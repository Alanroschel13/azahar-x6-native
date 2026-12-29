# Fuzzer de instruções do ARM11 para o tradutor (etapa 4): gera testes em assembly com instruções aleatórias
# (operandos e valores aleatórios) e um driver que imprime os registradores, as flags e a memória depois de
# cada teste. Compare a saída do qemu-arm com a do runner.
# uso: fuzz.py <semente> <testes> <instruções por teste> [arm|thumb]
import random, sys

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
T = int(sys.argv[2]) if len(sys.argv) > 2 else 100
K = int(sys.argv[3]) if len(sys.argv) > 3 else 12
mode = sys.argv[4] if len(sys.argv) > 4 else "arm"
random.seed(seed)

CONDS = ["", "eq", "ne", "cs", "cc", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt", "gt", "le"]
VALS = [0, 1, 2, 31, 32, 33, 63, 64, 255, 256, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFF, 0x8000, 0x7FFF, 0xFF00FF00]

def rv():
    return random.choice(VALS) if random.random() < 0.4 else random.randint(0, 0xFFFFFFFF)

def r(lo=0, hi=9):
    return f"r{random.randint(lo, hi)}"

def imm_arm():
    # imediato codificável: 8 bits girados de um número par
    v = random.randint(0, 255)
    rot = random.choice([0, 0, 2, 4, 8, 16, 24, 30])
    return (v >> rot | v << (32 - rot)) & 0xFFFFFFFF if rot else v

def op2():
    k = random.random()
    if k < 0.25:
        return f"#{imm_arm()}"
    if k < 0.45:
        return r()
    if k < 0.75:
        sh = random.choice(["lsl", "lsr", "asr", "ror"])
        n = random.randint(1, 31) if sh in ["lsl", "ror"] else random.randint(1, 32)
        return f"{r()}, {sh} #{n}"
    if k < 0.8:
        return f"{r()}, rrx"
    return f"{r()}, {random.choice(['lsl','lsr','asr','ror'])} {r()}"

def arm_insn():
    k = random.random()
    c = random.choice(CONDS) if random.random() < 0.35 else ""
    if k < 0.45:
        op = random.choice(["and", "eor", "sub", "rsb", "add", "adc", "sbc", "rsc", "orr", "bic", "mov", "mvn", "tst", "teq", "cmp", "cmn"])
        s = "s" if random.random() < 0.5 and op not in ["tst", "teq", "cmp", "cmn"] else ""
        if op in ["mov", "mvn"]:
            return f"{op}{s}{c} {r()}, {op2()}"
        if op in ["tst", "teq", "cmp", "cmn"]:
            return f"{op}{c} {r()}, {op2()}"
        return f"{op}{s}{c} {r()}, {r()}, {op2()}"
    if k < 0.55:
        op = random.choice(["mul", "mla", "umull", "smull", "umlal", "smlal", "umaal"])
        s = "s" if random.random() < 0.3 and op != "umaal" else ""
        if op == "mul":
            return f"mul{s}{c} {r()}, {r()}, {r()}"
        if op == "mla":
            return f"mla{s}{c} {r()}, {r()}, {r()}, {r()}"
        lo, hi = random.sample(range(10), 2)
        return f"{op}{s}{c} r{lo}, r{hi}, {r()}, {r()}"
    if k < 0.68:
        x, y = random.choice("bt"), random.choice("bt")
        return random.choice([
            f"smul{x}{y}{c} {r()}, {r()}, {r()}",
            f"smla{x}{y}{c} {r()}, {r()}, {r()}, {r()}",
            f"smulw{y}{c} {r()}, {r()}, {r()}",
            f"smlaw{y}{c} {r()}, {r()}, {r()}, {r()}",
            "smlal{x}{y}{c} r{lo}, r{hi}, {a}, {b}".format(x=x, y=y, c=c, lo=(p := random.sample(range(10), 2))[0], hi=p[1], a=r(), b=r()),
            f"{random.choice(['qadd','qsub','qdadd','qdsub'])}{c} {r()}, {r()}, {r()}",
            f"ssat{c} {r()}, #{random.randint(1,32)}, {r()}" + random.choice(["", f", lsl #{random.randint(0,31)}", f", asr #{random.randint(1,32)}"]),
            f"usat{c} {r()}, #{random.randint(0,31)}, {r()}" + random.choice(["", f", lsl #{random.randint(0,31)}", f", asr #{random.randint(1,32)}"]),
            f"pkhbt{c} {r()}, {r()}, {r()}, lsl #{random.randint(0,31)}",
            f"pkhtb{c} {r()}, {r()}, {r()}, asr #{random.randint(1,32)}",
            f"{random.choice(['rev','rev16','revsh','clz'])}{c} {r()}, {r()}",
            f"{random.choice(['sxtb','uxtb','sxth','uxth'])}{c} {r()}, {r()}, ror #{random.choice([0,8,16,24])}",
            f"{random.choice(['sxtab','uxtab','sxtah','uxtah'])}{c} {r()}, {r()}, {r()}, ror #{random.choice([0,8,16,24])}",
            f"msr{c} apsr_nzcvq, {r()}",
            f"msr{c} apsr_g, {r()}",
            f"{random.choice(['s','q','sh','u','uq','uh'])}{random.choice(['add8','sub8','add16','sub16','asx','sax'])}{c} {r()}, {r()}, {r()}",
            f"sel{c} {r()}, {r()}, {r()}",
            f"{random.choice(['smuad','smuadx','smusd','smusdx','smmul','smmulr','usad8'])}{c} {r()}, {r()}, {r()}",
            f"{random.choice(['smlad','smladx','smlsd','smlsdx','smmla','smmlar','smmls','smmlsr','usada8'])}{c} {r()}, {r()}, {r()}, {r()}",
            "{op}{c} r{lo}, r{hi}, {a}, {b}".format(op=random.choice(['smlald','smlaldx','smlsld','smlsldx']), c=c, lo=(q := random.sample(range(10), 2))[0], hi=q[1], a=r(), b=r()),
            f"{random.choice(['sxtb16','uxtb16'])}{c} {r()}, {r()}, ror #{random.choice([0,8,16,24])}",
            f"{random.choice(['sxtab16','uxtab16'])}{c} {r()}, {r()}, {r()}, ror #{random.choice([0,8,16,24])}",
            f"ssat16{c} {r()}, #{random.randint(1,16)}, {r()}", f"usat16{c} {r()}, #{random.randint(0,15)}, {r()}",
            f"mrs{c} {r()}, apsr",
        ])
    if k < 0.88:
        return random.choice([
            f"ldr{c} {r()}, [r12, #{random.randrange(0, 252, 4)}]",
            f"str{c} {r()}, [r12, #{random.randrange(0, 252, 4)}]",
            f"ldrb{c} {r()}, [r12, #{random.randint(0, 255)}]",
            f"strb{c} {r()}, [r12, #{random.randint(0, 255)}]",
            f"ldrh{c} {r()}, [r12, #{random.randrange(0, 250, 2)}]",
            f"strh{c} {r()}, [r12, #{random.randrange(0, 250, 2)}]",
            f"ldrsb{c} {r()}, [r12, #{random.randint(0, 255)}]",
            f"ldrsh{c} {r()}, [r12, #{random.randrange(0, 250, 2)}]",
            "ldrd{c} r{a}, r{b}, [r12, #{o}]".format(c=c, a=(e := random.randrange(0, 8, 2)), b=e + 1, o=random.randrange(0, 240, 8)),
            "strd{c} r{a}, r{b}, [r12, #{o}]".format(c=c, a=(e := random.randrange(0, 10, 2)), b=e + 1, o=random.randrange(0, 240, 8)),
            f"and r11, {r()}, #60\n\tldr{c} {r()}, [r12, r11]",
            f"and r11, {r()}, #60\n\tstr{c} {r()}, [r12, r11, lsl #1]",
            f"add r10, r12, #64\n\tldr{c} {r()}, [r10, #{random.randrange(-60, 60, 4)}]!",
            f"add r10, r12, #64\n\tstr{c} {r()}, [r10], #{random.randrange(-60, 60, 4)}",
            f"add r10, r12, #128\n\t{random.choice(['stmia','stmib','stmda','stmdb'])}{c} r10!, {{{','.join(sorted(set(r() for _ in range(random.randint(1,6)))))}}}",
            f"add r10, r12, #128\n\t{random.choice(['ldmia','ldmib','ldmda','ldmdb'])}{c} r10, {{{','.join(sorted(set(r() for _ in range(random.randint(1,6)))))}}}",
        ])
    if k < 0.94:
        sz = random.choice(["", "b", "h", "d"])
        off = random.choice([0, 8, 16, 32])
        if sz == "d":
            a = random.randrange(0, 8, 2)
            return (f"add r10, r12, #{off}\n\tldrexd r{a}, r{a+1}, [r10]\n\tadds r{a}, r{a}, #1\n\t" +
                    random.choice(["", "clrex\n\t"]) + f"strexd r11, r{a}, r{a+1}, [r10]\n\tadd r9, r9, r11")
        x, y = random.sample(range(9), 2)
        return (f"add r10, r12, #{off}\n\tldrex{sz} r{x}, [r10]\n\tadd r{x}, r{x}, #3\n\t" +
                random.choice(["", "clrex\n\t", f"str r{y}, [r12, #200]\n\t"]) + f"strex{sz} r11, r{x}, [r10]\n\tadd r9, r9, r11")
    # salto condicional curto para frente (pula a próxima instrução)
    return f"b{random.choice(CONDS[1:])} 1f\n\t{arm_insn()}\n1:"

def thumb_insn():
    lo = lambda: f"r{random.randint(0, 6)}"   # r7 é a base da memória
    hi = lambda: f"r{random.choice([0,1,2,3,4,5,6,8,9])}"
    k = random.random()
    if k < 0.6:
        return random.choice([
            f"lsls {lo()}, {lo()}, #{random.randint(0,31)}",
            f"lsrs {lo()}, {lo()}, #{random.randint(1,32)}",
            f"asrs {lo()}, {lo()}, #{random.randint(1,32)}",
            f"adds {lo()}, {lo()}, {lo()}", f"subs {lo()}, {lo()}, {lo()}",
            f"adds {lo()}, {lo()}, #{random.randint(0,7)}", f"subs {lo()}, {lo()}, #{random.randint(0,7)}",
            f"movs {lo()}, #{random.randint(0,255)}", f"cmp {lo()}, #{random.randint(0,255)}",
            f"adds {lo()}, #{random.randint(0,255)}", f"subs {lo()}, #{random.randint(0,255)}",
            f"{random.choice(['ands','eors','lsls','lsrs','asrs','adcs','sbcs','rors','tst','cmp','cmn','orrs','muls','bics','mvns'])} {lo()}, {lo()}",
            f"rsbs {lo()}, {lo()}, #0",
            f"add {random.choice(['r8','r9'])}, {hi()}", f"add {lo()}, {random.choice(['r8','r9'])}", f"mov {hi()}, {hi()}", f"cmp {random.choice(['r8','r9'])}, {hi()}",
            f"{random.choice(['sxtb','uxtb','sxth','uxth','rev','rev16','revsh'])} {lo()}, {lo()}",
        ])
    if k < 0.85:
        return random.choice([
            f"ldr {lo()}, [r7, #{random.randrange(0,124,4)}]", f"str {lo()}, [r7, #{random.randrange(0,124,4)}]",
            f"ldrb {lo()}, [r7, #{random.randint(0,31)}]", f"strb {lo()}, [r7, #{random.randint(0,31)}]",
            f"ldrh {lo()}, [r7, #{random.randrange(0,62,2)}]", f"strh {lo()}, [r7, #{random.randrange(0,62,2)}]",
            f"movs r6, #{random.randrange(0,124,4)}\n\t{random.choice(['ldr','str','ldrb','strb','ldrh','strh','ldrsb','ldrsh'])} {r(0,5)}, [r7, r6]",
        ])
    return f"b{random.choice(CONDS[1:])} 1f\n\t{random.choice(['adds r0, r1, r2', 'movs r3, #7', 'lsls r4, r5, #3'])}\n1:"

FVALS = [0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0x7F800001, 0xFFC00001,
         0x00000001, 0x807FFFFF, 0x00800000, 0x7F7FFFFF, 0x4F000000, 0xCF000000, 0x4F800000, 0x3F000000, 0x40490FDB]
def fv():
    return random.choice(FVALS) if random.random() < 0.5 else random.randint(0, 0xFFFFFFFF)

def vfp_insn():
    sd = lambda: f"s{random.randint(0, 31)}"
    dd = lambda: f"d{random.randint(0, 15)}"
    c = random.choice(CONDS) if random.random() < 0.2 else ""
    k = random.random()
    if k < 0.45:
        op = random.choice(["vadd", "vsub", "vmul", "vdiv", "vmla", "vmls", "vnmla", "vnmls", "vnmul"])
        if random.random() < 0.6:
            return f"{op}{c}.f32 {sd()}, {sd()}, {sd()}"
        return f"{op}{c}.f64 {dd()}, {dd()}, {dd()}"
    if k < 0.6:
        op = random.choice(["vabs", "vneg", "vsqrt", "vmov"])
        return f"{op}{c}.f32 {sd()}, {sd()}" if random.random() < 0.6 else f"{op}{c}.f64 {dd()}, {dd()}"
    if k < 0.72:
        op = random.choice(["vcmp", "vcmpe"])
        z = random.random() < 0.3
        if random.random() < 0.6:
            a = f"{op}{c}.f32 {sd()}, " + ("#0" if z else sd())
        else:
            a = f"{op}{c}.f64 {dd()}, " + ("#0" if z else dd())
        return a + random.choice(["", "\n\tvmrs APSR_nzcv, fpscr\n\tmovgt r0, #1\n\tmovvs r1, #2\n\tmoveq r2, #3"])
    if k < 0.86:
        return random.choice([
            f"vcvt{c}.f32.s32 {sd()}, {sd()}", f"vcvt{c}.f32.u32 {sd()}, {sd()}",
            f"vcvt{c}.f64.s32 {dd()}, {sd()}", f"vcvt{c}.f64.u32 {dd()}, {sd()}",
            f"vcvt{c}.s32.f32 {sd()}, {sd()}", f"vcvt{c}.u32.f32 {sd()}, {sd()}",
            f"vcvtr{c}.s32.f32 {sd()}, {sd()}", f"vcvtr{c}.u32.f32 {sd()}, {sd()}",
            f"vcvt{c}.s32.f64 {sd()}, {dd()}", f"vcvtr{c}.s32.f64 {sd()}, {dd()}",
            f"vcvt{c}.f64.f32 {dd()}, {sd()}", f"vcvt{c}.f32.f64 {sd()}, {dd()}",
        ])
    return random.choice([
        f"vmov{c} {r()}, {sd()}", f"vmov{c} {sd()}, {r()}",
        "vmov{c} r{a}, r{b}, {d}".format(c=c, a=(x := random.sample(range(10), 2))[0], b=x[1], d=dd()),
        f"vmov{c} {dd()}, {r()}, {r()}",
        f"vmov{c}.32 {dd()}[{random.randint(0,1)}], {r()}", f"vmov{c}.32 {r()}, {dd()}[{random.randint(0,1)}]",
        f"vldr{c} {sd()}, [r12, #{random.randrange(0, 248, 4)}]", f"vstr{c} {sd()}, [r12, #{random.randrange(0, 248, 4)}]",
        f"vldr{c} {dd()}, [r12, #{random.randrange(0, 240, 8)}]", f"vstr{c} {dd()}, [r12, #{random.randrange(0, 240, 8)}]",
        f"add r10, r12, #64\n\tvldmia{c} r10!, {{s{(b := random.randint(0, 24))}-s{b + random.randint(0, 6)}}}",
        f"add r10, r12, #192\n\tvstmdb{c} r10!, {{d{(b := random.randint(0, 10))}-d{b + random.randint(0, 4)}}}",
        f"vmrs {r()}, fpscr",
    ])

out = [".syntax unified", ".fpu vfpv2", ".text"]
if mode == "thumb":
    out += [".arm", ".align 2", "get_flags:", "\tmrs r1, apsr", "\tstr r1, [r0]", "\tbx lr"]
for t in range(T):
    out += [f".{'thumb' if mode == 'thumb' else 'arm'}", ".align 2", f".global t{t}", f".type t{t}, %function", f"t{t}:"]
    if mode == "vfp":
        out.append("\tpush {r4-r11, lr}")
        out.append("\tvpush {d8-d15}")
        out.append("\tldr r12, =membuf")
        for i in range(10):
            out.append(f"\tldr r{i}, ={rv()}")
        for i in range(32):
            out.append(f"\tldr r10, ={fv()}")
            out.append(f"\tvmov s{i}, r10")
        fpscr = random.choice([0, 0, 1 << 22, 2 << 22, 3 << 22, 1 << 24, 1 << 25, (1 << 24) | (1 << 25), 3 << 24 | 1 << 22])
        out.append(f"\tldr r10, ={fpscr}")
        out.append("\tvmsr fpscr, r10")
    elif mode == "arm":
        out.append("\tpush {r4-r11, lr}")
        out.append("\tldr r12, =membuf")
        for i in range(10):
            out.append(f"\tldr r{i}, ={rv()}")
        out.append(f"\tldr r10, ={random.randint(0, 15) << 28}")
        out.append("\tmsr apsr_nzcvq, r10")
    else:
        out += ["\tpush {r4-r7, lr}", "\tmov r4, r8", "\tmov r5, r9", "\tmov r6, r10", "\tmov r7, r11", "\tpush {r4-r7}"]
        out += [f"\tldr r0, ={rv()}", "\tmov r8, r0", f"\tldr r0, ={rv()}", "\tmov r9, r0"]
        out += [f"\tldr r0, ={rv()}", f"\tldr r1, ={rv()}", "\tcmp r0, r1"]  # flags aleatórias
        out.append("\tldr r7, =membuf")
        for i in range(7):
            out.append(f"\tldr r{i}, ={rv()}")
    for _ in range(K):
        out.append("\t" + (arm_insn() if mode == "arm" else vfp_insn() if mode == "vfp" else thumb_insn()))
    if mode == "vfp":
        out.append("\tldr r10, =results")
        out.append("\tstmia r10!, {r0-r9}")
        out.append("\tvmrs r0, fpscr")
        out.append("\tstr r0, [r10], #4")
        out.append("\tvstmia r10, {s0-s31}")
        out.append("\tmovs r0, #0")
        out.append("\tvmsr fpscr, r0")
        out.append("\tvpop {d8-d15}")
        out.append("\tpop {r4-r11, pc}")
    elif mode == "arm":
        out.append("\tldr r10, =results")
        out.append("\tstmia r10, {r0-r9}")
        out.append("\tmrs r0, apsr")
        out.append("\tstr r0, [r10, #40]")
        out.append("\tpop {r4-r11, pc}")
    else:
        out += ["\tpush {r0-r6}", "\tldr r0, =results+40", "\tblx get_flags", "\tpop {r0-r6}"]
        out += ["\tldr r7, =results", "\tstmia r7!, {r0-r6}", "\tmovs r0, #0", "\tstr r0, [r7]", "\tmov r0, r8", "\tstr r0, [r7, #4]", "\tmov r0, r9", "\tstr r0, [r7, #8]"]
        out += ["\tpop {r4-r7}", "\tmov r8, r4", "\tmov r9, r5", "\tmov r10, r6", "\tmov r11, r7", "\tpop {r4-r7, pc}"]
    out.append("\t.ltorg")
out += [".data", ".align 4", ".global membuf", "membuf: .space 512", ".global results", "results: .space 256"]
open("fuzz.S", "w").write("\n".join(out) + "\n")
decl = "".join(f"void t{t}(void);" for t in range(T))
open("fdriver.c", "w").write(f"#define VFPMODE {1 if mode == 'vfp' else 0}\n" + decl + "static void (*const ts[])(void) = {" + ",".join(f"t{t}" for t in range(T)) + "};\n" + r'''
extern unsigned membuf[128]; extern unsigned results[64];
static int sys3(int n, int a, int b, int c) { register int r7 asm("r7") = n, r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c;
    asm volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory"); return r0; }
static char buf[256];
static int put_hex(int i, unsigned v) { for (int k = 7; k >= 0; k--) { unsigned d = (v >> (k * 4)) & 15; buf[i++] = d < 10 ? '0' + d : 'a' + d - 10; } buf[i++] = ' '; return i; }
void _start(void) {
    for (int t = 0; t < (int)(sizeof ts / sizeof ts[0]); t++) {
        for (int k = 0; k < 128; k++) membuf[k] = k * 0x01010101u ^ (t * 0x9E3779B1u);
        ts[t]();
        int i = put_hex(0, t);
        for (int k = 0; k < 10; k++) i = put_hex(i, results[k]);
        i = put_hex(i, results[10] & (VFPMODE ? 0xF3C00000u : 0xF80F0000u));
        if (VFPMODE) { buf[i++] = '\\n'; sys3(4, 1, (int)buf, i); i = 0; for (int k = 11; k < 43; k++) i = put_hex(i, results[k]); }
        unsigned h = 0; for (int k = 0; k < 128; k++) h = h * 31 + membuf[k];
        i = put_hex(i, h);
        buf[i++] = '\n'; sys3(4, 1, (int)buf, i);
    }
    sys3(1, 0, 0, 0); for (;;);
}
''')
