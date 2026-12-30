// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <array>
#include <cstdint>

namespace Cashew::XY {
constexpr bool Supported(std::uint64_t title) {
    return title == 0x0004000000055D00 || title == 0x0004000000055E00;
}
struct Move {
    int pp{}, max_pp{};
};
struct Member {
    int level{}, hp{}, max_hp{};
    std::array<Move, 4> moves{};
    bool Valid() const;
};
using Party = std::array<Member, 6>;
enum class Scene { Hidden, Field, Menu, Commands, Moves, Detail, Waiting };
enum class Action { Open, Close, Party, Bag, Original, Fight, Items, Escape, Switch,
                    Move1, Move2, Move3, Move4, Back };
struct Session {
    Scene scene{};
    Party party{};
    unsigned revision{1};
    void Enter(Scene next);
    bool Accepts(Action action, unsigned stamp) const;
    bool Choose(Action action, unsigned stamp);
};
} // namespace Cashew::XY
