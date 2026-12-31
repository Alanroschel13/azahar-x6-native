// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "core/xy_icons.h"
#include "core/xy_portrait.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <functional>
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
std::atomic<u32> icon_count{0};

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
        if (u64{d} + 0x18 > dirs.size())
            continue;
        const u32 child = R32(dirs, d + 8), file = R32(dirs, d + 12);
        for (u32 f = file; f != 0xFFFFFFFF && u64{f} + 0x20 <= files.size() && ++guard < 100000;
             f = R32(files, f + 4)) {
            u64 off, size;
            std::memcpy(&off, files.data() + f + 8, 8);
            std::memcpy(&size, files.data() + f + 16, 8);
            const std::string path = prefix + name(files, f + 0x20, R32(files, f + 0x1C));
            if (path.rfind("a/", 0) == 0)
                out.push_back({path, data_off + off, size});
        }
        for (u32 c = child; c != 0xFFFFFFFF && u64{c} + 0x18 <= dirs.size() && ++guard < 100000;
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

struct Raw {
    std::vector<u32> px;
    u32 w{}, h{};
};

// Decodifica uma textura de 16 bits numa das 8 organizações (ordem Z 8x8 ou linear; de cima ou de baixo;
// RGBA5551 ou RGBA4). Os outros formatos usam o decodificador do emulador.
Raw DecodeRaw(std::span<const u8> f, int mode) {
    Raw r;
    const auto clim = ReadClim(f);
    if (!clim || !clim->width || !clim->height || clim->width > 256 || clim->height > 256)
        return r;
    const bool sixteen = clim->format == 7 || clim->format == 8 || clim->format == 5;
    if (sixteen) {
        const u32 a8w = (clim->width + 7) & ~7u, a8h = (clim->height + 7) & ~7u;
        const std::pair<u32, u32> sizes[] = {{Pow2(clim->width), Pow2(clim->height)}, {a8w, a8h}};
        for (const auto [w, h] : sizes) {
            if (static_cast<std::size_t>(w) * h * 2 != clim->data)
                continue;
            const bool rgba4 = mode & 1, tiled = !(mode & 2), flip = mode & 4;
            r.px.resize(w * h);
            for (u32 y = 0; y < h; ++y)
                for (u32 x = 0; x < w; ++x) {
                    const u32 yy = flip ? h - 1 - y : y;
                    const std::size_t at = tiled ? ((yy / 8) * (w / 8) + x / 8) * 64 + Morton8(x, yy) : yy * w + x;
                    r.px[y * w + x] = Pixel16(f.data() + at * 2, rgba4);
                }
            r.w = w;
            r.h = h;
            return r;
        }
        return r;
    }
    const auto format = GpuFormat(clim->format);
    if (!format)
        return r;
    Pica::Texture::TextureInfo info{};
    info.format = *format;
    info.width = Pow2(clim->width);
    info.height = Pow2(clim->height);
    info.SetDefaultStride();
    if (static_cast<std::size_t>(info.stride) * (info.height / 8) > clim->data)
        return r;
    r.w = info.width;
    r.h = info.height;
    r.px.resize(r.w * r.h);
    for (u32 y = 0; y < r.h; ++y)
        for (u32 x = 0; x < r.w; ++x) {
            const auto c = Pica::Texture::LookupTexture(f.data(), x, y, info);
            r.px[y * r.w + x] = static_cast<u32>(c.a()) << 24 | c.r() << 16 | c.g() << 8 | c.b();
        }
    return r;
}

// Ícones de Pokémon do X/Y (a/0/9/3): apesar do rodapé dizer RGBA5551, os dados são u16 2, u16 nº de cores,
// a paleta em RGB5551 (alfa no bit 0) e índices em blocos 8x8 na ordem Z numa textura de 64x32: 4 bits
// (nibble alto primeiro) com até 16 cores, 8 bits com mais. Igual ao extrator público icons.py.
Raw DecodePaletted(std::span<const u8> f) {
    // Formato conferido com os bytes de dois ícones do jogo do usuário (Bulbasaur sai limpo):
    // u16 (2), u16 quantidade de cores (até 16), as cores em RGB5551 e então índices de 4 bits de uma textura
    // 64x32 em blocos 8x8 na ordem Z, nibble alto primeiro. Índice fora da paleta ou com alfa 0 = transparente.
    Raw r;
    constexpr u32 w = 64, h = 32;
    if (f.size() < 4)
        return r;
    const u32 colors = static_cast<u32>(f[2] | f[3] << 8);
    const bool wide = colors > 16; // um byte por pixel
    if (colors == 0 || colors > 256 || f.size() < 4 + colors * 2 + (wide ? w * h : w * h / 2))
        return r;
    std::array<u32, 256> pal{};
    for (unsigned i = 0; i < colors; ++i) {
        const u16 v = static_cast<u16>(f[4 + i * 2] | f[5 + i * 2] << 8);
        const u32 cr = (v >> 11) & 31, cg = (v >> 6) & 31, cb = (v >> 1) & 31;
        pal[i] = (v & 1) ? 0xFF000000u | ((cr << 3) | (cr >> 2)) << 16 | ((cg << 3) | (cg >> 2)) << 8 |
                               ((cb << 3) | (cb >> 2))
                         : 0u;
    }
    const u8* idx = f.data() + 4 + colors * 2;
    r.w = w;
    r.h = h;
    r.px.resize(w * h);
    for (u32 y = 0; y < h; ++y)
        for (u32 x = 0; x < w; ++x) {
            const u32 i = ((y / 8) * (w / 8) + x / 8) * 64 + Morton8(x, y);
            if (wide) {
                r.px[y * w + x] = pal[idx[i]];
                continue;
            }
            const u8 byte = idx[i / 2];
            r.px[y * w + x] = pal[i % 2 == 0 ? byte >> 4 : byte & 15];
        }
    return r;
}

// Tabela espécie -> ícones, no código do jogo (exefs/code.bin, carregado em 0x00100000; no X fica em
// 0x0053EA98). 16 bytes por espécie: u16 ícone, u16 ícone de fêmea, u32 endereço da lista de formas,
// u32 endereço da lista virada para a direita, u16 nº de formas, u16 nº de virados. Os ícones do GARC
// não seguem a ordem da Pokédex (formas e megas ficam intercaladas), por isso a tabela é obrigatória.
struct TableEntry {
    u16 index{}, female{};
    u32 form_ptr{};
    u16 form_count{};
};
constexpr std::size_t kEntry = 16;
constexpr std::size_t kTableBytes = 722 * kEntry;

u16 L16(const u8* q) { return static_cast<u16>(q[0] | q[1] << 8); }
u32 L32(const u8* q) { return q[0] | q[1] << 8 | q[2] << 16 | static_cast<u32>(q[3]) << 24; }

bool LooksLikeIconTable(const u8* p, std::size_t avail, u32 count) {
    if (avail < kTableBytes)
        return false;
    auto e = [&](unsigned i) { return p + i * kEntry; };
    // Assinatura: Bulbasaur está entre os primeiros ícones; das formas, pelo menos duas batem: Unown 28,
    // Arceus 17 ou 18, Vivillon 20.
    const u16 arceus = L16(e(493) + 12);
    if (L16(e(1)) > 2 ||
        (L16(e(201) + 12) == 28) + (arceus == 17 || arceus == 18) + (L16(e(666) + 12) == 20) < 2)
        return false;
    for (unsigned i = 1; i <= 721; ++i) {
        const u8* q = e(i);
        const u16 index = L16(q), female = L16(q + 2), forms = L16(q + 12), right = L16(q + 14);
        if (index == 0 || index >= count || female >= count || forms > 32 || right > 64)
            return false;
        if (i > 1 && index == L16(e(i - 1)))
            return false;
        const u32 fp = L32(q + 4), rp = L32(q + 8);
        if ((forms && (fp < 0x00100000u || fp >= 0x01000000u)) || (right && (rp < 0x00100000u || rp >= 0x01000000u)))
            return false;
    }
    return true;
}

std::mutex table_mutex;
std::vector<TableEntry> icon_table;                       // por espécie (vazio = ainda não achada)
std::unordered_map<unsigned, std::vector<u16>> form_icons; // espécie -> ícone de cada forma
bool forms_read = false;

// Recorta ao contorno (pixels com alfa): {largura, altura, pixels...}.
std::vector<int> Crop(const Raw& r) {
    int x0 = r.w, y0 = r.h, x1 = -1, y1 = -1;
    for (u32 y = 0; y < r.h; ++y)
        for (u32 x = 0; x < r.w; ++x)
            if ((r.px[y * r.w + x] >> 24) > 16) {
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
            out.push_back(static_cast<int>(r.px[y * r.w + x]));
    return out;
}

// The model GARC is about a GiB. Keep just its index and species directory in memory.
struct Resources {
    std::shared_ptr<FileSys::RomFSReader> reader;
    RomFile models{};
    std::vector<u8> index, directory, font;
    std::vector<int> moves;
    std::mutex io;

    std::vector<u8> read(const RomFile& file, u64 offset, u64 size) {
        if (size > (4u << 20) || !size || offset > file.size || size > file.size - offset ||
            file.offset > reader->GetSize() || file.size > reader->GetSize() - file.offset)
            return {};
        std::vector<u8> data(size);
        std::scoped_lock guard(io);
        if (reader->ReadFile(file.offset + offset, size, data.data()) != size)
            return {};
        return data;
    }

    std::vector<u8> part(unsigned number) {
        // X/Y version 4, one variant per entry.
        if (index.size() < 40 || number >= R16(index, 36))
            return {};
        const u64 alloc = 28ull + R32(index, 32);
        const u64 p = alloc + 12 + R32(index, 40 + 4 * number);
        if (p + 16 > index.size() || R32(index, p) != 1)
            return {};
        auto data = read(models, index.size() + R32(index, p + 4), R32(index, p + 12));
        if (!data.empty() && data.front() == 0x11)
            return Lz11(data);
        return data;
    }

    void load(const std::vector<RomFile>& files) {
        for (const auto& file : files) {
            if (file.path == "a/2/1/2") {
                auto garc = read(file, 0, file.size);
                moves.resize(618 * 4);
                for (unsigned id = 1; id < 618; ++id) {
                    auto entry = Cashew::XY::File(garc, id);
                    if (entry && entry->size() == 36)
                        std::copy_n(entry->begin() + 2, 4, moves.begin() + id * 4);
                }
            } else if (file.path == "a/1/8/5") {
                auto garc = read(file, 0, file.size);
                font = Entry(garc, 0);
            } else if (file.path == "a/0/0/7") {
                models = file;
                auto header = read(file, 0, 40);
                if (header.size() == 40 && !std::memcmp(header.data(), "CRAG", 4) &&
                    R32(header, 4) == 28 && R32(header, 20) == file.size) {
                    index = read(file, 0, R32(header, 16));
                    directory = part(0);
                }
            }
        }
    }
};
std::shared_ptr<Resources> resources;

void Load(std::shared_ptr<FileSys::RomFSReader> romfs, unsigned gen) {
    const auto files = ListFiles(*romfs);
    auto assets = std::make_shared<Resources>();
    assets->reader = romfs;
    assets->load(files);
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
        const int mode = 100; // paleta + índices de 4 bits (ver DecodePaletted)
        chosen_mode = mode;
        // Todos os ícones pelo número no arquivo; a espécie é ligada ao número pela tabela do jogo (Icon()).
        for (unsigned index = 0; index < count; ++index) {
            auto icon = Crop(DecodePaletted(Entry(garc, index)));
            if (!icon.empty())
                found.emplace(index, std::move(icon));
        }
        if (gen == generation)
            icon_count = count;
        {
            const auto f = Entry(garc, 1);
            if (const auto c = ReadClim(f))
                LOG_INFO(Core, "[cashew] tela única: ícone 1 = {}x{}, formato {}, {} bytes de imagem", c->width, c->height,
                         c->format, c->data);
            LOG_INFO(Core, "[cashew] tela única: modo dos ícones {}", mode);
        }
        LOG_INFO(Core, "[cashew] tela única: {} ícones lidos do jogo ({})", found.size(), file.path);
        std::scoped_lock lock(mutex);
        if (gen == generation) {
            resources = std::move(assets);
            icons = std::move(found);
        }
        return;
    }
    std::scoped_lock lock(mutex);
    if (gen == generation)
        resources = std::move(assets);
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
        std::scoped_lock lock(mutex);
        resources = std::make_shared<Resources>();
        return;
    }
    std::thread(Load, std::move(romfs), generation.load()).detach();
}

void Reset() {
    ++generation;
    chosen_mode = -1;
    icon_count = 0;
    {
        std::scoped_lock tl(table_mutex);
        icon_table.clear();
        form_icons.clear();
        forms_read = false;
    }
    started = false;
    std::scoped_lock lock(mutex);
    resources.reset();
    icons.clear();
}

std::vector<int> Moves() {
    std::scoped_lock lock(mutex);
    return resources ? resources->moves : std::vector<int>{};
}

std::vector<u8> Font() {
    std::scoped_lock lock(mutex);
    if (!resources)
        return {};
    if (resources->font.empty())
        return {0}; // leitura concluída sem fonte
    return resources->font;
}

std::vector<int> Model(unsigned key) {
    std::shared_ptr<Resources> assets;
    {
        std::scoped_lock lock(mutex);
        assets = resources;
    }
    if (!assets)
        return {}; // ainda carregando
    const unsigned species = key & 0xfff;
    const auto& table = assets->directory;
    if (!species || species > 721 || table.size() < species * 4)
        return {0};
    const unsigned p = (species - 1) * 4;
    const unsigned count = table[p + 2], flags = table[p + 3];
    const unsigned form = (key >> 16) & 31;
    const bool female = (key & 0x1000) && (flags & 2);
    const unsigned variant = form && (flags & 4) ? form + ((flags & 2) ? 1 : 0) : unsigned(female);
    if (variant >= count)
        return {0};
    const unsigned first = (R16(table, p) + variant) * 8 + 4;
    const auto mesh = assets->part(first);
    const auto texture = assets->part(first + ((key & 0x2000) ? 3 : 2));
    auto result = Portrait(mesh, texture);
    if (result.empty())
        return {0};
    return result;
}

std::vector<int> Icon(unsigned key) {
    const unsigned species = key & 0xFFF, female = (key >> 12) & 1, form = key >> 16;
    unsigned index;
    {
        std::scoped_lock tl(table_mutex);
        // Sem a tabela do jogo, não mostra nada (um número errado mostraria outro Pokémon).
        if (icon_table.size() < 722 || species == 0 || species > 721)
            return {};
        const auto& t = icon_table[species];
        // Espécie sem ícone próprio de fêmea pode trazer 0 ou o mesmo número: usa o ícone normal.
        index = female && t.female != 0 ? t.female : t.index;
        if (form) {
            const auto it = form_icons.find(species);
            if (it != form_icons.end() && form < it->second.size())
                index = it->second[form];
        }
    }
    std::scoped_lock lock(mutex);
    const auto it = icons.find(index);
    return it == icons.end() ? std::vector<int>{} : it->second;
}

u32 IconCount() {
    return icon_count.load();
}

bool HasTable() {
    std::scoped_lock tl(table_mutex);
    return !icon_table.empty();
}

// Procura a tabela na memória do jogo, um pedaço por chamada, na thread da emulação.
void OfferMemory(const u8* data, std::size_t size, u32 address) {
    const u32 count = icon_count.load();
    if (count == 0 || HasTable())
        return;
    for (std::size_t off = 0; off + kTableBytes <= size; off += 4) {
        if (!LooksLikeIconTable(data + off, size - off, count))
            continue;
        std::vector<TableEntry> t(722);
        for (unsigned i = 0; i < 722; ++i) {
            const u8* q = data + off + i * kEntry;
            t[i] = {L16(q), L16(q + 2), L32(q + 4), L16(q + 12)};
        }
        LOG_INFO(Core, "[cashew] tela única: tabela de ícones na memória em {:#010x}: 1->{}, 25->{}, 650->{}",
                 address + off, t[1].index, t[25].index, t[650].index);
        std::scoped_lock tl(table_mutex);
        icon_table = std::move(t);
        return;
    }
}

void ReadForms(const std::function<bool(u32, u32, std::vector<u8>&)>& read) {
    std::vector<std::pair<unsigned, TableEntry>> todo;
    {
        std::scoped_lock tl(table_mutex);
        if (icon_table.empty() || forms_read)
            return;
        for (unsigned i = 1; i <= 721; ++i)
            if (icon_table[i].form_count && !form_icons.contains(i))
                todo.emplace_back(i, icon_table[i]);
    }
    const u32 count = icon_count.load();
    std::unordered_map<unsigned, std::vector<u16>> found;
    unsigned failed = 0;
    for (const auto& [species, t] : todo) {
        std::vector<u8> raw;
        if (!read(t.form_ptr, t.form_count * 2u, raw) || raw.size() < t.form_count * 2u) {
            ++failed; // tenta de novo na próxima chamada
            continue;
        }
        std::vector<u16> list(t.form_count);
        bool ok = true;
        for (unsigned f = 0; f < t.form_count; ++f)
            ok &= (list[f] = L16(raw.data() + 2 * f)) < count;
        if (ok)
            found.emplace(species, std::move(list));
    }
    std::scoped_lock tl(table_mutex);
    if (icon_table.empty())
        return; // Reset no meio do caminho
    form_icons.merge(found);
    if (failed == 0) {
        forms_read = true;
        LOG_INFO(Core, "[cashew] tela única: formas de {} espécies lidas", form_icons.size());
    }
}
} // namespace Core::XYIcons
