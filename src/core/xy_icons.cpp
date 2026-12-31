// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "core/xy_icons.h"

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include "common/logging/log.h"
#include "core/core.h"
#include "core/file_sys/romfs_reader.h"
#include "core/loader/loader.h"
#include "video_core/texture/texture_decode.h"
#include "xy/garc.h"

namespace Core::XYIcons {
namespace {
std::mutex mutex;
std::unordered_map<unsigned, std::vector<int>> icons;
std::atomic<bool> started{false};
std::atomic<unsigned> generation{0};

u32 R32(const std::vector<u8>& b, std::size_t at) {
    if (at + 4 > b.size())
        return 0xFFFFFFFF;
    u32 v;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
u16 R16(std::span<const u8> b, std::size_t at) {
    return at + 2 <= b.size() ? static_cast<u16>(b[at] | b[at + 1] << 8) : 0;
}

struct RomFile {
    std::string path;
    u64 offset, size;
};

// Lista os arquivos do RomFS (nível 3) cujo caminho começa com "a/".
std::vector<RomFile> ListFiles(FileSys::RomFSReader& romfs) {
    std::vector<RomFile> out;
    std::vector<u8> head(0x28);
    if (romfs.ReadFile(0, head.size(), head.data()) != head.size())
        return out;
    const u32 dir_off = R32(head, 0x0C), dir_len = R32(head, 0x10);
    const u32 file_off = R32(head, 0x1C), file_len = R32(head, 0x20), data_off = R32(head, 0x24);
    if (dir_len > (8u << 20) || file_len > (32u << 20))
        return out;
    std::vector<u8> dirs(dir_len), files(file_len);
    if (romfs.ReadFile(dir_off, dir_len, dirs.data()) != dir_len ||
        romfs.ReadFile(file_off, file_len, files.data()) != file_len)
        return out;
    auto name = [](const std::vector<u8>& table, std::size_t at, u32 len) {
        std::string s;
        for (u32 i = 0; i + 1 < len && at + i + 1 < table.size(); i += 2)
            s += static_cast<char>(table[at + i]); // os nomes do RomFS do jogo são ASCII
        return s;
    };
    // Percorre a árvore a partir da raiz (entrada 0), com limite de profundidade e de itens.
    std::vector<std::pair<u32, std::string>> stack{{0u, std::string{}}};
    unsigned guard = 0;
    while (!stack.empty() && ++guard < 100000) {
        const auto [d, prefix] = stack.back();
        stack.pop_back();
        if (d + 0x18 > dirs.size())
            continue;
        const u32 child = R32(dirs, d + 8), file = R32(dirs, d + 12);
        for (u32 f = file; f != 0xFFFFFFFF && f + 0x20 <= files.size() && ++guard < 100000;
             f = R32(files, f + 4)) {
            u64 off, size;
            std::memcpy(&off, files.data() + f + 8, 8);
            std::memcpy(&size, files.data() + f + 16, 8);
            const std::string path = prefix + name(files, f + 0x20, R32(files, f + 0x1C));
            if (path.rfind("a/", 0) == 0)
                out.push_back({path, data_off + off, size});
        }
        for (u32 c = child; c != 0xFFFFFFFF && c + 0x18 <= dirs.size() && ++guard < 100000;
             c = R32(dirs, c + 4)) {
            const std::string sub = prefix + name(dirs, c + 0x18, R32(dirs, c + 0x14)) + "/";
            if (prefix.empty() || prefix.rfind("a/", 0) == 0 || sub == "a/")
                stack.push_back({c, sub});
        }
    }
    return out;
}

// Descompressão LZ11 (formato comum dos arquivos do 3DS). Vazio se os dados não forem LZ11 válidos.
std::vector<u8> Lz11(std::span<const u8> in) {
    if (in.size() < 4 || in[0] != 0x11)
        return {};
    std::size_t size = in[1] | in[2] << 8 | in[3] << 16, pos = 4;
    if (size == 0) {
        if (in.size() < 8)
            return {};
        size = in[4] | in[5] << 8 | in[6] << 16 | static_cast<std::size_t>(in[7]) << 24;
        pos = 8;
    }
    if (size > (4u << 20))
        return {};
    std::vector<u8> out;
    out.reserve(size);
    while (out.size() < size && pos < in.size()) {
        const u8 flags = in[pos++];
        for (int bit = 7; bit >= 0 && out.size() < size; --bit) {
            if (!(flags >> bit & 1)) {
                if (pos >= in.size())
                    return {};
                out.push_back(in[pos++]);
                continue;
            }
            if (pos + 1 >= in.size())
                return {};
            std::size_t len, disp;
            const u8 b0 = in[pos];
            switch (b0 >> 4) {
            case 0:
                if (pos + 2 >= in.size())
                    return {};
                len = (((b0 & 0xF) << 4) | (in[pos + 1] >> 4)) + 0x11;
                disp = (((in[pos + 1] & 0xF) << 8) | in[pos + 2]) + 1;
                pos += 3;
                break;
            case 1:
                if (pos + 3 >= in.size())
                    return {};
                len = (((b0 & 0xF) << 12) | (in[pos + 1] << 4) | (in[pos + 2] >> 4)) + 0x111;
                disp = (((in[pos + 2] & 0xF) << 8) | in[pos + 3]) + 1;
                pos += 4;
                break;
            default:
                len = (b0 >> 4) + 1;
                disp = (((b0 & 0xF) << 8) | in[pos + 1]) + 1;
                pos += 2;
                break;
            }
            if (disp > out.size())
                return {};
            for (std::size_t i = 0; i < len && out.size() < size; ++i)
                out.push_back(out[out.size() - disp]);
        }
    }
    return out.size() == size ? out : std::vector<u8>{};
}

// Um arquivo do GARC, já descomprimido se vier em LZ11.
std::vector<u8> Entry(std::span<const u8> garc, unsigned index) {
    const auto f = Cashew::XY::File(garc, index);
    if (!f)
        return {};
    if (!f->empty() && (*f)[0] == 0x11) {
        auto plain = Lz11(*f);
        if (!plain.empty())
            return plain;
    }
    return {f->begin(), f->end()};
}

// Rodapé de uma textura CLIM: largura, altura e formato (ordem do formato do arquivo, não da GPU).
struct Clim {
    u32 width, height, format, data;
};
std::optional<Clim> ReadClim(std::span<const u8> f) {
    if (f.size() < 0x28)
        return {};
    const auto foot = f.subspan(f.size() - 0x28);
    if (std::memcmp(foot.data(), "CLIM", 4) != 0 || std::memcmp(foot.data() + 0x14, "imag", 4) != 0)
        return {};
    return Clim{R16(foot, 0x1C), R16(foot, 0x1E), foot[0x20], static_cast<u32>(f.size() - 0x28)};
}

std::optional<Pica::TexturingRegs::TextureFormat> GpuFormat(u32 clim) {
    using F = Pica::TexturingRegs::TextureFormat;
    static constexpr F map[] = {F::I8, F::A8, F::IA4, F::IA8, F::RG8, F::RGB565, F::RGB8,
                                F::RGB5A1, F::RGBA4, F::RGBA8, F::ETC1, F::ETC1A4, F::I4, F::A4};
    if (clim >= std::size(map))
        return {};
    return map[clim];
}

u32 Pow2(u32 v) {
    u32 p = 8;
    while (p < v)
        p <<= 1;
    return p;
}

// Lê um pixel de 16 bits em RGBA5551 ou RGBA4.
u32 Pixel16(const u8* p, bool rgba4) {
    const u16 v = static_cast<u16>(p[0] | p[1] << 8);
    if (rgba4) {
        const u32 r = (v >> 12) & 15, g = (v >> 8) & 15, b = (v >> 4) & 15, a = v & 15;
        return (a * 17) << 24 | (r * 17) << 16 | (g * 17) << 8 | (b * 17);
    }
    const u32 r = (v >> 11) & 31, g = (v >> 6) & 31, b = (v >> 1) & 31, a = v & 1;
    return (a ? 0xFFu : 0u) << 24 | ((r << 3) | (r >> 2)) << 16 | ((g << 3) | (g >> 2)) << 8 | ((b << 3) | (b >> 2));
}

u32 Morton8(u32 x, u32 y) {
    static constexpr u8 xl[8] = {0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15};
    static constexpr u8 yl[8] = {0x00, 0x02, 0x08, 0x0a, 0x20, 0x22, 0x28, 0x2a};
    return xl[x & 7] + yl[y & 7];
}

// Quanto a figura parece uma figura: pixels opacos com vizinhos opacos contam, pixels soltos descontam.
long Coherence(const std::vector<u32>& px, u32 w, u32 h) {
    long score = 0, opaque = 0;
    auto op = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < static_cast<int>(w) && y < static_cast<int>(h) && (px[y * w + x] >> 24) > 16;
    };
    for (int y = 0; y < static_cast<int>(h); ++y)
        for (int x = 0; x < static_cast<int>(w); ++x) {
            if (!op(x, y))
                continue;
            ++opaque;
            const int n = op(x - 1, y) + op(x + 1, y) + op(x, y - 1) + op(x, y + 1);
            score += n >= 3 ? 2 : n == 0 ? -4 : 0;
        }
    if (opaque < static_cast<long>(w * h) / 20)
        return -1000000;
    // Ícones têm a borda transparente e alfa quase sempre 0 ou cheio: borda opaca e alfa parcial descontam.
    long border = 0, partial = 0;
    for (u32 x = 0; x < w; ++x)
        border += op(x, 0) + op(x, h - 1);
    for (u32 y = 0; y < h; ++y)
        border += op(0, y) + op(w - 1, y);
    for (const u32 c : px) {
        const u32 a = c >> 24;
        partial += a > 0 && a < 0xFF;
    }
    return score - border * 6 - partial * 3;
}

std::atomic<int> chosen_mode{-1};

// Decodifica e recorta ao contorno (pixels com alfa).
std::vector<int> Decode(std::span<const u8> f) {
    const auto clim = ReadClim(f);
    if (!clim || !clim->width || !clim->height || clim->width > 256 || clim->height > 256)
        return {};
    std::vector<u32> px;
    u32 tw = 0, th = 0;
    const bool sixteen = clim->format == 7 || clim->format == 8 || clim->format == 5;
    if (sixteen) {
        // Pixels de 16 bits: testa as organizações possíveis (8x8 em ordem Z ou linear, de cima ou de baixo,
        // RGBA5551 ou RGBA4) e fica com a que forma a figura mais coerente.
        const u32 a8w = (clim->width + 7) & ~7u, a8h = (clim->height + 7) & ~7u;
        const std::pair<u32, u32> sizes[] = {{Pow2(clim->width), Pow2(clim->height)}, {a8w, a8h}};
        long best = -2000000;
        int mode = chosen_mode.load();
        for (const auto [w, h] : sizes) {
            if (static_cast<std::size_t>(w) * h * 2 > clim->data)
                continue;
            for (int m = 0; m < 8; ++m) {
                if (mode >= 0 && m != mode)
                    continue;
                const bool rgba4 = m & 1, tiled = !(m & 2), flip = m & 4;
                std::vector<u32> img(w * h);
                for (u32 y = 0; y < h; ++y)
                    for (u32 x = 0; x < w; ++x) {
                        const u32 yy = flip ? h - 1 - y : y;
                        const std::size_t at = tiled ? ((yy / 8) * (w / 8) + x / 8) * 64 + Morton8(x, yy) : yy * w + x;
                        img[y * w + x] = Pixel16(f.data() + at * 2, rgba4);
                    }
                // Empate entre RGBA5551 e RGBA4 (mesmo contorno, alfa limpo nos dois): só o RGBA4 verdadeiro tem
                // alfa limpo lido como RGBA4, então ele leva o desempate.
                const long score = Coherence(img, w, h) + (rgba4 ? 1 : 0);
                if (score > best) {
                    best = score;
                    px = std::move(img);
                    tw = w;
                    th = h;
                    if (mode < 0)
                        chosen_mode = m; // a primeira figura boa decide para todas
                }
            }
            if (!px.empty())
                break;
        }
    } else {
        using F = Pica::TexturingRegs::TextureFormat;
        const auto format = GpuFormat(clim->format);
        if (!format)
            return {};
        Pica::Texture::TextureInfo info{};
        info.format = *format;
        info.width = Pow2(clim->width);
        info.height = Pow2(clim->height);
        info.SetDefaultStride();
        if (static_cast<std::size_t>(info.stride) * (info.height / 8) > clim->data)
            return {};
        tw = info.width;
        th = info.height;
        px.resize(tw * th);
        for (u32 y = 0; y < th; ++y)
            for (u32 x = 0; x < tw; ++x) {
                const auto c = Pica::Texture::LookupTexture(f.data(), x, y, info);
                px[y * tw + x] = static_cast<u32>(c.a()) << 24 | c.r() << 16 | c.g() << 8 | c.b();
            }
        (void)sizeof(F);
    }
    if (px.empty())
        return {};
    int x0 = tw, y0 = th, x1 = -1, y1 = -1;
    for (u32 y = 0; y < th; ++y)
        for (u32 x = 0; x < tw; ++x)
            if ((px[y * tw + x] >> 24) > 16) {
                x0 = std::min<int>(x0, x);
                y0 = std::min<int>(y0, y);
                x1 = std::max<int>(x1, x);
                y1 = std::max<int>(y1, y);
            }
    if (x1 < 0)
        return {};
    std::vector<int> out{x1 - x0 + 1, y1 - y0 + 1};
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            out.push_back(static_cast<int>(px[y * tw + x]));
    return out;
}

void Load(std::shared_ptr<FileSys::RomFSReader> romfs, unsigned gen) {
    const auto files = ListFiles(*romfs);
    for (const auto& file : files) {
        if (gen != generation)
            return;
        if (file.size < 0x40 || file.size > (24u << 20))
            continue;
        std::vector<u8> head(0x40);
        if (romfs->ReadFile(file.offset, head.size(), head.data()) != head.size() ||
            std::memcmp(head.data(), "CRAG", 4) != 0)
            continue;
        const u32 fato = R32(head, 4);
        if (fato + 12 > head.size())
            continue;
        const u16 count = static_cast<u16>(head[fato + 8] | head[fato + 9] << 8);
        if (count < 700 || count > 1400)
            continue;
        std::vector<u8> garc(file.size);
        if (romfs->ReadFile(file.offset, garc.size(), garc.data()) != garc.size())
            continue;
        // O GARC de ícones: as primeiras espécies são texturas CLIM de 40x30.
        unsigned hits = 0;
        for (unsigned i = 1; i <= 4; ++i) {
            const auto f = Entry(garc, i);
            const auto c = ReadClim(f);
            hits += c && c->width == 40 && c->height == 30;
        }
        if (hits < 3)
            continue;
        std::unordered_map<unsigned, std::vector<int>> found;
        for (unsigned species = 1; species <= 721 && species < count; ++species) {
            const auto f = Entry(garc, species);
            auto icon = Decode(f);
            if (!icon.empty())
                found.emplace(species, std::move(icon));
        }
        {
            const auto f = Entry(garc, 1);
            if (const auto c = ReadClim(f))
                LOG_INFO(Core, "[cashew] tela única: ícone 1 = {}x{}, formato {}, {} bytes de imagem", c->width, c->height,
                         c->format, c->data);
        }
        {
            const auto f = Entry(garc, 1);
            const auto raw = Cashew::XY::File(garc, 1);
            std::string hex;
            for (std::size_t i = 0; i < 32 && i < f.size(); ++i)
                hex += fmt::format("{:02x}", f[i]);
            LOG_INFO(Core, "[cashew] tela única: ícone 1 começa com {} (arquivo {} bytes, comprimido: {}), modo {}", hex,
                     raw ? raw->size() : 0, raw && !raw->empty() && (*raw)[0] == 0x11 ? "sim" : "não",
                     chosen_mode.load());
        }
        LOG_INFO(Core, "[cashew] tela única: {} ícones lidos do jogo ({})", found.size(), file.path);
        std::scoped_lock lock(mutex);
        if (gen == generation)
            icons = std::move(found);
        return;
    }
    LOG_INFO(Core, "[cashew] tela única: arquivo de ícones não encontrado no jogo");
}
} // namespace

void Start() {
    if (started.exchange(true))
        return;
    std::shared_ptr<FileSys::RomFSReader> romfs;
    auto& system = System::GetInstance();
    if (system.GetAppLoader().ReadRomFS(romfs) != Loader::ResultStatus::Success || !romfs) {
        LOG_INFO(Core, "[cashew] tela única: RomFS indisponível para os ícones");
        return;
    }
    std::thread(Load, std::move(romfs), generation.load()).detach();
}

void Reset() {
    ++generation;
    chosen_mode = -1;
    started = false;
    std::scoped_lock lock(mutex);
    icons.clear();
}

std::vector<int> Icon(unsigned species) {
    std::scoped_lock lock(mutex);
    const auto it = icons.find(species);
    return it == icons.end() ? std::vector<int>{} : it->second;
}
} // namespace Core::XYIcons
