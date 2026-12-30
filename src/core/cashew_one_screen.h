// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include "core/frontend/framebuffer_layout.h"
#include <optional>
#include "xy/pk6.h"
#include "xy/save6.h"
#include "xy/xy.h"

namespace Core::CashewOneScreen {
Layout::FramebufferLayout MakeLayout(unsigned width, unsigned height, bool portrait);
void OnModule(const std::string& name, bool loaded);
void TogglePanel();
void OnPad(bool x_pressed, bool b_pressed);
void OnWidgetTap(unsigned index, u32 layout_version);
u32 Version();
void Reset(u64 program_id);
using Snapshot = std::array<int, 3 + 6 * 11>;
struct XYInput {
    u32 buttons{}, x{}, y{}, frames{};
};
Snapshot ReadXY();
void UpdateParty(const Cashew::XY::Party& party, u32 stamp);
bool RequestXY(int action, u32 stamp);
// Equipe real lida da memória (fora da batalha também), desenhada pela interface nativa.
bool WantsNativeParty();
void UpdateNativeParty(const std::array<std::optional<Cashew::XY::PartyMon>, 6>& party);
std::string ReadNativeParty();
// Bolsa, Pokédex e nome do jogador lidos do save na memória.
void UpdateSave(const Cashew::XY::Bag& bag, const std::optional<std::array<std::uint8_t, 722>>& dex,
                const std::string& trainer);
std::string ReadSave();
XYInput PollXY(bool enabled);

// Three samples per control, away from the labels. The last group covers Back.
struct Point {
    int x, y;
};
inline constexpr std::array<Point, 15> Probes{{
    {105, 88}, {205, 88}, {133, 127},
    {27, 220}, {56, 226}, {39, 200},
    {138, 223}, {179, 224}, {158, 200},
    {256, 222}, {293, 222}, {275, 199},
    {285, 228}, {298, 208}, {314, 214},
}};
struct RGB {
    int r, g, b;
};
using Samples = std::array<RGB, Probes.size()>;
bool NeedsSamples();
void Observe(const Samples& pixels, u32 version);
} // namespace Core::CashewOneScreen
