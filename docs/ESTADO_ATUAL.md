> **Cashew 3DS** — [Estado do projeto, testes e próximos passos para X/Y](../CONTINUIDADE.md). O APK atual ainda usa emulação.

## X/Y experimental e componentes nativos

O APK ainda usa emulação. Veja [escopo, limitações e testes](XY.md). A integração deste passo é exclusiva de X e Y.

## Tela única experimental para Pokémon X/Y e Omega Ruby/Alpha Sapphire

- Com Vulkan e Tela única ligados, X no mapa envia o botão ao jogo e mostra o menu tátil centralizado. B esconde a camada. Use "Mostrar ou ocultar menu de toque" para recuperar um submenu ou outra tela.
- Em DllBattle, a cada leitura concluída, 15 pontos de cor do framebuffer inferior distinguem os comandos dos golpes e da espera. Não há retorno por tempo. Os quatro golpes e a seta são áreas de toque independentes. Bolsa e equipe usam o menu nativo centralizado.
- Limites conhecidos. A classificação é experimental, usa cores estimadas e depende do formato da textura (RGBA8 ou BGR8 sem MSAA). Menus em vários níveis, golpes especiais e algumas cenas podem precisar da alternância manual. O minimapa, dados extras e atalhos próprios da modificação do vídeo não fazem parte dos jogos originais. A camada não modifica a ROM.
- Teste em aparelho. Abrir e fechar X, entrar em batalha, aguardar os comandos, tocar Lutar, esperar mais de quatro segundos, voltar pela seta, abrir Bolsa, voltar e usar um golpe. Conferir se os controles somem durante o ataque e voltam no próximo turno. Desative Tela única nos ajustes para usar a apresentação tradicional.

## build-24: batalha integrada no canto (estilo Omega Ruby / Sun & Moon)

- O usuário não quer a tela de baixo como janela no meio do jogo. Referência: vídeo do projeto PokeDaisy (Pokémon X
  para telas únicas). Análise do vídeo: na batalha, FIGHT (oval) e BAG / RUN / POKÉMON (círculos) no canto inferior
  direito, sem o fundo cinza; fora da batalha, a interface (barra do time, WILD/TOUCH/COMPANION, minimapa, janelas de
  PARTY/BAG/STATES e lista de encontros) é desenho novo do romhack, que não existe no jogo original.
- Agora, na batalha do X/Y, os quatro botões são recortes da tela de baixo (posições medidas num print do jogo) postos
  no canto inferior direito da tela de cima, à esquerda dos botões A/B/X/Y, com máscara elíptica no shader de
  apresentação (`cashew_mask` em `PresentUniformData`, 128 bytes) para tirar o fundo. Toque mapeado para cada botão.
- FIGHT, BAG e POKÉMON abrem a tela de baixo compacta no canto (golpes, bolsa, time); 4 s sem toque e voltam os botões.
- Fora da batalha a tela de baixo fica escondida; Menu do jogo > "Mostrar ou esconder o painel de toque" a põe no canto.

## build-23: tela única sempre deitada e também em pé

- No build-22 a tela única não apareceu: o usuário viu o layout "tela grande" do Azahar deitado e as duas telas em pé
  (a tela única só valia deitado, e a orientação travada em pé deixava o app no layout de retrato).
- Com a tela única ligada, o jogo abre sempre deitado (`SCREEN_ORIENTATION_SENSOR_LANDSCAPE`). Em pé, a tela única
  também vale: tela de cima na largura inteira, painel sobre o canto inferior direito dela.
- Log: `[cashew] ajustes` mostra se a tela única está ligada; `[cashew] tela única: deitado/em pé WxH, batalha...`
  aparece a cada mudança de modo.

## build-22: tela única com painel de toque

- **Tela única** (Ajustes > Depuração > ajustes do X6, ligada; `core/cashew_one_screen.cpp`): deitado, a tela de cima
  ocupa a altura do celular (5:3, no centro) e a tela de baixo vira um painel de toque embaixo, no centro, entre o
  direcional e os botões da tela. Fora da batalha: 30 % da altura, 72 % de opacidade. Na batalha (módulo `DllBattle`
  carregado, avisado pelo LDR_RO): 46 % da altura e opaco. O toque no painel vai para a tela de baixo.
- Recorte por jogo (`bottom_crop` no `FramebufferLayout`, aplicado nas coordenadas de textura e no toque): a tabela
  dos Pokémon começa com a tela inteira; os recortes finos entram com capturas da tela de baixo de cada jogo.
- Menu do jogo > Tela: "Mostrar ou esconder o painel de toque".
- Vem junto do build-21 (medição `pace tempo` e diagnóstico do 60 fps).

## build-21: medição de onde vai o tempo do quadro e diagnóstico do 60 fps

- Log do build-20: médias de 29-30 fps, travadas só na troca para a batalha (100-200 ms); o quadro em que o jogo
  desenha leva 18-21 ms (p90), acima dos 16,6 ms. Nenhuma linha "[cashew] 60 fps": o patch não foi aplicado.
- Nova linha `[cashew] pace tempo (ms por segundo)`: trabalho total, CPU do 3DS (com código nativo e chamadas ao
  sistema dentro), GPU do 3DS (`PicaCore::ProcessCmdList`) e espera pela GPU do celular (`Scheduler::Wait/WaitWorker`),
  só da thread da emulação. Diz também se o 60 fps está ativo.
- Linha `[cashew] ajustes` no começo de cada jogo (nativo, 30 fps, 60 fps, núcleos) e aviso quando o endereço do
  60 fps ainda não existe na memória.

## build-20: menos travadas e modo 60 fps

- Log do build-19: `DllBattle` nativo (traduzido em 0,4 s), médias de 28-30 fps, mas travadas de 150-220 ms. Causas:
  a imagem salva do módulo (~10 MB) era lida na thread da emulação a cada troca mapa/batalha, e o aprendizado refazia a
  imagem principal a cada 32 destinos (dezenas de vezes por sessão), com ~2 s de CPU forte cada.
- Agora a leitura e a tradução de módulos vão para outra thread; as threads de compilação rodam nos núcleos pequenos
  com prioridade baixa; a imagem principal é refeita no máximo a cada 2 min.
- **Modo 60 fps** (Ajustes > Depuração > ajustes do X6, desligado): em Pokémon X, Y e Ultra Sun escreve a cada quadro o
  byte do limitador de 30 fps do jogo (códigos de Reshiban, só os de endereço igual em todas as versões; Omega Ruby
  fica de fora porque muda entre 1.0 e 1.4). Desliga a trava de 30 fps. Nesses jogos a jogabilidade também acelera.

## build-19: a batalha traduzida de verdade e sem limpeza total do cache

- Log do build-18: `DllField` nativo (100 %), mas `DllBattle` e `DllTitle` falharam com "erro interno do tradutor:
  out of range". Um pedaço grande punha o caminho lento da memória a mais de 32 KB do TBNZ que desvia para ele
  (exceção do oaknut). Reproduzido com `tests/big_block.s` (3000 acessos seguidos). Agora o pedaço é cortado antes
  disso (código do pedaço + caminhos lentos <= 20 KB) e o resto continua num pedaço novo, já com rótulo.
- A imagem principal refeita pelo aprendizado entrava limpando o cache inteiro do dynarmic (travada a cada troca);
  agora só as entradas novas são refeitas.

## build-18: nativo encadeado, módulos CRO, ícones nítidos e cena do jogo

- **Nativo segue sozinho** (`Runtime::Run`): um salto para outro módulo (principal <-> DllBattle/DllField) continua no
  nativo, e um SVC é atendido ali mesmo (`ARM_Dynarmic::RunNative`: ciclos passados ao timer, estado para o JIT, SVC
  do kernel, estado de volta). Volta ao dynarmic só quando os ciclos acabam, o sistema pede troca de thread
  (`native_reschedule`), um módulo entra ou sai, ou falta tradução. SVC condicional fica com o dynarmic.
- **Módulos CRO** (do build-17): troca de módulo não limpa mais o cache inteiro do dynarmic; só a faixa do módulo que
  ganhou imagem é refeita. Ficam guardadas as 32 imagens de módulo mais novas.
- **Ícones**: o ícone 48x48 do SMDH passa três vezes pelo Scale2x (48 -> 384), sem o borrão do filtro.
- **Cena do jogo** no lugar do castelo: a tela de cima é capturada depois de ~1 min de jogo e a cada ~5 min
  (sem telas escuras ou de uma cor só), em `files/cashew_scenes/<title id>.png`; a tela inicial a usa.
- Auditoria: o SVC condicional e a limpeza total do cache foram corrigidos antes de publicar.

## build-17: módulos CRO também em ARM64 nativo

- Log do build-16 (Pokémon Y): núcleos certos ("valendo 4,5,6,7"), mas quedas a 18 fps nas batalhas. O código da
  batalha fica no módulo `DllBattle` (o mapa no `DllField`), carregado na hora pelo LDR_RO, e o tradutor só cobria o
  programa principal: a batalha inteira rodava no dynarmic (trabalho p90 ~20 ms, acima dos 16,6 ms).
- Agora cada módulo é traduzido quando o jogo o carrega (`Runtime::OnModuleLoaded`, chamado no `LoadCRO` com o código
  já ligado e realocado), em segundo plano, com a imagem guardada pelo hash do código (id com o bit 63 ligado): da
  segunda vez entra na hora. No `UnloadCRO` a imagem sai. A linha `pace nativo` lista os módulos nativos.
- Próximo: inverter o comando (o nativo roda direto e o dynarmic só cobre o que falta).

## build-16: emulação de volta aos núcleos fortes

- Log do build-15: "emulação só no 7", mas a thread rodou nos núcleos 2 a 6 e o 7 ficou a 400 MHz. O HyperOS não
  libera o núcleo 7 para apps comuns (cpuset); pedir só ele fazia o kernel ignorar o pedido, e a emulação caía até
  nos núcleos pequenos. O pior caso por quadro subiu de 14-17 para 21-25 ms.
- Agora a emulação fica nos núcleos fortes que o sistema permite (lidos em Cpus_allowed_list; no X6 Pro, 4 a 6, que
  mudam de clock juntos), a linha "núcleos fortes" mostra o que valeu de fato, e a fixação é conferida a cada 10 s.
- Shaders: o Azahar já monta na abertura todos os pipelines do cache do jogo. Os do 3DS são gerados na hora pelo
  jogo, então não há como montar antes de a cena aparecer uma vez; depois disso ficam no cache.

## build-15: 30 fps constantes

- Log do build-14 (Pokémon Y): de 13,6 para ~30 fps do jogo; trabalho da emulação p50 6-9 ms, p90 14-17 ms.
  A oscilação vinha de: o jogo alterna 30 e 60 fps (menus e cenas), a thread da emulação pulava entre os núcleos
  4-7 e caía num que o Android deixou a 500 MHz, e picos de shader (692 e 886 ms).
- **30 fps constantes** (Ajustes > Depuração > ajustes do X6, ligado): a tela recebe imagem a cada duas
  atualizações do 3DS, sempre no mesmo ritmo (`RendererVulkan::RenderToWindow`). A velocidade do jogo não muda.
- A thread da emulação fica só no núcleo mais forte (maior cpu_capacity e clock; no MT6897, o de 3,35 GHz); as
  threads do Vulkan ficam nos outros núcleos fortes.

## build-14: app mais leve

- Sai do APK a camada de validação do Vulkan (23 MB, ferramenta para depurar a GPU, baixada a cada build): o APK
  fica uns 8 MB menor. Ligar a depuração do renderizador só registra no log que a camada não existe.
- Com o nativo ligado, as etapas 1 e 2 do recompilador não rodam mais ao abrir o jogo (análise repetida e
  pré-tradução de ~360 mil blocos no dynarmic). Com o nativo desligado, elas continuam como antes.

## build-13: menos trocas entre o nativo e o dynarmic

- Log do build-12 (Pokémon Y): o erro fatal sumiu, o jogo chega ao mapa (DllField). Mas 13,6 fps: em 10 s houve
  9,1 milhões de entradas no nativo e 9,09 milhões delas saíram na hora por um salto para um CRO (código fora do
  .text, que fica com o dynarmic). Cada troca copia o estado inteiro: quase 1 milhão de trocas por segundo.
- Agora cada entrada é medida: depois de 256 entradas, se a média de trabalho fica abaixo de 1024 ciclos, ela volta
  para o dynarmic até o jogo fechar (`Runtime::Run` -> `RanAndDemoted`, o bloco-gancho é invalidado). O nativo fica
  onde roda bastante a cada entrada (laços, tickouts) e por dentro dele os saltos continuam nativos.
- Linha `pace nativo`: separa os saltos para fora do .text (CROs) dos destinos novos e mostra as entradas devolvidas.
- Falta: comparar no mesmo trecho com o nativo ligado e desligado.

## build-12: correção do erro fatal no Pokémon Y e log resumido

- **Erro fatal (Pokémon Y, logo depois de carregar os módulos CRO):** o tradutor copiava os literais do .text
  (constantes que o `LDR Rx, =valor` lê) para dentro do código ARM64. Ao ligar um módulo CRO, o LDR_RO do 3DS
  reescreve esses literais com o endereço das funções do módulo; o código nativo ficava com o valor antigo e o jogo
  saltava para 0xE5902000 (instrução indefinida, repetida 42 mil vezes no log). Agora os literais são lidos da
  memória na hora (`Emitter::kFoldLiterals = false`). Versão do tradutor 3: imagens antigas são refeitas sozinhas.
- **Compartilhar log:** vai um resumo (`log/cashew_log_resumido.txt`): começo, linhas do Cashew, erros e avisos
  (cada mensagem uma vez), mensagens mais repetidas com a contagem e o fim do log. O log inteiro passava de 100 MB.

## build-11: recompilador, etapa 4 (o jogo rodando em código nativo ARM64)

- Tradutor próprio ARM11 → ARM64 (`src/core/cashew_recomp/native/`): ARM, Thumb-1, VFPv2, multiplicações, mídia
  (paralelas, SEL, SMUAD e família, USAD8, SSAT16), LDREX/STREX e CP15 (TLS, barreiras). O resultado é uma imagem
  salva na pasta **privada** do app (`files/cashew_recomp/<title id>.a64`, nunca na pasta compartilhada: outro app
  poderia trocar o arquivo), que roda direto no processador do celular; o dynarmic fica só para o
  que o tradutor não cobre (SVC, código fora do .text, instruções raras) e como reserva.
- **Página do jogo > Compilar para o X6**: traduz o jogo inteiro com barra de progresso; "Compilar de novo" e "Apagar".
  Ao jogar, destinos novos são aprendidos (`<title id>.learned`, também na pasta privada) e a imagem é refeita em segundo plano a cada 32.
- Ajustes > Depuração > "Recompilador: rodar o código nativo" (ligado). Desligado, tudo volta ao dynarmic.
- Auditoria: arquivo conferido inteiro antes de virar código (tamanhos, deslocamentos, hash do jogo); applets e
  módulos do sistema não trocam a imagem do jogo; o nativo não entra em modo vetor do VFP nem com o estado IT.
- Log: linha `[cashew] pace nativo:` (entradas no nativo, saídas, destinos aprendidos).
- Testado no PC (qemu, contra o qemu-arm como referência): ~10 mil testes aleatórios de instruções e 20 programas
  gerados, todos idênticos. **Ainda não testado num jogo de verdade nem no celular.**
- Falta: medir no celular (pace com nativo ligado e desligado no mesmo trecho) e ver a cobertura num jogo ARMCC.

## build-10: recompilador, etapa 2 (tradução para ARM64 antes de o jogo chegar)

- O mapa da etapa 1 agora é traduzido para ARM64 nos primeiros segundos de jogo, pelo próprio dynarmic
  (`Jit::PrecompileBlock`, patch em `externals/patches/`). Áreas novas não precisam esperar o JIT traduzir.
- Ajustes > Depuração > "Recompilador: traduzir para ARM64 antes" (ligado). Linha `[cashew] recomp tradução` no log.
- Testado no PC: mesmos resultados do JIT normal em 94 mil chamadas, e quase nada traduzido durante a execução.
- Falta: medir no celular (pace com a opção ligada e desligada no mesmo trecho).

## build-9: recompilador, etapa 1 (análise do código do jogo)

O Cashew 3DS começa a virar um recompilador, como o Cashew Native: o plano inteiro está em `docs/RECOMPILADOR.md`.
- Novo `src/core/cashew_recomp/`: ao abrir um jogo, o código dele é analisado em segundo plano (funções, blocos,
  tabelas de salto, ARM e Thumb) e o mapa vai para `cashew/recomp/<title id>.blocks`. Linha `[cashew] recomp` no log.
- Ajustes > Depuração > "Recompilador: analisar o código do jogo" (ligado; desliga sem efeito no jogo).
- Testado no PC com programas compilados para o ARM11 do 3DS: 100% das funções em 6 programas, nenhum dado
  confundido com código. Falta: ver a linha do log num jogo de verdade (ARMCC).
- Próximo: etapa 2, traduzir os blocos para ARM64.

## build-8: acabamento da interface do Codex
- **Fonte:** a Manrope variável começava no peso 200 e o texto saía fino. Agora são cinco pesos fixos
  (`res/font/manrope_400…800.ttf`, tirados da variável com fontTools) numa família `res/font/manrope.xml`.
- **Deitado:** a barra de destinos vai para a lateral esquerda e não cobre mais os jogos (`HomeParts.dock(vertical)`).
- **Capas:** o coração só aparece nos favoritos. O toque longo abre um menu rápido (Jogar, Página do jogo,
  Favoritar), em vez de iniciar o jogo.
- **Página do jogo:** o favorito virou um coração ao lado do Jogar (antes, um botão da largura inteira).
- **"+" do topo:** abre "Adicionar jogos" (escolher pasta, instalar CIA, Central).
- **Título:** "Cashew 3DS" (antes "Cashew", igual ao Cashew Native).

## Interface Cashew • integração Android local

A tela inicial usa o histórico e os ícones dos jogos instalados ou encontrados na pasta selecionada. A ilustração de fundo faz parte do tema. O botão Jogar inicia o título pelo fluxo habitual. A restauração de um estado continua sendo uma escolha explícita no menu de emulação.

- **Início** mostra o último título aberto e até seis outros jogos recentes. Antes de haver histórico, exibe uma seleção da coleção.
- **Coleção** reúne busca, filtros, ordem e visualização. O toque na capa abre a página do jogo. O toque longo inicia o jogo. O coração alterna os favoritos. Na lista, a mesma ação está na página do título.
- **Central** reúne pastas, instalação de CIA, arquivos do sistema, driver de GPU, multijogador, Artic Base e compartilhamento do log.
- **Ajustes** concentra as preferências globais. A página de cada jogo mantém seus ajustes individuais, arquivos, estados e atalhos conforme a disponibilidade no emulador.

A fonte Manrope acompanha o aplicativo. A licença está em `src/android/MANROPE-OFL.txt`. A paleta ameixa e mel pertence ao tema Cashew. Usuários que escolheram outra paleta ou Material You mantêm suas preferências.

### Verificação em aparelho

1. Testar a configuração inicial sem biblioteca e escolher uma pasta com arquivos próprios.
2. Marcar um favorito, encerrar e reabrir o aplicativo e confirmar o filtro Favoritos.
3. Abrir a página de um título e alterar uma preferência individual. Conferir que os outros jogos continuam usando o perfil global.
4. Iniciar o jogo, abrir o menu, trocar telas e conferir controles e estados disponíveis. Voltar ao início e conferir o histórico.
5. Conferir a navegação com controle, teclado, TalkBack, fonte ampliada e rotação da tela.

# Estado atual (2026-12-29)

## build-6: a interface inteira do Cashew Native
Pedido do usuário: trocar a interface toda, não só o tema. Todas as telas do Azahar foram substituídas:
- **Início / Biblioteca / Instalar** (`fragments/GamesFragment.kt`), sem a barra de abas do Azahar. Dock com Buscar, Ordenar e Visual.
- **Página do jogo** (`GamePageFragment.kt`): ajustes só do jogo, conteúdo, saves, atalho.
- **Ajustes** (`HomeSettingsFragment.kt`) em cartões; as listas de ajustes são agrupadas em cartões (`ui/cashew/GroupedCards.kt`).
- **Menu dentro do jogo** (`ui/cashew/GameMenu.kt`), montado por páginas no `EmulationFragment.kt`; tela de carregamento com a castanha.
- Primeiro uso, arquivos do sistema, drivers, sobre, licenças, truques, multijogador e diálogos com os estilos de `values/cashew_ui.xml`.
- Peças em `ui/cashew/` (`Ui.kt` é a base: textos, botões, linhas, grupos, páginas).
- Textos do Azahar que ainda estavam em inglês foram traduzidos em `values-b+pt+BR/cashew_strings.xml`.
- O núcleo do emulador (C++) não mudou nesta versão.
- Conferido por imagens renderizadas (Robolectric, retrato e paisagem), **não no celular**: falta testar toque, animações e um jogo rodando.

## build-5: cara e medição do Cashew Native
- **Identidade do Cashew Native** (`Alanroschel13/cashew-native`): noite índigo `#15173A`, cartões `#212453`, coral `#FF6F5B`
  para jogar, manga `#FFC65C` e verde `#4FDDB8`; ícone com a castanha manga do Cashew Native. Escuro por padrão.
- **Tela inicial** (`ui/cashew/CashewHomeAdapter.kt`): o último jogo em destaque, com a capa dentro da silhueta da castanha
  (`CashewFrameView`, borda coral → manga), botões Jogar, Ajustes (deste jogo) e Log, faixa de recentes e a biblioteca embaixo.
- **Compartilhar log** na tela inicial, em Ajustes e no menu do jogo (`utils/LogShare.kt`).
- **Medição pace** (`src/core/cashew_pace.cpp`), a cada 10 s no log:
  - `[cashew] pace até o quadro N`: fps do sistema e do jogo, intervalo do quadro p50/p90/máx, trabalho da emulação p50/p90,
    % de quadros acima de 20 ms, resolução e se os shaders estão em 32 bits;
  - `[cashew] pace threads`: ms de CPU por segundo de cada thread, o núcleo (`@N`) e `*` se está fixada nos fortes;
  - `[cashew] pace aparelho`: clock dos núcleos 0-7 e temperatura da bateria.
  A leitura do `/proc` roda numa thread à parte, não na emulação.
- **Núcleos fortes** (lição do Galar e do Let's Go): a thread da emulação, `VulkanWorker` e `VulkanPresent` ficam nos núcleos
  de `cpu_capacity` >= 60 % do maior (no MT6897, do 4 ao 7). O log diz `[cashew] núcleos fortes: 4,5,6,7`.
- As duas opções ficam em Configurações → Depuração → Cashew 3DS · X6 e vêm ligadas.

### Como medir um jogo
1. Jogue 1 a 2 minutos na mesma cena (ex.: uma rota, uma batalha).
2. Toque em **Log** na tela inicial (ou no menu do jogo → Compartilhar log) e mande o arquivo.
3. Compare as linhas `[cashew] pace` entre builds: fps, intervalo p90 (travadas) e as threads mais ocupadas.

## build-4: nova identidade, Cashew 3DS
- Nome **Cashew 3DS**, pacote `com.x6native.cashew3ds` (o anterior nunca chegou a ser instalado).
- Ícone novo em vetor (castanha de caju sobre fundo café), também no ícone monocromático e na notificação.
- Tema **Cashew** como padrão (claro e escuro); os temas antigos continuam em Configurações → Tema.
- "Azahar" trocado por "Cashew 3DS" nos textos do app em todos os idiomas.
- Site, código e suporte apontam para este repositório; o aviso de atualização do Azahar oficial foi desligado.
- Mantido por exigência da GPL: `license.txt`, cabeçalhos de copyright e o crédito ao Azahar em Sobre → Colaboradores.
  Os links de ajuda (como extrair jogos, pasta de dados) ainda vão para a wiki do Azahar, até termos a nossa.
- Próximo passo de UI/UX: redesenho da tela inicial e da lista de jogos, depois de o usuário ver esta identidade no celular.

## build-1 a build-3: base do fork (Azahar X6)
- Azahar `bfb6fce` importado sem mudanças no núcleo.
- Pacote próprio `com.x6native.azahar`, nome "Azahar X6": instala ao lado do Azahar oficial.
- Só arm64 (o x86_64 saiu do APK).
- CI próprio (`build-apk.yml`), release `build-<n>` com `AzaharX6.apk`; os workflows do upstream foram removidos.

### Padrões novos no Android (todos voltam pelo menu Configurações → Gráficos)
| Ajuste | Azahar | Azahar X6 | Por quê |
|---|---|---|---|
| Precisão rápida dos shaders (`shaders_fast_precision`) | ligada | **desligada** | Calcula a iluminação em 16 bits; no driver da Arm isso quebra a imagem (a mesma lição das chamas brancas do Galar X6) |
| Compilação assíncrona de shaders (`async_shader_compilation`) | desligada | **ligada** | Menos travadas quando aparece um efeito novo |
| Escala de resolução (`resolution_factor`) | 1x (400x240) | **3x** (1200x720) | Imagem nítida na tela do X6 Pro |

Atenção: quem já tem um `config.ini` mantém os valores antigos; os padrões novos valem para uma instalação nova.

## Achados no código do Azahar
- `vk_instance.cpp`: errata da Arm 3809538 já tratada para drivers antes do r44p1 (o X6 Pro está no r44p1).
- `vk_render_manager.cpp`: flush ao fim de cada render pass grande no driver da Arm (segue o guia da Mali).
- `vk_pipeline_cache.cpp`: `has_float16` depende de `shaders_fast_precision`.
- CPU: dynarmic (JIT) em `src/core/arm/dynarmic`.

## Próximos passos
1. Usuário instala o build-1, testa o jogo e diz o que melhorou e o que ainda cai.
2. Escolher o primeiro jogo-alvo.
3. Relatório de desempenho (fps, tempo de CPU e GPU por quadro) e threads nos núcleos fortes (lição do HyperOS no Galar).
4. Recompilador estático ARM11 → C → arm64 do `code.bin`, com o JIT como reserva.
