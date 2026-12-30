// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Cashew 3DS: uma cena do jogo para a tela inicial. Durante o jogo, a tela de cima é capturada de tempos em tempos
// (telas pretas e de carregamento ficam de fora) e gravada na pasta privada do app: cashew_scenes/<title id>.png.

#pragma once

namespace Core::CashewScene {

/// Um quadro do jogo terminou (thread da emulação)
void OnGameFrame();

/// Começo de uma sessão de jogo
void Reset();

} // namespace Core::CashewScene
