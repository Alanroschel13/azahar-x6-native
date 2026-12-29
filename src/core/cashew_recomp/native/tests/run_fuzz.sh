#!/bin/bash
# Fuzzer de instruções: compara o runner (tradutor) com o qemu-arm.
# uso: run_fuzz.sh <semente> <testes> <instruções> [arm|thumb] [ciclos]   (RUNNER=runner ARM64, W=pasta)
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
W=${W:-/tmp/cw_fuzz}; mkdir -p $W; cd $W
python3 "$HERE/fuzz.py" ${1:-1} ${2:-100} ${3:-12} ${4:-arm}
T="--target=armv6k-linux-gnueabihf -mfloat-abi=hard -mfpu=vfpv2 -ffreestanding -fno-builtin -O2 -fomit-frame-pointer -w"
clang $T -marm -c fuzz.S -o f.o
clang $T -mthumb -c fdriver.c -o d.o
ld.lld -nostdlib -static -e _start d.o f.o -o fuzz.elf
timeout 120 qemu-arm -cpu arm1176 ./fuzz.elf > ref.txt
timeout 600 qemu-aarch64 -L /usr/aarch64-linux-gnu ${RUNNER:-$HERE/runner} ./fuzz.elf ${5:-1000} --stats > nat.txt 2> stats.txt || { echo "runner falhou ($?)"; tail -5 stats.txt; exit 1; }
grep -E "traduzidas|não coberta" stats.txt | head -5
if cmp -s ref.txt nat.txt; then echo "IGUAL: $(wc -l < ref.txt) testes"; else echo "DIFERENTE: $(diff ref.txt nat.txt | grep -c '^<') testes"; diff ref.txt nat.txt | head -6; exit 1; fi
