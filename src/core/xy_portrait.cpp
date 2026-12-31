// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include <algorithm>
#include <utility>
#include <bit>
#include <cmath>
#include <string_view>
#include <unordered_set>
#include "core/xy_portrait.h"

namespace Core::XYIcons {
namespace {
using Byte = std::uint8_t;
using Word = std::uint32_t;
using Bytes = std::span<const Byte>;
using Offset = std::size_t;
struct Block {
    Bytes data;
    bool has(Offset p, Offset n) const {
        return p <= data.size() && n <= data.size() - p;
    }
    Word u(Offset p) const {
        if (!has(p, 4))
            return 0;
        return data[p] | data[p + 1] << 8 | data[p + 2] << 16 | Word(data[p + 3]) << 24;
    }
    float f(Offset p) const {
        return std::bit_cast<float>(u(p));
    }
};

// BCH 7. Offsets in the command lists and object tables are relative to different sections.
struct Bch : Block {
    Offset meta{}, strings{}, gpu{}, raw{};
    bool open(Bytes bytes, char type) {
        data = bytes;
        if (!has(0, 12) || data[0] != 'P' || data[1] != type || u(4) > u(8) || !has(0, u(8)))
            return false;
        data = bytes.subspan(u(4), u(8) - u(4));
        meta = u(8);
        strings = u(12);
        gpu = u(16);
        raw = u(20);
        return u(0) == 0x484342 && has(0, 56) && data[4] == 7 && meta >= 56 && meta < strings &&
               strings < gpu && gpu < raw && has(raw, u(40)) && has(u(24), u(44));
    }
    std::string_view name(Offset p) const {
        const auto start = strings + u(p);
        if (start >= gpu)
            return {};
        std::string_view s(reinterpret_cast<const char*>(data.data() + start),
                           std::min<Offset>(128, gpu - start));
        return s.substr(0, s.find('\0'));
    }
};
struct Texture {
    Bytes bytes;
    int w, h, step;
    Word pixel(float x, float y) const {
        int i = std::min(w - 1, int(std::abs(std::remainder(x, 2.f)) * w));
        int j = (h - 1 - int((y - std::floor(y)) * h)) & (h - 1);
        auto spread = [](int n) { return (n & 1) | ((n & 2) << 1) | ((n & 4) << 2); };
        int offset = ((j & ~7) * w + (i & ~7) * 8 + spread(i) + 2 * spread(j)) * step;
        const auto* c = bytes.data() + offset;
        return (step == 4 ? Word(c[0]) << 24 : 0xff000000u) | c[step - 1] << 16 | c[step - 2] << 8 |
               c[step - 3];
    }
};
Texture Find(const Bch& t, std::string_view name) {
    auto table = t.meta + t.u(t.meta + 36);
    for (unsigned i = 0; i < std::min(128u, t.u(t.meta + 40)); ++i) {
        auto entry = t.meta + t.u(table + i * 4);
        if (name.empty() || t.name(entry + 28) != name)
            continue;
        auto cmd = t.gpu + t.u(entry);
        int h = t.u(cmd) & 65535, w = t.u(cmd) >> 16;
        int step = t.u(cmd + 16) == 0 ? 4 : t.u(cmd + 16) == 1 ? 3 : 0;
        Offset p = t.raw + t.u(cmd + 8);
        if (step && w >= 8 && h >= 8 && w <= 1024 && h <= 1024 && !(w & (w - 1)) &&
            !(h & (h - 1)) && t.has(p, w * h * step))
            return {t.data.subspan(p, w * h * step), w, h, step};
    }
    return {};
}
struct Vertex {
    float x, y, z, u, v, light;
};
struct Triangle {
    Vertex a, b, c;
    Texture tex;
};
constexpr int N = 384;
struct Raster {
    std::vector<Triangle> triangles;
    std::vector<float> depth = std::vector<float>(N * N, -1e10f);
    std::vector<int> image = std::vector<int>(N * N + 2);
    int budget = 20000000;
    bool draw(const Triangle& tri) {
        const auto& [a, b, c, tex] = tri;
        float det = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
        if (std::abs(det) < 0.001f)
            return true;
        int left = std::max(0, int(std::min({a.x, b.x, c.x}))),
            right = std::min(N - 1, int(std::max({a.x, b.x, c.x})));
        int top = std::max(0, int(std::min({a.y, b.y, c.y}))),
            bottom = std::min(N - 1, int(std::max({a.y, b.y, c.y})));
        budget -= (right - left + 1) * (bottom - top + 1);
        if (budget < 0)
            return false;
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x) {
                float l = ((b.y - c.y) * (x - c.x) + (c.x - b.x) * (y - c.y)) / det;
                float m = ((c.y - a.y) * (x - c.x) + (a.x - c.x) * (y - c.y)) / det;
                float n = 1 - l - m;
                if (l < 0 || m < 0 || n < 0)
                    continue;
                int idx = y * N + x;
                float z = l * a.z + m * b.z + n * c.z;
                if (z < depth[idx])
                    continue;
                Word pixel = tex.pixel(l * a.u + m * b.u + n * c.u, l * a.v + m * b.v + n * c.v);
                if ((pixel >> 24) < 128)
                    continue;
                float light = std::clamp(l * a.light + m * b.light + n * c.light, 0.72f, 1.08f);
                auto chan = [&](int shift) {
                    return std::min(255u, Word(((pixel >> shift) & 255) * light)) << shift;
                };
                image[idx + 2] = 0xff000000u | chan(16) | chan(8) | chan(0);
                depth[idx] = z;
            }
        return true;
    }
    std::vector<int> render() {
        float xmin = 1e9f, ymin = 1e9f, xmax = -1e9f, ymax = -1e9f;
        for (auto& t : triangles)
            for (auto v : {t.a, t.b, t.c}) {
                xmin = std::min(xmin, v.x);
                xmax = std::max(xmax, v.x);
                ymin = std::min(ymin, v.y);
                ymax = std::max(ymax, v.y);
            }
        if (xmax - xmin < 0.01f || ymax - ymin < 0.01f)
            return {};
        float scale = (N - 12) / std::max(xmax - xmin, ymax - ymin);
        for (auto& t : triangles) {
            for (auto v : {&t.a, &t.b, &t.c}) {
                v->x = (v->x - (xmin + xmax) * 0.5f) * scale + N / 2;
                v->y = (ymax - v->y) * scale + 6;
            }
            if (!draw(t))
                return {};
        }
        if (std::none_of(image.begin() + 2, image.end(), [](int pixel) { return pixel != 0; }))
            return {};
        image[0] = image[1] = N;
        return std::move(image);
    }
};
} // namespace

std::vector<int> Portrait(Bytes model, Bytes textures) {
    Bch b, t;
    if (!b.open(model, 'C') || !t.open(textures, 'T'))
        return {};
    Offset root = b.meta + b.u(b.meta + b.u(b.meta));
    Offset materials = b.meta + b.u(root + 52), meshes = b.meta + b.u(root + 64);
    if (!b.u(root + 68) || b.u(root + 68) > 128 || b.u(44) > 262144)
        return {};
    // Relocation type distinguishes 16-bit from 8-bit PICA indices.
    std::unordered_set<Word> wide, narrow;
    for (Offset i = b.u(24); i + 4 <= Offset(b.u(24)) + b.u(44); i += 4) {
        Word rel = b.u(i);
        if ((rel >> 24) == 0x4e)
            wide.insert((rel & 0xffffff) * 4);
        if ((rel >> 24) == 0x50)
            narrow.insert((rel & 0xffffff) * 4);
    }
    Raster r;
    for (unsigned i = 0; i < b.u(root + 68); ++i) {
        auto mesh = meshes + i * 56;
        auto material = materials + (b.u(mesh) & 65535) * 88;
        Texture tex = Find(t, b.name(material + 72));
        float sx = b.f(b.meta + b.u(material) + 16), sy = b.f(b.meta + b.u(material) + 20);
        if (tex.bytes.empty())
            return {};
        auto cmd = b.gpu + b.u(mesh + 8);
        // X/Y interleaves float3 position, normal, optional tangent and float2 UV0.
        Word attrs = b.u(cmd + 40), mapping = b.u(cmd + 16);
        int stride = (b.u(cmd + 56) >> 16) & 255;
        int uv = (mapping & 0xffff) == 0x2410 ? 24 : 36;
        if ((attrs & 255) != 0xbb || stride < uv + 8 || (b.u(cmd + 36) & 65535) != 0x200)
            return {};
        Offset base = b.raw + b.u(cmd + 48);
        auto vertex = [&](unsigned idx, Vertex& v) {
            Offset p = base + idx * stride;
            if (!b.has(p, stride))
                return false;
            float x = b.f(p), y = b.f(p + 4), z = b.f(p + 8);
            v = {0.96f * x + 0.28f * z,
                 y,
                 0.96f * z - 0.28f * x,
                 sx * b.f(p + uv),
                 sy * b.f(p + uv + 4),
                 0.91f + 0.18f * b.f(p + 16) + 0.1f * b.f(p + 20) - 0.08f * b.f(p + 12)};
            return std::abs(v.x) < 1e5f && std::abs(y) < 1e5f && std::abs(v.z) < 1e5f &&
                   std::abs(v.u) < 1000 && std::abs(v.v) < 1000 && std::isfinite(v.light);
        };
        if (b.u(mesh + 20) > 128)
            return {};
        for (unsigned j = 0; j < b.u(mesh + 20); ++j) {
            Offset sub = b.meta + b.u(mesh + 16) + 52 * j;
            Word off = b.u(sub + 44);
            Offset ic = b.gpu + off;
            if (!b.has(ic, 28) || (!wide.contains(off + 16) && !narrow.contains(off + 16)))
                return {};
            bool big = wide.contains(off + 16);
            Offset indices = b.raw + b.u(ic + 16);
            Word count = b.u(ic + 24);
            if (count % 3 || count > 150000 || r.triangles.size() + count / 3 > 50000 ||
                !b.has(indices, count * (big ? 2 : 1)))
                return {};
            for (unsigned k = 0; k < count; k += 3) {
                Triangle tri{{}, {}, {}, tex};
                for (auto v : {&tri.a, &tri.b, &tri.c}) {
                    unsigned idx = b.data[indices++];
                    if (big)
                        idx |= b.data[indices++] << 8;
                    if (!vertex(idx, *v))
                        return {};
                }
                r.triangles.push_back(tri);
            }
        }
    }
    return r.render();
}
} // namespace Core::XYIcons
