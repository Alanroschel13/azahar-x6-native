# 4. Câmera: por que o X/Y fica melhor no FullDex do que no Cashew
Mauro (reverse-engineering), 2026-12-31. re_finding_id: RE-CAM-XY-001

## Resumo
A diferença não está na "câmera" do jogo. São quatro coisas separadas, e o FullDex faz as quatro dentro do runtime fechado (omega-nx / Pocket Native):
1. **16:9 de verdade**: a tela de cima é renderizada mais larga, com 428x240 em 16:9 e mais que isso em "Fill screen".
2. **Resolução interna maior** ("sharp 3D up to 4K").
3. **Layout**: a batalha ocupa a imagem toda, com os botões por cima.
4. **60 fps "smoothed from the games' own 30"**: quadros intermediários gerados. A lógica do jogo continua a 30.

O Cashew mostra 400x240 em 5:3, com faixas pretas. A escala padrão é 3x, e o 60 fps vem de destravar o limitador, ou seja, a lógica do jogo roda a 60.

## Verificado (com arquivo:linha)
### FullDex (código lido em scratchpad/fdsrc/fulldex-main; o runtime 3DS não está no repositório)
- `tools/pc/usum-addon/usumfix.c:2364-2366` (GL) e `:3208-3210` (Vulkan): "the top screen: 400 x 240, or wider (428 for 16:9, more with "Fill screen")". O add-on enxerga a textura da tela de cima que o runtime gera. Ela tem 428 de largura em 16:9, então o runtime renderiza mesmo um framebuffer de cima mais largo. Não é só esticar a imagem.
- `CHANGELOG.md:176`: "3DS games fill a phone's wide screen by default ... Fill screen: on a 20:9 phone the game fills the screen with more of the world at the sides". Aqui há mais cenário dos lados, o que pede FOV e culling ajustados.
- `CHANGELOG.md:178`: "ORAS: the speech box is whole in widescreen ... now keeps the 3DS's own width, centred". O 2D/HUD é tratado à parte: os elementos 2D são recentralizados, sem esticar.
- `README.md:53-55`: "60 fps in widescreen: smoothed from the games' own 30, sharp 3D up to 4K ... battles that fill the whole picture".
- `README.md:445-447`: "widescreen or one screen, sharp 3D up to 4K".
- `tools/pc/usum-addon/README.txt:51,77-78`: o runtime tem as opções Resolution (Original 240p, 720p, 1080p...) e Aspect ratio (16:9, 4:3, Integer scale, Fill screen).
- O motivo de fundo (estudo 3, `3_3ds_gba.md:63-75`): o omega-nx recompila o ARM11 e reimplementa a GPU (os shaders PICA viram shaders nativos). Ele controla o tamanho dos buffers e as matrizes sem obedecer ao hardware, e por isso consegue mudar o framebuffer de cima.

### Cashew (/home/user/azahar-emu/azahar)
- `src/core/cashew_one_screen.cpp:182-183`, `MakeLayout`: `w = min(width, height*5/3)` e `h = min(height, width*3/5)` travam a tela de cima em 5:3. No POCO (2712x1220) isso dá 2033x1220 com faixas.
- `cashew_one_screen.cpp:191-201`: no menu, no Resumo e na batalha (`battle_screens`), as telas de cima e de baixo ficam lado a lado (720x240). Por isso a batalha não ocupa a tela toda.
- `src/common/settings.h:608`: `resolution_factor` padrão 3 (1200x720). A tela tem 1220 linhas, e 720 linhas ampliadas para 1220 ficam moles. O 5x (2000x1200) seria quase 1:1.
- `src/core/cashew_fps.cpp:21-25,66`: escreve 0 no byte 0x08C61A85 (X/Y 1.0 e 1.5) a cada quadro. É o código de Reshiban: destrava o limitador e a lógica roda a 60 (não é interpolação).
- `src/core/perf_stats.cpp:125-127`: os ganchos por quadro (Pace, Scene, Fps). Um patch de widescreen por RAM entraria aqui, igual ao de fps.
- `src/core/cheats/cheats.cpp:81-104` carrega `cheats/<titleid>.txt` no formato Gateway. `:105-115` executa os cheats ligados em intervalo fixo. `gateway_cheat.cpp:233` tem o interpretador (Write32/16/8, condicionais, offset). Um código de widescreen por escrita em RAM já roda aqui sem mudar nada no código.
- `src/video_core/renderer_vulkan/renderer_vulkan.cpp:277-305`, `LoadFBToScreenInfo`: a tela de cima vem do buffer que o jogo entrega ao GSP (400x240, girado 240x400). `AccelerateDisplay` (`rasterizer_cache.h:~340-370`) busca a surface por endereço e tamanho.
- `renderer_vulkan.cpp:901-921`, `DrawTopScreen`: desenha a textura no retângulo `layout.top_screen`. Se o retângulo for 16:9, a imagem estica (anamórfico). `:190,329-334`: filtro linear ou nearest (`filter_mode`).
- `src/video_core/pica/shader_setup.cpp:55-110` (`WriteUniformFloatReg` e `WriteUniformFloatRegRange`) e `src/video_core/shader/generator/shader_uniforms.cpp:10-24` (`SetFromRegs`, chamado em `vk_rasterizer.cpp:1269-1273`): este é o ponto por onde passam as matrizes (projeção incluída) a caminho do vertex shader. Um hack de projeção no emulador entraria aqui.
- O Azahar upstream não tem widescreen: o issue #696 (Android, 16:9) foi fechado como "not planned", e o #2446 segue aberto, sem implementação.

## Fontes públicas sobre widescreen e FOV no 3DS
- **Pokémon X/Y, ORAS e USUM: não achei nenhum código público de widescreen** (nem AR/Gateway, nem CTRPF, nem IPS). As buscas por "Pokemon X Y widescreen cheat", "16:9 Citra cheat" e listas de cheats X/Y (Project Pokémon, GBAtemp) só trazem cheats de item e captura. Reddit e GBAtemp ficaram em parte bloqueados nesta rede.
- **WonderAliceUwU/ds-3ds-60fps-120fps** (https://github.com/WonderAliceUwU/ds-3ds-60fps-120fps):
  - mods para Azahar em `load/mods/` (IPS `exefs/code.ips` + BPS de `.cro`).
  - Pokémon Y 1.0: 60 fps "test build, 45%" (`games3ds/poky/release/README.md`), "runs at 60 fps at its normal speed", ou seja, 60 de verdade com a velocidade corrigida. Batalha selvagem e cidade foram verificadas; captura, evolução e cutscenes não.
  - ORAS 1.4: 70%. Ultra Moon: 88%.
  - O widescreen 16:9 só existe para outros jogos, e só no fork "Azahar RF 120".
- **WonderAliceUwU/azahar-rf-framegen** (https://github.com/WonderAliceUwU/azahar-rf-framegen): fork do Azahar só para Adreno (Turnip), com mods 16:9 por jogo (Fire Emblem Awakening, Mario Kart 7, Super Mario 3D Land) e 120 fps. O README não explica a técnica, nem se aumenta o framebuffer ou só a matriz. Não é Pokémon e não vale para Mali.
- **Azahar issue #2446** (https://github.com/azahar-emu/azahar/issues/2446): aponta cheats de widescreen por jogo no Reddit (reddit.com/comments/173wx6a, que não consegui ler) e sugere "graphics packs" no estilo Cemu.
- **Azahar issue #251** (https://github.com/azahar-emu/azahar/issues/251): "More and more games now have support for 16/9 or widescreen through cheats but the image format is always stuck to original 3DS". A saída é o layout customizado ou o stretch.
- **Azahar issue #696** (https://github.com/azahar-emu/azahar/issues/696): 16:9 no Android, fechado como "not planned".
- Técnica análoga, documentada: os cheats de widescreen de DS no GBAtemp (https://gbatemp.net/threads/widescreen-cheats-for-ds-games-on-3ds.543212/). Eles mexem no FOV/aspect e desligam a verificação que recalcula a projeção. No TWiLight Menu++ (https://github.com/DS-Homebrew/wiki/blob/main/pages/_he-IL/twilightmenu/playing-in-widescreen.md), "most patches only adjust 3D elements, so 2D menus are just stretched". A mesma ideia aparece no PR de 16:9 do eternal-ring-recomp (https://github.com/daveleone/eternal-ring-recomp/pull/37), que escala o fator horizontal da projeção.

## A técnica (como funciona no PICA200)
- O LCD de cima é 400x240 (o jogo guarda o buffer girado, 240x400). Não há uma projeção fixa no hardware. O jogo calcula a matriz na CPU e a envia como 4 uniforms float (vec4 = linha, para `dp4`) do vertex shader. Para isso usa a proporção 400/240 = 1,6667 (float 0x3FD55555), mais uma rotação de 90 graus, por causa da tela girada.
- Para 16:9 (1,7778, float 0x3FE38E39), são três peças:
  a. **Projeção**: dividir o coeficiente horizontal por 1,0667 (multiplicar por 0,9375). Na matriz girada, o horizontal da tela é o eixo que vai para o **clip Y**.
  b. **Culling/frustum**: o jogo descarta na CPU o que fica fora do frustum 5:3. Sem ajustar, os objetos somem ou aparecem de repente nas bordas extras. Em 16:9 a borda extra é cerca de 3,3% por lado; em 20:9 (Fill) é cerca de 17% por lado, e aí o problema fica bem visível.
  c. **Saída**: mostrar mais largo. Há dois caminhos.
     - Anamórfico: o buffer continua 400x240 x escala, com a projeção comprimida, e a apresentação estica para 16:9. Em escala alta não se nota no 3D, mas o HUD 2D (ortho) fica 6,7% esticado. É o que o Dolphin faz na "widescreen hack".
     - Framebuffer mais largo (o que o FullDex faz, 428x240): exige que o buffer de cor/profundidade, o viewport, o scissor e o display transfer sejam mais largos. No emulador, isso quer dizer mexer no rasterizer cache (surfaces chaveadas por endereço e tamanho na VRAM) e no `AccelerateDisplay`. Ou então patchear o jogo para alocar e declarar o buffer maior, mas a VRAM de 6 MB tem buffers vizinhos. É caro e arriscado.
- A melhor peça para (a)+(b) juntas é o **float de aspect da câmera na RAM**. Muitos motores guardam `aspect` no objeto câmera e calculam dele tanto a projeção quanto o frustum. Trocar 0x3FD55555 por 0x3FE38E39 com Write32 a cada quadro corrige as duas coisas de forma coerente. Isto é **hipótese**: falta achar o endereço no X/Y.

## Viável no Cashew (em ordem de esforço e risco)
1. **Nitidez (baixo esforço, baixo risco, ganho visível já)**: padrão 5x no POCO em `settings.h:608` (ou opção 4x/5x). Isso deixa 1200 linhas para uma tela de 1220. Custo: 2,8x de pixels contra 3x, então é preciso medir fps e temperatura no Mali-G615. Conferir o `filter_mode` (`renderer_vulkan.cpp:190`).
2. **Layout da batalha ocupando a tela (baixo a médio)**: em `cashew_one_screen.cpp:191-201`, não colocar as telas lado a lado durante `battle_screens` e usar os widgets (`:253-277`, `DrawScreens` `renderer_vulkan.cpp:1074-1097`) sobre a tela de cima cheia. Isso é UI, não câmera.
3. **16:9 anamórfico experimental (médio)**: (a) em `MakeLayout:182-183`, trocar 5/3 por 16/9 quando "widescreen" estiver ligado. (b) Hack de projeção no ponto de upload dos uniforms (`shader_setup.cpp:55-110`, ou num filtro antes de `shader_uniforms.cpp:19-23`): detectar a matriz de perspectiva (linha w ≈ (0,0,-1,0)) e escalar a linha do clip Y por 0,9375, só no X/Y. Efeitos colaterais: HUD esticado 6,7%, culling 5:3 (popping pequeno nas bordas) e o risco de pegar matrizes que não são a câmera (sombras, reflexos). Precisa de uma sonda que mostre no log quais slots de uniform levam a projeção no X/Y.
4. **16:9 correto por RAM (médio, depende de engenharia reversa no aparelho)**: achar o float de aspect da câmera do X/Y (busca por 0x3FD55555 na RAM com o jogo rodando, dump do próprio cartucho) e escrevê-lo como o `cashew_fps.cpp` escreve o byte de fps (nova entrada em `kPatches`, `cashew_fps.cpp:21-25`, ou em um `cashew_wide.cpp` com gancho em `perf_stats.cpp:127`), mais o passo 3a. Corrige projeção e culling de uma vez. O HUD continua anamórfico.
5. **Framebuffer de cima mais largo, como o FullDex (alto, alto risco)**: mexer no rasterizer cache e no display para alargar a surface da tela de cima (`rasterizer_cache.h:~340-370`, `framebuffer_base.h:78-115`, `renderer_vulkan.cpp:277-305`), ou patchear o código do jogo (alocação, viewport, transfer). Só vale depois que 3 e 4 funcionarem.
6. **60 fps "interpolado" (alto)**:
   - Não existe nada público para 3DS em emulador. O GameTechWiki diz que frame generation em emulador "is unfortunately quite challenging" (https://emulation.gametechwiki.com/index.php/3DS), e o fork azahar-rf-framegen não documenta o método.
   - Opção externa: LSFG-Android (https://newreleases.io/project/github/FrankBarretta/LSFG-Android/release/0.1.0), que captura a tela e desenha num overlay. Precisa dos shaders do Lossless Scaling, pago, fornecidos pelo usuário. Nada vai embutido no app.
   - Opção interna: interpolar só a textura da tela de cima no present, com fluxo óptico ou mistura de quadros (o jogo a 30, o present a 60). Isso gera fantasmas no HUD e no texto.
   - O caminho mais barato que existe hoje é o que já está no Cashew: lógica a 60. O mod de Pokémon Y 1.0 da WonderAlice (`code.ips` + `.cro.bps`) mostra que o 60 "na velocidade certa" pede patch de código, não só o byte do limitador.

## Riscos e o que falta confirmar no aparelho
- Medir fps e temperatura a 4x e 5x no X/Y (cidade de Lumiose e batalha).
- Confirmar se o byte de fps em 0x08C61A85 deixa animações ou timers acelerados (o mod da WonderAlice cobre só 45% do jogo).
- Achar o float de aspect e conferir se a mesma variável alimenta o culling (ligar 16:9 e andar em Lumiose olhando as bordas).
- Hack de projeção: pegar a matriz errada distorce sombras, a seleção de batalha e o 3D estéreo. Deixar atrás de uma opção desligada por padrão.
- Endereços: X/Y 1.0 e 1.5 podem ser diferentes. O de fps é o mesmo nas duas; o de aspect ainda não se sabe.

## Handoff
- **ui-engineer / programmer-android**:
  - opção "Resolução 3D" (3x/4x/5x);
  - opção "Widescreen (experimental)", que muda `MakeLayout:182-183` para 16:9;
  - layout da batalha em tela cheia com widgets.
- **reverse-engineering (Mauro, no aparelho)**:
  - sonda que registre no log, por draw, os slots de uniform com matriz de perspectiva (em `WriteUniformFloatRegRange`);
  - busca do float 0x3FD55555 na RAM do X/Y 1.0/1.5, com save state.
- **programmer-android**: com o endereço em mãos, um `cashew_wide.cpp` no molde de `cashew_fps.cpp`, chamado em `perf_stats.cpp:127`.

Fontes: links acima, mais https://github.com/Reshiban/60FPS-AR-CHEATS-3DS (o código de fps já usado; não tem widescreen).
