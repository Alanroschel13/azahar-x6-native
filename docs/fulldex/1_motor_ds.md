# FullDex — estudo de engenharia, parte 1: o motor dos jogos de DS e o build

Repositório lido: `mamesj/fulldex` (cópia local em `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main`).
Somente leitura, sem builds. Caminhos abaixo são relativos à raiz do repositório.
Os números de linha do melonDS são do código **já com o patch aplicado** (`melonDS/src/...`); o `melonDS-ssrecomp.patch` é a lista das mudanças.

---

## 0. As três descobertas que mudam a conversa

1. **O FullDex dos DS não é um port nativo; é emulação com uma camada que entende o jogo.** O próprio README diz:
   "It is **not a native port** (those are the dream...)" (`README.md:100-113`).
   O melonDS 1.1 continua emulando todo o hardware: as duas GPUs 2D, a geometria 3D, o som, o cartucho e o ARM7.
2. **Os downloads de release (PC, Android, Switch) nem usam o código recompilado.** Eles rodam no **JIT do melonDS** (ARM64 no Android).
   Os jogos são reconhecidos por tabelas de endereços de funções, que só observam o que roda.
   Está em `docs/DEVELOPING.md`, "How the program fits together": *"the all-games builds do not use recompiled game code"*.
   No Android, `tools/android/build_all.sh:140-145` compila com `-DSSR_JIT=ON -DSSR_PC_ALL_GAMES=ON` e usa `tools/soulsilver/tables_only.py`.
   A recompilação estática só existe no caminho "um jogo só" (`setup.sh`, `ssrecomp_setup.py`): SoulSilver US, compilado na máquina do jogador.
3. **O motor dos jogos de 3DS (X/Y, ORAS, USUM) não está neste repositório.** É um programa externo:
   - nomes que aparecem: "omega-nx", "Zakuro", "pocket-native"; arquivos citados: `savefile.rs`, `lang.rs`, ou seja, Rust;
   - o FullDex só lista, prepara e lança esse programa (`frontend/n3ds.h:1-12`, `frontend/n3ds_setup.h`);
   - no Android ele entra como um "kit" opcional: `libpocketnative.so`, um compilador que roda no celular (`assets/cc`) e Java próprio (`tools/android/build_all.sh:164-178`, `tools/android/n3ds/java/.../FullDex3ds.java`);
   - o código do jogo sai do dump do jogador: `--prepare` no PC leva de 5 a 15 min e gera `title.so`/`title.dll`; o build no celular leva ~25 min (`README.md:441-466`).
   A técnica do 3DS (recompilação ARM11 para C, 60 fps, widescreen) **não pode ser estudada aqui**, só a integração com ela.

Consequência prática para o projeto do usuário: "fazer como o FullDex" nos jogos de DS significa **emulador + ganchos em funções do jogo + recomposição das telas do próprio jogo**, não reescrever o jogo.

---

## 1. Arquitetura geral

```
            ┌──────────────── frontend/ (C++17 + SDL2) ────────────────┐
            │ main.cpp (16 mil linhas): laço, pickScene, layouts,       │
            │ widescreen, 60fps, menus (Nav, Companion), launcher       │
            │ funcwatch.h / recomp_api.h  ← "o que o jogo está fazendo" │
            └───────▲──────────────────────────────┬────────────────────┘
                    │ probes / hooks / rc_ran_recently │ Wide.*, InterpolationEnabled
┌───────────────────┴───────────┐        ┌──────────▼─────────────────────────────┐
│ runtime/ (recomp_rt.cpp,       │        │ melonDS/ (núcleo 1.1 + patch ssrecomp)  │
│ recomp_mem.cpp, recomp_gen.h)  │◄──────►│ ARM9: interpretador | JIT | RecompRun   │
│ dispatcher dos "chunks"        │        │ ARM7, SPU, GPU2D, GPU3D, cartucho       │
└───────────────▲───────────────┘        │ + GPU3D_Wide*.cpp (widescreen, 60 fps)   │
                │                        └─────────────────────────────────────────┘
        gen/ (gerado; código do jogo em C++, nunca versionado)
```

### O que é emulado
Tudo o que é hardware fica no melonDS: as duas GPUs 2D, o motor de geometria e o rasterizador 3D do DS, o som, o cartucho, a memória de save, o ARM7 (sempre interpretado) e o BIOS.
A fonte é `docs/original-ssrecomp-README.md:1-12`.

### O que é recompilado (só no caminho de um jogo)
- Só o **código ARM9 do jogo**: o módulo principal, o bloco ITCM e todos os overlays, mais o tratador de IRQ do FreeBIOS (seção `bios9`, `tools/recomp.py:63-76`).
- O ARM7 não é recompilado.

### Como o código vira C++
Cada instrução ARM/Thumb vira **uma instrução C++ rotulada** dentro de uma função "chunk" de até 256 instruções (`tools/recomp.py:26,285-321`).
Exemplo do que é gerado para uma instrução ARM:

```
L17: RC_A_FETCH_AT(0x02001048u) RC_A_GUARD(0xE5901004u) { …LDR inline… } RC_POST(0x02001048u)
```

- `RC_A_FETCH_AT` reproduz o pipeline do interpretador: R15, CurInstr e NextInstr (`runtime/recomp_gen.h:59-76`).
- `RC_A_GUARD` confere se o opcode na memória é o mesmo que foi gerado; se não for, vai para `rc_bail` (`recomp_gen.h:82-86`).
- O corpo vem de duas formas:
  - instruções comuns (ALU, LDR/STR, LDM/STM, PUSH/POP, branches; ~97% do total) viram C++ inline com os operandos embutidos (`tools/recomp_inline.py`);
  - o resto **chama o handler do interpretador do melonDS** (`emit_arm` em `tools/recomp.py:177-198`).
- `RC_POST` sai do chunk em três casos: se o PC saiu da linha reta, se a CPU precisa parar (halt/IRQ) ou se o *time slice* acabou (`recomp_gen.h:93-100`).
  - Um branch para dentro do mesmo chunk vira `goto` (`RC_POST_BR`, `recomp_gen.h:115-125`).
  - Uma instrução "pura" só confere o tempo (`RC_POST_PURE`).
- O desenho exige **resultado idêntico, bit a bit, ao interpretador**: registradores, flags e ciclos (`recomp_gen.h:1-3`). Por isso o ganho é pequeno: 6–9% sobre o interpretador (`docs/original-ssrecomp-README.md:426-430`).
  O JIT do melonDS chega a ser ~1,7x mais rápido que o recompilado (`CHANGELOG.md:990,1030-1034`). Por isso as releases usam o JIT.

### Como o runtime conversa com o melonDS
O patch adiciona um desvio no laço do ARM9 (`melonDS/src/ARM.cpp:705`):

```cpp
if (RecompEnable && RecompRun(this)) { /* rodou código recompilado */ }
else if (CPSR & 0x20) { … interpretador Thumb … } else { … ARM … }
```

`RecompRun` (`runtime/recomp_rt.cpp:404-452`) funciona assim:
- procura o chunk do PC numa tabela por meia-palavra da RAM principal, do ITCM e do BIOS (`viewMain`/`viewItcm`/`viewBios`);
- se não acha, chama `Miss`, que faz uma busca binária nas seções e um **`memcmp` dos bytes do chunk contra a RAM emulada** antes de "carimbar" o chunk (`recomp_rt.cpp:101-134`);
- se o `memcmp` falha, entra num atraso de 255 tentativas; um endereço sem chunk vai para o cache `noChunk` por 4 quadros;
- se não houver chunk, devolve `false` e o interpretador executa **uma instrução**.

Acesso à memória e saltos usam funções curtas com caminho rápido para TCM e RAM principal. Elas ficam fora de linha de propósito: copiadas em cada instrução, o binário crescia 30 MB e ficava mais lento (`runtime/recomp_mem.cpp`, `recomp_gen.h:39-51`).

### Como o frontend sabe o que o jogo está fazendo (a peça mais reaproveitável)
A API está em `runtime/recomp_api.h`:
- `rc_ran_recently(section, addr, frames)`: uma função rodou nos últimos N quadros?
- `rc_add_probe` e `rc_probe_last_frame`: em que quadro uma função foi chamada pela última vez.
- `rc_add_hook(section, addr, fn, user)`: chama `fn(user, cpu)` **na entrada da função**, com os argumentos em `R[0..3]`, que o hook pode até alterar (`recomp_api.h:39-45`).
- `rc_apps[]` vem de `tools/apps.py`: a função por quadro de cada "aplicação" do jogo (bolsa, party, batalha...).
- `rc_focus_syms[]` vem de `tools/focus_symbols.txt`.

Sem código recompilado (JIT ou interpretador), os mesmos sinais vêm do **SsrWatch** (`melonDS/src/SsrWatch.h`):
- um bitmap com um bit por meia-palavra marca os inícios de função vigiados;
- no interpretador, todo salto passa por `ARMv5::JumpTo`, que testa o bit (`ARM.cpp:363`);
- no JIT, um bloco nunca atravessa um endereço vigiado (`ARMJIT.cpp:781,826`) e o dispatcher testa o bit antes de rodar cada bloco (`ARM.cpp:674`). O custo é **um teste de bit por bloco**.

Muitos overlays ocupam o mesmo endereço. Uma função de overlay só conta se os primeiros bytes na memória forem os dela (`WatchChunkPresent`, `recomp_rt.cpp:255-270`; `frontend/funcwatch.h:1-10`).

Esses sinais alimentam `pickScene` (`frontend/main.cpp:4678`; a variante BW2 está em `main.cpp:3858`), que escolhe o layout:
- uma regra por situação: overworld, batalha, escolha de golpe, bolsa, PC...; a tabela inteira está em `docs/original-ssrecomp-README.md:300-350`;
- **histerese**: um layout novo precisa ser pedido por vários quadros seguidos antes de entrar.

A recomposição usa **as telas do próprio jogo**:
- um patch no renderizador 2D grava de qual camada (BG0-3, sprites, 3D) veio cada pixel, e o frontend apaga o fundo e reaproveita só os botões (`rc_hide_layers`, `RecordEdges` em `GPU2D_Soft.cpp`; `frontend/merged.h`; GPU: `frontend/gpucompose.h`);
- na batalha, os botões FIGHT/BAG/POKéMON/RUN e os 4 golpes saem do touch screen e viram uma faixa embaixo;
- apertar A **toca no botão** em nome do jogador, para que o jogo continue sendo quem decide (`docs/original-ssrecomp-README.md:313`).

---

## 2. A recompilação estática, passo a passo

| # | Etapa | Entrada | O que acontece | Arquivo |
|---|---|---|---|---|
| 1 | Obter um build fiel | ROM do jogador + decomp pret/pokeheartgold | `make soulsilver`; o SHA-1 tem de bater com o cartucho (`f8dc38ea…`) | `setup.sh:96-117` |
| 1b | Ou direto da ROM | ROM + `layouts/soulsilver-us.json` | o layout tem só endereços, faixas ARM/Thumb, símbolos e o SHA-1 de cada seção, feito uma vez por `tools/make_layout.py`; os bytes vêm da ROM via `tools/ndsrom.py`, que descomprime o BLZ dos overlays | `tools/recomp.py:79-106`, `tools/ndsrom.py:11-45` |
| 2 | Análise | `.nef` (ELF) + `.sbin` por seção | os símbolos de mapeamento `$a`/`$t`/`$d` dizem **exatamente** quais bytes são ARM, Thumb ou dado; **não há descoberta heurística de código** | `load_sections`, `recomp.py:109-155`; diagnóstico: `tools/probe.py` |
| 3 | ITCM | fim do `main.sbin` | lê a tabela de autoload (endereço, tamanho, bss) | `autoload_image`, `recomp.py:49-60` |
| 4 | Decodificação | tabelas `ARMInstrTable`/`THUMBInstrTable` do melonDS | o handler é escolhido **pelo nome na tabela do interpretador**, então a tradução sempre corresponde ao que o melonDS rodaria | `parse_instr_tables`, `recomp.py:30-38` |
| 5 | Geração | | chunks de 256 instruções, arquivos de 24 000 instruções (`rc_NNN.cpp`), imagens das seções (`rc_images.S` com `.incbin`), tabelas (`rc_tables.cpp`), `sources.cmake` | `recomp.py:285-357` |
| 6 | Incremental | | gera em `gen.new` e só move os arquivos alterados (`sync_dir`) | `recomp.py:258-264,364-381` |
| 7 | Compilação | ~1,69 milhão de instruções, 71 arquivos | biblioteca `gamecode` em **-O1 -g0** ("enorme e uniforme"); ~1,5 GB de RAM por job; 20–40 min | `CMakeLists.txt:98-105`; `setup.sh:127-135` |
| 8 | Tabela de apps | símbolos `OverlayManagerTemplate` | `gen/apps_table.cpp` | `tools/apps.py` |

### Código autoalterável e overlays
Não há tradução dinâmica. A defesa tem três camadas:
- o `memcmp` do chunk inteiro na entrada (`Miss`);
- a guarda de opcode em **cada** instrução (`RC_A_GUARD`/`RC_T_GUARD`);
- quando a guarda falha, `rc_bail_arm`/`rc_bail_thumb` executam a instrução real no interpretador e **despejam** o chunk (`Evict`) (`recomp_rt.cpp:381-402`).

O código anticópia que se decifra sozinho cai no cache `noChunk` e roda interpretado (`recomp_rt.cpp:56-67`).

### Fallback
Qualquer PC sem chunk válido roda **uma instrução** no interpretador e volta ao dispatcher. `rc_print_stats` mostra a % de fallbacks.

### Portabilidade sem distribuir código ("tables only")
`tools/soulsilver/tables_only.py` monta um `gen/` só com endereços. O runtime lê o código dos overlays da ROM do jogador no início (`rc_portable_load`, `recomp_rt.cpp:199-235`).
Outras versões do jogo funcionam com uma lista de *shifts*:
- `RcPortableShift`, aplicado por `Remap`;
- o HeartGold US é o SoulSilver com trechos deslocados (`tools/soulsilver/heartgold-us.json`).

As ferramentas que acham as funções em outra versão:
- `tools/port_version.py` (outro idioma): procura cada função no mesmo módulo, perto do *shift* corrente, comparando instruções **mascaradas**, isto é, sem alvos de BL, literais e endereços;
- `tools/port_family.py` (jogo irmão, Platinum → Diamond/Pearl): indexa com numpy todas as posições, fixa âncoras únicas, pareia módulos pela maioria das âncoras e posiciona o resto pelos vizinhos;
- `tools/shift_table.py` gera a tabela final; os primeiros bytes ficam como `?` e são lidos da ROM.

---

## 3. Como sai o 60 fps nos DS: quadros intermediários de verdade, no nível da geometria

Fontes: `docs/original-ssrecomp-README.md:386-405`, `melonDS/src/GPU3D.cpp`, `GPU3D_Wide.cpp:304-470` e `:502-700`.

1. **Captura.** Em `GPU3D::SubmitPolygon` (`GPU3D.cpp:1010`), cada polígono que o jogo envia é gravado *antes do clipping* num `RawPolygon`: 4 vértices em espaço de clip, modo, atributos, textura, paleta, viewport e flag de strip. Vai para `RawCurrent`, com `RawPrevious` guardando o quadro anterior (`GPU3D.h`).
2. **Detecção de cadência.** No `VBlank`, só interpola se o jogo fez flush **exatamente 2 VBlanks depois do anterior** (30 fps estável) e não está capturando a tela 3D para a VRAM (`GPU3D.cpp:2645`). Fora disso, desliga e registra o motivo no log (`InterpSkipLog`).
3. **Pareamento** (`Pair`, `GPU3D_Wide.cpp:318`):
   - **mesmo tipo**: modo, atributo, textura e paleta iguais;
   - um vértice que andou mais de 1/8 da tela descarta o par (corte de câmera);
   - **voto do movimento da cena**: cada polígono vota com cada candidato numa janela de ±48 na lista, contada pelo começo e pelo fim (objetos entram e saem); o movimento mais votado é "a câmera";
   - parceiro preferido: **o polígono seguinte ao último parceiro**, porque objetos mantêm a ordem; isso também pega quem se mexe sozinho (pás de moinho, NPCs);
   - senão, o candidato que mais se parece com o movimento da cena, dentro de um limite;
   - quem fica sem par é desenhado na posição nova;
   - polígonos de *strip* com vizinho tratado diferente são reconstruídos sozinhos, para não rasgar faces.
4. **Replay** (`Replay`, `GPU3D_Wide.cpp:508`):
   - ressubmete o quadro com cada vértice na **média** entre o atual e o par: posição, cor e UV;
   - UV que "salta" um quadro de animação inteiro mantém o valor novo, para não mostrar o vão entre quadros;
   - o estado do `GPU3D` é salvo e restaurado: **o jogo não vê diferença**.
   - Só sai o quadro intermediário se pelo menos 50% dos polígonos tiverem par (`BuildInterpolatedFrame`, `GPU3D.cpp:2549`).
5. **Apresentação** (`VCount215`, `GPU3D.cpp:2728`): desenha o intermediário agora e o real no quadro seguinte.
   - Custo: **1 quadro (16,7 ms) de latência** no 3D.
   - O 2D (caixas de texto) continua a 30.
   - A velocidade e o estado do jogo não mudam.
6. **Desempenho.** O pareamento e as listas widescreen podem rodar numa thread auxiliar (`ListHelper`, `GPU3D_Wide.cpp:709-855`; no Switch é o core 1).
   - O intermediário em resolução de DS é montado com os pares que a thread já calculou (`WideReplayPaired`).
   - Medido no Switch: listas 5 ms e intermediário +3 ms.

Não há fluxo óptico, nem geração de quadro na imagem, nem mudança na lógica do jogo: é **interpolação de geometria**, possível porque o DS entrega polígonos já transformados.

---

## 4. Widescreen 3D no nível da GPU

Fontes: `docs/original-ssrecomp-README.md:352-385`, `melonDS/src/GPU3D_Wide.h`, `GPU3D_Wide.cpp`, `GPU3D_WideGpu*.cpp`.

- **Projeção.**
  - A lista gravada é ressubmetida com a coordenada X de clip multiplicada por `xnum/xden = 256/(largura da view)` (`GPU3D_Wide.cpp:651`, `:916`).
  - Assim, o que estava à esquerda e à direita da tela 4:3 sobrevive ao clipping. Vai para buffers próprios com o dobro da capacidade do DS (`MaxPolygons = 4096, MaxVertices = 12288`, `:163`).
  - Em seguida é rasterizada no tamanho da saída (até 4K): com correção de perspectiva, profundidade, translucidez e fog, sem edge marking nem shadow volumes.
  - Por enquanto **só no overworld**: batalhas e menus ficam em 4:3 com as bordas continuadas.
- **Rasterizador.** Há duas opções:
  - CPU: SIMD com vetores do compilador (AVX2 ou NEON), em várias threads, opacos de frente para trás (`GPU3D_Wide.cpp:105-130`; flags `-O3 -ffast-math` em `melonDS/src/CMakeLists.txt`, final do patch);
  - GPU, "WORLD ON GPU": um backend por API (`GPU3D_WideGpu.h:1-27`):
    - deko3D no Switch: ~3 ms a 720p, contra 47 ms do OpenGL do Mesa;
    - OpenGL 4.3 no PC;
    - **OpenGL ES 3.2 no Android**, com os mesmos shaders (`wide_gpu/*.glsl`).
  - O backend GPU tem um atlas de texturas decodificadas e recodificadas só quando a VRAM muda (`WideGpuAtlas`). As regras de ordem e blend do DS são imitadas com stencil.
  - **Detalhe Mali:** a Mali não oferece storage buffer no vertex shader (o limite é 0). No ES, os vértices entram como atributos (`wide_vsh.glsl`, bloco `WIDE_ES`; `GPU3D_WideGpu_GL.cpp:51-60,92`).
- **Culling.**
  - O jogo decide se desenha árvores e prédios com o **BoxTest** da geometria do DS.
  - Com widescreen ligado, o teste é feito contra a **view larga e 10% maior em cada eixo** (`GPU3D.cpp:1649-1662`). É o único ponto em que o widescreen muda o que o jogo vê; por isso o `--lockstep` desliga o widescreen.
  - Para BW/BW2, o jogo carrega só uma janela de 2x2 chunks do mapa. O `frontend/bw2map.h` muda a tabela `MAP_CONFIGS` na memória logo antes do uso, de 2 para 3 chunks de largura, e aumenta o heap.
  - Para caber, o DS emulado ganha **8 MB de RAM** (como o kit de desenvolvimento): `NDS::LargeMainRAM`, com uma marca no savestate.
- **Céus e bordas** (`ExtendToEdges`, `GPU3D_Wide.cpp:940-1100`). O jogo não desenha o que a tela dele não mostra, então o céu acaba antes da borda larga. A heurística:
  - um polígono "camada do fundo" (W perto do mais distante, cantos com W parecido) com ≥1/10 da largura, que passa da borda do DS e termina a menos de 1/12 da borda larga sem vizinho, é **esticado até a borda**, levando UV, cor e profundidade junto;
  - a decisão tem **histerese de 4 quadros** para não piscar;
  - fica desligado em SS/HG/Pt (`WideState::ExtendEdges`).
- **2D por cima.** O frontend põe o 3D largo atrás e desenha só os pixels 2D da tela de cima.
  - Fades vêm dos registradores de brilho.
  - Wipes que tocam a borda são continuados (`RecordEdges` no `GPU2D_Soft.cpp`).
  - Em batalha, cada linha tem o pixel mais externo continuado para os lados, escurecendo.

---

## 5. Build multiplataforma e dependências

| Alvo | Como | Dependências | Fonte |
|---|---|---|---|
| Um jogo, nativo (Linux/macOS/Windows/Android) | `setup.sh` ou `ssrecomp_setup.py` (GUI Tk; também empacotado); recompila e compila na máquina do jogador | CMake 3.16+, Ninja, C++17, SDL2, libpng, zlib, Python 3 + pyelftools; para a decomp, `arm-none-eabi-gcc`, bison, flex | `setup.sh:44-90`; `ssrecomp_setup.py:433-575` |
| Android, um jogo | `android_steps`: baixa o NDK, compila o SDL2 2.32.10 e o `libmain.so` com `gamecode`; `tools/android/apk.py` monta o APK sobre `skeleton.apk` (o Java do SDL) | NDK; o APK **contém o jogo**: não distribuir | `ssrecomp_setup.py:525-575` |
| Android, todos os jogos (release) | `tools/android/build_all.sh <SoulSilver.nds>`: tabelas sem código, JIT ARM64, GLES 3.2, `SSR_PC_ALL_GAMES` (launcher), arm64-v8a + x86_64, `android-24` | SDK build-tools 34, platform 34, NDK 27.2.12479018, JDK 17, Pillow; kit 3DS opcional (`SSR_3DS_ANDROID_KIT`) | `tools/android/build_all.sh:1-60,140-200`; `CMakeLists.txt:166-185` |
| PC (Linux/Windows/ARM64/AppImage) | `tools/pc/build_all.sh`, num container Ubuntu 24.04 (podman) | MinGW-w64, glslang, Vulkan (add-on do USUM), zsync etc. | `docs/DEVELOPING.md` |
| Switch | `tools/switch/build.sh` (um jogo) e `build_game.sh` (todos); devkitPro, libnx, **deko3D** (shaders compilados por `uam`); o JIT ganhou memória de código própria e um tratador de exceção para fastmem | devkitPro | `CMakeLists.txt:57-74,185-300`; patch `ARMJIT_A64/*`, `ARMJIT_Memory.cpp` |
| macOS/iOS | `tools/mac`, `tools/ios`, consomem `build-gen-tables/` | Xcode | `docs/DEVELOPING.md` |

Opções do CMake que importam:
- `SSR_GPU3D` liga o renderizador OpenGL e o WideGpu; vem ligado no Switch, no Android e no Linux com EGL;
- `SSR_JIT`;
- `SSR_PC_ALL_GAMES`;
- `SSR_PORTABLE_X86`;
- `SSR_GENERATED_DIR` aponta para `gen/` ou para as tabelas;
- o núcleo melonDS é compilado como `core` estático, sem o frontend Qt (`CMakeLists.txt:26-60`).

Outras mudanças de núcleo no patch, todas pensadas para desempenho:
- **time slice de 512 ciclos** em vez de 64 (`NDS.cpp:57`), ~10% mais rápido; 3 de 2 312 screenshots de teste diferem;
- **pula laços de espera do SPI (ARM7) e do cartão (ARM9)**, avançando o relógio em voltas inteiras: `SkipSPIWait` e `SkipCardWait` (`NDS.cpp:3902,2800`);
- o ARM7 lê a RAM e a WRAM diretamente (`ARM.cpp:373`);
- o 2D redesenha só as linhas que mudaram;
- quadros que ninguém vê no fast forward não desenham 2D nem 3D largo (`rc_frame_hidden`, `rc_wide_render_skip` em `GPU.cpp`);
- a fila de stall da geometria foi de 64 para **2048** (`GPU3D.h:212`). Sem isso, o JIT perdia comandos e "cada comando lia os parâmetros do vizinho": o overworld do W2 sumia e fundos de batalha ficavam pretos (`CHANGELOG.md:998-1004`).

---

## 6. Testes existentes

- **`--lockstep`** (`frontend/main.cpp:806,882,2286`): roda um console interpretado e um recompilado lado a lado e **compara registradores, flags, ciclos e timestamps após cada instrução do ARM9**. É a garantia de que a recompilação está correta. Está descrito em `docs/original-ssrecomp-README.md:597-604`.
- **Execução headless roteirizada:**
  - `--input` (script de entrada, com controle virtual `pad:...`), `--shot-at` e `--shot-every`, `--state-save` e `--state-load`, `--hash-every`;
  - `--nav "x,z;..."`: anda até tiles usando a grade de colisão de `tools/navmap.py`;
  - `--battle-mash`, `--log-sections` (screenshot a cada troca de layout);
  - scripts `tools/try.sh`, `mshots.sh`, `wshots.sh` (gamescope headless), `strip.py` (folhas de contato), `scroll.py` (mede o scroll entre quadros), `grind.sh`.
  - Os savestates e scripts reais **não estão no repo**, porque contêm memória do jogo.
- **Diagnóstico por variável de ambiente:** `SSR_PERF`, `SSR_SAMPLE` (amostrador de pilha, `frontend/sampler.h`), `SSR_WIDE_PROF`, `SSR_PAIR_DEBUG`, `SSR_INTERP_LOG`, `SSR_WIDE_EXTEND_TRACE`, `SSR_CPU_COMPOSE=1` (compara a composição por CPU com a por GPU).
- **Suíte do CI** (`python3 -I -m unittest discover -s tests`): 235 arquivos em `tests/`, a maioria do frontend.
  - Os que tocam o motor:
    - `tests/native_smoke.py`: gera código de um fixture ARM/Thumb **sintético**, linka e compila o frontend;
    - `test_funcwatch.py`, `test_wide_edges.py`, `test_wide_upload_reuse.py`;
    - `test_portable_french.py`, `test_japanese_portable.py`;
    - `test_n3ds_prepare_*.py` (interrupção e ciclo de vida do `--prepare` do 3DS);
    - `test_gen5_layout.cpp`, `test_layout_touch.cpp`.
  - Há testes instrumentados de Android em `tests/android/`.
  - O CI roda em `.github/workflows/native.yml`; nenhuma fixture contém ROM.

---

## 7. O que serve para um projeto de 3DS em Android (fork do Azahar, Pokémon X/Y)

Premissa: o Azahar emula o ARM11 com o JIT **dynarmic**, e a GPU PICA200 é programável (vertex shaders). As ideias abaixo foram traduzidas para esse cenário.
O que é **ideia** (precisa ser implementada no Azahar) está separado do que é **código copiável**. Licença: o FullDex é GPL-3.0, compatível com o Azahar (GPLv2+ → GPLv3 no conjunto).

### 7.1 Ganchos em funções do jogo: a peça central e a mais útil
- **O quê:** um bitmap de endereços vigiados (`melonDS/src/SsrWatch.h`, 30 linhas), testado no dispatcher do JIT. Os blocos são forçados a terminar antes de um endereço vigiado (`ARMJIT.cpp:781,826`; `ARM.cpp:674`). Em cima disso:
  - `rc_add_hook`: um callback na entrada da função, com acesso a R0–R3;
  - `rc_ran_recently`: uma função rodou nos últimos N quadros?
- **Para quê:** dá para saber **qual tela o jogo está mostrando** (menu de golpes, troca de Pokémon, bolsa) e **ler os dados certos no momento certo**. Exemplo: o ponteiro da struct do batalhador ativo chega como argumento na função que monta o menu de golpes.
  É o que resolve "os golpes ficam todos do Chespin": em vez de adivinhar um endereço fixo, lê-se a struct que **o próprio jogo** passa para a função de desenho dos golpes, no momento da troca.
- **No Azahar:**
  - Opção A: no frontend do dynarmic para A32, terminar o bloco antes de endereços marcados e chamar um callback na entrada. É o mesmo padrão do patch do melonDS; precisa ser implementado, porque o dynarmic não tem isso pronto que eu tenha confirmado.
  - Opção B: usar os breakpoints do stub GDB do Azahar como prova de conceito.
  - Atenção: o X/Y carrega módulos **CRO**, realocáveis. Os endereços dos overlays devem ser **base do CRO + offset**, não endereços absolutos como no DS. O equivalente da checagem de "primeiros bytes" (`WatchChunkPresent`, `recomp_rt.cpp:255-270`) continua útil para confirmar qual módulo está carregado.

### 7.2 Reconhecer a cena com histerese (`pickScene`)
- `frontend/main.cpp:4678`: regras de layout pelas funções que rodaram nos últimos quadros. Um layout novo precisa ser pedido por **vários quadros seguidos** antes de entrar, o que evita piscar uma tela errada na transição.
- Isso se aplica direto ao "menu X que sumiu ou aparece na hora errada": o estado da UI nativa deve seguir o **sinal do jogo com histerese**, não um evento único.

### 7.3 Usar as telas do próprio jogo em vez de telas "mock"
- O FullDex **não redesenha** a bolsa, a party ou a batalha. Ele:
  - recorta e reposiciona as camadas que o jogo desenhou: flags de camada por pixel no 2D (`rc_hide_layers`, `RecordEdges` em `GPU2D_Soft.cpp`; `frontend/merged.h`, `frontend/gpucompose.h`);
  - **injeta toques** para agir, e o jogo continua sendo dono da lógica (`docs/original-ssrecomp-README.md:313`).
- No 3DS, a tela de baixo é um framebuffer separado no Azahar. O equivalente é compor regiões da tela de baixo sobre a de cima e traduzir botão em toque.
- Isso confirma a direção que o usuário pediu ("a própria tela do jogo") e elimina dados mock: a fonte da verdade passa a ser o jogo.

### 7.4 Portar tabelas de funções entre versões (X↔Y, idiomas, ORAS)
- `tools/port_version.py` (idioma) e `tools/port_family.py` (jogo irmão), com o formato de tabela de `tools/shift_table.py`.
- Técnica: casar funções por **prefixo de instruções mascarado** (alvos de BL, literais e endereços zerados), com âncoras únicas e posicionamento pelos vizinhos.
- Os scripts são de ARM9/NDS, mas a máscara de ARM/Thumb **serve para ARM11** quase sem mudança; a leitura da ROM (`tools/ndsrom.py`) teria de virar leitura de ExeFS/`code.bin` e CROs.
- Útil para fazer uma tabela de X valer para Y e para outros idiomas sem trabalho manual.

### 7.5 60 fps por interpolação de geometria: a ideia serve, o código não
- O código do FullDex depende de o DS entregar **polígonos já transformados** (`RawPolygon`, `GPU3D.cpp:1010`). Na PICA200, a transformação acontece no vertex shader com uniforms (matrizes).
- O equivalente no Azahar é parear **draw calls** entre dois quadros: mesmo shader, texturas e vertex buffer. Depois, interpolar os **uniforms de matriz** pela metade, ou capturar a saída do vertex shader e interpolar os vértices.
- Regras do FullDex que valem copiar:
  1. só interpolar com cadência estável de 30 fps (`GPU3D.cpp:2645`), senão desligar e logar o motivo;
  2. a chave "mesmo tipo" pelo estado de render (`sameKind`, `GPU3D_Wide.cpp:325`);
  3. o voto de movimento da cena e a busca que respeita a ordem da lista (`GPU3D_Wide.cpp:370-470`);
  4. rejeitar saltos maiores que 1/8 da tela (corte de câmera);
  5. exigir ≥50% de pares;
  6. aceitar 1 quadro de latência;
  7. manter UI e 2D na taxa original.
- O FullDex anuncia 60 fps nos jogos de 3DS, mas essa parte está no motor externo (omega-nx), **não neste repo**.

### 7.6 Widescreen
- **Projeção:** no DS, a coordenada X de clip é dividida pela largura extra (`GPU3D_Wide.cpp:651,916`). No 3DS, o equivalente é escalar o X da matriz de projeção (uniform) por 4:3/16:9 ou pela razão desejada.
- **Culling:** o DS usa o BoxTest do hardware, que o FullDex alarga em 10% (`GPU3D.cpp:1649-1662`). No 3DS, o culling é **feito em software pelo jogo** (frustum na CPU), então é preciso achar e patchar a função de culling ou o FOV. O ponto de entrada seria o mecanismo de 7.1.
- **Mapa:** a técnica do `frontend/bw2map.h` (mudar na memória a tabela que define quanto do mapa é carregado, logo antes do jogo ler) é diretamente transferível como ideia.
- **Céus:** a heurística `ExtendToEdges` (`GPU3D_Wide.cpp:940-1100`) é específica do DS e serve só de referência.

### 7.7 Android e Mali, aplicável já
- **Mali sem SSBO no vertex shader:** use atributos (`wide_vsh.glsl`, bloco `WIDE_ES`; `GPU3D_WideGpu_GL.cpp:92`). Isso vale para o Mali-G615 do POCO X6 Pro em qualquer shader que o fork escrever.
- **Atlas de texturas decodificadas**, recodificadas só quando a memória de origem muda (`WideGpuAtlas`, `GPU3D_WideGpu.h`): mais da metade do tempo de GPU era decodificação.
- **Pular quadros ocultos no fast forward** (`rc_frame_hidden`, `GPU.cpp`).
- **Pular laços de espera de I/O** avançando o relógio em voltas inteiras (`SkipSPIWait`, `NDS.cpp:3902`). A ideia serve para o Azahar se houver *spin loops* conhecidos (o Citra/Azahar já tem detecção de idle loop no dynarmic; vale medir).

### 7.8 Infraestrutura de teste e diagnóstico, alto valor e baixo custo
- **Lockstep** entre dois motores, para validar qualquer hack de CPU (`main.cpp:2286`).
- **Testes headless:** script de entrada, screenshots em quadros fixos, folhas de contato, `--nav` para andar até um tile, `--battle-mash`.
- **Log de cada troca de cena** (`--log-sections`). É exatamente o que falta para depurar o bug da troca de Pokémon: gravar a sequência de cenas e funções vistas.
- **Variáveis de ambiente de diagnóstico** por subsistema (`SSR_PAIR_DEBUG`, `SSR_INTERP_LOG`...). No Android, viram flags no menu Avançado ou no relatório de depuração.

### 7.9 O que NÃO serve
- `tools/recomp.py`, `recomp_inline.py` e `runtime/recomp_*`: são presos ao interpretador do melonDS e ao ARMv5 do DS, e o ganho medido é pequeno (6–9%). Para 3DS, o equivalente real é o motor externo (omega-nx/Zakuro), que não está disponível.
- O patch do JIT para Switch (`ARMJIT_A64`, fastmem por exceção), o renderizador 3D do DS e o `GPU3D_Wide` como código: tudo é específico do hardware do DS.

---

## Arquivos-chave (absolutos)
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/tools/recomp.py`
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/tools/recomp_inline.py`
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/runtime/recomp_gen.h`
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/runtime/recomp_rt.cpp`
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/runtime/recomp_api.h`
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/melonDS/src/SsrWatch.h`
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/melonDS/src/GPU3D.cpp` (1010, 1649, 2549, 2645, 2728)
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/melonDS/src/GPU3D_Wide.cpp` (Pair 318, Replay 508, OnFlush 892, ExtendToEdges 1008)
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/melonDS/src/GPU3D_WideGpu.h`, `GPU3D_WideGpu_GL.cpp`, `wide_gpu/wide_vsh.glsl`
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/frontend/funcwatch.h`, `frontend/bw2map.h`, `frontend/main.cpp` (pickScene 4678)
- `/tmp/claude-0/s/437510876968/scratchpad/fdsrc/fulldex-main/frontend/n3ds.h`, `tools/android/build_all.sh` (164-178), `tools/android/n3ds/java/io/github/mamesj/omeganx/FullDex3ds.java`
