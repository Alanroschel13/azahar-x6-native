> **Cashew 3DS** — [Estado do projeto, testes e próximos passos para X/Y](../CONTINUIDADE.md). O APK atual ainda usa emulação.

# Recompilador do Cashew 3DS

Objetivo: o Cashew 3DS deixa de emular a CPU do jogo e passa a rodar o código dele já traduzido para ARM64,
como o Cashew Native faz com os jogos de Switch. Tudo acontece no celular, com o dump do próprio usuário:
o jogo, as chaves e o código traduzido nunca saem do aparelho nem vão para o CI.

A diferença para o Switch: o 3DS usa um ARM11 (ARMv6K, 32 bits, modos ARM e Thumb, VFPv2). O Switch já é ARM64,
então lá o código quase roda direto; aqui cada instrução precisa ser traduzida. O dynarmic (o JIT do Azahar) faz
isso durante o jogo, bloco a bloco, e por isso trava quando encontra código novo. O recompilador faz antes, de uma
vez, e guarda o resultado.

## Etapas

| Etapa | O que faz | Estado |
|---|---|---|
| 1. Análise | Ao abrir o jogo, acha as funções, os blocos e as tabelas de salto do code.bin (ARM e Thumb) e grava o mapa | build-9 |
| 2. Tradução antes | Traduz para ARM64 cada bloco do mapa nos primeiros segundos, antes de o jogo chegar nele | build-10 |
| 3. Guardar no disco | Grava o ARM64 traduzido em `cashew/recomp/<title id>.a64` e carrega pronto na próxima vez (sem traduzir de novo) | build-11 |
| 4. Execução nativa | Funções inteiras em ARM64 (registradores do ARM11 fixos nos do ARM64, sem voltar ao despachante entre blocos); o que não estiver no mapa (CROs, código gerado) vai para o dynarmic | build-11 |
| 5. Botão Compilar | Na página do jogo: compilar, ver o progresso e o tamanho, apagar | build-11 |
| 6. Patches por jogo | 60 fps e resolução, aplicados no código já traduzido | depois |

Cada etapa liga e desliga em Ajustes > Depuração, como as outras mudanças do Cashew 3DS.

## Etapa 1: análise (`src/core/cashew_recomp/`)

- `analyzer.cpp`: lê o código sem executar. Parte da entrada do programa, segue cada BL/BLX, cada B, cada literal
  que guarda endereço de função e cada ponteiro de função em .rodata/.data (vtables). Reconhece as tabelas de
  `switch` do ARM (`LDR PC, [Rn, Rm, LSL #2]`, `ADD PC, PC, Rm, LSL #2`) e do Thumb (`ADD Rx, PC` / `LDRB` / `ADD PC, Rx`),
  chamadas de cauda, veneers do ligador e funções que ninguém chama (pelos buracos entre as outras).
  Um candidato incerto que leva a lixo é descartado inteiro, para nenhum dado virar instrução.
- `recomp.cpp`: roda a análise numa thread própria quando o jogo abre (não atrasa o boot) e escreve no log:
  `[cashew] recomp análise <title id>: código N KB …; F funções (T Thumb), B blocos, … % do código explicado …`
  O mapa vai para `<pasta do usuário>/cashew/recomp/<title id>.blocks`.
- Opção: Ajustes > Depuração > "Recompilador: analisar o código do jogo" (`cashew_recomp_analyze`).

### Como foi testado (sem nenhum jogo)

`src/core/cashew_recomp/tests/`: `gen.py` gera um programa grande parecido com código de jogo (C e C++,
metade ARM e metade Thumb, `switch`, ponteiros de função, vtables, chamadas de cauda), o clang compila para o ARM11
do 3DS (`armv6k`, VFPv2) e `check.py` compara o resultado com os símbolos e com as marcas `$a/$t/$d` do ELF.

| Programa | Funções reais | Achadas | Modo errado | Dado tratado como código |
|---|---|---|---|---|
| 300 funções, -O2 | 380 | 380 | 0 | 0 bytes |
| 600 funções, -O2 | 693 | 693 | 0 | 0 bytes |
| 400 funções, -O3 | 481 | 481 | 0 | 0 bytes |
| 400 funções, -Os | 482 | 482 | 0 | 0 bytes |
| 300 funções, -O1 | 388 | 388 | 0 | 0 bytes |
| 800 funções, -O2 | 900 | 900 | 0 | 0 bytes |
| 8000 funções (1 MB), -O2 | 8446 | 8429 | 0 | 0 bytes |

As 17 que faltam no programa grande são funções-folha alcançadas só por um salto final (B) e ficam como parte da
função anterior; o código delas está nos blocos do mesmo jeito. O 1 MB foi analisado em menos de 0,5 s no PC.
Bytes aleatórios com ASan e UBSan: nenhum erro.

### O que conferir no celular (log do botão Log)

- A linha `[cashew] recomp análise`: tamanho do código, número de funções e "% do código explicado".
- Os jogos de 3DS foram compilados com o ARMCC da Arm, não com o clang. Se a porcentagem vier baixa, o ARMCC tem
  padrões que o teste não cobre (por exemplo, `__ARM_common_switch8`, que guarda a tabela logo depois do BL):
  esses entram no analisador antes da etapa 2.

## Etapa 2: tradução antes (build-10)

O tradutor é o próprio dynarmic, que já traduz ARM11 para ARM64 corretamente. O que muda é quando: em vez de
traduzir cada bloco na hora em que o jogo chega nele (o que trava a imagem numa área nova), o Cashew 3DS traduz
todos os blocos do mapa logo depois de abrir o jogo.

- `externals/patches/dynarmic-cashew-precompile.patch`: `Jit::PrecompileBlock(pc, thumb)` no dynarmic (ARM64 e x64).
  Traduz com a mesma chave que o JIT usaria naquele momento (modo do FPSCR e endianness atuais) e para quando
  metade do cache de código está em uso, para o JIT nunca precisar apagar tudo. O `externals/CMakeLists.txt` aplica
  o patch no submódulo na configuração do build (uma vez; detecta se já está aplicado).
- `analyzer.cpp` `PrecompileTargets`: onde o dynarmic começa um bloco: o começo de cada bloco do mapa, o ponto de
  retorno de cada chamada e, em ARM, cada instrução em que a condição muda.
- `arm_dynarmic.cpp` `Run`: na CPU 0, se o processo rodando é o jogo do mapa, traduz por até 2 ms antes de cada
  rodada do JIT, até acabar. O log ganha `[cashew] recomp tradução <title id>: N de M blocos … ms de CPU`.
- Opção: Ajustes > Depuração > "Recompilador: traduzir para ARM64 antes" (`cashew_recomp_precompile`).

### Como foi testado

`tests/precompile_test.cpp` (com `run_precompile.sh`) roda o programa de teste do ARM11 no dynarmic do PC (x64) duas
vezes, chamando cada função com 10 argumentos diferentes: uma do jeito de hoje e outra com tudo traduzido antes.

| Programa | Chamadas | Resultados iguais | Instruções traduzidas durante a execução: hoje → antes | Tradução antes |
|---|---|---|---|---|
| 300 funções, -O2 | 3000 | 3000 | 11211 → 1 | 4509 blocos, 48 ms |
| 400 funções, -O3 | 4000 | 4000 | 16793 → 1 | 6133 blocos, 70 ms |
| 400 funções, -Os | 4000 | 4000 | 12576 → 1 | 5088 blocos, 46 ms |
| 300 funções, -O1 | 3000 | 3000 | 9257 → 1 | 3491 blocos, 40 ms |
| 8000 funções (1 MB) | 80000 | 80000 | 278743 → 1 | 116114 blocos, 1,3 s |

A instrução que sobra é o SVC do próprio teste (fora do programa). O lado ARM64 do patch foi compilado com o NDK.

### O que conferir no celular

- A linha `[cashew] recomp tradução`: quantos blocos e quantos ms. Um jogo de 3 a 5 MB deve levar alguns segundos de
  CPU, espalhados pelas primeiras rodadas; se aparecer "parou na metade do cache", o jogo é grande demais para
  traduzir tudo e o resto fica com o JIT, como hoje.
- As linhas `[cashew] pace`: com a opção ligada, as travadas ao entrar numa área nova devem sumir ou diminuir.
  Para comparar, desligue a opção, abra o mesmo trecho e mande os dois logs.


## Etapa 4: o jogo rodando nativo (build-11)

O Cashew 3DS tem o seu próprio tradutor de ARM11 para ARM64 (`src/core/cashew_recomp/native/`). Ele não usa o
dynarmic para traduzir: gera um ARM64 próprio, função por função, e grava a imagem no celular. O dynarmic continua
só como reserva para o que o tradutor não cobre.

### Como o código traduzido é feito

| Parte | Arquivo | O que faz |
|---|---|---|
| Contrato | `native_abi.h` | R0-R14 do ARM11 ficam sempre em W0-W14; as flags NZCV são as do próprio ARM64 (mesmo significado); X27 conta os ciclos, X28 é a tabela de páginas, X29 aponta para o `Ctx` |
| Gerador | `emitter.cpp` | Trampolim de entrada e saída, busca de saltos indiretos (tabela hash na imagem), caminho lento da memória, contagem de ciclos por bloco |
| ARM | `arm.cpp`, `arm_common.h` | Operações de dados com o carry exato do ARM11 (inclusive deslocamento por registrador de 32 ou mais e RRX), multiplicações (MUL/MLA/UMULL/SMLAL/UMAAL/SMULxy/SMLAxy/SMULWy/SMLAWy/SMLALxy), QADD/QSUB, SSAT/USAT, PKH, REV, SXT/UXT, CLZ, MRS/MSR, LDR/STR (todas as formas), LDRH/LDRSB/LDRSH/LDRD/STRD, LDM/STM, B/BL/BLX/BX, LDREX/STREX (B/H/D) e CLREX, MRC do TLS e barreiras do CP15 |
| Thumb | `thumb.cpp` | Todo o Thumb-1 do ARMv6K, com REV e SXT/UXT |
| VFP | `vfp.cpp` | VFPv2 simples e duplo: contas (VMLA/VMLS/VNMLA/VNMLS com a negação exata do ARM11), VCMP/VCMPE, conversões (VCVT/VCVTR), VMOV, VLDR/VSTR, VLDM/VSTM, VMRS/VMSR. O FPCR do ARM64 recebe o arredondamento, o FZ e o DN do FPSCR, e as flags de exceção acumuladas ficam no FPSR |
| Executor | `runtime.cpp` | Carrega a imagem salva (confere versão e hash do código), diz ao dynarmic onde há código nativo, roda, aprende destinos e recompila em segundo plano |

Também cobertos: as somas paralelas (S/Q/SH/U/UQ/UH × ADD8/SUB8/ADD16/SUB16/ASX/SAX, com GE), SEL,
SMUAD/SMLAD/SMUSD/SMLSD/SMLALD/SMLSLD, SMMUL/SMMLA/SMMLS, USAD8/USADA8, SSAT16/USAT16 e SXTB16/UXTB16 (com soma).
Ficam com o dynarmic: SWP, os vetores curtos do VFP (FPSCR.LEN) e tudo o que estiver fora do .text (CROs, código
gerado em memória). Um pedaço que começa num SVC nunca é entrada (o nativo sairia no mesmo PC, sem fim).

### Como o código nativo e o dynarmic se revezam

- `externals/patches/dynarmic-cashew-native.patch`: o dynarmic pergunta ao Cashew (`UserConfig::cashew_native_entry`)
  se há código nativo num endereço antes de montar um bloco. Se há, o bloco só grava o PC e chama o SVC especial
  `0xCA5E3D`; o Azahar (`ARM_Dynarmic::RunNative`) copia o estado, roda o nativo e devolve registradores, CPSR, FPSCR
  e PC. O dynarmic continua de onde o nativo parou.
- O nativo sai: quando os ciclos do quadro acabam (volta na mesma entrada), num SVC (o kernel do Azahar atende e o
  nativo continua na instrução seguinte), numa instrução não coberta (o dynarmic segue até o próximo salto) e num
  salto indireto para um destino que não está na imagem.
- **Aprendizado:** esse último destino é anotado em `cashew/recomp/<title id>.learned`. A cada 32 destinos novos a
  imagem é refeita em segundo plano e trocada sem parar o jogo; na próxima abertura ela já vem completa.
- Só o processo do jogo usa a imagem (outros processos, como applets, usam os mesmos endereços): só aplicativos
  (title id `00040000…` ou `00040002…`) carregam imagem, e `Runtime::Run` recusa um processo com outro title id.
- A imagem fica só na pasta privada do app (`filesDir/cashew_recomp/`), gravada num `.tmp` único e trocada com
  `rename`. Ao carregar, tudo é conferido antes do `mmap` (tamanho do arquivo, limites, deslocamentos de cada
  entrada, hash e endereço do código). Uma compilação de cada vez (botão e segundo plano).
- Literais do .text (`LDR Rx, =valor`, `VLDR` com PC) são lidos da memória na hora, nunca copiados para o código:
  o LDR_RO reescreve palavras do .text ao ligar os módulos CRO (erro fatal no Pokémon Y no build-11).
- O gancho só vale sem modo vetor do VFP (LEN = STRIDE = 1), sem estado IT e em little-endian; um VMSR que liga o
  modo vetor sai do nativo na instrução seguinte.

### Como foi testado (sem jogos)

`native/tests/`: `runner.cpp` roda no ARM64 pelo qemu-aarch64, carrega um programa do ARM11, traduz e executa;
a saída é comparada com a do mesmo programa no qemu-arm (`-cpu arm1176`).

| Teste | O que cobre | Resultado |
|---|---|---|
| `run_gen2.sh` | Programas C gerados (`gen2.py`): ARM e Thumb, `switch`, laços, 64 bits, vetores de 8/16/32 bits, estruturas, ponteiros de função, `float`/`double`; `-O0` a `-O3`; orçamento de ciclos de 37 a 100000 | 16 programas, saída idêntica |
| `run_fuzz.sh ... arm` | Instruções ARM aleatórias com valores aleatórios (todas as condições, carry, saturação, memória, LDREX/STREX) | 5.600 testes de 20 instruções, idênticos |
| `run_fuzz.sh ... thumb` | Instruções Thumb aleatórias | 1.600 testes, idênticos |
| `run_fuzz.sh ... vfp` | VFP com NaN, infinito, denormais, os quatro arredondamentos, FZ e DN | 2.700 testes, idênticos (registradores, FPSCR e flags de exceção) |

### O que conferir no celular

- Página do jogo → **Compilar para o X6**: a porcentagem do código em ARM64 e o que ficou com o JIT.
- No log, a cada 10 s: `[cashew] pace nativo: ...` (entradas, saídas por tipo e os PCs que mais saem por instrução
  não coberta). Mande o log para eu cobrir as instruções que mais aparecem.
- Ajustes → Depuração → "Recompilador: rodar o jogo nativo (ARM64)" desliga tudo (volta ao dynarmic) para comparar.
