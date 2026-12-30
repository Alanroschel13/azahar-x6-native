// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Cashew 3DS: modo 60 fps. Em jogos conhecidos, destrava o limitador de 30 fps do próprio jogo (o mesmo byte que os
// códigos de 60 fps da comunidade mudam, só onde o endereço é igual em todas as versões do jogo).

#pragma once

namespace Core::CashewFps {

/// Um quadro do jogo terminou (thread da emulação)
void OnGameFrame();

/// O jogo aberto tem o modo 60 fps e ele está ligado
bool Active();

} // namespace Core::CashewFps
