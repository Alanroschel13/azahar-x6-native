#!/bin/bash
# Roda o precompile_test sobre um programa feito pelo build_test.sh (W = a mesma pasta)
W=${W:-/tmp/cw_recomp_test}; ELF=$W/prog.elf
llvm-readelf -s $ELF | python3 -c '
import sys
for l in sys.stdin:
    p = l.split()
    if len(p) >= 8 and p[3] == "FUNC" and p[7][0] == "f" and p[7][1:].isdigit():
        v = int(p[1], 16); print("%x %s" % (v & ~1, "T" if v & 1 else "A"))' > $W/funcs.txt
sec() { llvm-readelf -S $ELF | awk -v n="$1" '$2==n || $3==n {for(i=1;i<=NF;i++) if ($i==n) {print "0x"$(i+2); exit}}'; }
E=0x$(llvm-readelf -h $ELF | grep Entry | grep -o '[0-9a-f]*$')
args=()
for s in .rodata .data; do a=$(sec $s); [ -n "$a" ] && args+=($W/$s.bin $a); done
exec $W/precompile_test $W/text.bin $(sec .text) $E $W/funcs.txt "${args[@]}"
