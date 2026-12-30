// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "garc.h"
#include <bit>

namespace Cashew::XY {
namespace {
std::uint32_t Word(Bytes s, std::size_t i) {
    return s[i] | (s[i+1] << 8) | (s[i+2] << 16) | (std::uint32_t(s[i+3]) << 24);
}
bool Tag(Bytes s, const char* tag) {
    for (unsigned i = 0; i < 4; ++i)
        if (s[i] != tag[i]) return false;
    return true;
}
} // namespace

std::optional<Bytes> File(Bytes a, unsigned index, unsigned variant) {
    if (a.size() < 28 || !Tag(a, "CRAG") || Word(a, 20) != a.size() || variant >= 32)
        return {};
    const auto header = Word(a, 4);
    if (header < 28 || header > a.size() || Word(a, 12) != 4)
        return {};
    auto section = a.subspan(header);
    if (section.size() < 12 || !Tag(section, "OTAF"))
        return {};
    const auto table = Word(section, 4);
    if (table < 12 || table > section.size() || index >= (Word(section, 8) & 65535u) ||
        index >= (table - 12) / 4)
        return {};
    const auto offset = Word(section, 12 + index * 4);
    section = section.subspan(table);
    if (section.size() < 12 || !Tag(section, "BTAF"))
        return {};
    const auto alloc = Word(section, 4);
    if (alloc < 16 || alloc > section.size() || offset > alloc - 16)
        return {};
    const auto mask = Word(section, 12 + offset);
    const auto bit = 1u << variant;
    if (!(mask & bit)) return {};
    const auto entry = 16ull + offset + 12ull * std::popcount(mask & (bit - 1));
    if (entry + 12 > alloc) return {};
    const auto begin = Word(section, entry);
    const auto end = Word(section, entry + 4);
    const auto length = Word(section, entry + 8);
    section = section.subspan(alloc);
    if (section.size() < 12 || !Tag(section, "BMIF") || Word(section, 4) != 12 ||
        Word(a, 16) != a.size() - section.size() + 12 || Word(section, 8) > section.size() - 12 ||
        begin > end || end > Word(section, 8) || length > end - begin)
        return {};
    return section.subspan(12ull + begin, length);
}
} // namespace Cashew::XY
