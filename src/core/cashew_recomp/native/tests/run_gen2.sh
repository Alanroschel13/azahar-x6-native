#!/bin/bash
# Compara o tradutor com o qemu-arm num programa do gen2.py.
# uso: run_gen2.sh <semente> <funções> [ciclos por entrada] [--float]   (OPT=-O2, W=pasta, RUNNER=runner ARM64)
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
W=${W:-/tmp/cw_native_g2}; mkdir -p $W; cd $W
SEED=${1:-1}; N=${2:-100}; BUDGET=${3:-1000}; FL=${4:-}; OPT=${OPT:--O2}
python3 "$HERE/gen2.py" $SEED $N $FL
T="--target=armv6k-linux-gnueabihf -mfloat-abi=hard -mfpu=vfpv2 -ffreestanding -fno-builtin $OPT -w"
clang $T -marm -c g_arm.c -o a.o
clang $T -mthumb -c g_thumb.c -o t.o
clang $T -marm -c g_data.c -o dd.o
clang $T -O2 -fomit-frame-pointer -mthumb -c driver.c -o d.o
ld.lld -nostdlib -static -e _start d.o a.o t.o dd.o -o prog.elf
timeout 120 qemu-arm -cpu arm1176 ./prog.elf > ref.txt
timeout 300 qemu-aarch64 -L /usr/aarch64-linux-gnu ${RUNNER:-$HERE/runner} ./prog.elf $BUDGET --stats > nat.txt 2> stats.txt || { echo "runner falhou ($?)"; cat stats.txt; exit 1; }
cat stats.txt
if cmp -s ref.txt nat.txt; then echo "IGUAL: $(wc -l < ref.txt) linhas"; else echo "DIFERENTE"; diff ref.txt nat.txt | head; exit 1; fi
