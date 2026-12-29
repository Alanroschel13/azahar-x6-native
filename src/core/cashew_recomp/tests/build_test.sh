#!/bin/bash
# Compila o programa de teste para o ARM11 do 3DS (ARMv6K, VFPv2) e confere o analisador contra os símbolos.
set -e
# uso: build_test.sh [semente] [nº de funções]   (W = pasta de saída, OPT = otimização)
# Depois: g++ -std=c++20 -O2 -I<repo>/src analyze_tool.cpp ../analyzer.cpp -o $W/analyze_tool && python3 check.py $W
HERE="$(cd "$(dirname "$0")" && pwd)"; W=${W:-/tmp/cw_recomp_test}; mkdir -p $W; cd $W
SEED=${1:-1}; N=${2:-300}; OPT=${OPT:--O2}
python3 "$HERE/gen.py" $SEED $N
T="--target=armv6k-none-eabi -mfloat-abi=hard -mfpu=vfpv2 -ffreestanding -fno-builtin $OPT -fno-exceptions -fno-rtti"
clang $T -marm -c gen_arm.c -o $W/a.o
clang $T -mthumb -c gen_thumb.c -o $W/t.o
clang++ $T -marm -c gen_cpp.cpp -o $W/c.o
clang $T -mthumb -c start.c -o $W/s.o
ld.lld -nostdlib -e _start --image-base=0x100000 -Ttext=0x100000 $W/s.o $W/a.o $W/t.o $W/c.o -o $W/prog.elf
llvm-objcopy -O binary --only-section=.text $W/prog.elf $W/text.bin
for s in .rodata .data .data.rel.ro .init_array; do llvm-objcopy -O binary --only-section=$s $W/prog.elf $W/$s.bin 2>/dev/null || true; done
