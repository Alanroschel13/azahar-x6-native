// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// Cashew 3DS: widescreen 16:9 experimental (Pokémon X/Y). A tela de cima passa a ser esticada de 5:3 para 16:9
// (MakeLayout), e as matrizes de perspectiva enviadas ao vertex shader têm o eixo horizontal da tela multiplicado por
// 0,9375 = (5/3) / (16/9): o jogo desenha uma faixa mais larga do cenário e o esticamento devolve a proporção certa.
//
// Eixo: a tela de cima do 3DS é girada 90 graus. O framebuffer tem 240 de largura e 400 de altura e o Azahar o gira
// ao mostrar (a tela de baixo também é lida girada, ver vk_rasterizer). O clip X percorre os 240 (vertical da tela) e o
// clip Y percorre os 400 (horizontal da tela). Por isso a linha escalada é a segunda linha da matriz (a que gera o clip
// Y), não a primeira. Ortográficas (HUD, texto: última linha (0,0,0,1)) não mudam.
namespace Pica::CashewWidescreen {

constexpr float kScale = 0.9375f;
constexpr unsigned kRegs = 96;
using Row = std::array<float, 4>;

inline bool Near(float a, float b, float eps) {
    return std::fabs(a - b) <= eps;
}

// 4 linhas seguidas (como o shader as usa no dp4: c[n] = linha 0 ... c[n+3] = linha 3) formam uma perspectiva?
// Última linha (0,0,+-1,0); a de profundidade (0,0,a,b) com a e b não nulos; as duas primeiras sem translação (w = 0),
// sem z grande e com algum termo em x ou y (normal ou girada: (sx,0,..) / (0,sy,..) ou trocadas).
inline bool IsPerspective(const Row& r0, const Row& r1, const Row& r2, const Row& r3) {
    constexpr float eps = 1e-4f;
    if (!Near(r3[0], 0, eps) || !Near(r3[1], 0, eps) || !Near(r3[3], 0, eps) || !Near(std::fabs(r3[2]), 1.f, 1e-3f))
        return false;
    if (!Near(r2[0], 0, 1e-3f) || !Near(r2[1], 0, 1e-3f) || std::fabs(r2[2]) < eps || std::fabs(r2[3]) < eps)
        return false;
    for (const Row* r : {&r0, &r1}) {
        const float xy = std::fabs((*r)[0]) + std::fabs((*r)[1]);
        if (!Near((*r)[3], 0, eps) || xy < 1e-3f || xy > 1e3f || !std::isfinite(xy))
            return false;
    }
    // As duas primeiras linhas usam eixos diferentes (uma em x, a outra em y).
    const bool r0x = std::fabs(r0[0]) > std::fabs(r0[1]);
    const bool r1x = std::fabs(r1[0]) > std::fabs(r1[1]);
    return r0x != r1x;
}

// Procura perspectivas nas janelas de 4 registros que tocam a faixa escrita e escala a linha horizontal (a segunda).
// Get(i) -> Row e Set(i, Row) leem e gravam o registro i (f24 no Pica). O cache por registro guarda o valor já escalado
// (como ficou depois de gravar), para uma reescrita parcial da matriz não escalar a mesma linha duas vezes.
struct Patcher {
    std::array<Row, kRegs> scaled{};
    std::array<bool, kRegs> has_scaled{};
    std::array<bool, kRegs> detected{}; // início de matriz achado (diagnóstico)
    bool fresh{};                       // apareceu um início novo desde a última sonda

    template <typename Get, typename Set>
    bool OnWrite(unsigned first, unsigned count, Get&& get, Set&& set) {
        if (!count || first >= kRegs)
            return false;
        const unsigned last = std::min(kRegs - 1, first + count - 1);
        bool changed = false;
        // Só matrizes gravadas inteiras nesta escrita (as 4 linhas). Em Lumiose o jogo reusa c3..c6 para a projeção e
        // para a câmera (vista); com a câmera gravada linha a linha, as linhas antigas da projeção ainda estavam lá e
        // a linha da câmera era escalada por engano (log do aparelho: "perspectiva em c3..c6: [1 0 0 -8108.99] ...").
        for (unsigned start = first; start + 3 <= last && start + 3 < kRegs; ++start) {
            const Row r0 = get(start), r1 = get(start + 1), r2 = get(start + 2), r3 = get(start + 3);
            if (has_scaled[start + 1] && r1 == scaled[start + 1])
                continue; // a linha já é a nossa (escalada)
            if (!IsPerspective(r0, r1, r2, r3))
                continue;
            set(start + 1, Row{r1[0] * kScale, r1[1] * kScale, r1[2] * kScale, r1[3] * kScale});
            scaled[start + 1] = get(start + 1);
            has_scaled[start + 1] = true;
            fresh |= !detected[start];
            detected[start] = true;
            changed = true;
        }
        return changed;
    }
};

} // namespace Pica::CashewWidescreen
