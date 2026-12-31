// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <cstdint>
#include <vector>

// Ícones dos Pokémon lidos dos arquivos do próprio jogo (RomFS do cartucho do usuário), na hora, sem
// guardar nada: acha o GARC de ícones pelo formato (texturas CLIM de 40x30) e decodifica com o decodificador
// de texturas do emulador.
namespace Core::XYIcons {
void Start();                  // chamado na thread da emulação; o resto roda numa thread própria
void Reset();                  // outro jogo: esquece tudo
// ARGB recortado ao contorno do ícone: out = {largura, altura, pixels...}. Vazio se ainda não houver.
std::vector<int> Icon(unsigned species);
} // namespace Core::XYIcons
