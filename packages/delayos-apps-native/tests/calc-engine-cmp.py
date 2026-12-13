#!/usr/bin/env python3
"""하는 일: 계산기 C++ 엔진을 원본(engine.js 와 calc/main.py)과 비교해요. 시험 줄을 만들고, 세 곳의 답을 견줘요.
부르는 곳: 빌드 VM 에서 손으로: calc-engine-cmp.py <calc-engine-test 실행 파일> <apps/calc 폴더>  (qjs: quickjs-ng 필요)."""
import json, random, subprocess, sys, types, os

test_bin, calc_dir = sys.argv[1], sys.argv[2]
rnd = random.Random(20261213)
cases = []

# ---- numbers
specials = [0.1 + 0.2, 1 / 3, 2 / 3, 1e16, 9999999999999998, 1e-15, 1.5e-15, 1e-7, 123456.789, -0.000001234, 1e21, 1e300 * 1e10,
            12345678901234567, 0.5, -42, 3.14159265358979, 1e-300, 5e-324, 1.7976931348623157e308, 100, 1e15, 999999999999999.9]
def jsnum(x):
    return ("-" if x < 0 else "") + "Infinity" if x in (float("inf"), float("-inf")) else "%r" % x
for x in specials:
    cases.append("F " + jsnum(x))
for _ in range(200):   # exact halves at the 16th digit: JS rounds them up, printf to even
    cases.append("F %r" % ((rnd.randint(10**14, 9 * 10**14) + rnd.choice([.25, .75, .5, .125])) * rnd.choice([1, -1])))
for _ in range(400):
    e = rnd.randint(-20, 22)
    x = rnd.uniform(-10, 10) * 10 ** e
    if rnd.random() < .3:
        x = round(x, rnd.randint(0, 6))
    cases.append("F %r" % x)
# ---- expressions
ops = ["+", "−", "×", "÷", "mod", "^", "yroot", "log_y"]
def num():
    return rnd.choice(["0", "1", "2", "3", "7", "10", "0.5", "-2", "%r" % rnd.uniform(-100, 100), "%r" % rnd.uniform(0, 5)])
for _ in range(500):
    toks, depth = [], 0
    for _ in range(rnd.randint(1, 9)):
        r = rnd.random()
        if r < .12:
            toks.append("("); depth += 1
        elif r < .22 and depth:
            toks.append(")"); depth -= 1
        elif toks and toks[-1] not in ops and toks[-1] != "(" and r < .6:
            toks.append(rnd.choice(ops))
        else:
            toks.append(num())
    cases.append("E " + " ".join(toks))
for n in [0, 1, 5, 10, 20, 69, 170, 171, -1, 0.5, 2.5, -2.5, 3.3]:
    cases.append("X %r" % n)
# ---- converters (12 categories)
sizes = [12, 11, 9, 3, 8, 9, 5, 7, 4, 9, 6, 3]
for _ in range(300):
    c = rnd.randrange(12)
    cases.append("C %d %r %d %d" % (c, rnd.choice([0, 1, -40, 100, 37.5, rnd.uniform(-1e6, 1e6)]), rnd.randrange(sizes[c]), rnd.randrange(sizes[c])))
# ---- dates
for _ in range(400):
    y1, y2 = rnd.randint(1900, 2100), rnd.randint(1900, 2100)
    if rnd.random() < .5: y2 = y1 + rnd.randint(-1, 1)
    cases.append("D %d %d %d %d %d %d" % (y1, rnd.randrange(12), rnd.randint(1, 31), y2, rnd.randrange(12), rnd.randint(1, 31)))
cases += ["D 2024 0 31 2024 1 29", "D 2023 0 31 2023 2 1", "D 2024 1 29 2025 1 28", "D 2026 11 13 2026 11 13", "D 2026 0 1 2026 0 8"]
for _ in range(300):
    s = rnd.choice([1, -1])
    cases.append("A %d %d %d %d %d %d" % (rnd.randint(1950, 2050), rnd.randrange(12), rnd.randint(1, 31), s * rnd.randint(0, 999), s * rnd.randint(0, 999), s * rnd.randint(0, 999)))
# ---- programmer
pops = ["+", "−", "×", "÷", "%", "&", "|", "^x", "nand", "nor", "<<", ">>", "rol", "ror"]
def pnum(bits):
    lim = 1 << (bits - 1)
    return str(rnd.choice([0, 1, -1, 2, 3, 63, 64, -5, lim - 1, -lim, rnd.randint(-lim, lim - 1), rnd.randint(-100, 100)]))
for _ in range(800):
    bits = rnd.choice([8, 16, 32, 64])
    toks, depth = [], 0
    for _ in range(rnd.randint(1, 9)):
        r = rnd.random()
        if r < .1:
            toks.append("("); depth += 1
        elif r < .2 and depth:
            toks.append(")"); depth -= 1
        elif toks and toks[-1] not in pops and toks[-1] != "(" and r < .6:
            toks.append(rnd.choice(pops))
        else:
            toks.append(pnum(bits))
    cases.append("P %d %s" % (bits, " ".join(toks)))
for _ in range(200):
    bits = rnd.choice([8, 16, 32, 64])
    cases.append("R %d %s" % (bits, rnd.choice(["_", "0", "-1", pnum(64), pnum(bits), str(rnd.randint(-2**70, 2**70))])))
    cases.append("N %d %s" % (bits, pnum(bits)))
for _ in range(300):
    bits, base = rnd.choice([8, 16, 32, 64]), rnd.choice([2, 8, 10, 16])
    digits = "0123456789ABCDEF"[:base]
    t = "".join(rnd.choice(digits) for _ in range(rnd.randint(1, 24)))
    if rnd.random() < .2: t = "-" + t
    if rnd.random() < .1: t = rnd.choice(["_", "-", "1,2", "G"])
    cases.append("Q %d %d %s" % (base, bits, t))
for _ in range(300):
    bits = rnd.choice([8, 16, 32, 64])
    t = "".join(rnd.choice("0123456789") for _ in range(rnd.randint(1, 22)))
    if rnd.random() < .3: t = "-" + t
    cases.append("T %d %s" % (bits, t))

# ---- C++
cpp = subprocess.run([test_bin], input="\n".join(cases) + "\n", capture_output=True, text=True,
                     env=dict(os.environ, DELAYOS_LANG="ko_KR")).stdout.split("\n")

# ---- engine.js through qjs (QML: qsTr returns the text; QString.arg replaces the lowest %N)
src = open(os.path.join(calc_dir, "qml", "engine.js"), encoding="utf-8").read().replace(".pragma library", "")
js_cases = [c for c in cases if c[0] in "FEXCDA"]
js = """
function qsTr(s) { return s }
String.prototype.arg = function (v) {
  const m = this.match(/%[1-9]/g); if (!m) return String(this);
  const lo = m.map(x => +x[1]).sort()[0]; return this.split('%' + lo).join(String(v)) }
""" + src + """
const cases = %s;
const out = [];
for (const line of cases) {
  const a = line.split(' '); const c = a.shift(); const A = a.map(x => x === '_' ? '' : x);
  let r = '';
  if (c === 'F') r = fmt(parseFloat(A[0]));
  else if (c === 'E') r = fmt(evaluate(A.map(w => (w === '(' || w === ')' || isNaN(parseFloat(w))) ? w : parseFloat(w))));
  else if (c === 'X') r = fmt(factorial(parseFloat(A[0])));
  else if (c === 'C') { const cat = CATS[+A[0]]; r = fmt(convert(cat, parseFloat(A[1]), +A[2], +A[3])) }
  else if (c === 'D') { const x = new Date(+A[0], +A[1], +A[2]), y = new Date(+A[3], +A[4], +A[5]); r = diffText(x, y) + ' | ' + daysBetween(x, y) }
  else if (c === 'A') r = longDateText(new Date(+A[0] + +A[3], +A[1] + +A[4], +A[2] + +A[5]));
  out.push(r);
}
console.log(JSON.stringify(out));
""" % json.dumps(js_cases)
open("/tmp/calc-ref.js", "w", encoding="utf-8").write(js)
jr = subprocess.run(["qjs", "/tmp/calc-ref.js"], capture_output=True, text=True)
if jr.returncode:
    print(jr.stderr); sys.exit(2)
js_out = dict(zip(js_cases, json.loads(jr.stdout)))

# ---- main.py prog* (PySide6 stubbed)
qc = types.ModuleType("PySide6.QtCore")
qc.QObject = object
qc.Slot = lambda *a, **k: (lambda f: f)
sys.modules["PySide6"] = types.ModuleType("PySide6"); sys.modules["PySide6.QtCore"] = qc
da = types.ModuleType("delayapp"); da.run = None; da.lazy = lambda n: __import__(n)
sys.modules["delayapp"] = da
ns = {"__name__": "calcmain", "__file__": os.path.join(calc_dir, "main.py")}
exec(compile(open(os.path.join(calc_dir, "main.py"), encoding="utf-8").read(), "main.py", "exec"), ns)
B = ns["Backend"]()
def py(line):
    a = line.split(" "); c = a.pop(0); a = ["" if x == "_" else x for x in a]
    if c == "P": return B.progEval(json.dumps(a[1:]), int(a[0]))
    if c == "R":
        v = B.progFormat(a[1] if len(a) > 1 else "", int(a[0])); return "|".join([v["HEX"], v["DEC"], v["OCT"], v["BIN"], v["dec"]])
    if c == "Q": return B.progParse(" ".join(a[2:]) if len(a) > 2 else "", int(a[0]), int(a[1]))
    if c == "N": return B.progNot(a[1], int(a[0])) + " " + B.progNeg(a[1], int(a[0]))
    if c == "T": return "1" if B.progParse(a[1], 10, int(a[0])) == B.progParse(a[1], 10, 128) else "0"

bad = 0
for i, line in enumerate(cases):
    want = js_out[line] if line[0] in "FEXCDA" else py(line)
    got = cpp[i] if i < len(cpp) else "<missing>"
    if got != want:
        bad += 1
        if bad <= 40: print("DIFF %s\n  want %r\n  got  %r" % (line, want, got))
print("%d cases, %d differ" % (len(cases), bad))
sys.exit(1 if bad else 0)
