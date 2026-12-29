#!/bin/bash
# Compara o tradutor com o qemu-arm num programa gerado (gen.py da etapa 1) com um driver que imprime os resultados.
# uso: run_gen.sh <semente> <funções> [ciclos por entrada]   (OPT=-O2, W=pasta, RUNNER=caminho do runner ARM64)
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; GEN="$HERE/../../tests"
W=${W:-/tmp/cw_native_test}; mkdir -p $W; cd $W
SEED=${1:-1}; N=${2:-200}; BUDGET=${3:-1000}; OPT=${OPT:--O2}
python3 "$GEN/gen.py" $SEED $N
python3 - $N <<'PY'
import sys
n=int(sys.argv[1])
decl="".join(f"int f{i}(int,int);" for i in range(n))
tab="static int (*const fs[])(int,int)={"+",".join(f"f{i}" for i in range(n))+"};"
open("driver.c","w").write(decl+tab+r'''
int run_objs(int);
static int sys3(int n,int a,int b,int c){register int r7 asm("r7")=n,r0 asm("r0")=a,r1 asm("r1")=b,r2 asm("r2")=c;asm volatile("svc 0":"+r"(r0):"r"(r7),"r"(r1),"r"(r2):"memory");return r0;}
static char buf[64];
static void out_hex(const char* tag, unsigned v){int i=0;while(tag[i]){buf[i]=tag[i];i++;}for(int k=7;k>=0;k--){unsigned d=(v>>(k*4))&15;buf[i++]=d<10?'0'+d:'a'+d-10;}buf[i++]='\n';sys3(4,1,(int)buf,i);}
void _start(void){
  unsigned h=2166136261u;
  for(int f=0;f<(int)(sizeof fs/sizeof fs[0]);f++){unsigned fh=0;for(int k=0;k<4;k++){int r=fs[f](k-1,0);fh=fh*31+(unsigned)r;}h=(h^fh)*16777619u;out_hex("f ",fh);}
  out_hex("objs ",(unsigned)run_objs(3)); out_hex("total ",h);
  sys3(1,0,0,0); for(;;);
}
''')
PY
T="--target=armv6k-linux-gnueabihf -mfloat-abi=hard -mfpu=vfpv2 -ffreestanding -fno-builtin $OPT -fno-exceptions -fno-rtti"
clang $T -marm -c gen_arm.c -o a.o
clang $T -mthumb -c gen_thumb.c -o t.o
clang++ $T -marm -c gen_cpp.cpp -o c.o
clang $T -mthumb -c driver.c -o d.o
ld.lld -nostdlib -static -e _start d.o a.o t.o c.o -o prog.elf
qemu-arm -cpu arm1176 ./prog.elf > ref.txt
qemu-aarch64 -L /usr/aarch64-linux-gnu ${RUNNER:-$HERE/runner} ./prog.elf $BUDGET --stats > nat.txt 2> stats.txt || { echo "runner falhou ($?)"; cat stats.txt; exit 1; }
cat stats.txt
if cmp -s ref.txt nat.txt; then echo "IGUAL: $(wc -l < ref.txt) linhas"; else echo "DIFERENTE"; diff ref.txt nat.txt | head; exit 1; fi
