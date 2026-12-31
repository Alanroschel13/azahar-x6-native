// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

// Ícones dos Pokémon lidos dos arquivos do próprio jogo (RomFS do cartucho do usuário), na hora, sem
// guardar nada: acha o GARC de ícones pelo formato (texturas CLIM de 40x30) e decodifica com o decodificador
// de texturas do emulador.
namespace Core::XYIcons {
void Start();                  // chamado na thread da emulação; o resto roda numa thread própria
void Reset();                  // outro jogo: esquece tudo
// ARGB recortado ao contorno do ícone: out = {largura, altura, pixels...}. Vazio se ainda não houver.
// key = espécie | fêmea << 12 | forma << 16.
std::vector<int> Icon(unsigned key);
std::vector<int> Model(unsigned key);
std::vector<std::uint8_t> Font();
std::vector<int> Moves();
// Para achar a tabela espécie -> ícone na memória do jogo (thread da emulação).
std::uint32_t IconCount();
bool HasTable();
void OfferMemory(const std::uint8_t* data, std::size_t size, std::uint32_t address);
// Depois de achar a tabela: lê as listas de ícones por forma (endereços da tabela) com o leitor dado.
void ReadForms(const std::function<bool(std::uint32_t, std::uint32_t, std::vector<std::uint8_t>&)>& read);
} // namespace Core::XYIcons
