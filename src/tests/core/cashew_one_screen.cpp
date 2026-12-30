// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
#include <catch2/catch_test_macros.hpp>
#include "core/cashew_one_screen.h"
#include "core/xy_bridge.h"

TEST_CASE("Cashew touch controls follow the lower display", "[core]") {
    using namespace Core::CashewOneScreen;
    const auto layout = [] { return MakeLayout(1280, 576, false); };
    Reset(0x0004000000055D00);
    REQUIRE(!layout().bottom_screen_enabled);
    OnPad(true, false);
    REQUIRE(layout().bottom_screen_enabled);
    REQUIRE(layout().bottom_screen.GetHeight() > 500);
    OnPad(false, true);
    REQUIRE(!layout().bottom_screen_enabled);
    OnModule("DllBattle", true);
    REQUIRE(NeedsSamples());
    Samples dim{};
    dim[0] = {52, 5, 8};
    dim[3] = {53, 39, 3};
    dim[6] = {5, 7, 47};
    Observe(dim, Version());
    REQUIRE(layout().cashew_widget_count == 0);
    Samples commands{};
    commands[1] = {212, 50, 55};
    commands[4] = {233, 161, 25};
    commands[7] = {20, 97, 180};
    Observe(commands, Version());
    REQUIRE(layout().cashew_widget_count == 4);
    OnWidgetTap(0, Version());
    REQUIRE(!layout().bottom_screen_enabled);
    Samples moves{};
    moves[12] = moves[13] = {18, 104, 194};
    Observe(moves, Version());
    const auto stamp = Version();
    Observe(commands, stamp - 1);
    REQUIRE(layout().cashew_widget_count == 5);
    for (auto [w, h] : {std::pair{1280u, 576u}, {1920u, 1080u}, {1080u, 2400u}}) {
        const auto frame = MakeLayout(w, h, w < h);
        REQUIRE(!frame.bottom_screen_enabled);
        for (unsigned i = 0; i < frame.cashew_widget_count; ++i) {
            const auto& item = frame.cashew_widgets[i];
            const auto& r = item.dst;
            REQUIRE(r.left >= frame.top_screen.left);
            REQUIRE(r.right <= frame.top_screen.right);
            REQUIRE(r.bottom <= frame.top_screen.bottom);
            REQUIRE(item.Contains((r.left + r.right) / 2, (r.top + r.bottom) / 2));
            REQUIRE(!item.Contains(r.left, r.top));
            REQUIRE(item.mask_cx > item.src.left);
            REQUIRE(item.mask_cx < item.src.right);
        }
    }
    Observe({}, Version());
    REQUIRE(layout().cashew_widget_count == 0);
    Observe(commands, Version());
    OnWidgetTap(1, Version());
    Observe(commands, Version());
    REQUIRE(layout().bottom_screen_enabled);
    Observe({}, Version());
    Observe(commands, Version());
    REQUIRE(layout().cashew_widget_count == 4);
    OnModule("DllBattle", false);
    Observe(moves, stamp);
    REQUIRE(layout().cashew_widget_count == 0);
    Reset(123);
    OnPad(true, false);
    REQUIRE(!layout().bottom_screen_enabled);
    TogglePanel();
    REQUIRE(layout().bottom_screen_enabled);
    Reset(0);
    REQUIRE(!layout().bottom_screen_enabled);
}


TEST_CASE("XY ignores stale taps, rejects bad stats and isolates other titles", "[core]") {
    using namespace Core::CashewOneScreen;
    using Cashew::XY::Action;
    Core::XYBridge::Record raw{};
    raw[0] = 26;
    raw[2] = 17;
    raw[10] = 7;
    raw[266] = 34;
    raw[267] = 35;
    auto member = Core::XYBridge::Decode(raw);
    REQUIRE(member.Valid());
    raw[2] = 80;
    REQUIRE(!Core::XYBridge::Decode(raw).Valid());
    for (const auto id : {0x0004000000055D00ULL, 0x0004000000055E00ULL}) {
        Reset(id);
        OnModule("DllField", true);
        const auto field = ReadXY();
        REQUIRE(RequestXY(static_cast<int>(Action::Open), field[1]));
        REQUIRE(PollXY(true).buttons == (1u << 10));
        OnPad(true, false);
        const auto menu = ReadXY();
        REQUIRE(menu[0] == 2);
        REQUIRE(!RequestXY(static_cast<int>(Action::Open), field[1]));
        for (int i=0; i<3; ++i) REQUIRE(PollXY(true).buttons == (1u << 10));
        const auto released_x = PollXY(true);
        REQUIRE(!released_x.frames);
        REQUIRE(!released_x.buttons);
        REQUIRE(RequestXY(static_cast<int>(Action::Close), menu[1]));
        for (int i = 0; i < 4; ++i) REQUIRE(PollXY(true).buttons == (1u << 1));
        REQUIRE(!PollXY(true).buttons);
        OnPad(false, true);
        REQUIRE(ReadXY()[0] == 1);
        OnPad(true, false);
        REQUIRE(RequestXY(static_cast<int>(Action::Original), ReadXY()[1]));
        OnPad(false, true);
        REQUIRE(ReadXY()[0] == 1);
        OnPad(true, false);
        REQUIRE(RequestXY(static_cast<int>(Action::Party), ReadXY()[1]));
        REQUIRE(PollXY(true).x == 52);
        OnModule("DllBattle", true);
        REQUIRE(!PollXY(true).frames);
        UpdateParty({member}, Version());
        REQUIRE(ReadXY()[4] == 17);
        OnModule("DllBattle", false);
        REQUIRE(ReadXY()[3] == 7);
        OnModule("DllField", false);
        REQUIRE(ReadXY()[0] == 0);
    }
    Reset(0x000400000011C400);
    OnModule("DllField", true);
    REQUIRE(ReadXY()[0] == 0);
    REQUIRE(ReadXY()[3] == 0);
    Reset(0);
}
