# FullDex — a camada que "sabe o que o jogo está fazendo" e monta uma imagem widescreen (jogos de DS)

Estudo somente leitura de `mamesj/fulldex` (cópia local em
`/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main`). Caminhos abaixo são relativos a essa pasta.
Nada foi compilado nem executado.

## 0. Contexto que muda tudo

- **Os jogos de DS no FullDex não são "só emulados".** SoulSilver (e HeartGold, por tabelas com deslocamentos)
  é **recompilado estaticamente** (ssrecomp): o código ARM do jogo vira C++ que roda nativo, com o melonDS
  só fazendo o hardware (GPU 2D/3D, som, memória). Platinum, Diamante/Pérola, Black, White, Black 2 e White 2
  rodam no interpretador/JIT do melonDS, mas com o mesmo tipo de "sonda" de funções (ver §1.2).
- **Os jogos de 3DS (X/Y, ORAS, USUM) NÃO estão neste repositório.** São programas separados, "omega-nx"
  ("Zakuro"), outra recompilação estática, em Rust, que o FullDex só lista e inicia (`frontend/n3ds.h:1-11`,
  `:247`, `:329-334`). Então **a camada de tela de X/Y do FullDex não está disponível para estudo aqui**: o que
  dá para trazer para o Azahar são os *princípios e os padrões de código* da camada de DS, adaptados.
- A arquitetura toda tem três peças, e vale separar bem:
  1. **Detecção** (o que o jogo está fazendo): sondas na entrada de funções do jogo + leitura de estruturas na
     RAM + alguns testes de pixels.
  2. **Composição** (a imagem única): uma "cena" = lista de retângulos recortados das duas telas do DS,
     posicionados numa vista larga. Não há imagens prontas: **tudo é pixel que o próprio jogo desenhou naquele frame**.
  3. **Entrada**: o toque na imagem composta é mapeado de volta para a coordenada da tela de toque original;
     o controle (D-pad/A) é convertido em **toques sintéticos** nos botões reais do jogo.

---

## 1. Como detecta a cena / tela / menu / batalha

São três sinais, combinados em `pickScene` (`frontend/main.cpp:4678`).

### 1.1 Sondas de função ("esta função do jogo rodou nos últimos N frames?")

- Cada "aplicação" do jogo (Bag, PartyMenu, Pokedex, Battle, PokemonSummary, TownMap…) tem uma função
  executada uma vez por frame. `tools/apps.py` acha essas funções pelos símbolos `gApplication_*`/
  `gOverlayTemplate_*` do build da decompilação (pret/pokeheartgold): lê o template `{init, exec, exit, overlay}`
  (`tools/apps.py:121-150`) e grava a tabela `rc_apps` com os endereços de **exec, init e exit**
  (`tools/apps.py:40-58`). Init/exit entram para o layout valer também durante o fade de entrada e de saída
  (`tools/apps.py:153-166`).
- Uma segunda lista, `tools/focus_symbols.txt`, nomeia funções "de foco": `Task_StartMenu` (menu X aberto),
  `Task_StartMenu_WaitApp` (menu X abrindo uma app), `BattleInput_CheckTouch` (batalha esperando comando),
  `TouchscreenHitbox_*` (algo na tela de baixo espera toque), `FieldMap_Main` (overworld desenhando),
  `HandleWriteSaveAsync_*` (salvando), `EvolutionScene_Task` etc.
- O runtime registra, por sonda, **o último frame em que a função foi chamada**: `rc_add_probe` /
  `rc_probe_last_frame` / `rc_current_frame` (`runtime/recomp_api.h:27-33`, implementação em
  `runtime/recomp_rt.cpp:471-513`). Existe também `rc_add_hook`, que chama um callback do frontend na entrada
  da função, com acesso aos registradores R0–R3 (`runtime/recomp_api.h:35-42`).
- No frontend:
  - `focusProbe("Task_StartMenu")` etc. em `frontend/main.cpp:2984-3003`;
  - `probeActive(p)` = rodou nos últimos 3 frames (`main.cpp:3009-3012`);
  - `fieldActive()` = `FieldMap_Main` nos últimos 16 frames, porque o overworld "some" ~10 frames durante
    alguns scripts (`main.cpp:3018-3043`);
  - `appActive("Bag")` = exec/init/exit da app nos últimos 6 frames, ou o overlay exclusivo dela rodando há
    ≥ 8 frames enquanto o menu X está em `WaitApp` (`main.cpp:3100-3140`);
  - `sectionActive("OVY_12")` = o overlay 12 (a batalha) rodou nos últimos 3 frames (`main.cpp:3142-3148`).
- **Jogos não recompilados (BW2, Black/White, Platinum, DP)**: `FuncWatch` (`frontend/funcwatch.h:1-10`, `:28`)
  faz o mesmo no JIT/interpretador do melonDS. Um bitmap marca os endereços de início das funções vigiadas;
  o JIT encerra o bloco antes de um endereço vigiado e o dispatcher chama um hook quando um bloco começa ali,
  "uma checagem de bit por bloco" (`melonDS/src/SsrWatch.h:1-30`). Os nomes vêm do mapa de funções da
  decompilação pokebw2: `FieldmapProc_Update`, `BtlvCore_WaitCommandSelect`, `BtlvCore_WaitMoveSelect`,
  `PokeListProc_Main`, `ItemMenuProc_Main`, `ZknListSeq_Main` etc. (`frontend/main.cpp:3196-3250`).
  - Overlays dividem endereços; por isso a função só conta como "entrada" se **os primeiros 4 bytes na memória
    forem os dela** (`funcwatch.h:31-40`, `FillFirstBytes` `:86-116`, que lê esses bytes da ROM do jogador).

### 1.2 Leitura de estruturas na RAM (ponteiros validados)

Usado tanto para o painel de dados (Companion) quanto para estado de campo/batalha (vindo do PokeDaisy):

- `frontend/pokedaisy/pk_nds_field.h:12-72`: por jogo, `fieldSystemPtr` (o `sFieldSystem` estático),
  offsets de `processManager`, `task`, `runningFieldMap`, `battleTemplate`, `offBattleContext`, `offCommand`…
- `pk_nds_field_state` (`frontend/pokedaisy/pk_nds_field.cpp:958-985`): segue
  `sFieldSystem → processManager → {parent, child, pause}`.
  - Se há `child`: é batalha se `*(child) == *(gBattleApplicationTemplate)` (o template é copiado inteiro);
    senão, é um menu (party, bag, pokédex…).
  - Se o field tem `task`: há script, caixa de texto ou menu X. O menu X é reconhecido pelo ponteiro da
    função da task (`touch->startMenuTask`).
- `pk_nds_battle_command` (`pk_nds_field.cpp:932-956`): `child + 0x1C → BattleSystem → ctx → command`.
  `command == PK_NDS_BATTLE_SELECTING` quer dizer que **a batalha está esperando o jogador escolher**
  (`pk_nds_field.h:80`).
- Cada passo testa `inMainRam(ptr)` antes de seguir. Um ponteiro fora da RAM vira "desconhecido" (−1/0),
  nunca lixo.

### 1.3 Pixels (desempate e sub-estado)

As sondas dizem "a batalha está no menu de comando"; os pixels dizem **qual painel** está visível naquele frame
e se os botões já terminaram de deslizar:

- Batalha Gen 4: cores amostradas na tela de toque: vermelho em (128,60) + laranja em (40,160) + azul em
  (128,166) = painel FIGHT/BAG/RUN/POKÉMON; azul em (40,166), (128,166) e (216,166) = lista de golpes
  (`frontend/main.cpp:3339-3420`, `cmd` em `:3369`).
- O menu X de HGSS: caixa de texto no topo (`AutoFocus::TopTextBox`, `main.cpp:1290-1300`); cartão laranja
  do save (`main.cpp:4752-4766`).
- Tela "em branco/uma cor só" = fade (`AutoFocus::Blank`), usado para não trocar layout no meio de transição.
- Camadas: o renderizador 2D do melonDS foi alterado para expor **flags por pixel** (BG0–3, OBJ, 3D, backdrop).
  `LayerClass` (`frontend/merged.h:19-37`). Exemplo: "a barra do menu X sobre o overworld" é detectada como 2D
  nas linhas 152–189 com 3D acima (`main.cpp:14146-14163`), e as camadas dela são escondidas
  (`rc_hide_layers[topUnit] = 0x18`, `main.cpp:14162`).

### 1.4 Estabilidade (o que evita "piscar" layout)

- Um layout novo só substitui o atual depois de ser pedido por N frames seguidos: 4 por padrão, 1 para
  bottom→field, 2 para yes/no→batalha, 40 para menu→batalha (`main.cpp:14178-14215`, `need` em `:14204`).
- Troca **imediata** quando as duas telas estão pretas (fade) ou ao voltar ao menu X (`main.cpp:14178-14196`).
- O layout de uma app persiste até 90 frames durante o fade de saída (`main.cpp:14114-14140`).
- Enquanto o save grava, o layout congela (`saveWriting`, `main.cpp:3013-3020`, `:14175`).
- Rede de segurança: tela sem layout próprio, mas esperando toque por ≥ 40 frames → as duas telas lado a lado
  ("spread"), para nunca esconder nada (`main.cpp:5673-5676`).

---

## 2. Como monta a imagem única

### 2.1 O modelo: `Element` e `Scene` (`frontend/merged.h`)

- `Element` (`merged.h:41-104`) é um retângulo de uma tela do DS: `screen` 0 = topo, 1 = toque, −1 = retângulo
  de cor; origem `sx,sy,sw,sh`; destino `dx,dy` + `scale`. Opções:
  - `drop` (camadas que não são desenhadas: tira o fundo do menu e fica só o botão);
  - `keys[]` + `keyTolerance` + `keyRing` (cores tornadas transparentes, só na borda);
  - `keyGrey`;
  - `flipX/flipY` (fecha uma caixa cortada na borda espelhando o outro lado);
  - `stretchX` (alarga a parte lisa de um botão);
  - `border`, `borderRadius`;
  - `holes`;
  - `alpha` (0 = invisível, mas ainda **tocável**, ver §2.3).
- `Scene` (`merged.h:128-238`): `items` desenhados em ordem; `wide` (o 3D do overworld em widescreen),
  `edgeFill` (estende céu e chão da batalha até a borda), `wideBox` (caixa de texto alargada), `weatherObj`
  (repete chuva e neve ao lado da tela), `bgScreen` (cor de fundo amostrada da própria tela).
- Coordenadas em "pixels base": a área 256×192 de uma tela 4:3 fica no centro e a vista se estende à esquerda
  e à direita (`viewWidth`, `L = 128 - viewWidth/2`).
- Ajudantes:
  - `FullScreen` / `Crop` (`merged.h:822-833`);
  - `Stack` (`:964`): empilha recortes em coluna ou linha, escalados para caber;
  - `CleanMenu` (`:1012`): peças lado a lado sobre uma cor lisa;
  - `SideBySide` (`:1043`);
  - `TouchLargeScene` (`:939`): a tela de toque grande à direita e o topo pequeno à esquerda;
  - `BattleChoiceScene` (`:835`);
  - `BagScene` (`:861`).

### 2.2 Regras por cena (exemplos reais de HGSS em `pickScene`, `main.cpp:4678-5710`)

| Detecção | Cena montada |
|---|---|
| `appActive("MainMenu")` | Tela de toque inteira, cor de fundo continuada até a borda (`:4842-4851`) |
| `appActive("TitleScreen")` | As duas telas lado a lado (`:4852-4856`) |
| `appActive("PokemonSummary")` | O cartão partido entre as duas telas é remontado em 3–4 painéis lado a lado, com bordas fechadas por cópias espelhadas; o painel de detalhes do golpe é detectado por pixel (`:4866-5066`) |
| `appActive("Bag")` | Faixa do topo (y 142–191) sobre a tela de toque inteira (`:5067-5071`) |
| `appActive("Pokedex")` | Capa, lista e página com recortes próprios (`:5080-5386`) |
| `GearMap/TownMap`, `GearRadio`, `GearPhone`, `TrainerCard` | `Stack` com recortes fixos (`:5387-5422`) |
| `probeMart` (loja) | Faixa do topo + toque (`:5572-5575`) |
| menu X (`probeStartMenu && fieldActive`) | `startMenu()` (`:4740-4838`): o overworld widescreen inteiro e o **painel do menu X recortado da tela de toque** (x 5–162, y 0–185), escala 0,8, encostado na borda direita, com borda redesenhada e título recentralizado; o botão Running Shoes é guardado do último frame em que apareceu e desenhado embaixo |
| batalha esperando comando (`probeBattleInput`) | `gen4BattleInput` (§3) |
| batalha, sub-menu (overlay 8: bag/party da batalha) | Tela de toque inteira (`:5650-5656`) |
| nada específico, mas esperando toque | "spread": as duas telas lado a lado (`:5673`) |
| padrão | Topo; `edgeFill` se for batalha (`:5680-5703`) |

Depois, `sc.wide = fieldActive && primeira peça = topo inteiro` liga o **3D widescreen**
(`main.cpp:5705-5708`). O `GPU3D_Wide` (`melonDS/src/GPU3D_Wide.h:1-8`) reenvia os polígonos do frame com o
clip horizontal comprimido, sem alterar o estado emulado. Na batalha, `battlewide.h:1-9` alarga o fundo
(o mapa de BG tem 512 px, mas o jogo só mostra metade) e empurra as caixas de HP para as bordas.

### 2.3 Repasse do toque (mapeamento inverso)

- `MergedTouch` (`frontend/merged.h:1794-1806`) percorre os itens **de cima para baixo**. No primeiro item da
  tela 1 que contém o ponto, converte `(bx-dx)/(scale*stretchX)` em `sx+lx, sy+ly`, a coordenada real da tela
  de toque. Itens do topo e retângulos de cor não bloqueiam.
- Chamado por `touchAt` (`main.cpp:12589-12595`). Ou seja, **qualquer recorte da tela de toque posto na vista
  já é tocável**, sem tabela extra de hitboxes.
- Truque importante: `SmButtons::TouchOver` (`frontend/sm_buttons.h:104-115`). Põe um recorte **invisível
  (alpha 0)** do botão real da tela de toque exatamente sobre um botão desenhado pelo FullDex. O toque no
  botão "nativo" cai, via `MergedTouch`, no botão do jogo.

---

## 3. A batalha

### 3.1 Como sabe que é hora de mostrar os botões

- `probeActive(probeBattleInput)` (`BattleInput_CheckTouch` rodando) **ou** um "grace" de 20 frames
  (`battleStripUntil`) enquanto os botões deslizam entre comando e golpes (`main.cpp:5657-5670`, `:3412-3414`).
- Pelo caminho de memória: `ctx->command == SELECTING` (`pk_nds_field.cpp:954`).
- No BW2: as funções `BtlvCore_WaitCommandSelect` e `BtlvCore_WaitMoveSelect` dizem diretamente qual painel
  está ativo (`main.cpp:3203-3204`).

### 3.2 Como desenha FIGHT/BAG/RUN/POKÉMON e os golpes

`gen4BattleInput` (`main.cpp:3339-3857`):

- A batalha (tela de cima) fica inteira e alargada. A faixa de baixo (y 144–191, onde fica "What will X do?")
  é dividida em duas: **à esquerda a própria caixa de mensagem do jogo**, recortada e fechada com cópia
  espelhada (`flipX`); **à direita os botões**.
- **Cada botão é recortado da tela de toque do jogo** (`Cut {sx,sy,sw,sh,lx0,lx1,tileX,tileW}`) e redesenhado
  na altura da faixa:
  - o rótulo fica intacto;
  - as colunas lisas do botão viram preenchimentos de cor lisa, linha a linha (`rowColour`), para alargar o
    botão sem esticar pixels;
  - o rótulo é remedido em cada frame, para servir em qualquer idioma (`main.cpp:3500-3545`).
- **Golpes: nome, PP e tipo vêm dos pixels que o jogo desenhou nos botões de golpe naquele frame.** Por isso
  nunca ficam "presos" em outro Pokémon: quando o jogo troca de Pokémon, ele redesenha os botões, e o FullDex
  recorta o que estiver lá.
- Slot de golpe vazio é detectado por pixel (sem branco na área do nome) e pulado na navegação
  (`usable`, `main.cpp:13031-13045`).
- Variações:
  - Platinum só com FIGHT;
  - botão de Mega do HG-Engine, detectado por bordas e cores (`main.cpp:3381-3405`);
  - Yes/No ("Usar próximo Pokémon?") (`main.cpp:3406-3411`);
  - visual "Sun e Moon" opcional, desenhado pelo FullDex com `TouchOver` sobre os botões reais
    (`sm_buttons.h:1-12`, `:119-140`; uso em `main.cpp:3625-3636`).

### 3.3 Entrada na batalha

`main.cpp:12999-13130`:

- O D-pad move um contorno próprio (`battleSel`) com tabelas de vizinhança: `cmdTo` (FIGHT acima de
  BAG/RUN/POKÉMON) e `movTo` (2×2). O cursor do jogo não é usado.
- **A = toque sintético por 4 frames no centro do botão real**:
  - comandos `cmdX = {128,39,216,128}`, `cmdY = {84,168,168,172}`;
  - golpes `movX = {64,192,64,192}`, `movY = {52,52,116,116}` (`main.cpp:13027-13028`, `:13096-13120`).
- B na lista de golpes = toque em CANCEL (128,172).
- As setas, A e B são removidas da entrada do jogo nesse momento (`main.cpp:13121`).
- Lembra o último golpe usado na batalha (`lastMove`) e zera depois de 30 s sem a faixa.
- O toque direto do dedo funciona sozinho, via `MergedTouch`.

### 3.4 Pokémon em campo e troca (dados, para o painel BATTLE INFO)

`frontend/companion_data.h:486-546`. O FullDex **não lê "party[0]"**. Ele lê a estrutura de batalha:

- **Gen 4 (HGSS/Pt)**: `fieldSystem → manager → child (app atual)`. Confere que o child é a batalha
  (HGSS: `child+0x0C == 12`, o overlay da batalha; Pt: compara com o template). Depois `system = child+0x1C`,
  `battle = system+0x30`, `trainerBattle = system+0x2C & 1`.
  - **Os 4 battlers ativos ficam em `battle+0x2D40`, 0xC0 bytes cada** (jogador, inimigo, 2º do jogador,
    2º do inimigo) (`companion_data.h:499-516`).
  - Lê espécie, nível, HP/maxHP, status, tipos (bytes 0x24/0x25), habilidade, item, 4 golpes (+0x0C) e
    4 PP (+0x2C), stats e estágios.
- **Gen 5**: `GameSystem → procSys → proc` (`proc+4 == battleProc` confere que é a batalha) `→ main+0xCC`
  `→ parties[client] → membro ativo` (`companion_data.h:518-540`).
- **Validação**: espécie entre 1 e maxSpecies, nível entre 1 e 100, `hp ≤ maxHp`. Se falhar, o battler é
  zerado (`m={}`) e nada é mostrado, em vez de lixo.
- É relido a cada atualização. **Na troca, o jogo grava o novo Pokémon nessa mesma estrutura de battler
  ativo**, e o FullDex simplesmente lê o que estiver lá. Não há estado próprio a manter.
- `CompanionBattle` (`frontend/companion_battle.h`) calcula efetividade e faixa de dano a partir desses dados:
  nomes e tipos dos golpes vêm das tabelas da própria ROM (`companion_rom.h:1-3`: "Read a supported cart's
  own names and dex data; none is bundled").

### 3.5 Pokémon da party (Companion → Party)

`DecodeMon` (`companion_data.h:170-226`) decifra a estrutura de 236 bytes de cada slot:

- o checksum de 16 bits valida o bloco;
- trata o caso em que o jogo está no meio de re-cifrar o slot (tenta as metades);
- um slot que não fecha o checksum é **descartado** (`invalidSlots`, `:441`).

---

## 4. Menus: Nav, Party, Bag, Pokédex

- **Menu X do jogo**: é o **menu nativo do jogo**, reposicionado. O painel é recortado da tela de toque e posto
  na borda direita sobre o overworld widescreen (`startMenu`, `main.cpp:4740-4838`). As opções abrem as
  telas do próprio jogo (Bag, Party…), cada uma com seu layout recortado (§2.2).
- **FULLDEX NAV** (`frontend/fulldex_nav.h:1-4`): um "relógio" desenhado pelo FullDex com 9 apps (Fly,
  Party, Open PC, Repel, Encounters, Reset, Map, Pokédex, Bag). Abre com L3/Tab ou com o botão NAV na tela,
  **com o jogo rodando atrás**.
- O que cada app faz (`main.cpp:11343-11420`):
  - **Party / Bag / Pokédex / Map**: abrem **páginas próprias do FullDex** (Companion) (`default:` em
    `main.cpp:11407-11419`), feitas a partir de um snapshot somente leitura da RAM
    (`readCompanion(true)` → `Companion::Read`). Abrem **instantaneamente** porque não navegam no jogo:
    não há macro de botões nem espera de animação, só leitura de memória e desenho.
  - **Repel**: escreve direto na RAM: tira um Repel da bag e põe os passos (`main.cpp:11362-11399`).
  - **Open PC / Fly**: **chamam funções do próprio jogo** (PokeDaisy, `frontend/pokedaisy/pk_nds_call.h:1-5`).
    Um "job" de operações (call/load/store) roda a partir de um hook no laço principal do jogo, entre duas
    chamadas do próprio jogo, **só quando o field está livre** (sem task, menu ou batalha).
    - O PC inicia o script do PC da Pokémon Center (`pk_nds_call.cpp:657-668`).
    - Fly chama `FieldMoves_CheckFly`, cria o contexto e dispara `FieldMoves_FlyTask`
      (`pk_nds_call.cpp:669-690`).
    - Cada receita valida o jogo, a versão e o estado do field antes de instalar o hook temporário
      (`frontend/pokedaisy_actions.h:5-6`).
- Resumo: **menus de dados = UI nativa lendo memória; ações do jogo = chamada direta da função do jogo;
  menus do jogo = tela real do jogo recortada e reposicionada.**

---

## 5. Entrada, modos e orientação

- `docs/UI-INPUT-MODES.md`: todas as entradas ficam ativas ao mesmo tempo (toque, controle, mouse). A "última
  usada" só muda a apresentação (anel de foco ou hover), nunca o layout. Toque = arrastar rola, soltar sem mover
  é tap.
- No jogo, o SDL não sintetiza mouse a partir do toque; o jogo pega `SDL_FINGER*` e decide: botão virtual
  (`frontend/touchpad.h`, um dedo por controle), app do NAV, ou tela de toque via `MergedTouch`.
- Controles na tela: editor com arrastar, PREV/NEXT e redimensionar de 50% a 175%, com perfis separados
  para DS/GBA e retrato/paisagem (`docs/REGIONAL-AND-TOUCH-CONTROLS.md:3-8`, `frontend/touchlayout.h`).
- Modos de layout (`frontend/layout.h:6-14`): Merged (a imagem única), Hybrid, Side, Vertical, Top, Bottom.
  Só Vertical usa o telefone em pé (`frontend/mobile_orientation.h:12-15`, via JNI
  `showPortraitGameOrientation`/`showGameOrientation`). Os demais ficam em paisagem. No Vertical, o painel de
  controles ocupa a parte de baixo (`main.cpp:12560-12564`).
- Proporção da vista: 16:9, 16:10, 3:2 ou 4:3 (`main.cpp:12566-12569`). Abaixo de ~300 px base, várias cenas
  passam para a variante "estreita".

---

## 6. Dados por jogo/idioma e validação

- **Layout de recompilação** (`layouts/soulsilver-us.json`, gerado por `tools/make_layout.py:1-11`): SHA-1 da
  ROM, e por seção (main + overlays) a origem na ROM, o SHA-1 dos bytes, as faixas ARM/Thumb e os símbolos,
  além de `apps` e `focus` com endereços. Diz explicitamente que "não contém código nem dados do jogo"; a
  ROM do jogador é conferida contra os SHA-1.
- **Portabilidade para outra versão** (HeartGold a partir das tabelas do SoulSilver): faixas de endereços
  deslocadas por jogo (`RcPortableShift`, `runtime/recomp_api.h:58-80`).
- **Perfis regionais** (`frontend/regional_profiles.h`, gerado por `tools/regions/*.txt`): código do jogo,
  revisão, tamanho exato da ROM e **SHA-1 da ROM inteira**; recusa com mensagem clara se não bater
  (`Check`, linhas finais). Cada idioma tem o seu próprio `.sav`.
- **Companion** (`ProfileFor`, `companion_data.h:284-330`): endereços conhecidos só para as carts US. Nas
  outras revisões tenta os mesmos e, se o cabeçalho da party (contagem = 6, etc.) não bater, **procura o save
  na RAM** (`FindSave`, `:380-408`, no máximo uma vez por segundo). Batalha só onde foi mapeada
  (`BattleMapped`, `:331`); fora disso, o painel diz "não mapeado" em vez de mostrar errado.
- **FuncWatch**: confere os primeiros bytes de cada função de overlay antes de contar uma "entrada"
  (`funcwatch.h:31-40`).
- **Free Flight**: confere a primeira palavra das funções antes de patchear (`orig[]`, `main.cpp:5858-5870`).

---

## 7. O que dá para trazer para um fork do Azahar com Pokémon X/Y no Android

Lembrete: o FullDex não tem a camada de tela de X/Y neste repositório (é o omega-nx, separado). O que segue
é a **tradução dos padrões de DS** para a 3DS no Azahar. Onde cito código do Azahar, é a estrutura herdada do
Citra; **confira os nomes no fork**.

### 7.1 Detecção (o que mais falta, e o que corrige o "golpe preso no Chespin")

1. **Leitura de estrutura na RAM por frame, com cadeia de ponteiros validada**, no estilo de
   `pk_nds_battle_command` (`pk_nds_field.cpp:932-956`) e `Companion::Read` (`companion_data.h:486-546`).
   - Em X/Y o heap é dinâmico: é preciso uma âncora estática (global no `.data/.bss` do code.bin) e offsets.
     **Os endereços de X/Y precisam ser levantados e conferidos no seu ROM/versão (1.0 vs 1.5)**: não existem
     neste repositório.
   - Regras do FullDex a copiar:
     - cada ponteiro testado contra a faixa de RAM;
     - confirmar o tipo da app pelo ponteiro do template ou função (`*(child) == *(battleTemplate)`);
     - validar espécie, nível e `hp ≤ maxHp`; senão "desconhecido" e não mostrar;
     - **ler o battler ATIVO da estrutura de batalha, nunca o slot 0 da party**;
     - reler todo frame, sem cache por slot.
2. **Sondas de função, opcionais e mais robustas.** No melonDS o FullDex faz o JIT terminar o bloco num endereço
   vigiado (`SsrWatch.h:1-30`). No dynarmic do Azahar não há hook por início de bloco pronto. As alternativas
   (a avaliar) são: patch temporário com `SVC`/`BKPT` na entrada da função e tratamento no callback de exceção;
   ou se limitar à leitura de memória. Comece pela memória: é o que o FullDex usa para o Companion e para o
   estado de batalha do PokeDaisy.
3. **Pixels como desempate**: amostrar a tela de baixo (framebuffer da tela inferior, 320×240) para saber se o
   painel de comando ou de golpes **já terminou de deslizar**, como em `gen4BattleInput` (`main.cpp:3355-3411`).
   Use limiares de cor, não igualdade.
4. **Histerese**: o layout novo só entra após 4 frames estáveis; troca imediata se as duas telas estiverem
   pretas; 20 frames de "grace" na faixa de batalha; congelar durante o save (`main.cpp:14178-14215`, `:3412`).
   Isso mata o "pisca" e o "abre devagar" causados por decisões erradas.

### 7.2 Composição: tela única com pedaços da tela de baixo

- Portar o modelo `Element` + `Scene` + `MergedTouch` (`merged.h:41-104`, `:128-238`, `:1794-1806`) quase
  literalmente, trocando 256×192 por **400×240 (topo) e 320×240 (baixo)**.
  - No Azahar, o lugar natural é onde o apresentador desenha as duas telas em retângulos do layout (no Citra,
    `core/frontend/framebuffer_layout.cpp` e o `DrawScreens` do renderer OpenGL/Vulkan).
  - Em vez de 2 quads fixos, desenhar N quads com UV = recorte da textura da tela de baixo e destino =
    `dx,dy,scale` da cena.
  - Diferença de hardware: a 3DS não tem flags de camada por pixel (PICA200), então `drop`/`LayerClass` não se
    aplicam. Use `keys`/`keyTolerance`/`keyRing` (cor-chave) e recortes mais justos.
- **Botões de batalha recortados da tela de baixo do próprio jogo**, como no `gen4BattleInput`: o nome, o PP e
  o tipo do golpe saem certos de graça, em qualquer idioma e depois de qualquer troca, porque são os pixels que
  o jogo acabou de desenhar. Isso **substitui todo dado mock** de golpes.
  - Se quiser botões com visual próprio (como o "Sun e Moon"), desenhe-os, mas use **dado real da RAM** e ponha
    por cima o recorte invisível do botão real (`TouchOver`, `sm_buttons.h:104-115`), para o toque cair no
    botão do jogo.
- **Menu X**: em X/Y o menu X fica na tela de cima, mas a tela de baixo tem o PSS/Amie/Training. A abordagem do
  FullDex é manter o menu **do jogo** e só reposicionar o painel ou recorte (`startMenu`, `main.cpp:4740-4838`),
  sem esconder o menu. Esconder ou mostrar segue a detecção (sonda ou memória), não um timer.

### 7.3 Entrada

- Toque na imagem composta → `MergedTouch` → coordenada da tela de baixo → `TouchPressed` do Azahar com a
  coordenada original. Não mapeie hitboxes à mão: o próprio recorte é a hitbox.
- Controle na faixa de batalha: um cursor próprio (`battleSel` + `cmdTo`/`movTo`), e **A = toque sintético por
  ~4 frames no centro do botão real** (`main.cpp:13027-13028`, `:13096-13130`). Consuma as setas, A e B para o
  jogo não receber em dobro. Pule slot vazio por pixel (`usable`, `:13031-13045`).

### 7.4 Menus rápidos (o "não pode demorar para abrir")

- **Party/Bag/Pokédex como páginas nativas lendo a RAM** (padrão Companion/NAV, `main.cpp:11407-11419`):
  abrem no mesmo frame, com o jogo rodando atrás. Nada de macro de botões que navega pelo menu do jogo:
  é isso que deixa lento.
- Ações que precisam do jogo (abrir PC, Fly): chamar a função do jogo a partir de um hook no laço principal,
  só com o field livre, com uma receita validada por versão (`pk_nds_call.h:1-5`, `pk_nds_call.cpp:605-690`).
  Para X/Y isso exige descobrir as funções equivalentes; é a parte mais cara.

### 7.5 Validação por versão

- Uma tabela por título e versão (X/Y, 1.0/1.5, idioma) com o hash do code.bin. Se não bater, desliga a
  detecção ou a feature e avisa, como em `regional_profiles.h` (`Check`) e `BattleMapped`
  (`companion_data.h:331`). Nunca "adivinhar" endereço.
- Modo de teste: um dump dos structs de batalha para conferir offsets (`BattleDump`, ligado por
  `SSR_TEST_BATTLEDUMP`, `companion_data.h:255-261`), e capturas de tela automáticas por frame
  (`docs/GUIDE.md`, "Test hooks").

### 7.6 Ordem sugerida (do menor risco ao maior)

1. Histerese e regras de troca de layout (§1.4): é só lógica do frontend.
2. Faixa de batalha com botões **recortados da tela de baixo** + `MergedTouch` + toque sintético no A. Isso
   corrige golpes errados e remove o mock sem precisar de endereço nenhum.
3. Detecção de "batalha esperando comando" por pixel (cores dos botões) e depois por memória (o battler ativo).
4. Páginas nativas Party/Bag lendo a RAM, validadas por checksum (as estruturas PK6 de X/Y usam a mesma
   ideia de cifra e checksum do `DecodeMon`).
5. Ações por chamada de função do jogo (PC, Fly): só depois de tudo acima estar estável.
