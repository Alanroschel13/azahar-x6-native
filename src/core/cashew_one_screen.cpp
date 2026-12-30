// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version

#include <algorithm>
#include <atomic>
#include <mutex>
#include "core/cashew_one_screen.h"

namespace Core::CashewOneScreen {
namespace {
enum class View { Field, Waiting, Commands, Moves, Menu };
std::mutex mutex;
std::atomic<u32> version{1};
std::atomic<bool> sampling{false};
bool supported{}, battle{}, manual{}, entered_submenu{};
View view = View::Field;

void Show(View next) {
    if (view != next) {
        view = next;
        ++version;
    }
}

View Detect(const Samples& pixels) {
    auto matches = [&](unsigned group, auto predicate) {
        const auto first = pixels.begin() + group * 3;
        return std::count_if(first, first + 3, predicate);
    };
    const auto blue = [](RGB c) { return c.b > 85 && c.b > c.r + 32 && c.b > c.g + 12; };
    const auto red = matches(0, [](RGB c) { return c.r > 85 && c.r > std::max(c.g, c.b) + 32; });
    const auto orange = matches(1, [](RGB c) { return c.r > 95 && c.r > c.b + 45 && c.g > c.b + 12; });
    const auto green = matches(3, [](RGB c) { return c.g > 75 && c.g > std::max(c.r, c.b) + 16; });
    if (red && ((orange > 0) + (matches(2, blue) > 0) + (green > 0) >= 2))
        return View::Commands;
    if (matches(4, blue) >= 2)
        return View::Moves;
    return View::Waiting;
}
} // namespace

Layout::FramebufferLayout MakeLayout(unsigned width, unsigned height, bool portrait) {
    std::scoped_lock lock(mutex);
    const unsigned w = std::min(width, height * 5 / 3);
    const unsigned h = std::min(height, (width * 3 + 2) / 5);
    const unsigned x = (width - w) / 2;
    const unsigned y = portrait ? 0 : (height - h) / 2;
    Layout::FramebufferLayout res{width, height, true, false, {x, y, x+w, y+h}, {}, true, false};
    res.cashew_version = version.load();
    if (!w || !h)
        return res;

    if (view == View::Menu) {
        // Native touch menu centred over the playfield. Preserve the full 320:240 touch domain.
        const unsigned mh = std::max(1u, h * 9 / 10);
        const unsigned mw = std::min(w, mh * 4 / 3);
        const unsigned left = x + (w - mw) / 2, top = y + (h - mh) / 2;
        res.bottom_screen_enabled = true;
        res.bottom_screen = {left, top, left + mw, top + mh};
        return res;
    }
    if (view != View::Commands && view != View::Moves)
        return res;

    // Positions in a 400x240 playfield. Keep the right edge clear of Android ABXY.
    const unsigned edge = portrait ? x + w : std::min(x + w, width * 81 / 100);
    auto add = [&](unsigned left, unsigned top, unsigned right, unsigned bottom,
                   float sx, float sy, float ex, float ey) {
        auto& item = res.cashew_widgets[res.cashew_widget_count++];
        item.dst = {edge - (400-left)*w/400, y + top*h/240,
                    edge - (400-right)*w/400, y + bottom*h/240};
        item.src = {sx/320, sy/240, ex/320, ey/240};
        item.mask_cx = (sx+ex)/640;
        item.mask_cy = (sy+ey)/480;
        item.mask_rx = (ex-sx)/640;
        item.mask_ry = (ey-sy)/480;
        item.capsule = view == View::Moves && res.cashew_widget_count <= 4;
    };
    if (view == View::Commands) {
        add(286, 135, 385, 191, 47, 36, 273, 172);
        add(275, 196, 312, 233, 9, 179, 78, 240);
        add(317, 196, 354, 233, 124, 181, 196, 240);
        add(359, 196, 396, 233, 242, 179, 311, 240);
    } else {
        add(242, 121, 317, 152, 0, 42, 158, 99);
        add(320, 121, 395, 152, 162, 42, 320, 99);
        add(242, 155, 317, 186, 0, 102, 158, 159);
        add(320, 155, 395, 186, 162, 102, 320, 159);
        add(359, 194, 395, 230, 271, 194, 320, 240);
    }
    return res;
}

void OnModule(const std::string& name, bool loaded) {
    if (name != "DllBattle")
        return;
    std::scoped_lock lock(mutex);
    if (battle == loaded)
        return;
    battle = loaded;
    sampling = supported && battle;
    manual = false;
    Show(!battle ? View::Field : supported ? View::Waiting : View::Menu);
    ++version;
}

void TogglePanel() {
    std::scoped_lock lock(mutex);
    manual = view != View::Menu;
    Show(manual ? View::Menu : battle ? View::Waiting : View::Field);
}

void OnPad(bool x_pressed, bool b_pressed) {
    std::scoped_lock lock(mutex);
    if (!supported)
        return;
    if (b_pressed && view == View::Menu) {
        manual = false;
        Show(battle ? View::Waiting : View::Field);
    } else if (x_pressed && !battle) {
        Show(view == View::Menu ? View::Field : View::Menu);
    }
}

void OnWidgetTap(unsigned index, u32 layout_version) {
    std::scoped_lock lock(mutex);
    if (version != layout_version || view != View::Commands)
        return;
    if (index == 1 || index == 3) {
        manual = entered_submenu = false;
        Show(View::Menu);
    }
}

bool NeedsSamples() {
    return sampling.load();
}

void Observe(const Samples& pixels, u32 stamp) {
    std::scoped_lock lock(mutex);
    if (!sampling || stamp != version || manual)
        return;
    const View next = Detect(pixels);
    if (view == View::Menu) {
        // Ignore the last command frames while Bag/Party is opening.
        if (next != View::Commands)
            entered_submenu = true;
        if (!entered_submenu || next != View::Commands)
            return;
    }
    Show(next);
}

u32 Version() {
    return version.load();
}

void Reset(u64 id) {
    std::scoped_lock lock(mutex);
    supported = id == 0x0004000000055D00 || id == 0x0004000000055E00 ||
                id == 0x000400000011C400 || id == 0x000400000011C500;
    sampling = false;
    battle = manual = false;
    view = View::Field;
    ++version;
}
} // namespace Core::CashewOneScreen
