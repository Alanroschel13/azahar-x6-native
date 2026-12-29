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
| 3. Guardar no disco | Grava o ARM64 traduzido em `cashew/recomp/<title id>.a64` e carrega pronto na próxima vez (sem traduzir de novo) | próxima |
| 4. Execução nativa | Funções inteiras em ARM64 (registradores do ARM11 fixos nos do ARM64, sem voltar ao despachante entre blocos); o que não estiver no mapa (CROs, código gerado) vai para o dynarmic | depois |
| 5. Botão Compilar | Na página do jogo: compilar, ver o progresso e o tamanho, apagar | depois |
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
