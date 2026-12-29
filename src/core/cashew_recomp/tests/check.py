# Compara as funções achadas pelo analisador com as funções reais (símbolos do ELF).
import subprocess, sys, re
W = sys.argv[1]; elf = W + "/prog.elf"
secs = {}
for l in subprocess.run(["llvm-readelf", "-S", elf], capture_output=True, text=True).stdout.splitlines():
    m = re.search(r"\]\s+(\S+)\s+\S+\s+([0-9a-f]{8})\s+[0-9a-f]+\s+([0-9a-f]+)", l)
    if m: secs[m[1]] = (int(m[2], 16), int(m[3], 16))
entry = int(re.search(r"Entry point address:\s+0x([0-9a-f]+)", subprocess.run(["llvm-readelf", "-h", elf], capture_output=True, text=True).stdout)[1], 16)
args = [W + "/text.bin", hex(secs[".text"][0]), hex(entry)]
for s in (".rodata", ".data", ".data.rel.ro", ".init_array"):
    if s in secs: args += [f"{W}/{s}.bin", hex(secs[s][0])]
out = subprocess.run([W + "/analyze_tool"] + args, capture_output=True, text=True, check=True).stdout
found = {}
blocks = []
for l in out.splitlines():
    if l.startswith("F "):
        _, a, m, size, nblocks, origin = l.split(); found[int(a, 16)] = m
    elif l.startswith("S "): summary = l[2:]
    elif l.startswith("B "):
        _, a, b, m = l.split(); blocks.append((int(a, 16), int(b, 16), m))
truth = {}
for l in subprocess.run(["llvm-readelf", "-s", elf], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) >= 8 and p[3] == "FUNC":
        v = int(p[1], 16); truth[v & ~1] = "T" if v & 1 else "A"
hit = [a for a in truth if a in found and found[a] == truth[a]]
wrongmode = [a for a in truth if a in found and found[a] != truth[a]]
miss = sorted(a for a in truth if a not in found)
extra = sorted(a for a in found if a not in truth)
print(summary)
print(f"funções reais {len(truth)}: achadas {len(hit)} ({100*len(hit)/len(truth):.1f}%), modo errado {len(wrongmode)}, faltando {len(miss)}, a mais {len(extra)}")
names = {}
for l in subprocess.run(["llvm-nm", elf], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) == 3: names[int(p[0], 16) & ~1] = p[2]
if miss: print("faltando:", ", ".join(f"{a:x}:{names.get(a,'?')}" for a in miss[:15]))
if extra: print("a mais:", ", ".join(f"{a:x}" for a in extra[:15]))
# Gabarito por meia-palavra a partir dos símbolos de mapeamento $a / $t / $d
tstart, tsize = secs[".text"]
maps = []
for l in subprocess.run(["llvm-readelf", "-s", elf], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) >= 8 and p[-1].split(".")[0] in ("$a", "$t", "$d"):
        v = int(p[1], 16)
        if tstart <= v < tstart + tsize: maps.append((v, p[-1][1]))
maps.sort()
kind = {}
for i, (v, k) in enumerate(maps):
    e = maps[i + 1][0] if i + 1 < len(maps) else tstart + tsize
    for a in range(v, e, 2): kind[a] = {"a": "A", "t": "T", "d": "D"}[k]
wrong = [(a, k) for (s0, e0, m) in blocks for a in range(s0, e0, 2) for k in [kind.get(a, "?")] if k != m]
covered = {a for (s0, e0, m) in blocks for a in range(s0, e0, 2)}
code = [a for a, k in kind.items() if k in "AT"]
miss_code = [a for a in code if a not in covered]
print(f"instruções: {len(covered)*2} bytes em blocos, {len(wrong)*2} bytes de dado ou modo errado, código real sem bloco: {len(miss_code)*2} de {len(code)*2} bytes")
if wrong: print("errado:", ", ".join(f"{a:x}:{k}" for a, k in wrong[:10]))
if miss_code: print("sem bloco:", ", ".join(f"{a:x}" for a in sorted(miss_code)[:10]))
sys.exit(0 if not wrong and len(hit) == len(truth) and not wrongmode else 1)
