# FullDex — estudo de engenharia, parte 3: 3DS, GBA, tests/ e tools/

Repositório lido: `fulldex-main` (cópia local em `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main`).
Os caminhos abaixo são relativos a essa pasta. Estudo só de leitura: nada foi compilado nem executado.

---

## 0. Resumo para quem tem pressa

1. **No FullDex, os jogos de 3DS não rodam em emulador.** Eles rodam pelo **omega-nx**, um runtime de **recompilação estática** de código ARM11 do 3DS para código nativo (x86-64 ou arm64). O repositório do FullDex **não traz o código do omega-nx**. Ele traz só o launcher, que lista o jogo, manda compilar e inicia o executável, mais um **add-on por cima do executável** (o `usumfix`).
2. **O `usumfix` não lê a memória do jogo.** Nada de RAM, structs de batalha ou slot da party. Ele:
   - lê, a cada frame, **os pixels da tela de baixo** que o próprio jogo desenhou (cópia de 320×240 lida da GPU);
   - descobre a cena (comandos, golpes, alvos, sim/não, detalhes do golpe, menu X) **comparando pixels com valores de referência**;
   - **recorta pedaços dessa tela viva** e redesenha esses pedaços em painéis sobre a tela de cima;
   - **devolve o toque** convertido para a coordenada certa da tela de baixo original.
3. **Por isso, no FullDex os golpes nunca ficam "presos no Chespin".** O que aparece no botão de golpe é o pixel que o jogo acabou de desenhar. Depois de uma troca, o jogo desenha os golpes do novo Pokémon e o overlay mostra esses golpes. Não existe nenhum dado próprio para ficar desatualizado. É o oposto da abordagem "mock / dados fixos".
4. **Quando o FullDex lê dados de batalha da memória** (o Companion de GBA), ele lê a **struct do combatente ativo** (`gBattleMons[battler]` + `gBattlerPositions`). Ele **não** lê o slot 0 da party. Essa é a correção conceitual para o bug de troca no fork do Azahar.
5. **O widescreen de GBA tem dois mecanismos.**
   - (a) Um patch no mGBA cria **registradores de I/O fictícios** (`WIDECNT`, `WIDEMENU`, `WIDEBAND`…), e um patch IPS no ROM, compilado a partir da decompilação (pokeemerald/pokefirered), escreve nesses registradores. O ROM é verificado antes por uma lista `.safety` de CRCs.
   - (b) O `pk_wide.c` (PokeDaisy) **reconstrói as faixas laterais lendo a RAM do jogo**: mapa, metatiles, sprites e câmera, com os tiles e a paleta tirados da VRAM.

---

## A. Os jogos de 3DS

### A.1 O que é recompilado e o que é emulado

**Evidência no repositório**
- `frontend/n3ds.h:1-12`: "The games are the omega-nx programs, each in a folder of its own". No Windows, o programa é `3ds\program\Pokemon ORAS.exe`, copiado para `3ds\<title id>`. Lá dentro, "the game's code is built once from the dump (`Pokemon ORAS.exe --prepare`, 5 to 15 minutes)". No Linux, os arquivos são `pokemon-oras` + `title.so`.
- `n3ds.h:571-590`: o jogo conta como "preparado" (`Prepared`) quando existe **`title.dll` / `title.so`** na pasta. Esse arquivo é **o código do jogo recompilado para nativo**, uma biblioteca carregada pelo runtime.
- `n3ds.h:719-731`: o `--prepare` imprime as etapas `unpack-compiler` → `translate` → `compile` → `shaders` → `compile-shaders` → `finish`. A sequência é: desempacotar um compilador C embarcado, **traduzir o ARM11 para C**, **compilar esse C**, extrair os shaders PICA e compilar esses shaders.
- `frontend/n3ds_setup.h:23-97`, os scripts "Put On My Switch / Put On My Phone":
  - Switch: `3dsrecomp.exe port game.3ds work-switch` gera `work-switch\code\librecomp.a`. Esse arquivo é linkado com `libomeganx.a`, `libdeko3d.a` e `libnx.a` e vira `omega-nx.elf`, depois `.nro` (`n3ds_setup.h:36-47`).
  - Android: `3dsrecomp.exe build` com `RECOMP_CFLAGS=--target=aarch64-linux-android30`, `-Wl,-z,max-page-size=16384` (`n3ds_setup.h:83-97`). A saída é **`<title id>.so`**, o código do jogo como biblioteca nativa Android arm64.
  - Shaders do Switch: o exe do PC roda com `OMEGA_WIN_COLLECT=6000` para coletar shaders, depois `--switch-shader-sources` e `uam` (deko3d), e por fim `--pack-dksh` (`n3ds_setup.h:49-69`).
- `n3ds.h:132-137`: o runtime também se chama **"Zakuro"**, e exige o flag NoCrypto do NCCH. O FullDex escreve esse byte (0x18F, bit 2) no dump já decriptado (`MarkDecrypted`, `n3ds.h:137-163`).
- `n3ds.h:329-345`: dados do omega-nx citados por nome de arquivo: `savefile.rs` e `lang.rs`. **O runtime é escrito em Rust.** Ele recebe `OMEGA_NX_SAVE` (caminho da cópia do save) e `FULLDEX_LANG` (en/es/it/fr/de/ja/ko).
- `n3ds.h:882-917`: a saída com código 3 significa "Restart game".

**No Android** (`tools/android/n3ds/java/io/github/mamesj/omeganx/FullDex3ds.java`, `tools/android/build_all.sh:164-178`, `GameActivity.java:571-646`):
- O "kit" (`SSR_3DS_ANDROID_KIT`) contém:
  - **`jniLibs/arm64-v8a/libpocketnative.so`**, o runtime;
  - `assets/cc`, o **compilador que roda no próprio celular** (clang + headers) e "turns the player's own dump into game code";
  - `assets/titles`, a configuração de cada jogo;
  - `Oras.java`, mais um trecho de manifest com uma Activity própria.
- O FullDex chama `io.github.mamesj.omeganx.FullDex3ds` **por reflexão** (`GameActivity.java:574-576`), então o app compila mesmo sem o kit.
- O jogo roda numa **Activity separada**, iniciada com `startActivityForResult`. `Oras.RESTART` reinicia (`FullDex3ds.java:85-99`).
- `available()` verifica se `libpocketnative.so` existe em `nativeLibraryDir` (`FullDex3ds.java:20-22`).
- "Build For Best Speed" chama `Oras.build`, que é um **`BuildService` em primeiro plano, com notificação, de cerca de 25 min** (`FullDex3ds.java:31-61`; `launcher.h:349-351`).
- "Use Game Code From PC" chama `importCode(id, uri)`. O kit valida que o arquivo é código Android e confere que o nome `<title id>.so` é do jogo certo (`FullDex3ds.java:63-82`). O `<title id>.so` também é **importado sozinho se estiver na pasta de ROMs** (`n3ds.h:512-525`; `pc_launcher.cpp:3785-3791`).
- **Antes da build**, o jogo "play right away through the emulator" (`CHANGELOG.md:154`). O kit tem um modo interpretado/emulado de fallback. O 3ds-nx, projeto irmão, faz o mesmo: o código que o recompilador não achou roda interpretado, lento, e o endereço vai para `missing_functions.txt`.
- O dump é copiado para `<external files>/3ds/<title id>/game.3ds` (cerca de 2 a 4 GB), com verificação de espaço livre (`n3ds.h:553-565`).
- A primeira abertura já foi otimizada: "reads only the few megabytes that hold [the shaders]" em vez do dump inteiro. X/Y/USUM preparam os shaders já no setup (`CHANGELOG.md:174`).

**O que se sabe por fora do repositório** (web, só para contexto; trate como indício, não como prova):
- O `3dsrecomp` é de **Nathan Soufflet (nathsou)**: <https://github.com/nathsou/3dsrecomp>.
  - "The game's ARM11 code is translated to C ahead of time … It is not an emulator."
  - O README cita uma função C por função do jogo, registradores como locals, despachante para saltos indiretos e `core.cpp` com uma reserva de 4 GiB espelhando o espaço de endereços do jogo.
  - Kernel HLE (threads, SVC, scheduler), serviços HLE (fs, gsp, hid, apt, dsp, ldr:ro) e DSP HLE.
  - **GPU PICA200 traduzida**: "vertex programs become compute kernels and the fragment pipeline becomes generated shaders", com backends Metal / Vulkan / software, até 4× de resolução e shaders pré-compilados.
- **3ds-nx** (<https://github.com/Olmectron/3ds-nx>) usa o 3dsrecomp como recompilador e runtime para gerar NRO de Switch. Tem 8 layouts de tela e layouts personalizados sem rebuild.
- "Pocket Native" é o nome comercial e público do runtime Android. Isso bate com o `libpocketnative.so`.
- Não achei um repositório público chamado "omega-nx". Pelo código, é o runtime em Rust (`savefile.rs`, `lang.rs`) derivado dessa família, usado pelo FullDex com o nome "Pokemon ORAS". As páginas androidauthority.com e gbatemp.net estão bloqueadas na rede desta sessão e não foram lidas.

**Conclusão de arquitetura:**

| Camada | Natureza |
|---|---|
| Código ARM11 do jogo (`code.bin`) | **Recompilado** AOT → C → nativo (`title.dll`, `title.so`, `<id>.so`, `librecomp.a`) |
| Kernel / serviços do 3DS (fs, gsp, hid, apt, dsp…) | **Reimplementados** (HLE) no runtime omega-nx (Rust) |
| GPU PICA200 | **Traduzida**: shaders PICA → GLSL / SPIR-V / dksh pré-compilados, renderer GL / Vulkan / deko3d |
| Código não achado pelo recompilador / antes da build | **Interpretado** (fallback "emulator") |
| Tela única, botões, menu X "Laid out" | **No próprio runtime** (opções "Layout: One screen", "Battle buttons: Whole screen / Buttons only", "Menus: Laid out", "Battle button size"), mais o add-on `usumfix` no Windows para USUM |

### A.2 O launcher para 3DS (`frontend/n3ds.h`, 919 linhas)

- **Títulos** (`n3ds.h:53-61`): X `0004000000055D00`, Y `…55E00`, OR `…11C400`, AS `…11C500`, US `…1B5000`, UM `…1B5100`. O title id fica no offset 0x108 do NCSD (`DumpTitle`, `n3ds.h:86-104`).
- **Detecção de dump decriptado** (`DumpCrypt`, `n3ds.h:106-130`): olha o flag NoCrypto. Se o flag faltar, compara o program id do exheader com o do header NCCH: se forem iguais, o exheader está em claro.
- **Saves** (`n3ds.h:233-384`):
  - O save do jogo fica em `data/user/savedata/<id>/main`. O tamanho valida o arquivo: X/Y `0x65600`, ORAS `0x76000`, USUM `0x6CC00`.
  - Uma cópia fica na pasta de saves do FullDex.
  - `SyncSave` mantém as duas cópias iguais: "quem foi escrito por último vence", com backups rotativos (10).
  - Na primeira gravação, também cria o `.format` de 16 bytes.
- **Preparação em thread** (`n3ds.h:671-829`): `fork`/`exec` ou `CreateProcessW` com pipe. O launcher lê `progress a b`, `step x` e `error` linha por linha.
- **`MakeFolder`** (`n3ds.h:622-669`): copia o kit que estiver faltando, sem nunca sobrescrever. Coloca o `SDL2.dll` do add-on na frente do original, que vira `SDL2_real.dll`. Escreve `rom.txt` com o caminho do dump.

### A.3 O `usumfix` (`tools/pc/usum-addon/usumfix.c`, 3528 linhas). Toda a lógica.

#### A.3.1 Como entra no processo
- É um **`SDL2.dll` substituto**. O `usumfix.def` reexporta todas as funções para `SDL2_real.dll` (README.txt:3-8, 85-88). Só a `SDL_PollEvent` é interceptada de verdade (`usumfix.c:3365`).
- No `DllMain` (`usumfix.c:3503-3528`):
  - faz **IAT patch** de `wglGetProcAddress`, `SwapBuffers` e `GetProcAddress` do executável;
  - decide se é USUM pelo nome da pasta (title id) ou pelo cabeçalho do dump indicado em `rom.txt` (`detect_game`, `usumfix.c:3438-3465`);
  - força `battle_buttons = false` em `config\settings.toml` (`want_whole_screen`, `usumfix.c:3488-3501`), ou seja, "Battle buttons: Whole screen": o runtime desenha **a tela de baixo inteira numa caixa** e o add-on passa a trabalhar sobre ela.
- OpenGL: a função `gl_wrap_proc` (`usumfix.c:2469-2488`) substitui cerca de 30 funções GL por wrappers que observam o estado: programa, texturas, uniforms, viewport, scissor.
- Vulkan: `vkGetInstanceProcAddr` / `vkGetDeviceProcAddr` são embrulhados (`usumfix.c:3286-3307`). Os wrappers rastreiam imagens, views, push descriptors e o buffer mapeado.
- Liga e desliga pelos arquivos `usumfix_off.txt` e `usumfix_debug.txt`. O debug grava `usumfix.log` e dumps PPM da tela de baixo (`dump_rb`, `rb_arrived`, `usumfix.c:392-420`).

#### A.3.2 Descobrir onde a tela de baixo é desenhada
- No GL, `W_glDrawArrays` (`usumfix.c:2342-2370`) procura o draw do **programa compositor** do runtime, o que tem os uniforms `area`, `screen`, `upright`, `smooth_scale`, `source`, `window` (`usumfix.c:2042`):
  - `screen` ≈ 320 de largura (proporção 320:240): **tela de baixo**. Guarda a textura (`gl_bottom_tex`) e chama `saw_bottom(viewport…)`.
  - `screen` ≥ 398 de largura: **tela de cima**, `saw_top`.
  - O uniform `window` diz **qual pedaço** da tela de baixo aquele draw mostra. É assim que o add-on reconhece os "pedaços" que o próprio runtime desenha no modo "Menus: Laid out".
- O estado "one screen" (`one_screen`, `usumfix.c:139-145`) vale quando: a tela de cima é grande (≥72% da janela), a caixa de baixo tem 4:3, está dentro da tela de cima e ocupa menos de 70% da largura.
- Se o add-on está desenhando a UI, ele **suprime o draw da caixa** (`usumfix.c:2362-2363`, `return` antes do `r_glDrawArrays`) e também o quadradinho que marca o toque (`W_glClear`, `usumfix.c:2338`).
- O Vulkan faz o equivalente, identificando a tela pelas push constants (`usumfix.c` por volta de 3076-3215).

#### A.3.3 Leitura da tela de baixo (read-back)
- A textura da tela de baixo é girada de volta para a posição certa, copiada para um render target de 1280×960 (`CW`×`CH`, 4×) e reduzida para 320×240. Depois `glReadPixels` vai para um **PBO** com fence. São **3 slots** em rodízio, para não travar a GPU (`gl_copy_issue` / `gl_copy_collect`, `usumfix.c:2224-2276`; `NSLOT`, `usumfix.c:91`).
- O resultado chega em `rb[240][320][4]`, com 1 a 2 frames de atraso (`rb_frame`). O desenho usa sempre **a mesma cópia que foi analisada** (`art_slot`), para que a análise e o pixel desenhado batam.

#### A.3.4 Detecção de cena (`read_scene`, `usumfix.c:517-596`)
Tudo é feito com **pixels-âncora** (`Pt {x,y,r,g,b}`, tolerância ±36) e frações de regiões com "tipos de cor":

| Estado | Regra |
|---|---|
| `S_MOVEINFO` | Pontos brancos dos rótulos Category / Power / Accuracy / PP (`MI_PT`); para Z-move, `MZ_PT` (`usumfix.c:521-527`) |
| Arena acesa ou apagada | `PT_ARENA` (moldura da arena nos cantos, acesa) e `PT_ARENA_DIM` (apagada) (`usumfix.c:425-430`) |
| `S_TARGETS` | Arena apagada + botão voltar + hexágonos-alvo (`PT_HEX`), sem ícones "i" de golpe. Cursor = contagem de pixels vermelhos fora dos hexágonos, perto da ponta de cada alvo (`usumfix.c:537-551`) |
| `S_MOVES` | Arena apagada + voltar + o "i" do 1º golpe (`PT_ICIRC`, com deslocamento de 50 px por golpe, `usumfix.c:534`). `bars[b]` diz quais dos 4 golpes existem. Botão grande Z/Mega por região clara (`C_BRIGHT`); Mega ligada pela aura roxa; cursor pela **seta vermelha** perto de cada barra (`red_in`, `usumfix.c:552-557`) |
| `S_ZMOVE` | Faixa dourada embaixo (`C_GOLD`) |
| `S_YESNO` | `PT_YESNO` com arena apagada |
| `S_CMD` (escurecendo) | Arena apagada e letreiro FIGHT ainda visível pelas máscaras (`usumfix.c:569-575`) |
| `S_IDLE` | `PT_WAIT`, a arena redesenhada enquanto o turno roda: **nada é desenhado** |
| `S_CMD` | Arena acesa + vermelho de FIGHT em duas regiões (`usumfix.c:579-581`). Depois: `bag`, `ball` (pokébola rápida, batalha selvagem), `weather`, `run`, `back` (2º Pokémon da dupla) e `info[4]` (botões "+" laranja de cada Pokémon em campo, `INFO_AT`, `usumfix.c:501, 583-594`) |

- **Histerese** (`layout_frame`, `usumfix.c:1817-1858`):
  - a cena só é relida quando chega um read-back novo;
  - se a seta "piscou" (`sel<0`), mantém o cursor anterior;
  - para estado desconhecido nos 10 frames seguintes a um estado conhecido, continua escondendo a caixa ("troca de tela");
  - fora isso, devolve a caixa original do runtime.
- **Não existe detecção de "troca de Pokémon".** Party, bolsa e resumos ficam com o layout do runtime (README.txt:35). Na troca, a cena sai de `S_CMD`, a caixa original aparece, e na volta o `S_CMD` / `S_MOVES` é relido do zero com os novos pixels.

#### A.3.5 Recorte e layout
- **Modelo de desenho**: um `Quad` de 384 bytes (24 vec4) por elemento, com tipos `K_ART` (pixel da tela de baixo), `K_SOLID`, `K_GLOW`, `K_ATLAS`, `K_BODY` (gradiente), `K_ARTBODY` (arte do botão reajustada) (`usumfix.c:56-85`). Um **único shader** GLSL ES 3.0 recorta tudo por um **polígono convexo de até 8 pontos**, arredondado e antialiased: SDF em `poly_d`, `usumfix.c:181-268`. O mesmo shader é convertido para Vulkan por `mkglsl.py` + `glslangValidator` + `spv2h.py`.
- **Polígonos dos botões em coordenadas da tela de baixo** (`usumfix.c:599-635`): `POLY_FIGHT`, `POLY_MON`, `POLY_RUN`, `POLY_BAG_W`, `POLY_BALL`, `POLY_WEATHER`, `POLY_BIG`, `POLY_BACK`, `poly_bar(b)` (golpe b com topo em `22+50*b`), `poly_tag(b)` (pílula de efetividade), `poly_hex(i)` (alvos), `POLY_ZBAR`, `POLY_YES/NO`.
- **"Piece"** (`usumfix.c:691-770`): um polígono-fonte + posição na janela + escala `k` + moldura (escura/clara) + `lit` (brilho dourado quando o cursor do jogo está nele) + `on` (aura magenta "respirando" da Mega). O `pieces_draw` desenha, nesta ordem, sombra, aura, brilho, moldura e arte, e **registra o hit** para o toque.
- **Layouts** (u = escala relativa a 1280×720 × `battle_size`):
  - `lay_commands` (`usumfix.c:1315-1389`): FIGHT largo em cima; embaixo BAG / RUN (ou voltar) / POKÉMON alinhados às bordas do FIGHT; pokébola rápida à esquerda; clima no canto superior esquerdo; **coluna de info** com os ícones dos Pokémon em campo. Os ícones são **recortados pelo contorno escuro** (`icon_try`, `usumfix.c:1093-1192`: flood-fill a partir das bordas, remoção de "fiapos" e de componentes pequenos). A coluna rola com a roda do mouse.
  - Na versão pública, `USUM_NO_LETTERING` (`usum_masks.h:6-8`) zera as máscaras dos letreiros: `mask_ok()` retorna 0 (`usumfix.c:1035-1040`), e depois de 40 frames o código cai em `lay_commands_old` (`usumfix.c:808-851`), que **recorta os botões originais** e os rearranja.
  - `lay_moves` (`usumfix.c:1392-1465`): **as 4 barras de golpe recortadas da tela viva**, empilhadas no canto inferior direito, com a pílula de efetividade. A barra sob o cursor do jogo brilha. Botão Z/Mega vira uma coluna ao lado. No Z-move, a 4ª barra vira a barra Z. Botão voltar quadrado.
  - `lay_targets` (`usumfix.c:1467-1489`): 4 hexágonos em grade 2×2; a ponta com a seta do jogo é redesenhada.
  - `lay_moveinfo` (`usumfix.c:1500-1521`): o painel "ondulado" do golpe, com uma forma SDF pré-calculada (`mi_make`).
  - `lay_yesno` (`usumfix.c:1522-1530`).

#### A.3.6 Menu X
- **Pré-requisito**: o próprio runtime, com "Menus: Laid out", já desenha o menu X **em 9 pedaços** da tela de baixo à direita da janela: 6 opções, pontos de página, voltar e SAVE. O `usumfix` reconhece cada pedaço pelo retângulo-fonte exato (`XM_SRC`, `usumfix.c:1546-1558`; `xm_find`, `1570-1582`).
- O `xm_read` (`usumfix.c:1642-1665`) confirma o fundo amarelo em 10 pontos. Para cada opção:
  - **pílula + ícone**: flood-fill a partir do amarelo das bordas da faixa, parando no contorno escuro (`xm_pill`, `1589-1615`). Gera uma máscara no atlas;
  - **rótulo**: tinta escura vira cobertura, mais uma borda de 1,25 px (`xm_label`, `1617-1640`).
  - Página atual = ponto branco. O "!" verde de novidade na outra página é localizado.
- O `xm_draw` (`1685-1752`) desenha as pílulas **sem o fundo amarelo**, com sombra, os rótulos brancos com borda escura e as teclas L/R lado a lado (glyph SDF em `usum_glyphs.h`). O "!" vai para a tecla da outra página. Voltar e SAVE viram painéis limpos.
- **Toques**: passam para o runtime **sem remapear**, porque tudo fica onde o pedaço original estava (`layout_frame` chama `publish(0)`, `usumfix.c:1794-1801`).
- Os pedaços originais são suprimidos no draw (`usumfix.c:2363`). As teclas L/R do runtime também, por bounding box dos vértices da UI dentro de `xm_zone` (`W_glDrawElements`, `2397-2420`).
- Há uma espera de cerca de 12 frames na abertura, enquanto o read-back alcança (`xm_layout`, `1755-1779`).

#### A.3.7 Repasse de toque (`remap`, `usumfix.c:3322-3364`; `SDL_PollEvent`, `3365-3413`)
- A cada frame, `publish()` copia a lista de hits (retângulo na janela + retângulo-fonte + polígono + "fx,fy" fixo opcional) para uma área protegida por critical section (`usumfix.c:663-674`).
- Para cada evento SDL de mouse (0x400-0x402) ou dedo (0x700-0x702):
  1. converte para pixels do quadro;
  2. percorre os hits do mais alto para o mais baixo e projeta o ponto para a tela de baixo;
  3. testa `poly_has` com margem;
  4. se acertou, **reescreve o evento** para `box.x + sx/320*box.w`, `box.y + sy/240*box.h`, onde box é a caixa que o runtime acha que está desenhando. O runtime recebe um toque normal na posição certa da tela de baixo.
- Para botões cujo pixel exato não importa, existe um **ponto fixo** (`fx,fy`): FIGHT vai para (282,150), RUN (160,226), BAG (30,150), POKÉMON (30,75) ou (30,150), voltar (13.5,224.5) (`usumfix.c:1345-1371`).
- O press "gruda" no hit do `down` até o `up` (`press_hit`). Um toque fora de botão mas dentro da caixa escondida é **engolido** (`res=2`), assim como o resto daquele gesto.
- A roda do mouse sobre a coluna de info rola a coluna (`usumfix.c:3392-3402`).

#### A.3.8 Batalha e troca: o que acontece de fato
- Os golpes exibidos são `K_ART` da `poly_bar(b)` **da cópia atual da tela de baixo**. Depois de trocar de Pokémon, o jogo redesenha a tela de golpes com os golpes novos, e o overlay mostra esses golpes na hora. Não há cache de golpes. Só o **botão voltar** fica guardado no atlas (`back_save`, `usumfix.c:380-389`), porque o jogo o escurece atrás do painel de detalhes.
- Quantidade de golpes (1-4): `PT_ICIRC` com deslocamento por barra. Golpe selecionado: seta vermelha.
- Dupla ou multi: o botão voltar ocupa o lugar do RUN no turno do 2º Pokémon. A coluna de info lista até 4 Pokémon (inimigos em vermelho, aliados em azul) e rola.

### A.4 O que dá para aproveitar num fork do Azahar (Pokémon X/Y, Android)

Diferença de base: o Azahar **emula** (dynarmic JIT + PICA em Vulkan/GL). O FullDex **recompila** e tem um runtime próprio. Mesmo assim, as técnicas da UI valem 1:1, porque o `usumfix` só depende de: (1) saber onde a tela de baixo é composta, (2) conseguir ler os pixels dela e (3) conseguir injetar toque na coordenada da tela de baixo. No Azahar, as três coisas são **mais fáceis**: você é dono do código, não precisa de hooks.

1. **Tela única com UI tirada da própria tela do jogo.** No `RendererVulkan` / `RendererOpenGL` do Azahar, a tela de baixo já existe como textura (`screen_infos[2]`), antes da composição do layout.
   - Faça um **compute ou blit para 320×240 + read-back assíncrono** com ring de 3 buffers e fence, como em `gl_copy_issue` / `collect`, em vez de `glReadPixels` síncrono.
   - **Desenhe os pedaços recortados** com um shader de polígono SDF: dá para copiar `GLSL_BODY` (`usumfix.c:181-268`), que é GPL-3.0, compatível com o Azahar (GPL-2.0+? Confira antes; o FullDex é GPLv3).
   - Esconda a tela de baixo no layout "Single screen" quando a cena for conhecida.
   - Resultado: **a tela é do próprio jogo, remodelada**, não uma imagem fixa. É exatamente o que o usuário pediu.
2. **Detecção de cena.** Duas opções, combináveis:
   - (a) **Por pixel**, como o `usumfix`: tabelas `Pt` medidas na tela de baixo de X/Y. Precisa de uma nova coleta: o `usumfix` tem o modo `usumfix_collect.txt` / `dump_rb` justamente para isso (`usumfix.c:405-420`).
   - (b) **Por memória** (mais robusta no Azahar): ler a RAM emulada (`Memory::Read*` / `system.Memory()`) para flags de batalha, menu ativo e cursor. Ou **observar entradas de função** no JIT, como o FullDex faz no DS com `FuncWatch` (`frontend/funcwatch.h:1-10`: bitmap de inícios de função; o JIT avisa quando um bloco começa num endereço marcado). Também como `tools/apps.py`, que descobre "qual aplicação está rodando" pelos `exec` por frame dos overlays. No Azahar dá para usar os callbacks do dynarmic ou um hook barato no despachante de blocos.
3. **Menu X nativo, sem perder o X.** O padrão do FullDex:
   - o **botão / menu X sempre existe** (o runtime mostra os pedaços, e o add-on só melhora o visual);
   - o toque cai **no mesmo lugar** da tela de baixo (`publish(0)` + layout no mesmo retângulo);
   - quando uma opção abre uma tela que o add-on não conhece (Pokémon, bolsa…), a caixa original volta sozinha (`default:` em `layout_frame`).
   - No fork: manter o menu X visível e só trocar para a tela de baixo inteira quando o usuário tocar numa opção. Foi exatamente a reclamação do usuário ("era para manter, somente quando clicava nas opções").
4. **Toque**: um mapa de hits (polígono + retângulo-fonte + ponto fixo opcional) publicado por frame. Na thread de input, converter para (x,y) da tela de baixo e chamar o equivalente ao `TouchPressed` do Azahar (`Frontend::EmuWindow::TouchPressed` / `InputCommon` touch) com as coordenadas da caixa. Copiar também o "grudar no down até o up" e o "engolir o toque fora de botão" (`remap`).
5. **Golpes certos depois da troca**:
   - **Opção A (a do FullDex)**: não ter dados próprios. Os botões de golpe mostram o recorte da barra que o jogo desenhou. Depois da troca, o jogo redesenha, e o overlay acompanha. Zero mock, zero bug de sincronia.
   - **Opção B (se precisar de texto ou dados, como nome, PP, tipo)**: ler da struct **do combatente ativo** da batalha, nunca do slot 0 da party. O FullDex faz isso no GBA: `gba_companion.h:426-450` lê `gBattlerPositions` + `gBattleMons[b]` (struct `BattlePokemon`, `moves[4]`, `pp[4]`) e escolhe `pos==0` como "meu" e `pos==1` como "inimigo". No X/Y é preciso achar o equivalente (o objeto `BTL_POKEPARAM` do combatente ativo no cliente de batalha). E **reler a cada mudança de turno ou cena**, em vez de guardar na entrada da batalha.
   - Combinar A+B: o texto vem da memória e a arte vem da tela, com a verificação "o pixel bate com o golpe lido?" para descartar dado velho.
6. **Escala e preferência**: `battle_size` em percentual (50-200%), aplicado em toda a UI (`read_battle_size`, `usumfix.c:3466-3487`). Sobre a letterbox: o layout é calculado dentro do retângulo da tela de cima, não da janela (`usumfix.c:1830-1844`).
7. **Abertura rápida** (o usuário reclamou da demora): o FullDex resolveu na primeira execução **lendo só os MB dos shaders, não o dump inteiro**, e **pré-compilando os shaders no setup** (`CHANGELOG.md:174`). No Azahar: cache de shaders em disco (já existe) mais o pré-aquecimento do pipeline cache Vulkan no primeiro boot. A UI de overlay deve ser **inicializada sob demanda** (`gl_init` é preguiçoso, `usumfix.c:2097`), sem atrasar o boot.

---

## B. GBA (`gba/`)

### B.1 Estrutura
- `gba/README.md`: é o mGBA no commit de `patches/mgba.commit` + `patches/mgba-wide.patch` (975 linhas) + frontend próprio (`frontend/main.cpp`, 7088 linhas) + patches de widescreen por jogo (`wide-patches/*.ips` + `.safety`). As versões de pokeemerald, pokefirered e agbcc ficam fixadas em `patches/*.commit`, e o código dos patches é compilado a partir da decompilação.

### B.2 Mecanismo 1: registradores "wide" no mGBA + patch no ROM
- `mgba-wide.patch:17-50` cria registradores de I/O em endereços que não existem no hardware real:
  - `WIDEINFO` (0x05C, leitura): `0x5700 | colunas extras por lado`. Serve para o jogo saber se está em widescreen.
  - `WIDECNT` (0x05E, escrita): `0xA500 | máscara de camadas BG0-3 / OBJ` a desenhar nas laterais neste frame. O bit 5 faz as 48 linhas de baixo (caixa de texto e menus) repetirem o pixel da borda.
  - `WIDEMAP` (0x058) e `WIDEMAPBASE` (0x05A): mapas de texto de BG lidos da EWRAM (64×32), para jogos sem espaço na VRAM.
  - `WIDEMENU` (0x056): desloca a BG0 a partir de uma coluna (o menu START vai para a direita da imagem larga).
  - `WIDEBAND` (0x04E): faixas de linhas que repetem a borda (barra de ajuda).
- O renderer ganha até 128 colunas extras por lado (`GBA_VIDEO_WIDE_MAX_EXTRA`), com um fade de 12 frames quando o jogo para de pedir.
- O **patch IPS** (`gba/wide-patches/<jogo>-wide.ips`) é "our own code only" (`tools/embed_patches.py:2-4`): código novo, compilado da decompilação, que substitui funções de câmera e BG e escreve nesses registradores a cada frame.
- **Segurança** (`gba/frontend/games.h:198-276`): o `.safety` lista linhas `call <off> <size> <crc> <nome>`, `same …` e `free <off> <size>`.
  - `PatchFits` confere o CRC32 de cada função substituída ou chamada e confirma que o espaço livre continua 0xFF.
  - `PatchCantTry` decide se um hack pode tentar mesmo assim: só se as funções chamadas não se moveram e o espaço livre está livre. Isso resolve o caso do Emerald Legacy travando (#163).
  - Tudo é embutido no binário por `embed_patches.py`.
  - Os jogos são reconhecidos por SHA-1 (`games.h:288-330`).

### B.3 Mecanismo 2: `pk_wide.c` (PokeDaisy, GPL-3, 4633 linhas). ZOOM e "look-around"
- Fica no cabeçalho, `pk_wide.c:1-26`. O jogo guarda só um anel de 256×256 de tiles na VRAM. Por isso as faixas laterais são **redesenhadas do jeito que `DrawMetatile` e `BuildOamBuffer` fariam**:
  - mapa: `VMap` + mapas conectados (ROM, `gMapHeader.connections`) + borda;
  - metatiles: dos tilesets primário e secundário (ROM);
  - pixels: VRAM + paleta (então animações, fades e tints são os do próprio jogo);
  - câmera: registradores de scroll + âncora na RAM;
  - sprites: `gSprites` em `gSpriteOrder`, mostrando NPCs que o jogo só escondeu por estarem fora da tela.
- **Sincronia**: snapshot da RAM do frame N-1; vários candidatos de câmera, validados contra o tilemap real na VRAM (`MIN_SCORE` 900‰); hook em `drawScanline` para os registradores de cada linha (`pk_wide.c:785-817`).
- Endereços por jogo e engine: `pk_wide.h:28-109`, tabelas geradas em `pk_wide_games.h` e famílias FR / EM / RS / expansion em `pk_wide.c:74-91`.
- Cena (`pk_wide_scene`, `pk_wide.h:229-231`): FIELD / TEXT / OVERLAY / BATTLE_START / OFF / FADE / MENU. Fora do campo, as faixas fazem crossfade para um "brilho ambiente" das bordas.
- Uso no frontend: `pkWide = pk_wide_configure(crc)` (`main.cpp:1289`); `ZoomOn()` (`main.cpp:1750`); `pk_wide_view(...)` (`main.cpp:1721-1726`).
- **`pk_flight.c` e `pk_call_lite.c`**: chamam **funções do próprio jogo** a partir do host. O jogo fica "estacionado" num `b .` (`pk_lite_park`), e as chamadas só acontecem no repouso do main loop, com a pilha na profundidade certa (`pk_call_lite.c:1-60`). O voo livre usa movimentos do próprio jogo. É um padrão útil: **agir pelo código do jogo em vez de simular**.

### B.4 `touchlayout.h` (250 linhas)
- Perfil de controles na tela por orientação (paisagem e retrato), com `x`, `y`, `size` normalizados, salvo em `touch-layout-<system>.cfg` (formato `fulldex-touch-v1`), mais um editor. Útil como referência para os controles virtuais do fork.

### B.5 Companion GBA: leitura correta da batalha
- `frontend/gba_companion.h:237-256, 426-450`: `Battler` vem de `gBattleMons` (0x58 bytes por combatente) indexado por `gBattlerPositions`. Moves e PP são **do combatente em campo**, e o inimigo inclui `gEnemyParty`. **É o modelo certo para "golpes depois da troca".**

---

## C. tests/ e tools/ restantes

### C.1 tools/ (scripts soltos)

| Arquivo | Para que serve |
|---|---|
| `samples.py` | Resume um arquivo de amostragem de perfil (`SSR_SAMPLE`): resolve endereços com `addr2line` e soma o tempo próprio e o inclusivo por função e por thread |
| `scroll.py` / `scroll2.py` / `scroll3.py` | Medem o deslocamento (dx, dy, erro) entre screenshots consecutivos (240×160 GBA, 256×192 DS, ou qualquer tamanho). Servem para validar suavidade de câmera e scroll do widescreen |
| `sheet.py` / `strip.py` | Contact sheets de screenshots com rótulos, para revisão visual |
| `shift_table.py` | Gera a tabela de funções de outra versão de idioma a partir da referência mais os deslocamentos achados por `port_version.py`. Funções de overlay ficam com "?" nos primeiros bytes, lidos do ROM do jogador (`funcwatch.h`) |
| `port_version.py` / `port_family.py` | Acham onde ficam as funções em outra versão ou idioma (deslocamentos) e em outro jogo da mesma base (Platinum → D/P), por prefixo mascarado de instruções e âncoras únicas |
| `recomp.py` + `recomp_inline.py` | **Recompilador estático do ARM9 do DS** (pokeheartgold): gera C++ com uma instrução por statement em "chunks", com o melonDS como hardware. Modo `--lockstep` compara registradores e ciclos com o interpretador |
| `make_layout.py`, `ndsrom.py`, `probe.py` | Recompilar a partir do ROM do jogador: layout de seções e SHA-1, descompressão BLZ, mapa de ARM/Thumb |
| `apps.py` | Gera a tabela das funções `exec` de cada "aplicação" (bolsa, party, batalha…). O frontend sabe **qual tela está ativa observando que função roda**. Técnica direta para detectar cena por código |
| `navmap.py` | Grade de permissões de movimento para o navegador de testes |
| `tools/regions/*` | Casamento de funções, estruturas e ponteiros entre regiões |
| `tools/android/*` | `apk.py` e `check_native_alignment.py` (páginas de 16 KB) |
| `tools/pc/build_all.sh` | Empacota o PC e põe o kit 3DS + o add-on (`SSR_3DS_WIN_DIR`, `SSR_3DS_LINUX_KIT`) |

### C.2 tests/ (235 arquivos)
- O padrão é um par `test_X.cpp` + `test_X.py`: o `.py` compila o `.cpp` contra os headers do `frontend/` e roda asserts. Não precisa de ROM: as fixtures são sintéticas ("never commercial game content", `native_smoke.py:2-6`, `test_callback_match.py:1`).
- Cobertura: launcher, saves e nuvem (`fake_drive.py` imita OAuth/Drive), kit 3DS (`test_runtime_kit*`, `test_n3ds_prepare_interrupt/lifetime`), toque e menus (`local_menu_touch.cpp`, `test_layout_touch.cpp`), geometria de segunda tela Android (`tests/android/*.java` + `run_dual_screen_checks.py`), widescreen GBA (`test_gba_wide_clip.c`, `test_gba_wide_wrap.c`), funcwatch, cheats, idiomas, cálculo de dano do Companion (`local_companion_battle.cpp`).
- Lição para o fork: dá para testar a lógica de layout e de toque **sem dispositivo** (geometria pura em Java/C++ com asserts), como `DsScreenGeometryTest.java` faz.

---

## D. Recomendações concretas para o fork do Azahar (X/Y)

1. Implementar no renderer do Azahar: read-back assíncrono da tela de baixo + shader de recorte por polígono + desenho de "pieces" + mapa de hits → `TouchPressed`. Basta portar as seções A.3.3-A.3.7, sem hooks, porque o código é nosso.
2. Tirar todo dado mock dos botões de golpe. Mostrar o recorte da barra do jogo (A.3.8). Se precisar de texto, ler o combatente ativo da batalha (B.5), relido a cada turno.
3. Menu X: o botão continua sempre presente. Abrir os pedaços do menu redesenhados no mesmo lugar. Ao tocar numa opção, devolver a tela de baixo inteira até a cena voltar a ser conhecida (fallback do `layout_frame`).
4. Detectar cena por memória ou função no lugar de pixel, quando possível (FuncWatch / apps.py). Pixel como verificação cruzada.
5. Boot rápido: shaders pré-compilados e cache; UI de overlay preguiçosa.
6. Coletar referências de pixel de X/Y com um modo de dump igual a `usumfix_collect.txt`.

**Limitações deste estudo**: o código do omega-nx / Pocket Native não está no repositório, e a descrição dele vem do launcher e de READMEs públicos de projetos irmãos (3dsrecomp, 3ds-nx). As páginas androidauthority.com e gbatemp.net estão bloqueadas na rede desta sessão. As tabelas de pixel do `usumfix` são de **USUM em inglês**: não servem direto para X/Y, só como método.

Fontes web:
- [nathsou/3dsrecomp](https://github.com/nathsou/3dsrecomp)
- [Olmectron/3ds-nx](https://github.com/Olmectron/3ds-nx)
- [nathsou/nx README](https://raw.githubusercontent.com/nathsou/nx/main/README.md)
- [mamesj/fulldex releases](https://github.com/mamesj/fulldex/releases)
