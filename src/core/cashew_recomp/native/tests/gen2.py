# Gera um programa de teste para o tradutor (etapa 4): funções em C com bastante variedade de instruções,
# metade compilada em ARM e metade em Thumb, sem recursão (cada função só chama as de número menor) e
# sem divisão (não há libgcc). O driver chama cada função com vários argumentos e imprime os resultados.
# uso: gen2.py <semente> <funções> [--float]
import random, sys

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
N = int(sys.argv[2]) if len(sys.argv) > 2 else 100
use_float = "--float" in sys.argv
random.seed(seed)

VARS = ["a", "b", "c", "d", "x", "y"]
def var():
    return random.choice(VARS)

def expr(depth=0):
    if depth > 2 or random.random() < 0.3:
        r = random.random()
        if r < 0.5:
            return var()
        if r < 0.8:
            return str(random.choice([0, 1, 2, 3, 7, 15, 31, 255, 0xFF00, 0x12345678, 0x80000000, 0xFFFFFFFF, random.randint(0, 0xFFFFFFFF)])) + "u"
        return f"arr32[({var()}) & 63]"
    a, b = expr(depth + 1), expr(depth + 1)
    op = random.choice(["+", "-", "*", "&", "|", "^", "<<", ">>", "s>>", "cmp", "?:", "rot", "mul64hi", "add64", "sx8", "sx16", "min", "clz"])
    if op in ["<<", ">>"]:
        return f"(({a}) {op} (({b}) & 31))"
    if op == "s>>":
        return f"((unsigned)((int)({a}) >> (({b}) & 31)))"
    if op == "cmp":
        return f"((int)({a}) {random.choice(['<','>','<=','>=','==','!='])} (int)({b}) ? {expr(depth+1)} : {expr(depth+1)})"
    if op == "?:":
        return f"((({a}) {random.choice(['<','>','=='])} ({b})) ? ({a}) : ({b}))"
    if op == "rot":
        return f"rotl({a}, {b})"
    if op == "mul64hi":
        return f"(unsigned)(((unsigned long long)({a}) * ({b})) >> 32)"
    if op == "add64":
        return f"(unsigned)((((unsigned long long)({a}) << 32 | ({b})) + 0x1234567890ull) >> {random.randint(0,40)})"
    if op == "sx8":
        return f"((unsigned)(int)(signed char)({a}))"
    if op == "sx16":
        return f"((unsigned)(int)(short)({a}))"
    if op == "min":
        return f"((int)({a}) < (int)({b}) ? ({a}) : ({b}))"
    if op == "clz":
        return f"(({a}) ? (unsigned)__builtin_clz({a}) : 32u)"
    return f"(({a}) {op} ({b}))"

def stmt(i, depth=0):
    r = random.random()
    v = var()
    if r < 0.30:
        return f"{v} = {expr()};"
    if r < 0.40:
        return f"arr32[({expr()}) & 63] = {expr()};"
    if r < 0.48:
        return f"arr16[({expr()}) & 63] = (short){expr()}; {v} += (unsigned)arr16[({var()}) & 63];"
    if r < 0.55:
        return f"arr8[({expr()}) & 63] = (unsigned char){expr()}; {v} ^= arr8[({var()}) & 63] + (unsigned)(signed char)arr8[({var()}+1) & 63];"
    if r < 0.65 and depth < 2:
        body = " ".join(stmt(i, depth + 1) for _ in range(random.randint(1, 3)))
        return f"for (unsigned i = 0; i < ({var()} & 7); i++) {{ {body} {var()} += i; }}"
    if r < 0.72 and depth < 2:
        cases = " ".join(f"case {k}: {stmt(i, depth + 1)} break;" for k in range(random.randint(3, 9)))
        return f"switch ({var()} & 15) {{ {cases} default: {stmt(i, depth + 1)} }}"
    if r < 0.78:
        return f"{{ struct S s = gs[({var()}) & 7]; s.p ^= {expr()}; s.q += s.r; gs[({var()}+1) & 7] = s; {v} += s.p + s.q; }}"
    if r < 0.84:
        return f"{v} += leaf[({var()}) & 7]({expr()}, {expr()});"
    if r < 0.90 and i > 0 and depth == 0 and not called[0]:
        called[0] = True
        j = random.randint(0, i - 1)
        return f"{v} += f{j}({expr()}, {expr()});"
    if r < 0.95 and use_float and not in_thumb[0]:
        return f"{{ float fa = (float)(int)({expr()}) * 0.5f, fb = (float)({var()} & 1023) + 1.25f; double dd = (double)fa * fb - {random.random()*100:.4f}; fa = fa / fb + (float)dd; {v} += (unsigned)(int)fa + (unsigned)(dd > 3.0); }}"
    return f"if ({expr()} {random.choice(['<','>','==','!='])} {expr()}) {{ {stmt(i, depth + 1)} }} else {{ {stmt(i, depth + 1)} }}"

common = """
typedef unsigned (*fp)(unsigned, unsigned);
struct S { unsigned p, q, r; unsigned short h; unsigned char k; };
extern unsigned arr32[64]; extern short arr16[64]; extern unsigned char arr8[64]; extern struct S gs[8];
extern fp leaf[8];
static inline unsigned rotl(unsigned v, unsigned s) { s &= 31; return s ? (v << s) | (v >> (32 - s)) : v; }
""" + "".join(f"unsigned f{i}(unsigned, unsigned);" for i in range(N)) + "\n"

files = {"arm": [], "thumb": []}
called = [False]
in_thumb = [False]
for i in range(N):
    called[0] = False
    which = random.choice(["arm", "thumb"])
    in_thumb[0] = which == "thumb"
    body = " ".join(stmt(i) for _ in range(random.randint(3, 8)))
    src = f"__attribute__((noinline)) unsigned f{i}(unsigned a, unsigned b) {{ unsigned c = a ^ 0x5a5a, d = b + 3, x = a * 7, y = b >> 1; {body} return a ^ b ^ c ^ d ^ x ^ y; }}\n"
    files[which].append(src)

leafs = ""
VARS = ["a", "b"]
for k in range(8):
    leafs += f"static unsigned leaf{k}(unsigned a, unsigned b) {{ return {expr()} ^ (a {random.choice(['+','-','^','*'])} b); }}\n"
data = common + leafs + "unsigned arr32[64]; short arr16[64]; unsigned char arr8[64]; struct S gs[8];\nfp leaf[8] = {" + ",".join(f"leaf{k}" for k in range(8)) + "};\n"
data = data.replace("static unsigned leaf", "unsigned leaf")
# Ajudas que o Thumb-1 chama (não há libgcc): compiladas em ARM
data += """
unsigned long long __aeabi_lmul(unsigned long long a, unsigned long long b) { return a * b; }
int __clzsi2(unsigned v) { return __builtin_clz(v); }
unsigned long long __aeabi_llsl(unsigned long long v, int s) { return v << s; }
unsigned long long __aeabi_llsr(unsigned long long v, int s) { return v >> s; }
long long __aeabi_lasr(long long v, int s) { return v >> s; }
unsigned __aeabi_uidiv(unsigned n, unsigned d) { unsigned q = 0, r = 0; for (int i = 31; i >= 0; i--) { r = (r << 1) | ((n >> i) & 1); if (r >= d) { r -= d; q |= 1u << i; } } return q; }
unsigned long long __aeabi_uidivmod(unsigned n, unsigned d) { unsigned q = __aeabi_uidiv(n, d); return q | ((unsigned long long)(n - q * d) << 32); }
int __aeabi_idiv(int n, int d) { int neg = (n < 0) != (d < 0); unsigned q = __aeabi_uidiv(n < 0 ? -n : n, d < 0 ? -d : d); return neg ? -(int)q : (int)q; }
"""

open("g_arm.c", "w").write(common + "".join(files["arm"]))
open("g_thumb.c", "w").write(common + "".join(files["thumb"]))
open("g_data.c", "w").write(data)
open("driver.c", "w").write(common + "static fp const fs[] = {" + ",".join(f"f{i}" for i in range(N)) + "};\n" + r'''
static int sys3(int n, int a, int b, int c) { register int r7 asm("r7") = n, r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c;
    asm volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory"); return r0; }
static char buf[64];
static void out_hex(const char* tag, unsigned v) { int i = 0; while (tag[i]) { buf[i] = tag[i]; i++; }
    for (int k = 7; k >= 0; k--) { unsigned d = (v >> (k * 4)) & 15; buf[i++] = d < 10 ? '0' + d : 'a' + d - 10; }
    buf[i++] = '\n'; sys3(4, 1, (int)buf, i); }
static const unsigned args[] = {0, 1, 2, 3, 7, 100, 0x7fffffff, 0x80000000, 0xffffffff, 0x12345678, 31, 32, 33};
void _start(void) {
    for (int k = 0; k < 64; k++) { arr32[k] = k * 0x9E3779B1u; arr16[k] = (short)(k * 1234); arr8[k] = (unsigned char)(k * 37); }
    for (int k = 0; k < 8; k++) { gs[k].p = k; gs[k].q = k * 3; gs[k].r = k * 5; gs[k].h = k; gs[k].k = k; }
    unsigned h = 2166136261u;
    for (int f = 0; f < (int)(sizeof fs / sizeof fs[0]); f++) {
        unsigned fh = 0;
        for (int i = 0; i < 13; i++) { unsigned r = fs[f](args[i], args[(i * 5 + 3) % 13]); fh = fh * 31 + r; }
        for (int k = 0; k < 64; k++) fh = fh * 7 + arr32[k] + (unsigned)arr16[k] + arr8[k];
        h = (h ^ fh) * 16777619u; out_hex("f ", fh);
    }
    out_hex("total ", h);
    sys3(1, 0, 0, 0); for (;;);
}
''')
