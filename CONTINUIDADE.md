# Cashew 3DS • onde retomar

**Prioridade do usuário** — Pokémon X e Y no Android, em uma única tela, com os controles do jogo sensíveis ao toque. A meta final é jogar **sem emulação**. Adiar outros títulos até validar X e Y. Manter o pacote Android e os saves existentes.

## Estado em 31/12/2026

| Entrega | Situação | Evidência e limite |
|---|---|---|
| Resumo e menus X/Y | Resumo interativo em 16:9, retratos BCH estáticos e fonte CFNT da ROM | Testes locais com recursos de Y. Pendente validar no Android e em X. Ver histórico de 31/12. |
| Aplicativo Cashew | Experimental, ainda emula o 3DS | O APK usa Azahar, serviços do 3DS, tradução gráfica e Dynarmic quando necessário. |
| Componentes isolados de X/Y | Testados em ARM64 | [Execução 1](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52821215118) passou em Linux ARM64 e gerou a biblioteca para Android arm64-v8a. Apenas os testes de componentes foram executados. |
| Port jogável sem emulador | **Pendente** | Ainda não há um aplicativo independente que carregue X/Y. O binário `xy_test` executa testes sintéticos. |
| Menu X, comandos e golpes | Implementados em caráter experimental | [Integração 4870cfb](https://github.com/Alanroschel13/azahar-x6-native/commit/4870cfb). Falta testar no aparelho com X e Y, incluindo versões e idiomas diferentes. |
| Build Android 43 | **Publicado** | [APK assinado](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-43/Cashew3DS.apk) · [Código 4c089f0](https://github.com/Alanroschel13/azahar-x6-native/commit/4c089f0869a015c863510250db2a783a79f4aace) · [Esteira](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52903204135). Pendente validar jogando. |
| Build Android 28 | Histórico | [APK assinado](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-28/Cashew3DS.apk) · [Execução](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52822157790) · [Código bbc09c1](https://github.com/Alanroschel13/azahar-x6-native/commit/bbc09c1). Ainda sem teste no aparelho. |
| Referência visual | Protótipo externo | O HTML da conversa usou quadros da gravação do usuário. Não comprova o funcionamento do APK. |

## Próxima sessão

1. Confira `git status -sb`, `git log -5 --oneline`, a seção de pendências e o último resultado das duas esteiras. Se o código mudou depois desta nota, compare o diff antes de retomar.
2. **Primeiro marco do port** — crie um executável Android separado que vincule somente `cashew_xy` e bibliotecas de plataforma. Carregue um arquivo GARC local pelo seletor do Android, liste uma entrada válida e recuse arquivos truncados. Teste com uma amostra sintética e depois com recursos extraídos localmente pelo usuário. O leitor atual recebe bytes em memória. Ainda não há seletor, catálogo nem carregador de jogo nesse alvo.
3. **Em paralelo, valide a interface existente** com o [roteiro de X/Y](docs/XY.md). Registre por edição, atualização e idioma o que ocorreu no mapa, na batalha selvagem e contra treinador. Não extrapole os resultados de X para Y.
4. Ao encerrar ou interromper, atualize este arquivo. Guarde aqui os bloqueios e a próxima ação concreta, mesmo que a compilação ainda esteja em andamento.

## Como a tela deve funcionar

- No mapa, X ou toque abre o menu integrado. A referência abre a equipe, com Bolsa, salvamentos e ajustes em abas. O fundo do jogo continua visível. Os cartões devem refletir os integrantes de verdade.
- Lutar, Bolsa, Fugir e Time ocupam o canto inferior direito. Tocar em Lutar deve abrir os golpes e uma seta para voltar. O toque deve atingir a ação desenhada uma única vez. Durante o ataque, ocultar os comandos até o jogo aceitar outra escolha.
- A gravação também mostrava minimapa, encontros e atalhos. Esses recursos continuam pendentes. Evitar a miniatura permanente da tela inferior e os recortes escuros sem legenda.
- Referência de arquitetura do usuário: [Pkbw2-Native, revisão 9774cd7](https://github.com/Alanroschel13/Pkbw2-Native/tree/9774cd745713e39546249c40b56296b81cb8fc53/eidos/engine). Estudar `boot_bw2/ui_bridge.c`, `ui/field/menu.c`, `ui/battle/scene.c` e `ui/core/input.c`. O DS fornece o modelo de separação entre dados, cena e ação. Seus endereços e coordenadas não servem para 3DS.

## Mapa do código e lacunas

| Parte | Onde ler | O que ainda falta |
|---|---|---|
| Controle nativo | [xy.cpp](src/xy/xy.cpp), [xy.h](src/xy/xy.h) | O adaptador usa a validação de ações. A progressão completa da partida ainda depende do jogo emulado. |
| Arquivos | [garc.cpp](src/xy/garc.cpp), [test.cpp](src/xy/test.cpp) | Conferir arquivos reais, variantes e tamanhos. Não há decodificação de mapas, modelos ou roteiros. |
| Amostras de batalha | [xy_bridge.cpp](src/core/xy_bridge.cpp), [xy_bridge.h](src/core/xy_bridge.h), [perf_stats.cpp](src/core/perf_stats.cpp) | Confirmar os endereços de nível, HP e PP. Os cartões mostram a última batalha. Faltam nomes, espécies, retratos e atualização da equipe fora do combate. |
| Cenas e entradas | [cashew_one_screen.cpp](src/core/cashew_one_screen.cpp), [hid.cpp](src/core/hle/service/hid/hid.cpp) | O Vulkan ainda distingue telas por cores. Validar transições, B em submenus e destinos de Equipe e Bolsa. |
| Desenho e toque | [XYOverlay.kt](src/android/app/src/main/java/org/citra/citra_emu/overlay/XYOverlay.kt), [InputOverlay.kt](src/android/app/src/main/java/org/citra/citra_emu/overlay/InputOverlay.kt), [JNI](src/android/app/src/main/jni/native.cpp) | Conferir toque simultâneo, áreas transparentes, recorte da câmera e interferência dos controles virtuais. Golpes ainda usam imagens do jogo. |
| CPU do APK | [runtime.cpp](src/core/cashew_recomp/native/runtime.cpp), [ARM_Dynarmic](src/core/arm/dynarmic/arm_dynarmic.cpp) | O recompilador traduz ARM11 para ARM64 e pode retornar ao JIT. Não confundir cobertura da CPU com um port integral. |

## Critérios de aceite do port

- [x] Compilar e testar componentes C++ em ARM64 sem dependências do emulador.
- [ ] Abrir recursos locais autorizados em um alvo Android independente. Verificar a árvore de dependências do binário final.
- [ ] Carregar um mapa real, movimentar o personagem, executar eventos e reproduzir gráficos e áudio sem serviços emulados de CPU, GPU ou sistema do 3DS.
- [ ] Abrir a equipe real, entrar em batalha, escolher golpes, consumir PP, resolver o turno e retornar ao mapa com os valores corretos.
- [ ] Salvar em espaço separado, reiniciar e recuperar o progresso sem alterar o save original.
- [ ] Validar do início ao fim nas duas edições no POCO X6 Pro. Anexar resultados reproduzíveis por versão antes de expandir o escopo.

## Histórico de trabalho

### 01/01/2027 • Lumiose: o código nativo pausa inteiro enquanto a cidade está carregada (Claude + agentes)

- **Objetivo:** o log do build 56 no aparelho confirmou "módulo DllUSC02 roda no dynarmic", mas os direcionais continuaram girados 180° em Lumiose. Então a tradução do DllUSC02 não é a causa. Sobram o DllField nativo e a imagem principal nativa.
- **Feito:** em `src/core/cashew_recomp/native/runtime.cpp/.h`, a lista `kPauseNative = {"DllUSC02"}` pausa o nativo inteiro enquanto o módulo está carregado (mapa `pausing` begin→nome). Com a pausa ligada, `ImageFor` e `HasEntry` devolvem vazio, e `SetPaused` sobe `generation` (o dynarmic limpa o cache) e `modules_epoch`. Os logs são "[cashew] nativo: pausado (DllUSC02 carregado), tudo no dynarmic" e "[cashew] nativo: retomado". O pace mostra "nativo pausado". A implementação foi do Juninho.
- **Verificado:** fuzz arm 100 e thumb 100 (IGUAL), `xy_test` passou e o gradle terminou com BUILD SUCCESSFUL. O android-auditor deu PASS com 3 avisos (WARN): a causa ainda não está provada; carregar um save state não refaz a pausa; e Lumiose fica mais lenta.
- **Pendente:** testar no aparelho. Se os direcionais ficarem certos, a causa está no nativo, e o próximo passo é separar DllField da imagem principal e achar a instrução. Se continuarem girados, a causa não é o nativo; os suspeitos passam a ser o desbloqueio de 60 fps, o widescreen e a entrada. Também falta refazer `pausing` depois de carregar um save state.
- **Publicação:** `main`, commit `eed90e4`, [build 57](https://github.com/Alanroschel13/azahar-x6-native/releases/tag/build-57) publicado com Cashew3DS.apk (CI concluído com sucesso). Para voltar: build 56.

### 01/01/2027 • Lumiose: o módulo da cidade roda no dynarmic (Claude + agentes)

- **Objetivo:** no build 55, em Lumiose, os direcionais e o analógico continuavam girados 180° (frente andava para trás, esquerda ia para a direita). O usuário escolheu a opção 1: o módulo da cidade roda sempre no dynarmic, sem ajuste manual.
- **Feito:** em `src/core/cashew_recomp/native/runtime.cpp` (`Runtime::OnModuleLoaded`) entrou a lista de exceção `kDynarmicOnly = {"DllUSC02"}`. O módulo não é traduzido, não lê a imagem salva e não entra em `modules`, e por isso o `ImageFor` nunca acha código nativo para ele. O log sai uma vez: `[cashew] nativo: módulo DllUSC02 roda no dynarmic (lista de exceção)`. A implementação foi do Juninho. O modo de verificação (lockstep) e a opção de interface foram cancelados antes de qualquer mudança.
- **Verificado:** fuzz do tradutor com arm 100 e thumb 100 (IGUAL), `xy_test` passou e `assembleVanillaRelWithDebInfo` terminou com BUILD SUCCESSFUL. O android-auditor deu PASS com dois avisos (WARN): a causa no tradutor continua desconhecida, e ainda falta o teste no aparelho.
- **Pendente:** no aparelho, andar em Lumiose, confirmar a linha do log acima e confirmar que não aparece "DllUSC02 traduzido e em uso". Se os direcionais continuarem girados, a causa não está na tradução desse módulo; os próximos suspeitos são o desbloqueio de 60 fps e o código de campo compartilhado. Achar a instrução mal traduzida continua pendente.
- **Publicação:** `main`, commit `91f78e8`, [build 56](https://github.com/Alanroschel13/azahar-x6-native/releases/tag/build-56) publicado com Cashew3DS.apk (CI concluído com sucesso). Para voltar: build 55.

### 01/01/2027 • Correção: o widescreen experimental alterava a câmera em Lumiose (Claude)

- **Relato do usuário (build 54, widescreen ligado):** em Lumiose, empurrar o analógico para frente fazia o personagem voltar para trás.
- **Log:** "widescreen: perspectiva em c3..c6: [1.0 0 0 -8108.99] [0 0.4518 -0.8921 8416.39] (escalada) …" é a matriz da câmera (vista), não a projeção.
  - Em Lumiose o jogo reusa c3..c6 para as duas. Com a câmera gravada linha a linha, as linhas antigas da projeção ainda estavam lá, o detector aceitava a janela e escalava uma linha da câmera.
  - A projeção verdadeira (c86..c89: [0 3.732 0 0] [-2.0993 …] [0 0 1.0092 32.29] [0 0 -1 0]) foi escalada certo: 3,732/2,0993 = 16:9.
- **Correção em `cashew_widescreen.h`:** só examina janelas de matriz gravadas inteiras na mesma escrita, as 4 linhas. Uma linha sozinha nunca é escalada.
- **Verificado:** teste unitário (uma linha da câmera sobre restos da projeção não muda; a matriz inteira reenviada escala uma vez; ortográfica intacta), os demais testes e gradle com BUILD SUCCESSFUL. Não testado no aparelho.
  - Não está provado que isso causava o controle invertido. Se continuar, testar com o widescreen desligado para separar do jogo e do destravamento de 60 fps.
- **Publicação:** o [build 55](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-55/Cashew3DS.apk), do commit `91ffcee`, foi aprovado no Build APK. Para voltar, use o build 54.

### 01/01/2027 • Correção: a tela "qual Pokémon mandar?" depois de um desmaio não é mais vista como comandos (Claude)

- **Falha no aparelho (build 53):** depois de um desmaio, os recortes de LUTAR/BOLSA/FUGIR/POKÉMON mostraram pedaços da grade da equipe.
  - O log mostra "batalha: cena comandos" com (105,88)=96,218,75 (verde do cartão), (205,88)=154,107,58 e (133,127)=136,92,43.
  - O Detect antigo aceitava comandos com só um ponto avermelhado.
- **Correção no `DetectXY`:** comandos só se os 3 pontos do LUTAR forem o vermelho dele e não houver verde nos pontos 0..2, J e K; senão a tela é "outra" e aparece lado a lado.
  - A auditoria conferiu os comandos reais de todos os logs (219,37,36 / 225,52,51 / 233,40,29 e 226,119,118 …): todos passam.
- **Auditoria:** PASS.
- **Verificado:**
  - teste com as amostras reais do log (desmaio → lado a lado; comandos reais → comandos) e com os 5 quadros de referência;
  - `xy_test` passou;
  - gradle terminou com BUILD SUCCESSFUL.
  - Não testado no aparelho.
- **Conferir:** batalha dupla ou horda, com o cursor em outro botão.
- **Publicação:** o [build 54](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-54/Cashew3DS.apk), do commit `fbb3215`, foi aprovado no Build APK. Para voltar, use o build 53.

### 31/12/2026 • PC e Caixa (e outras telas fora do campo) com as duas telas do jogo (Claude)

- **Falha no aparelho (build 52):** a Caixa do PC aparecia só com a tela de cima, e não dava para concluir a troca entre a Caixa e a equipe.
  - O log mostra DllUSPokecen (com o campo), depois o DllField descarregando e o DllPCMenu e o DllBox carregando.
- **Correção genérica, como o fallback do FullDex:** `away_modules` guarda os módulos carregados que não são base nem complemento do campo (DllUS*, DllFieldEvent*).
  - `AwayScreens()` vale quando é X/Y, fora da batalha, sem campo, sem modo menu nem Resumo, sem sequência, com algum desses módulos carregado, e depois de cerca de 0,3 s estável (`away_stable`).
  - Com ele, o layout fica lado a lado, `state[2]` liga o bit 8 e a cena vai para 5: o Kotlin fica transparente e a entrada vai direto ao jogo.
  - Quando o DllField carrega, a lista é limpa.
- **Auditoria:** PASS. WARNs aplicados: espera de 0,3 s contra piscar no fim da batalha e em cenas, e a lista limpa ao voltar ao campo.
- **Verificado:** teste da máquina de estados com ASan/UBSan (Centro Pokémon não liga; PC e Caixa ligam depois de 0,3 s, na cena 5, com a tela de baixo e sem `exclusive`; desliga ao voltar ao campo; a batalha não liga), `xy_test` e gradle com BUILD SUCCESSFUL. Não testado no aparelho.
- **Conferir no aparelho:** troca entre a Caixa e a equipe, Holo Caster, PSS, Pokémon-Amie e Super Treino.
- **Publicação:** o [build 53](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-53/Cashew3DS.apk), do commit `5b5fe1e`, foi aprovado no Build APK. Para voltar, use o build 52.

### 31/12/2026 • Correção: a tela de troca não é mais confundida com a de golpes (Claude + agentes)

- **Falha no aparelho (build 51):** "mudar de Pokémon está cagado". A grade de troca do jogo foi detectada como golpes, porque só o botão azul de voltar decidia, e os recortes de golpe mostraram pedaços da grade.
- **Mauro:** mediu 181 quadros reais e rotulou cada tela (golpes, comandos, espera, Bolsa, troca, opções, resumo, check moves). Propôs 9 pontos novos e regras de cor; o resultado foi zero golpes falsos, mesmo com ±1 px e ruído de ±10.
- **Juninho:** Probes passaram de 15 para 24, e o `DetectXY` agora decide assim:
  - golpes exige voltar azul, cinza em A e B, rosa em C e D, a borda da cápsula e nenhum verde em J e K;
  - comandos exige não ter o voltar azul;
  - espera cobre a tela desfocada, escura ou preta;
  - o resto é "outra", com a tela do jogo lado a lado.
  - Log com as 24 amostras por mudança de cena.
- **Auditoria:** PASS. Se os golpes não forem reconhecidos no aparelho, a tela cai no lado a lado, que é seguro.
- **Verificado:** os 5 quadros reais (golpes, troca, Bolsa, comandos, espera) saem na cena certa no teste com ASan/UBSan. `xy_test` e gradle passaram. Não testado no aparelho.
- **Conferir no aparelho:** a linha "batalha: cena …; amostras" em 3x, 4x e 5x, com MEGA e em batalha dupla.
- **Publicação:** o [build 52](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-52/Cashew3DS.apk), do commit `5252484`, foi aprovado no Build APK. Para voltar, use o build 51.

### 31/12/2026 • Batalha igual ao FullDex: comandos recortados e tela desconhecida lado a lado (Claude + agentes)

- **Pergunta do usuário:** "Você fez igualzinho no FullDex? Lá não acontecem esses bugs." A resposta foi não.
  - No `usumfix.c` todos os botões da batalha são recortes do jogo, e qualquer tela de batalha não reconhecida mostra a tela de baixo inteira.
  - Aqui os comandos ainda eram nossos, e as perguntas do jogo ficavam escondidas: aprender golpe, sim/não, alvo, apelido, próximo Pokémon.
- **Juninho (núcleo):**
  - LUTAR, BOLSA, FUGIR e POKÉMON viraram CashewWidgets recortados da tela de baixo, com as máscaras medidas pelo Mauro (elipse e círculos), `touch_x/touch_y` e `exact_mask`.
  - Soltar em BOLSA ou POKÉMON liga o lado a lado.
  - `DetectXY` classifica comandos, golpes, espera (escura ou preta) e "outra"; "outra" abre o lado a lado automaticamente.
  - Log "batalha: cena …" por mudança.
- **Rogério (Kotlin):** cena 3 passiva; só sobra a faixa "O que fazer?".
- **Auditoria:** PASS. WARNs aplicados:
  - "outra" pede 10 amostras, contra 4 antes, para não piscar;
  - toque em BOLSA/POKÉMON perdido pelo jogo: cerca de 1 s só de comandos fecha o lado a lado.
- **Verificado:** teste da máquina de estados com ASan/UBSan (recortes, máscaras, fallback, espera, toque perdido), `xy_test` e gradle com BUILD SUCCESSFUL. Não testado no aparelho.
- **Conferir no aparelho:** a linha "batalha: cena …" do log, para ver se a espera é reconhecida e se nada pisca.
- **Publicação:** o [build 51](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-51/Cashew3DS.apk), do commit `0c8d1c7`, foi aprovado no Build APK. Para voltar, use o build 50.

### 31/12/2026 • Do FullDex para o Cashew: golpes recortados do jogo, histerese, nitidez e widescreen experimental (Claude + agentes)

- **Falha no aparelho (build 49):** os golpes continuaram do Chespin. O log mostrou "cópia PK6 em 0x08804a70 … em campo = índice 0" só no começo da batalha, sem mudar depois da troca: a cópia não é reordenada, e a hipótese caiu.
- **Estudo completo do FullDex:** [docs/fulldex](docs/fulldex/COMPARATIVO.md), com três relatórios, a câmera e o comparativo.
  - No FullDex, os botões da batalha são recortes da tela do próprio jogo.
  - O 3DS deles roda no omega-nx (fechado). A tela de cima é mais larga (428 em 16:9), com resolução maior e quadros intermediários.
- **O que entrou:**
  - **Golpes recortados da tela do jogo** (CashewWidgets, renderer_vulkan + emu_window):
    - recortes medidos pelo Mauro: 0..158×41..98, 161..320×41..98, 0..158×101..159, 161..320×101..159, voltar 255..320×196..240;
    - destino no canto da tela de cima, com a proporção preservada e máscara de cápsula;
    - só o primeiro toque é aceito até a cena mudar.
    - Nome, tipo e PP saem sempre do próprio jogo. Na batalha, o Snapshot não manda mais dado deduzido (out[69..75] = -1, out[3..13] = 0), e os comandos não usam nome.
  - **Histerese de cena** no Observe: 4 amostras iguais (2 para Commands depois do lado a lado).
  - **"Resolução 3D"** (3x/4x/5x) nas configurações do Cashew, usando o `resolution_factor`.
  - **"Widescreen 16:9 (experimental)"** (`cashew_widescreen`, padrão desligado):
    - `MakeLayout` em 16:9 na tela de cima;
    - `cashew_widescreen.h`, chamado em `pica_core.cpp`, escala por 0,9375 a linha horizontal das matrizes de perspectiva do VS, só com o layout 16:9 ativo (`WideActive`);
    - o overlay centraliza em 426,7×240;
    - sondas no log: "widescreen: perspectiva em c…" e a busca de 0x3FD55555 na RAM.
- **Agentes:**
  - Mauro fez as medições e os estudos.
  - Juninho fez o núcleo.
  - Rogério fez o Kotlin e as configurações.
  - O android-auditor deu PASS duas vezes, com WARNs aplicados: projeção só no layout 16:9, desempenho do gancho e toque duplo.
- **Verificado:** teste da máquina de estados com ASan/UBSan (widgets, proporção, histerese, perspectiva sintética, WideActive, toque único), `xy_test` e gradle com BUILD SUCCESSFUL. Não testado no aparelho.
- **Riscos do widescreen:**
  - HUD esticado cerca de 7%;
  - objetos que o jogo corta podem aparecer tarde nas bordas;
  - se o X/Y mandar a matriz já multiplicada (MVP), não há detecção e a imagem só estica — a sonda mostra.
- **Fica para depois:** 60 fps com quadros intermediários.
- **Publicação:** o [build 50](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-50/Cashew3DS.apk), do commit `8689af6`, foi aprovado no Build APK. Para voltar, use o build 49.

### 31/12/2026 • Batalha: Pokémon em campo pela memória e equipe/Bolsa do próprio jogo, como o FullDex (Claude + agentes)

- **Falha no aparelho (build 48):** depois de trocar Chespin por Pikachu, os golpes e o "EM CAMPO" ficaram do Chespin, e a troca seguinte escolhia o Pokémon errado.
- **Causa (Mauro):**
  - a UI usava a struct de batalha 0 e achava o ativo por nível e HP máx.;
  - a lista de troca vinha da equipe do save, na ordem original;
  - a grade do jogo segue a ordem da batalha.
  - O FullDex (`tools/pc/usum-addon`) usa as telas do próprio jogo para equipe, Bolsa e resumo. No DS, ele lê quem está em campo pelas structs da batalha.
- **Correção:**
  - **Juninho (núcleo):**
    - `xy_bridge` lê a cópia PK6 da equipe na batalha, escolhida pelo tipo de batalha (selvagem 0x08804A70, treinador 0x08803F28; Citra-Tracker; espaçamento 484), com checksum;
    - cada posição é casada com a equipe do save pelo Encryption Constant → k (em campo) e `battle_order`;
    - Snapshot de 76 posições: out[3..13] = struct de 580 de índice k (zerado se k = -1), out[69] = k, out[70..75] = ordem;
    - logs `[cashew]` por mudança, com as espécies na ordem e k;
    - kind 23: POKÉMON (276,213) e BAG (44,213) abrem a tela do próprio jogo lado a lado e saem quando o Observe vê Commands;
    - kind 22 na batalha manda um B e espera os comandos;
    - os kinds 3 e 5 foram removidos.
  - **Rogério (Kotlin):**
    - `activeMon` = party[k], sem palpite;
    - golpes de party[k] com o PP da struct k;
    - POKÉMON e BOLSA usam o kind 23 e o botão "‹ Voltar";
    - removidos: troca nativa, Bolsa nativa da batalha e seletor de alvo.
- **Auditoria:** PASS. WARNs aplicados: cópia pelo tipo de batalha, ativo zerado sem k e B ao voltar.
- **Falta confirmar no aparelho a hipótese central:** que a cópia PK6 segue a ordem da batalha. Se seguir a ordem original, k fica 0 e o bug continua.
- **Verificado:**
  - teste da máquina de estados com ASan/UBSan, com PK6 sintéticos: k, ordem, cópia velha, multi, Snapshot, kind 23, kind 22 e fim de batalha;
  - `xy_test` passou;
  - gradle terminou com BUILD SUCCESSFUL.
  - Não testado no aparelho.
- **Próxima ação:** no log do aparelho, procurar "cópia PK6 em ..." antes e depois de uma troca.
- **Publicação:** o [build 49](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-49/Cashew3DS.apk), do commit `7a5cbd7`, foi aprovado no Build APK. Para voltar, use o build 48.

### 31/12/2026 • Menu X nativo de volta; as opções abrem as telas do jogo lado a lado na hora (Claude + agentes)

- **Correção de rumo:** o usuário não queria que o menu X nativo saísse no build 47 ("era para manter, somente quando clicava nas opções dentro do menu").
- **Como ficou:**
  - X no campo abre o menu nativo compacto, com o menu do X do jogo aberto atrás e a máscara de A/cruz/Y como antes.
  - Pokémon, Pokédex, Bolsa, cartão e Opções chamam o kind 21: um único toque no botão do jogo (79,60 / 235,60 / 79,120 / 235,120 / 235,180) liga na hora o modo lado a lado (bit 8, entrada livre).
  - Salvar continua no diálogo nativo (kind 1).
- **Volta:**
  - o DllField carrega (a opção voltou ao menu do X) → menu nativo, com a seta no último item;
  - se o último toque no submenu começou no X vermelho da barra de baixo (x 240..272, y ≥ 210) → campo;
  - B físico ou uma tela nova do jogo (módulo carregando) desmarcam o X vermelho;
  - "‹ Menu" (kind 22, só com o bit 16) volta ao menu nativo sem mandar nada ao jogo;
  - B e X não saem do modo; batalha e Reset desligam.
- **Agentes:**
  - Juninho fez o núcleo: kinds 21 e 22, a volta pelo campo e o X nativo.
  - Rogério fez o Kotlin: menu nativo restaurado, itens no kind 21 e "‹ Menu".
  - O Claude acrescentou o X vermelho.
  - O android-auditor deu PASS duas vezes, com WARNs.
- **WARNs que ficam para o aparelho:**
  - Pokédex, cartão e Opções talvez não descarreguem o campo; nesse caso a volta é pelo "‹ Menu";
  - coordenadas de POKÉDEX e cartão;
  - o X vermelho em todas as telas com barra.
- **Verificado:**
  - teste da máquina de estados com ASan/UBSan (`scratchpad/livetest/t.cpp`): X → menu nativo, kind 21, volta pelo campo, kind 22, B/X não saem, X vermelho → campo, seta → menu, X vermelho e depois B → menu, Salvar, batalha e Reset;
  - teste antigo do vivo/kind 13 passou;
  - `xy_test` passou;
  - `assembleVanillaRelWithDebInfo` terminou com BUILD SUCCESSFUL (antes da última linha, que limpa a marca do X vermelho; essa mudança foi compilada no teste com ASan).
  - Não testado no aparelho.
- **Publicação:** o [build 48](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-48/Cashew3DS.apk), do commit `31a3db0`, foi aprovado no Build APK. Para voltar, use o build 47 (menu do jogo direto) ou o 46.

### 31/12/2026 • Modo menu: todas as telas do jogo lado a lado, sem espera (Claude + agentes)

- **Pedido do usuário:** "pode ser assim, todas as telas do jogo, mas não pode demorar tanto para abrir". O Resumo do build 46 levava cerca de 3 s por causa dos toques escondidos.
- **Nova arquitetura, sem sequência escondida:**
  - X no campo vai ao jogo, que abre o próprio menu do X, e o núcleo liga `menu_mode`: as duas telas reais lado a lado, a de cima à esquerda e a de baixo à direita.
  - A entrada vai direto ao jogo, sem `exclusive` e sem máscara. Equipe, Resumo, Bolsa, Pokédex, Opções e Salvar são o jogo de verdade, na velocidade dele.
  - O menu nativo de campo (menu GBA, Equipe e Resumo próprios, kinds 10 a 13) saiu da rota. A batalha nativa continua igual.
- **Saída do modo:**
  - B ou X com o DllField carregado e sem Salvar aberto (os submenus descarregam o campo; o Salvar, DllReport, abre por cima dele);
  - soltar um toque que começou no X de fechar do jogo (x 284..314, y ≥ 212), pelo hook `OnTouch` em hid.cpp;
  - "✕ Mapa" (kind 20), que só aparece com o menu do X na frente (`state[2]` bit 16) e manda um B curto ao jogo;
  - batalha ou Reset.
- **Controles da tela:** somem só os que caem sobre a tela de baixo do jogo; os outros funcionam.
- **Agentes:**
  - Juninho fez o núcleo: `menu_mode`, hook de toque, kind 20 e bits 8/16.
  - Rogério fez o Kotlin: rotas antigas removidas, overlay passivo, "✕ Mapa" e controles parciais.
  - O android-auditor deu **FAIL** primeiro, com um BLOCKER real: todo módulo fora de uma lista base contava como "tela por cima", e o DllUSMirror, que fica carregado com o campo, travava todas as saídas.
  - Corrigido com uma lista fechada (só DllReport) e saída garantida, mais o ponto de início do toque e o retrato. Na reauditoria: **PASS**.
  - A trava de entrada por DllFieldEventPlayer não foi posta: não se sabe quando ele carrega, e se ficasse carregado o X nunca funcionaria.
- **Verificado:**
  - teste da máquina de estados com ASan/UBSan (`scratchpad/livetest/t.cpp`): entrada, layout, entrada livre, B em submenu, B no menu do X, X alterna, toque no X de fechar, arrasto, Salvar, DllUSMirror, kind 20, batalha e Reset;
  - o repro do auditor (`scratchpad/audit_usm/u.cpp`) agora sai;
  - `xy_test` passou;
  - `assembleVanillaRelWithDebInfo` terminou com BUILD SUCCESSFUL.
  - **Não testado no aparelho.**
- **Pendente no aparelho:**
  - X em diálogo ou evento;
  - o jogo fechar o menu sozinho depois de Salvar (nesse caso, use o "✕ Mapa");
  - Pokédex, Opções, PSS e Holo Caster;
  - a área do X de fechar.
- **Publicação:** o [build 47](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-47/Cashew3DS.apk), do commit `7e40676`, foi aprovado no Build APK. Para voltar, use o build 46.

### 31/12/2026 • Resumo = a tela do próprio jogo, remontada lado a lado (Claude + agentes)

- **Decisão do usuário:** o recorte ao vivo dentro de uma caixa (build 45) foi reprovado por parecer colado. O usuário escolheu o caminho 2: o Resumo passa a ser a tela do próprio jogo, remontada.
- **Como funciona:**
  - Na Equipe nativa, abrir um integrante dispara o kind 13. O núcleo toca em (79,60), no cartão e em SUMMARY (275,103), numa sequência quieta que mantém a cena 5.
  - Quando o DllStatus carrega, liga `game_summary`. O `MakeLayout` então mostra as duas telas reais do jogo lado a lado: a de cima à esquerda e a de baixo à direita, juntas 720x240, na largura toda (em 2400x1080: 0..1333 e 1333..2400, com y de 140 a 940).
  - Botões físicos e toque vão direto ao jogo, sem entrada exclusiva e sem máscara. O XYOverlay fica totalmente passivo (`state[2]` bit 8). O InputOverlay esconde os controles da tela e manda todo toque para a tela de toque do jogo.
  - **Saída:** o `OnModule` rastreia o DllStatus e o DllPokeList.
    - B ou voltar do jogo: o DllStatus descarrega. Espera 1 s, toca em (295,222) e repete uma vez 3 s depois se a Equipe do jogo continuar carregada. A Equipe nativa volta com o foco no integrante.
    - X vermelho: o DllPokeList descarrega ou o DllField carrega antes do toque. Cancela a sequência e vai para o campo.
    - Se o SUMMARY não pegar (DllStatus não carregou), não liga o modo e volta da Equipe do jogo, se ela abriu.
  - O vivo (kinds 10 a 12) não é mais chamado pelo Kotlin. O código fica como reserva.
- **Agentes:**
  - Juninho fez o núcleo: kind 13, layout, rastreio de módulos e correções W1 a W3.
  - Rogério fez o Kotlin: rota do Resumo, overlay passivo, controles escondidos, toque direto ao jogo e foco.
  - O android-auditor revisou duas vezes: PASS e PASS, com os WARNs aplicados (repetição do toque de voltar, X vermelho decidido por evento, checagem do DllStatus, controles por cima da tela de baixo, dedo antigo no próximo Resumo e foco).
  - Fica um risco aceito: se a Equipe do jogo demorar mais de 3 s para fechar depois de um toque que funcionou, o segundo toque fecharia o menu do X. No log real esse tempo é de cerca de 1,7 s.
- **Verificado:**
  - o teste da máquina de estados com ASan/UBSan (`scratchpad/livetest/t.cpp`, fora do repo) passou nos casos de B, repetição, Equipe lenta, SUMMARY sem Resumo, X vermelho, campo no meio da volta, layout, vivo e batalha;
  - `xy_test` passou;
  - `assembleVanillaRelWithDebInfo` terminou com BUILD SUCCESSFUL.
  - **Não testado no aparelho.**
- **Pendente:**
  - no aparelho: abrir o Resumo pela Equipe, trocar de integrante pela cruz e pelas Poké Bolas da tela do jogo, abas do Resumo, sair pelo voltar, pelo B e pelo X vermelho;
  - medir o tempo real dos módulos;
  - levar o teste para o Catch2.
- **Publicação:** o [build 46](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-46/Cashew3DS.apk), do commit `d6cf83c`, foi aprovado no Build APK. Para voltar, use o build 45 (recorte ao vivo) ou o 43 (Resumo do Codex).

### 31/12/2026 • Correção: Resumo ao vivo travava no Resumo do jogo (Claude)

- **Falha no aparelho (build 44):** ao abrir o Resumo, a tela ficou no Resumo original do jogo e os botões pararam de responder.
  - O log mostra "Unloading CRO DllField" e depois DllPokeList e DllStatus: abrir a Equipe do jogo descarrega o campo, e `field` virava false.
  - No fim da abertura, `RefreshScene` passava a cena para Hidden. O Kotlin então escondia o nosso Resumo e não chamava o kind 12, porque só trata as cenas 2..5 como suas.
  - O vivo continuava com a entrada exclusiva: o jogo ficava preso com tudo bloqueado.
- **Correção em `cashew_one_screen.cpp`:**
  - A cena da Equipe e do Resumo próprios continua na frente durante a abertura, o vivo, o fechamento e até o DllField voltar (`live_restore`).
  - Proteção: se a interface parar de pedir quadros por 5 s, o núcleo fecha sozinho o Resumo do jogo, mantendo a entrada exclusiva.
- **Auditoria:** passou. WARNs aplicados: sem `return {}` no fechamento pela proteção, e `live_restore` até o DllField voltar.
- **Verificado:** o teste da máquina de estados, com ASan/UBSan, agora simula o DllField descarregando na abertura e voltando no fechamento. Ele confere a cena 5 durante o vivo e a proteção fechando com 2 toques. Também passaram `xy_test` e `assembleVanillaRelWithDebInfo`. Não testado no aparelho.
- **Publicação:** o [build 45](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-45/Cashew3DS.apk), do commit `8bc4655`, foi aprovado no Build APK.

### 31/12/2026 • Pokémon animado ao vivo no Resumo, com o modelo do próprio jogo (Claude + agentes)

- **Objetivo:** o usuário quer o Pokémon se mexendo no Resumo, como no jogo. O retrato BCH do Codex (build 43) é estático: interpretar as animações esqueléticas sem os arquivos para testar seria um tiro no escuro.
- **Solução:** o Resumo original do X/Y desenha o modelo 3D animado na tela de baixo, que fica escondida. O núcleo abre esse Resumo por trás com toques invisíveis e transmite ao vivo só o recorte do modelo. O retrato BCH continua como reserva enquanto o vivo não chega.
- **Agentes:** Mauro (reverse-engineering), Rogério (ui-engineer) e Juninho (programmer-android) trabalharam em paralelo. O android-auditor revisou.
  - **Mauro mediu nas gravações do usuário (`rec/s003..s016`):**
    - recorte do modelo: x 42..138, y 44..176, na tela de baixo 320x240 (o recorte antigo pegava as Poké Bolas e as marcas);
    - SUMMARY em (275,103), cartões e voltar em (295,222): confirmados;
    - o Resumo do jogo dá a volta do último para o primeiro;
    - o modelo leva cerca de 1 s para aparecer depois da troca.
  - **Juninho, no núcleo:**
    - `cashew_one_screen`:
      - kind 10 abre o Resumo do jogo e liga o vivo depois de 2,5 s;
      - kind 11 faz a cruz cima/baixo, enfileirada, a cada 1 s, com volta;
      - kind 12 fecha com dois toques de voltar;
      - descarte de cerca de 1 s de quadros depois de cada troca;
      - entrada física exclusiva enquanto o vivo estiver ligado;
      - o vivo desliga sozinho em batalha, Reset, cena trocada ou DllField.
    - `vk_rasterizer`: captura contínua só do sub-retângulo, em até 2x (192x264).
    - JNI `cashewXYLive(out: IntArray): Boolean` com buffer reaproveitado.
  - **Rogério, em `XYOverlay.kt`:**
    - `syncLive` abre, troca de integrante e fecha por qualquer saída, inclusive com o overlay destruído;
    - `readLive` e `drawLive` desenham com filtro, com Bitmap reaproveitado e retrato estático de reserva;
    - corrigiu quatro bugs do Resumo/Equipe do Codex: ↩ inalcançável pela cruz, Resumo sumindo durante sequência, Paint por quadro e medida de texto.
  - **Auditoria:** passou, sem BLOCKER. Os 5 WARNs foram corrigidos:
    - espera antes de fechar logo depois de uma troca;
    - intervalo de 1 s entre toques;
    - DllField fecha o Resumo;
    - JNI sem alocação;
    - reabertura fantasma da Equipe removida.
- **Verificado:**
  - `xy_test` passou;
  - o teste da máquina de estados com ASan/UBSan passou (`scratchpad/livetest/t.cpp`, fora do repo; cobre abrir, trocar com volta, fechar durante a abertura, "baixo e logo B", DllField e batalha);
  - `assembleVanillaRelWithDebInfo` terminou com BUILD SUCCESSFUL.
  - **Não testado no aparelho.**
- **Pendente:**
  - testar no aparelho: 2,5 s até o modelo animado, troca de integrante com a cruz, setas e Poké Bolas, volta do último para o primeiro, e fechar pelo X, ↩ e B, inclusive durante a abertura;
  - levar o teste do vivo para o Catch2 do repo;
  - confirmar o Resumo de ovo.
- **Publicação:** o [build 44](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-44/Cashew3DS.apk), do commit `b8b9661`, foi aprovado no Build APK. Para voltar atrás, use o build 43.

### 31/12/2026 • Publicação do resumo widescreen

- [APK 43](https://github.com/Alanroschel13/azahar-x6-native/releases/download/build-43/Cashew3DS.apk) publicado a partir de [4c089f0](https://github.com/Alanroschel13/azahar-x6-native/commit/4c089f0869a015c863510250db2a783a79f4aace). [Build, verificação da assinatura e release](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52903204135) e [componentes ARM64 9](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52903204206) passaram. O build 42 foi substituído e cancelado automaticamente. O link do APK 43 respondeu com o cabeçalho ZIP esperado. A árvore da main confere com a versão testada.
- Teste adicional em JVM simulada com seis integrantes, nomes de 12 caracteres e PP Ups. Conferidos encaixe, troca de foco, retorno e PP máximo. A auditoria motivou a correção do foco e a ampliação dos alvos quando há poucos integrantes. A prévia usa dados de exemplo. Continuam pendentes partida, legibilidade e precisão de toque no celular, outras formas, Pokémon X e pose de repouso animada.

### 31/12/2026 • Resumo widescreen de X/Y

- **Base publicada na main**. [4e5436b](https://github.com/Alanroschel13/azahar-x6-native/commit/4e5436b475a9d91516a6fdad2a4935437e7a7b46) introduziu os modelos e a fonte. [Componentes ARM64 8](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52902361819) passou. [APK 42](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52902361757) ainda compilava durante a revisão de layout. A esteira cancela builds anteriores quando chega código novo.
- **Interface**. `XYOverlay.kt` usa 16:9 no resumo, preservando os controles nas margens de celulares mais largos. Faixas de identificação e atributos na parte superior, painel de encontro à direita. Embaixo ficam o modelo menor, seletores de equipe, golpes e o painel que começa vazio. O código desenha as setas e o X sem depender de glifos. `kalos.txt` traz a numeração das três regiões de Kalos, com fonte indicada no arquivo. Fora dessas listas o rótulo indica o número nacional.
- **Interação**. Toque na Poké Bola, setas do rodapé ou cima/baixo para mudar de integrante. Toque no golpe ou use esquerda/direita para consultar dados sem executar um ataque. A abre ou recolhe detalhes. B e o retorno fecham o detalhe antes do resumo. X vermelho volta para a equipe. O foco retorna ao integrante escolhido. Em equipe cheia as Bolas ainda são pequenas, testar no aparelho.
- **Dados**. `pk6.cpp` lê marcações, característica e PP Ups. `cashew_one_screen.cpp` inclui esses campos no registro. `xy_icons.cpp` lê categoria, potência, precisão e PP no GARC a/2/1/2, via JNI. Os nomes e descrições existentes podem continuar em inglês. O texto das características é uma tradução livre. Não foi implementada a animação esquelética.
- **Verificação**. Testes de src/xy com UBSan passaram, inclusive PP Ups e desempate por EC. Leitor isolado com ASan e UBSan passou com a tabela real de Y, incluindo potência 50 para Tackle. Compilação Kotlin isolada passou. Prévia local do Kotlin compilado em JVM com Canvas simulado e dados de equipe de exemplo, usando modelo e fonte de Y. Verificados painel inicial, golpe selecionado, retorno, troca de integrante e foco. Sem teste de partida no telefone. O port independente permanece separado.
- **Próxima ação**. Confirmar a esteira e testar em Android com um e seis integrantes, nomes longos, dois tipos, PP Ups, X e Y. Testar controles físicos, toques e retornos rápidos. Nenhum recurso da ROM enviado ao GitHub.


### 31/12/2026 • Modelos e letras de Pokémon Y no resumo de X/Y

- **Mudança sobre 49ae585**. A equipe continua com os ícones pequenos. O resumo usa um retrato estático de 384 × 384 gerado em memória a partir da malha e da textura da ROM. O aplicativo funciona sem Drive ou PC. Não há imagem do jogador, fonte ou ROM neste commit.
- **Leitura**. Em `src/core/xy_icons.cpp`, o GARC a/0/0/7 fornece no arquivo 0 uma tabela de 4 bytes por espécie, a partir da espécie 1. Após escolher a variante, o índice de malha é 8 × variante absoluta + 4. Somar 2 para textura normal ou 3 para shiny. O primeiro teste usou uma posição a mais e mostrou a evolução. O teste final em Y distingue 650 e 651. O leitor mantém o índice e lê só as partes necessárias. `pk6.cpp` fornece o indicador shiny, com teste de fronteira em `src/xy/test.cpp`.
- **Desenho**. `xy_portrait.cpp` interpreta os pacotes PC/PT, BCH 7, vértices, índices PICA de 8/16 bits e texturas RGB8/RGBA8. Aplicar a escala UV do material e espelhar U corrigiu a face. O rasterizador usa pose base e luz aproximada. Não executa animações nem efeitos de batalha. Algumas poses deixam braços ou apêndices estendidos. Modelos incompatíveis usam ícone pequeno e nome. `NativeLibrary.kt`, `native.cpp` e `XYOverlay.kt` fazem a ponte, com trabalho fora da interface e cache de seis retratos. Removido o caminho Kotlin inativo de captura da tela inferior.
- **Tipografia**. Os layouts de Y referenciam cbf_std_kujira.bcfnt. `XYFont.kt` usa a primeira CFNT do GARC a/1/8/5, lê CMAP, CWDH e folhas A4, aplica avanço na quebra de linha e no alinhamento. Não foi demonstrada a correspondência de todas as variantes por idioma ou da fonte numérica. Rótulos com glifos ausentes, como ↩, usam Android.
- **Verificação local**. Em Linux, testes de src/xy com UBSan passaram. Um leitor de teste com intervalos reais de Y e partes do código de xy_icons, garc e xy_portrait passou com ASan e UBSan para 650 → 651 → 651 shiny → 650. LeakSanitizer indisponível sob ptrace. Conferência visual dos retratos em separado. Compilação Kotlin isolada sem NDK passou após limpar duplicata antiga de Manrope na cópia temporária. JVM com classes gráficas simuladas validou a leitura da fonte, acentos, símbolos de gênero e rejeição de arquivo truncado. Revisão independente apontou imagem vazia e consultas repetidas sem fonte, ambas tratadas.
- **Próximo teste no aparelho**. Abrir X → Equipe → Resumo, alternar rapidamente com as setas, conferir nome, retrato, acentos, habilidades e toques, voltar ao campo e abrir batalha. Repetir em X. Validar formas e gênero por espécie. Para pose natural, investigar animação de repouso e pesos do esqueleto. Nenhuma partida foi executada aqui. O APK ainda emula o jogo.
- **Publicação**. Envio à main para execução de Build APK e componentes ARM64. Registrar resultado abaixo. Base de comparação 49ae585.


### 31/12/2026 • Ícones certos confirmados; proporção do cartão da Equipe (Claude)

- **Confirmado pelo usuário (build 40):** os ícones batem com a equipe. O log do aparelho mostra:
  - "944 ícones lidos do jogo (a/0/9/3)";
  - "tabela de ícones na memória em 0x0053ea98: 1->1, 25->29, 650->881";
  - "formas de 61 espécies lidas".
- **Feito:** o cartão da Equipe estava desproporcional. O ícone era ampliado até ocupar 38 pontos e cobria a etiqueta HP.
  - Agora o ícone tem no máximo 0,75 ponto por pixel, no canto de cima à esquerda, como na referência.
  - O nome fica ao lado do ícone; a etiqueta HP, a barra e os números ficam embaixo, sem sobreposição.
  - No Resumo, o ícone tem no máximo 2,5 pontos por pixel.
  - `drawFit` ganhou o limite `maxUnits`.
- **Verificado:** `assembleVanillaRelWithDebInfo` terminou com BUILD SUCCESSFUL. Não houve teste no aparelho.
- **Pendente:** o usuário quer o Pokémon animado em 3D no Resumo, como no jogo.
  - Caminho proposto: abrir o Resumo real do jogo por trás e mostrar o modelo 3D que o próprio jogo desenha na tela de cima, numa janela do nosso painel.
  - A alternativa seria desenhar os modelos BCH no app, o que é muito maior.
  - Falta medir o toque do botão Resumo do jogo.

### 31/12/2026 • Ícone certo de cada Pokémon pela tabela do próprio jogo (Claude)

- **Objetivo:** o usuário viu ícones que não batiam com a equipe. A causa era o número do ícone no GARC, que não é o número da Pokédex: formas, megas e fêmeas ficam intercaladas.
- **Feito:** a tabela que liga a espécie aos ícones fica no código do jogo (`exefs/code.bin`; no X em `0x0053EA98` na memória). Isso segue o extrator público CatTrinket/pokemon-x-y-icons (`icons.py`). Cada espécie ocupa 16 bytes: ícone, ícone de fêmea, endereço da lista de formas, endereço da lista virada à direita, nº de formas e nº de virados.
  - `src/core/xy_icons.cpp` procura essa estrutura na memória a partir de `0x00100000`. A assinatura exige: Bulbasaur entre os primeiros ícones; pelo menos dois acertos entre Unown 28 formas, Arceus 17/18 e Vivillon 20; índices válidos; espécies vizinhas com ícones diferentes; endereços dentro do código.
  - `ReadForms` lê as listas de formas. A busca antiga por arquivos pequenos do RomFS foi removida.
  - `Icon()` agora recebe `espécie | fêmea<<12 | forma<<16`.
  - O PK6 passou a ler a forma (`0x1D >> 3`), que vai no fim da linha da equipe. `XYOverlay.kt` monta a chave e guarda os ícones em cache por ela.
- **Auditoria (android-auditor):** reprovou por 1 BLOCKER. O cursor da busca não voltava ao início ao trocar de jogo, porque `title` nunca volta a 0, e o Y ficaria sem ícones. Corrigido: o cursor fica no escopo do arquivo e volta a `0x00100000` na troca de título. Os WARNs foram aplicados:
  - a leitura pega só a parte válida do pedaço, página a página;
  - fêmea sem ícone próprio usa o ícone normal;
  - `icon_count` só é gravado pela geração atual;
  - as formas que falham são lidas de novo;
  - ícone com mais de 16 cores usa 8 bits por pixel, como no `icons.py`.
- **Verificado:**
  - o detector foi testado isolado sobre 2 MB aleatórios com a tabela plantada (ASan/UBSan) e achou só a posição certa;
  - `xy_test` passou;
  - `./gradlew assembleVanillaRelWithDebInfo` terminou com BUILD SUCCESSFUL depois das correções.
  - Não houve teste com a ROM nem no aparelho.
- **Pendente:** só enviar APK ao usuário depois do build passar. Confirmar no log a linha `tabela de ícones na memória em 0x...` e o número de formas lidas. O save na RAM continua não achado.

### 31/12/2026 • Formato real dos ícones descoberto; save procurado pelo cabeçalho do Pokémon (Claude)

- **Bytes dos ícones 1 e 650 tirados do log (build 38):** apesar do rodapé CLIM dizer RGBA5551 64x32, os dados são:
  - uma paleta de 16 cores RGB5551 (a cor 0 é o fundo);
  - índices de 4 bits em blocos 8x8 na ordem Z, nibble alto primeiro.
  - O ícone 650 decodifica limpo assim. O ícone 1 (LZ11) sai com blocos 4x2 deslocados; a suspeita é um defeito na descompressão. O build 39 loga o arquivo bruto do ícone 1.
  - O ícone 650 não parece o Chespin: o índice do GARC pode não ser o número da espécie.
- **Save:** a varredura inteira não achou. O build 39 compara só os 8 primeiros bytes do Pokémon (não cifrados) e confirma pela Bolsa. O time em RAM usa espaçamento 484.
- **Publicação:** build 39, commit `ceecf43`.

### 31/12/2026 • Diagnóstico dos ícones e busca do save na memória inteira (Claude)

- **Log do build 37:**
  - ícone 1 em LZ11, 263 bytes comprimidos;
  - os primeiros bytes já descomprimidos não são transparentes;
  - modo escolhido: 1 (RGBA4 em ordem Z), errado. Os sprites continuam sem aparecer.
  - Save não achado, então Bolsa, Pokédex e Opções caem na tela do jogo.
- **Feito:**
  - `xy_icons`: a organização é escolhida pela soma da coerência dos ícones 1 a 60, não só do primeiro.
  - O log traz os bytes descomprimidos dos ícones 1 e 650, em linhas de 128 bytes, para conferir o formato fora do aparelho. O usuário pediu que a ROM fosse lida.
  - `xy_bridge`: a busca do save varre a heap (0x08000000–0x10000000) e a FCRAM linear (0x14000000–0x1C000000), 1 MB a cada 4 quadros, e não depende mais do menu aberto.
  - A Bolsa aceita quantidade 0 nos itens-chave e TMs.
  - O log mostra o espaçamento da equipe que deu certo.
- **Verificado:** testes de `src/xy` e Gradle completo passaram.

### 31/12/2026 • Ícones por coerência, toques no controle e seta do menu (Claude)

- **Log do build 36:**
  - ícone 1 = 40x30, formato 7, 4096 bytes;
  - 721 ícones vindos de a/0/9/3;
  - mesmo assim, a imagem saiu como ruído em blocos 2x2.
  - "Save do jogo não achado na memória": a Bolsa e a Pokédex nativas ficam indisponíveis.
- **Feito:**
  - `xy_icons`: para 16 bits, testa 8 organizações e fica com a de figura mais coerente. As organizações combinam ordem 8x8 em Z ou linear, de cima ou de baixo, e RGBA5551 ou RGBA4. A pontuação favorece vizinhos opacos, borda transparente e alfa limpo. O primeiro ícone decide para todos. O teste sintético acerta as 8, salvo a inversão vertical, que é indistinguível; nesse caso fica de cima para baixo. O log mostra os primeiros 32 bytes do ícone 1, se veio comprimido e o modo escolhido.
  - A tela própria que cobre a tela inteira deixava os botões do controle sem toque. Agora um toque num botão do controle só fica com a tela própria se cair num botão dela.
  - A seta do menu acompanha a cruz e começa no último item usado.
  - O usuário mandou a ROM pelo Drive (2 GB): o conector não baixa arquivos desse tamanho. A leitura continua no aparelho.
- **Pendente:** achar o save na memória quando o time em RAM não está no formato do save. O log diz "não achado".

### 31/12/2026 • Botões do controle nas telas próprias e correção dos ícones (Claude)

- **Relato (build 35):** os ícones vieram embaralhados, e a cruz e o A/B não funcionam nas telas próprias nem na batalha.
- **Feito:**
  - `NativeLibrary.onGamePadEvent` virou um intermediário: pergunta antes ao `XYOverlay.onButton`, e o nativo passou a se chamar `onGamePadEventNative`.
  - Nas telas próprias (menu, páginas, Equipe, resumo, batalha e golpes):
    - a cruz anda até o botão mais próximo na direção, com cantos vermelhos;
    - o A faz o mesmo que o toque;
    - o B volta. No menu do X sem página aberta, o B segue para o jogo, que fecha o menu.
    - No resumo, cima e baixo trocam de Pokémon.
    - A soltura de um botão usado também não vai para o jogo.
  - `xy_icons`: o formato e o tamanho da textura são escolhidos pelo que bate com os bytes da imagem (numeração CLIM ou da GPU; potência de 2 ou múltiplo de 8). O log mostra o tamanho e o formato do ícone 1.
  - O usuário ofereceu subir a ROM; recusado. A leitura já é feita da ROM no aparelho, e a regra é não enviar arquivos do jogo.
- **Verificado:** Gradle completo passou. Sem teste no aparelho.

### 31/12/2026 • Ícones lidos dos arquivos do jogo; captura abandonada na Equipe (Claude)

- **Relato (vídeo do build 34):**
  - lento;
  - a primeira tentativa ficou no verde;
  - as imagens copiadas vieram da tela do PSS ("Acquaintances"), não da Equipe.
- **Causas:**
  1. Abrir a Equipe do jogo descarrega o DllField, e o `OnModule` cancelava a sequência no meio. Isso também afetava itens no mapa e MOVER/ITENS.
  2. A sequência partia do pressuposto de que o jogo estava no menu do X, e não estava.
- **Feito:**
  - `src/core/xy_icons.{h,cpp}`: lê o RomFS do cartucho, acha o GARC de ícones pelo formato (CLIM 40x30, com LZ11 se precisar) e decodifica com `Pica::Texture::LookupTexture`. Tudo numa thread própria, uma vez por jogo; nada é gravado. JNI `cashewXYIcon(espécie)`.
  - A Equipe abre na hora, sem sequência. O resumo usa o ícone ampliado em escala inteira.
  - A troca de DllField durante uma sequência não a cancela mais.
  - As sequências 6 e 7 (captura) ficaram sem uso. A captura do Vulkan continua no código.
- **Verificado:** Gradle completo passou; teste rápido do LZ11 com ASan/UBSan. O log deve mostrar "N ícones lidos do jogo (a/…)" ou "arquivo de ícones não encontrado".

### 30/12/2026 • Equipe e resumo no desenho do usuário, com sprites do próprio jogo (Claude)

- **Pedido:** o usuário mandou dois desenhos, um da Equipe (cartões verdes do jogo) e outro do resumo (identificação com sprite, dados e atributos, natureza/encontro e golpes). Os sprites devem vir do próprio jogo.
- **Feito:**
  - `vk_rasterizer.cpp`: captura inteira da tela de baixo (escondida) para um buffer de download, lida só quando o envio terminou e convertida para 320x240 ARGB (`CashewOneScreen::OnCapture`). Nada é guardado em disco nem no APK.
  - Sequências novas:
    - 6: abre a Equipe do jogo, captura e volta (ícones dos cartões).
    - 7: Equipe, Pokémon, SUMMARY (275,103), captura após 2,5 s e volta duas vezes (sprite do resumo).
    - 8/9: MOVE (40,222) e ITEMS (110,222) com dois Pokémon. Essas duas ainda não foram vistas numa gravação.
  - O fundo claro dos recortes é apagado por preenchimento a partir das bordas.
  - PK6: ID, gênero, data, local e nível de encontro, Poké Bola.
  - Tabelas públicas: tipos e crescimento por espécie, experiência por nível, descrição das habilidades, nomes de locais da geração 6.
  - `XYOverlay.kt`: Equipe e resumo no layout dos desenhos.
- **Verificado:** testes de `src/xy`, compilação Kotlin e Gradle completo passaram localmente. Sem teste no aparelho. Os recortes de ícone e sprite dependem das posições medidas e da escala da resolução interna.

### 30/12/2026 • Correções do teste do build 32 (Claude)

- **Relato do usuário:**
  - botões da batalha muito no centro;
  - golpe exige 2 ou 3 toques;
  - "Pokémon" levou à tela de baixo. O print mostra só o fundo verde do topo, ou seja, a Equipe do jogo aberta por trás.
- **Causa provável do verde:** com o menu próprio aberto, o menu do X do jogo continua aberto atrás, com o cursor em POKÉMON. O botão A físico ou o analógico confirmavam esse menu escondido.
- **Feito:**
  - Com o menu próprio aberto no campo, A, cruz, Y e analógico não chegam ao jogo (`XYInput::mask`, aplicado em hid.cpp também às direções do analógico).
  - Todos os toques e botões injetados ficam apertados 14 leituras do HID (~60 ms) em vez de 4 (~17 ms). Com o jogo a 30 quadros, um toque de 17 ms às vezes caía entre dois quadros.
  - Botões da batalha rentes à borda direita da imagem do jogo; o limite de 81% da largura saiu.
- **Verificado:** Gradle completo passou localmente. Sem teste no aparelho.

### 30/12/2026 • Salvar, Opções, troca e itens pela tela escondida (Claude)

- **Base:** três gravações do usuário com Tela única desligada: menu do X e telas do campo; batalha contra treinador; uso de Potion no campo, Poké Ball e Potion na batalha. As coordenadas (tela de baixo, 320x240) foram medidas nelas.
- **Feito:**
  - `cashew_one_screen.cpp`: sequência automática de toques (`RunScript` e `PollXY`), com esperas em leituras do HID (234 por segundo):
    - 1 Salvar: SAVE (79,180), YES (275,80), espera de 6 s. O jogo fecha o menu.
    - 2 Opções: OPTIONS (235,180), setas nas linhas y 60/90/120 (x 152 e 306), CONFIRM (137,226), Yes (285,76). Os valores atuais vêm do ConfigSave6 (0x16200).
    - 3 Troca na batalha: POKÉMON (276,213), grade 2x3 (x 80/240, y 25+60·linha), SWITCH (160,110).
    - 4 Item no mapa: BAG (79,120), aba (16+32·aba, 18), item (235, 28+30·linha), USE (275,133), Pokémon (60, 52+33·espaço), voltar (305,222). Só remédios, nos 6 primeiros itens do bolso.
    - 5 Item na batalha: BAG (44,213), categoria (80/240, 50/135), página (95,210), item (x 80/240, y 15+60·linha), USE (130,212) e Pokémon na grade.
  - Durante a sequência, os botões físicos não chegam ao jogo (`XYInput::exclusive` em hid.cpp). Ela é zerada no Reset e quando DllField ou DllBattle carregam ou descarregam.
  - O BAG do menu do X passou a ser (79,120); antes estava em (267,70), uma posição suposta.
  - `xy_bridge` saiu de dentro do lock do PerfStats.
  - `XYOverlay.kt`: pergunta de salvar, tela de Opções, escolha de Pokémon para troca e alvo do item, Bolsa da batalha com 4 categorias, e aviso de "aguarde" enquanto a sequência roda.
- **Auditoria independente:** PASS, sem bloqueios. Correções aplicadas:
  - script zerado no Reset e na troca de módulo;
  - Opções bloqueadas sem config;
  - Salvar e Opções exigem estar no campo;
  - B físico ignorado durante a sequência;
  - leitura fora do lock.
  Pendente da auditoria: teste unitário da sequência.
- **Riscos conhecidos:**
  - Coordenadas e esperas medidas em vídeo, sem teste no aparelho.
  - Se o usuário reorganizar os ícones do menu do X, os toques acertam outro botão.
  - A pergunta de apelido depois de capturar aparece na tela de baixo; por enquanto, responder com B (não).
- **Verificado:** testes de `src/xy`, compilação Kotlin e Gradle completo `assembleVanillaRelWithDebInfo` passaram localmente.

### 30/12/2026 • Batalha menor e telas próprias de Bolsa, Pokédex, cartão e resumo (Claude)

- **Pedido:** o usuário testou o build 31. A equipe e os golpes vieram certos, mas os botões da batalha estavam grandes demais e deviam ficar menores e mais no canto, como no FullDex. Também pediu para fazer o restante e mandar o APK só quando estiver tudo pronto.
- **Feito:**
  - Batalha: FIGHT ocupa cerca de 28% da largura, com BAG, RUN e POKÉMON embaixo, rente ao canto. As medidas vêm das fotos do FullDex. Golpes em barras de 23 de altura, numa grade de 150 de largura.
  - `src/xy/save6.{h,cpp}`: leitura da Bolsa (5 bolsos do PlayerBag6XY), da Pokédex (bits de capturado e visto do Zukan6) e do nome do jogador (MyStatus 0x48). Os deslocamentos do save seguem o PKHeX (SaveBlockAccessor6XY).
  - `xy_bridge`: acha na memória a cópia do save pelo primeiro Pokémon do time, que aparece nela com os mesmos bytes cifrados, e confere pela Bolsa. Faz no máximo 3 varreduras de 6 MB por jogo. O log registra se achou ou não.
  - PK6 ganhou natureza, habilidade, EXP e os 5 atributos da parte de equipe.
  - `XYOverlay.kt`: telas próprias de Bolsa (bolsos, lista e descrição), Pokédex (vistos e capturados), cartão do treinador e resumo (INFO, STATUS com setas da natureza, GOLPES).
  - Tabelas públicas novas: `assets/xy/items.txt` (nomes e descrições da geração 6) e `abilities.txt`.
- **Ainda pelo jogo:** Salvar, Opções, usar item, e Bolsa e troca na batalha. Fazer essas ações sem a tela de baixo exige mapear os toques dessas telas.
- **Verificado:** testes de `src/xy` (PK6, Bolsa, Pokédex, nome), também com ASan/UBSan. Compilação Kotlin e Gradle completo `assembleVanillaRelWithDebInfo` passaram localmente. Ainda sem commit enviado: aguardando a gravação do usuário para mapear Salvar, Opções, usar item e Bolsa/troca na batalha.

### 30/12/2026 • Menu do X no estilo pedido e batalha em barras (Claude)

- **Objetivo:** o usuário mandou uma imagem de referência do menu: painel azul no canto direito, botões em pílula com ícone, seta e cantos vermelhos no item escolhido. Os botões redondos da batalha foram recusados; o pedido é o estilo das fotos de Omega Ruby e Sun & Moon (barras retangulares).
- **Feito:**
  - `XYOverlay.kt`: menu do X refeito na referência, com Pokédex, Pokémon, Bolsa, nome do treinador, Salvar, Opções e Sair.
  - O nome vem do campo OT do PK6 (0xB0); entrou no decodificador e no teste.
  - Comandos da batalha em barras (FIGHT, BAG, RUN, POKÉMON) e golpes em barras na cor do tipo.
  - Equipe numa janela verde-clara.
- **Ainda passam pelo jogo:** Pokédex, Bolsa, Salvar e Opções abrem a tela do jogo até ganharem versão nativa. Rascunhos dessas telas foram mostrados ao usuário, que ainda não os aprovou.
- **FullDex (mamesj/fulldex):** o repositório só tem o lançador. A parte de 3DS (câmera widescreen, uso da área da câmera, batalha) fica num pacote fechado (`libpocketnative.so`). Pedimos o APK ao usuário para estudar os ajustes de câmera.
- **Verificado:** testes de `src/xy` e compilação Kotlin passaram. Não houve teste no aparelho.
- **Publicação:** [build 31](https://github.com/Alanroschel13/azahar-x6-native/releases/tag/build-31), commit `188aa15`. Com o ccache valendo, a etapa de compilação caiu de 14m27s (build 28) para 4m21s, e o run inteiro levou cerca de 6 minutos.

### 30/12/2026 • Build 29 publicado e build mais rápido (Claude)

- **Publicação:** o [build 29](https://github.com/Alanroschel13/azahar-x6-native/releases/tag/build-29), do commit `c5e609a`, traz a Equipe e os golpes nativos no X/Y. O GitHub Actions concluiu com sucesso. Ainda não houve teste no aparelho.
- **Build lento:** o log do build 28 mostrou o ccache com 0,0 GB. O `CMakeLists.txt` conferia `$ENV{NDK_CCACHE}`, mas usava `${NDK_CCACHE}`, uma variável do CMake sempre vazia. Corrigido no commit `bd298f7`. Na esteira entraram BASEDIR, compressão e limite de 2 GB.
- **Expectativa:** o primeiro build depois da correção ainda compila tudo para encher o cache. Os seguintes devem reaproveitar a maior parte do C++. Conferir `ccache -s` no log.

### 30/12/2026 • Tela única nativa no X/Y (Claude)

- **Objetivo:** o usuário pediu para esquecer a segunda tela. Tudo dela deve ser refeito na tela de cima, como o menu do Pokémon Emerald. Os golpes não podem ser recortes. Tocar em Pokémon deixava a tela toda verde.
- **Causa do verde:** o toque abria a lista do jogo na tela de baixo, que fica escondida. Na de cima, o X/Y mostra só um fundo verde.
- **Feito (sem commit no momento desta nota):**
  - `src/xy/pk6.{h,cpp}`: decodificador PK6, com cifra e embaralhamento de blocos documentados pela comunidade. Só aceita o Pokémon se a soma de verificação e os valores forem válidos.
  - `src/core/xy_bridge.*` lê a equipe em `0x8CE1CE8` e tenta três formatos de espaçamento. Fica com o que tiver mais Pokémon válidos.
  - JNI `cashewXYParty`.
  - Em `cashew_one_screen.cpp`, "Pokémon" não envia mais nada ao jogo. A interface desenha a Equipe a partir da memória.
  - No X/Y, a tela de baixo e os recortes de batalha não aparecem mais. Exceção temporária: Bolsa e troca na batalha.
  - `XYOverlay.kt` refeito com Equipe nativa (nome, espécie, nível, barra de HP, status e golpes com cor do tipo e PP). Os golpes da batalha também são desenhados, com o PP lido da batalha.
  - Tabelas públicas (veekun/pokedex) em `assets/xy/moves.txt` e `species.txt`, com nomes em inglês.
  - Marco GARC: `Inspect`, a biblioteca `cashew_xy_port` (JNI própria, sem o emulador) e a tela `XYPortActivity` na Central.
- **Verificado:**
  - Testes locais de `src/xy` (cenas, entrada, GARC e PK6 ida e volta nas 24 ordens, com recusa de dado alterado) passaram, também com ASan/UBSan.
  - Fuzz de 200 mil mutações no leitor GARC sem erro.
  - Gradle completo `assembleVanillaRelWithDebInfo` passou duas vezes, antes e depois das correções da auditoria. O APK contém `libcashew_xy_port.so` e `assets/xy`.
  - Auditoria independente: um bloqueio corrigido. "Menu do jogo" deixava o menu invisível, e agora mostra a tela do jogo até o B. `TogglePanel` ficou sem efeito no X/Y.
  - Também corrigidos: a equipe é zerada no Reset, e a leitura de arquivo recusa tamanho desconhecido e fica limitada pela memória.
  - Pendentes da auditoria: um vetor real de PK6 nos testes e testes das transições.
- **Pendente:**
  - O endereço e o espaçamento da equipe vêm de terceiros e ainda não foram testados no aparelho. Se a Equipe ficar em "Lendo a equipe…", registrar o log e conferir o formato.
  - Bolsa, troca na batalha e menu do jogo (Pokédex, Salvar) nativos. Hoje esses três ainda mostram a tela do jogo.
  - Nomes em português.

### 30/12/2026 • Publicação confirmada

- O [build 27](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52821215113) foi cancelado ao entrar a correção seguinte. Use o [build 28](https://github.com/Alanroschel13/azahar-x6-native/releases/tag/build-28), do commit `bbc09c1`.
- Resultado do GitHub Actions às 19h36 UTC — compilação Android concluída, verificação de assinatura com apksigner aprovada, artefato enviado e release publicada. SHA-256 do arquivo Cashew3DS.apk no log da compilação: `141cc9c065e0c682e1b84b5fd3d313495620146481abce66c362e695b7f28ff3`.
- A revisão das correções de X/B, Artic e toque desativado passou. A segunda compilação Kotlin isolada passou. O APK completo não foi executado no aparelho nesta sessão. Testar o menu do build 28 e registrar a primeira divergência por edição. A biblioteca nativa separada continua sendo apenas um conjunto de componentes.

### 30/12/2026 • Revisão da entrada e registro de continuidade

- A revisão independente detectou que X e B virtuais podiam ficar pressionados após quatro leituras. Corrigimos a limpeza do comando em `PollXY`. Testamos que a quinta leitura zera os botões para os dois títulos e que B sai do menu original.
- O caminho de entrada Artic agora consome os comandos pendentes, e a camada Android respeita o ajuste de toque desativado. Os testes locais de C++ com UBSan passaram. Ainda falta validar com controle Artic e com toques simultâneos no aparelho.
- O registro passou a ser compartilhado por Codex e Claude, com instruções em AGENTS.md e CLAUDE.md.
- Em caso de regressão, desligar Tela única. Para comparar o comportamento anterior aos cartões, usar o build 26, preservando uma cópia dos saves. Não desinstalar o aplicativo sem backup.

### 30/12/2026 • X/Y

- Comparamos o vídeo com a implementação anterior e o projeto de DS. [Build 26](https://github.com/Alanroschel13/azahar-x6-native/releases/tag/build-26), commit `4b3f739`, removeu o retorno de quatro segundos e separou os toques de golpes e comandos. A compilação e publicação passaram.
- Em `4870cfb`, adicionamos a camada Android de X/Y, envio de ações pelo HID e amostras de combate. A compilação Kotlin isolada passou. Os testes locais de cenas, toques e descarte de dados inválidos passaram com suporte de teste simplificado e dados simulados. Não houve teste com ROM ou console nesta sessão.
- Separamos os componentes em `src/xy`. O teste independente passou localmente em Linux x86-64 e no GitHub em ARM64. A [esteira nativa](.github/workflows/xy-native.yml) gerou o [artefato Android](https://github.com/Alanroschel13/azahar-x6-native/actions/runs/52821215118/artifacts/18269804173). O executável de teste Android declara apenas `libm.so`, `libdl.so` e `libc.so`. O artefato pode expirar. As instruções de reprodução estão em [XY.md](docs/XY.md).
- Consulte [ESTADO_ATUAL.md](docs/ESTADO_ATUAL.md) para o histórico de desempenho, interface e builds anteriores e [RECOMPILADOR.md](docs/RECOMPILADOR.md) para a evolução da CPU.

## Como manter este registro

Atualize o resumo e acrescente uma entrada datada para cada etapa relevante. Preserve o histórico. Pode usar o modelo abaixo.

> **Data e objetivo** — mudança solicitada e motivo.
> **Feito** — arquivos, decisões e commit ou link da execução.
> **Verificado** — comando, ambiente e resultado. Distinguir simulação, compilação, publicação e teste no aparelho.
> **Pendente** — falha observada, hipótese ainda sem teste e próxima ação.
> **Publicação** — branch, build, release e como voltar à versão anterior quando aplicável.

O usuário autorizou publicar este trabalho na `main`. A [esteira de APK](.github/workflows/build-apk.yml) publica automaticamente quando há mudanças de código. Atualizações só em Markdown e `docs/` não disparam outro APK. Ao finalizar uma execução, registre o resultado em uma atualização de documentação. Nunca inclua ROMs, dados do jogador, recursos proprietários, chaves, credenciais ou arquivos de assinatura.
