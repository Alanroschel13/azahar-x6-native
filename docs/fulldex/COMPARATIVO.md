# FullDex × Cashew 3DS: como é feito lá e como é feito aqui

Estudo de 31/12/2026 sobre o repositório público [mamesj/fulldex](https://github.com/mamesj/fulldex), lido inteiro em três frentes:

- [motor dos DS e build](1_motor_ds.md);
- [camada de tela, menus e batalha](2_camada_tela.md);
- [3DS (usumfix e omega-nx) e GBA](3_3ds_gba.md).

Os relatórios citam arquivo:linha.

## O ponto de partida

- **No FullDex, os jogos de 3DS (X/Y, ORAS, USUM) não rodam neste repositório.** Rodam num programa à parte, o omega-nx/"Pocket Native", que é uma recompilação estática em Rust e não é público. No Android ele vem como `libpocketnative.so`, mais um compilador que roda no celular por cerca de 25 min ("Build For Best Speed").
  - O FullDex só lança esse programa (`frontend/n3ds.h`).
  - A única peça de interface de 3DS aberta é o `tools/pc/usum-addon/usumfix.c`, para Ultra Sun/Moon no PC.
- **Os jogos de DS também não são port nativo.** Rodam no melonDS (JIT), com uma camada que entende o jogo. A recompilação estática dos DS existe só para o SoulSilver US.

## Comparativo

| Assunto | FullDex | Cashew (hoje, até o build 49) |
|---|---|---|
| **CPU do jogo** | 3DS: código ARM11 traduzido para C e compilado (PC, Switch, Android). DS: JIT do melonDS. | Recompilador ARM11→ARM64 próprio (100 % das instruções no log), com o dynarmic de reserva. |
| **GPU e serviços** | 3DS: reimplementados no runtime, shaders PICA pré-traduzidos. DS: melonDS. | Azahar: GPU Vulkan e serviços HLE emulados. |
| **Saber o que o jogo está fazendo** | Três sinais combinados com histerese: sondas de entrada de função (bitmap no dispatcher do JIT; `SsrWatch.h`, `funcwatch.h`, `apps.py`), RAM por cadeias de ponteiros validadas e pixel só como desempate. O layout só troca depois de 4 quadros estáveis (`main.cpp:14114`). No 3DS (usumfix), só pixels de referência (`read_scene`). | Carregamento de módulos CRO (DllField, DllBattle, DllPokeList, DllStatus, DllReport), cores da tela de baixo na batalha (`Observe`) e o estado do menu X por botões e toques. Sem sondas de função e sem histerese. |
| **Imagem única** | "Scene" = lista de recortes das duas telas, com cor-chave e camadas (`merged.h`). Só pixels que o jogo desenhou no quadro. | Tela de cima em 16:9. Nos menus, as duas telas reais lado a lado (builds 47 e 48). Na batalha, botões desenhados por nós. |
| **Toque** | O recorte é a hitbox: `MergedTouch` repassa o toque à coordenada original e `TouchOver` põe o botão real, invisível, sob o desenho (`sm_buttons.h:104`). A tecla A vira um toque de 4 quadros no centro do botão. | `CashewWidget` (dst/src) já existe e repassa o toque (`emu_window.cpp:137`), mas só começou a ser usado agora. Nos menus, o toque vai direto à tela de baixo lado a lado. |
| **Botões da batalha** | **Recortados da tela de toque do próprio jogo** (`gen4BattleInput`, `main.cpp:3339`; usumfix: polígonos, `usumfix.c:181-268`). Nome, tipo e PP sempre certos, em qualquer idioma e depois de qualquer troca. | Até o build 49: barras desenhadas por nós com dados lidos da memória. O Pokémon em campo era deduzido pela struct 0 ou pela cópia PK6, que não muda na troca. **Por isso os golpes ficavam do Chespin.** |
| **Pokémon em campo** | Quando lê a memória, lê o battler ativo na struct da batalha (DS: `battle+0x2D40`; GBA: `gBattleMons[gBattlerPositions]`), nunca o slot 0 da equipe, e valida espécie, nível e HP. | Endereço do ativo do X/Y ainda não conhecido: struct 0 e cópia PK6 não servem (log do build 49). |
| **Troca e Bolsa na batalha** | Telas desconhecidas pelo add-on (equipe, bolsa, troca) voltam à tela original do jogo. | Build 49: Pokémon e Bolsa abrem as telas do próprio jogo lado a lado (igual). |
| **Menu X** | 3DS: o menu do jogo é redesenhado no mesmo lugar (9 pedaços) e os toques passam direto. DS: o menu do jogo é recortado ao lado do mapa. Menu rápido "Nav" próprio, com Party, Bag e Pokédex como páginas próprias lendo a RAM. | Menu X nativo compacto, nosso desenho. As opções abrem as telas do jogo lado a lado na hora (build 48). |
| **Ações do jogo** | PC e Fly chamando funções do próprio jogo por hook no laço principal (`pk_nds_call.cpp`). | Toques escondidos (scripts) para Salvar; o resto passou a ser o jogo direto. |
| **Validação por versão** | SHA-1 da ROM e das seções, e os primeiros bytes de cada função vigiada. Batalha só onde foi mapeada; no resto avisa. | Program ID do título; tabelas validadas por formato (ícones) e checksum (PK6). |
| **60 fps e widescreen 3D** | DS: interpolação de polígonos entre quadros e projeção comprimida. 3DS: dentro do omega-nx, não estudável. | 60 fps pelo limitador do jogo destravado. Widescreen 3D ainda não feito. |
| **Testes** | `--lockstep`, execução headless com scripts e screenshots, 235 arquivos de teste sem ROM. | `xy_test`, testes de máquina de estados com ASan/UBSan (fora do repo) e Catch2 do Azahar. |

## O que já trouxemos do FullDex

1. **Equipe, Bolsa, troca e Resumo** como telas do próprio jogo (builds 46 a 49).
2. **Botões de golpe recortados da tela do jogo**, em andamento depois do build 49:
   - recortes medidos pelo Mauro na tela de baixo (golpes 0..158 × 41..98 etc., cápsulas de raio ~29);
   - desenhados pelo emulador no lugar das barras antigas;
   - toque repassado pelo `CashewWidget`.
   - Isso tira todo dado deduzido dos golpes.

## O que ainda dá para trazer (ordem de risco)

1. **Histerese de cena**: só trocar de layout depois de N quadros estáveis. Evita piscadas na troca de telas.
2. **A do controle como toque sintético** no centro do botão recortado, como faz o FullDex.
3. **Pokémon em campo pela memória do jogo, do jeito certo:** um gancho na função do menu de golpes que receba a struct do ativo (no X/Y os CROs são realocáveis: base + offset). Exige patch no dynarmic ou no nosso recompilador. Só depois disso voltam nome e golpes desenhados por nós.
4. **Tabelas por versão** validadas por hash, como o `port_version.py`.
5. **Widescreen 3D e 60 fps interpolado no 3DS**: ideia emprestada (parear draw calls e interpolar matrizes), mas sem código reaproveitável.

## O que não serve

- O recompilador e o runtime dos DS: presos ao melonDS e ao ARMv5.
- O `GPU3D_Wide` dos DS.
- As tabelas de pixel do usumfix: são de USUM em inglês; para X/Y seria preciso coletar outras.
