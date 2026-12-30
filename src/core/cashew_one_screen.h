// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Cashew 3DS: tela única. Deitado, a tela de cima ocupa o celular inteiro e a tela de baixo vira um painel de toque
// embaixo, no centro (entre o direcional e os botões da tela). Fora da batalha o painel é pequeno e transparente; na
// batalha (módulo de batalha carregado, como o DllBattle dos Pokémon) ele cresce, fica opaco e mostra só a parte da
// tela de baixo que tem os botões, com o toque mapeado de volta para o lugar certo.

#pragma once

#include <cstdint>
#include <string>
#include "core/frontend/framebuffer_layout.h"

namespace Core::CashewOneScreen {

/// O layout da tela única para uma janela deitada de width x height
Layout::FramebufferLayout MakeLayout(unsigned width, unsigned height, bool portrait);

/// Um módulo CRO entrou ou saiu (o de batalha muda o painel)
void OnModule(const std::string& name, bool loaded);

/// Mostra ou esconde o painel (menu do jogo)
void TogglePanel();

/// Um botão integrado foi tocado (FIGHT, BAG e POKÉMON abrem a tela de baixo compacta no canto)
void OnWidgetTap(unsigned index);

/// Toque na tela de baixo compacta (adia a volta aos botões integrados)
void OnPanelTouch();

/// A cada quadro: depois de alguns segundos sem toque na tela compacta, voltam os botões integrados
void Tick();

/// Sobe quando o painel muda: o renderizador refaz o layout
std::uint32_t Version();

/// Novo jogo: volta ao estado inicial
void Reset(std::uint64_t program_id);

} // namespace Core::CashewOneScreen
