# Gera um programa de teste grande, parecido com código de jogo, em C e C++ (ARM e Thumb).
import random, sys
random.seed(int(sys.argv[1]) if len(sys.argv) > 1 else 1)
N = int(sys.argv[2]) if len(sys.argv) > 2 else 300
out_c = []; out_t = []
names = [f"f{i}" for i in range(N)]
thumb = set(random.sample(range(N), N // 2))
decl = "\n".join(f"int {n}(int a, int b);" for n in names)
hdr = "typedef int (*fp)(int,int);\n" + decl + "\nextern fp table_a[]; extern volatile int sink;\n"
for i, n in enumerate(names):
    body = []
    k = random.random()
    callees = random.sample(names, 3)
    if k < 0.25:
        cases = random.randint(4, 14)
        body.append("switch (a & 31) {")
        for c in range(cases):
            body.append(f" case {c}: b += {callees[c%3]}(b, {c}) * {c+1}; break;")
        body.append(" default: b ^= a; }")
    elif k < 0.45:
        body.append(f"for (int i = 0; i < (a & 7); i++) b += table_a[(b + i) & 15](i, b);")
    elif k < 0.65:
        body.append(f"if (a > {random.randint(0,100)}) return {callees[0]}(b, a - 1); b = b * 3 + {callees[1]}(a, 2);")
    elif k < 0.8:
        body.append(f"sink = a; return b + (a << 2);")
    else:
        body.append(f"fp p = (a & 1) ? {callees[0]} : {callees[1]}; return p(b, a) + {callees[2]}(a,b);")
    src = f"__attribute__((noinline)) int {n}(int a, int b) {{ if (a <= 0) return b; {' '.join(body)} return b; }}\n"
    (out_t if i in thumb else out_c).append(src)
fptab = "fp table_a[16] = {" + ",".join(random.sample(names, 16)) + "};\nvolatile int sink;\n"
open("gen_arm.c","w").write(hdr + fptab + "".join(out_c))
open("gen_thumb.c","w").write(hdr + "".join(out_t))
open("gen_cpp.cpp","w").write("""
extern "C" { extern volatile int sink; int f0(int,int); }
struct Base { virtual int act(int x) = 0; virtual int more(int x) { return x + 1; } virtual ~Base() {} };
""" + "".join(f"""
struct D{i} : Base {{ int act(int x) override {{ sink = x; return f0(x, {i}) * {i+2}; }} int more(int x) override {{ return x * {i+3}; }} }};
""" for i in range(20)) + """
static D0 d0; static D1 d1; static D2 d2; static D3 d3; static D4 d4; static D5 d5; static D6 d6; static D7 d7; static D8 d8; static D9 d9;
static D10 d10; static D11 d11; static D12 d12; static D13 d13; static D14 d14; static D15 d15; static D16 d16; static D17 d17; static D18 d18; static D19 d19;
Base* objs[] = {&d0,&d1,&d2,&d3,&d4,&d5,&d6,&d7,&d8,&d9,&d10,&d11,&d12,&d13,&d14,&d15,&d16,&d17,&d18,&d19};
extern "C" int run_objs(int n) { int s = 0; for (int i = 0; i < 20; i++) s += objs[(i + n) % 20]->act(i) + objs[i]->more(n); return s; }
extern "C" void operator_delete_stub() {}
void operator delete(void*) noexcept {} void operator delete(void*, unsigned int) noexcept {}
extern "C" void __cxa_pure_virtual() { for(;;); }
""")
open("start.c","w").write("""
int f0(int,int); int run_objs(int);
void _start(void) { volatile int r = f0(5, 7) + run_objs(3); for(;;) (void)r; }
""")
