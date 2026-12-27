#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Check the debugger's breakpoints on random programs, whose lines run a
known number of times.

    $ uv run tests/debugvisits.py [--seeds 0-12] [--levels 0,g,2]
          [--test build/prospero_test] [--against OTHER_PROSPERO_TEST]
          [--keep DIR]

Each program is C made here from a seed: loops, ifs, functions put inline,
objects with a cleanup. A native build of it counts how often each marked
line runs. Then it is built as a plugin, for wasm32 with DWARF 5 or, for
odd seeds, wasm64 with DWARF 4, and "prospero_test --visits"
(src/test/debugvisits.cpp) counts how often a breakpoint on each stops, and
where steps do.

At -O0 every breakpoint has to stop as often as its line runs. Optimized
code can't always do that: compilers merge code, and leave some of it with
the line of what came before. So there it is a share of the lines that has
to be right (FLOOR), of those that have code, and few of those that never
run may stop (FALSE). When a new clang fails this, see what it changed
before lowering them.

With --against, the same for another build of prospero_test, as from before
a change to src/plugdebug.cpp, and the lines where the two differ in being
right. Nothing about them fails.

Needs a clang that has WebAssembly, and wasm-ld: Homebrew's llvm and lld, or
CLANG. Not part of ctest, since few machines have those.

This is free and unencumbered software released into the public domain.
"""

import argparse
import collections
import concurrent.futures
import os
import pathlib
import random
import shutil
import subprocess
import sys
import tempfile

ROOT  = pathlib.Path(__file__).resolve().parent.parent
FLOOR = {"0": 1.0, "1": 0.95, "g": 0.95, "2": 0.88, "3": 0.88, "s": 0.88, "z": 0.88}
FALSE = 0.02

MANIFEST = ('{"name": "visits", "version": "1", "description": "A random program.", '
            '"tools": [{"name": "visits", "readonly": true, "description": "Runs it."}]}\n')

# RAN counts a visit to its line, natively. MAY is of the next line, an else
# if, whose brace may stop too, as the arm that ends there has an object.
HEAD = """\
#ifdef NATIVE
#include <stdio.h>
static int ran[10000], may[10000];
static int count(int line) { return ran[line]++; }
#define RAN  count(__LINE__),
#define MAY  may[__LINE__+1]++;
#else
#include "prospero.h"
prospero_manifest("visits.json");
#define RAN
#define MAY
#endif
static volatile int zero, sum;
static inline void done(int *p) { sum ^= *p; }
#define OBJ  int __attribute((cleanup(done), unused))
__attribute((noinline)) static int put(int n, int line)
{
#ifdef NATIVE
    ran[line]++;
#endif
    sum += n + line;
    return sum & 15;
}
"""

TAIL = """\
static int run(void) { return f0(3+zero) + f1(6+zero) + f2(9+zero); }
#ifdef NATIVE
int main(void)
{
    run();
    for (int i = 0; i < 10000; i++) {
        if (ran[i] || may[i]) printf("%d %d %d\\n", i, ran[i], may[i]);
    }
}
#else
int prospero_tool(int len) { (void)len; run(); return prospero_reply("ok", 2); }
#endif
"""


class Program:
    def __init__(self, seed):
        self.r     = random.Random(seed)
        self.lines = HEAD.splitlines()
        self.names = 0
        helpers = []
        for i in range(3):
            self.put(0, f"static inline int h{i}(int x)")
            self.put(0, "{")
            how = self.r.random()
            if how < 0.3:       # it begins with a loop
                self.put(1, "while (x > 0) {")
                self.put(2, "put(x, __LINE__);  //@")
                self.put(2, "x -= 3;")
                self.put(1, "}")
            elif how < 0.45:
                self.put(1, f"for (int i = 0; i < {self.r.randint(2, 5)}; i++) {{")
                self.put(2, "put(i, __LINE__);  //@")
                self.put(1, "}")
            if how > 0.2:       # else that is all of it
                self.body(1, self.r.choice([1, 2]), helpers[:])
            self.put(1, "return x & 15;")
            self.put(0, "}")
            helpers.append(f"h{i}")
        for i in range(3):
            self.put(0, f"__attribute((noinline)) static int f{i}(int x)")
            self.put(0, "{")
            if not i:
                self.put(1, "put(x, __LINE__);  //@go")
            for _ in range(4):
                self.statement(1, 0, helpers)
            self.put(1, "return x & 15;")
            self.put(0, "}")
        self.text = "\n".join(self.lines) + "\n" + TAIL

    def put(self, depth, line):
        self.lines.append("    "*depth + line)

    def name(self):
        self.names += 1
        return f"v{self.names}"

    def cond(self):
        return self.r.choice(["x%3 == 1", "x > 4", "x & 1", f"x == {self.r.randrange(8)}",
                              "x*7%5 < 2"])

    def body(self, depth, loops, helpers):  # whether it has an object of its own
        has = self.r.random() < 0.25
        if has:
            self.put(depth, f"OBJ {self.name()} = x;")
        for _ in range(self.r.randint(1, 3)):
            self.statement(depth, loops, helpers)
        return has

    def simple(self, depth, helpers):
        how = self.r.random()
        if helpers and how < 0.42:
            self.put(depth, f"RAN x += {self.r.choice(helpers)}(x);  //@")
        elif how < 0.8:
            self.put(depth, "put(x, __LINE__);  //@")
        else:
            self.put(depth, "x = (x + put(x, __LINE__)) & 15;  //@")

    def statement(self, depth, loops, helpers):
        how = self.r.random()
        if depth>=4 or how<0.36:
            self.simple(depth, helpers)
        elif how < 0.6:
            self.branch(depth, loops, helpers)
        elif loops < 2:
            self.loop(depth, loops, helpers)
        else:
            self.put(depth, "put(x, __LINE__);  //@")

    def branch(self, depth, loops, helpers):
        self.put(depth, f"if (RAN {self.cond()}) {{  //@")
        has = self.body(depth+1, loops, helpers)
        if self.r.random() < 0.35:
            if has:
                self.put(depth+1, "MAY")
            self.put(depth, f"}} else if (RAN {self.cond()}) {{  //@")
            self.body(depth+1, loops, helpers)
        if self.r.random() < 0.4:
            self.put(depth, "} else {")
            self.body(depth+1, loops, helpers)
        self.put(depth, "}")

    def loop(self, depth, loops, helpers):
        v, n, how = self.name(), self.r.randint(2, 5), self.r.random()
        end = "}"
        if how < 0.5:
            self.put(depth, f"for (int {v} = {self.r.choice(['0', 'x&1', 'zero'])}; "
                            f"{v} < {n}; {v}++) {{")
        elif how < 0.75:
            self.put(depth, f"int {v} = {self.r.choice([str(n), 'x&3', 'zero'])};")
            self.put(depth, f"while ({v}-- > 0) {{")
        else:
            self.put(depth, f"int {v} = {n};")
            self.put(depth, "do {")
            end = f"}} while (--{v} > 0);"
        if self.r.random() < 0.25:  # one line is all of it
            self.put(depth+1, self.r.choice(
                [f"put({v}, __LINE__);  //@"] + [f"RAN x += {h}({v});  //@" for h in helpers]))
            self.put(depth, end)
            return
        if self.r.random() < 0.5:
            self.put(depth+1, f"x = (x + {v}) & 15;")
        self.body(depth+1, loops+1, helpers)
        if self.r.random() < 0.35:
            self.put(depth+1, f"if (RAN {self.cond()}) {{  //@")
            self.put(depth+2, self.r.choice(["break;", "continue;"]))
            self.put(depth+1, "}")
        if self.r.random() < 0.5:
            self.put(depth+1, "put(x, __LINE__);  //@")
        self.put(depth, end)


def clang():
    for c in [os.environ.get("CLANG"), "/opt/homebrew/opt/llvm/bin/clang",
              "/usr/local/opt/llvm/bin/clang"]:
        if c and pathlib.Path(c).exists():
            return c
    return shutil.which("clang") or sys.exit("debugvisits.py: no clang (set CLANG)")


def output(*args, **kw):
    p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, **kw)
    if p.returncode:
        raise RuntimeError(f"{' '.join(map(str, args))}: exit {p.returncode}\n{p.stderr[-2000:]}")
    return [line.split() for line in p.stdout.splitlines()]


# A verdict for each breakpoint of a program at a level by each prospero_test,
# and how many lines that never ran each had a step stop at.
def check(folder, cc, seed, level, tests):
    d = folder / f"{seed}-{level}"
    d.mkdir(parents=True)
    text = Program(seed).text
    (d / "g.c").write_text(text)
    (d / "visits.json").write_text(MANIFEST)
    output(cc, "-w", "-DNATIVE", "-O0", "-o", "native", "g.c", cwd=d)
    truth = {int(l): (int(n), int(n)+int(m)) for l, n, m in output(d / "native")}
    odd   = seed % 2
    output(cc, "--target=wasm64" if odd else "--target=wasm32", "-w", "-g", f"-O{level}",
           "-gdwarf-4" if odd else "-gdwarf-5", "-nostdlib", "-Wl,--no-entry", "--no-wasm-opt",
           f"-ffile-prefix-map={d}=/visits", "-fdebug-compilation-dir=/visits",
           "-I", ROOT / "plugins", "-I", d, "-o", "g.wasm", "g.c", cwd=d)
    marked = {i for i, line in enumerate(text.splitlines(), 1) if "//@" in line}
    all    = []
    for test in tests:
        verdicts, steps = {}, 0
        for what, line, *rest in output(test, "--visits", d / "g.wasm", d / "g.c", "/visits/g.c"):
            line   = int(line)
            lo, hi = truth.get(line, (0, 0))
            if what == "step":
                steps += line in marked and not hi
                continue
            at, n = map(int, rest)
            verdicts[line] = ("no code" if at!=line else "right"   if lo<=n<=hi else
                              "false"   if not hi   else "never"   if not n     else
                              "too few" if n<lo     else "too many", n, lo)
        if verdicts.keys() != marked:
            raise RuntimeError(f"{test} --visits: it left lines out")
        all.append((verdicts, steps))
    return all


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", default="0-12", help="A-B, up to but without B")
    ap.add_argument("--levels", default="0,g,2")
    ap.add_argument("--test", type=pathlib.Path, default=ROOT / "build/prospero_test")
    ap.add_argument("--against", type=pathlib.Path)
    ap.add_argument("--keep", type=pathlib.Path, help="leave the programs in this new folder")
    args   = ap.parse_args()
    lo, hi = map(int, args.seeds.split("-"))
    levels = args.levels.split(",")
    tests  = [t.resolve() for t in [args.test, args.against] if t]
    cc     = clang()
    failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        folder = args.keep.resolve() if args.keep else pathlib.Path(tmp).resolve()
        with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 4) * 3//4)) as pool:
            jobs = {(level, seed): pool.submit(check, folder, cc, seed, level, tests)
                    for level in levels for seed in range(lo, hi)}
            for level in levels:
                counts = [collections.Counter() for _ in tests]
                steps  = [0 for _ in tests]
                wrong, differ = [], []
                for seed in range(lo, hi):
                    got = jobs[level, seed].result()
                    for i, (verdicts, odd) in enumerate(got):
                        counts[i].update(v for v, _, _ in verdicts.values())
                        steps[i] += odd
                    for line, (v, n, want) in got[0][0].items():
                        where = f"seed {seed} -O{level} line {line}: {v}, {n} stops for {want}"
                        if v not in ("right", "no code"):
                            wrong.append(where)
                        if len(got)>1 and (v=="right") != (got[1][0][line][0]=="right"):
                            differ.append(f"{'better' if v=='right' else 'worse '} {where}, "
                                          f"was {got[1][0][line][0]}, {got[1][0][line][1]}")
                for i, test in enumerate(tests):
                    c     = counts[i]
                    coded = c.total() - c["no code"]
                    ok    = c["right"]>=FLOOR.get(level, 0.88)*coded and c["false"]<=FALSE*coded
                    print(f"-O{level}{' against' if i else ''}: "
                          f"{c['right']} of {coded} right ({100*c['right']/max(coded, 1):.1f}%), "
                          + ", ".join(f"{c[k]} {k}" for k in
                                      ["never", "false", "too few", "too many", "no code"])
                          + f"; steps stopped at {steps[i]} lines that never ran"
                          + ("" if ok or i else ": FAILED"))
                    failed += not ok and not i
                for line in differ or (wrong if level=="0" else []):
                    print(f"  {line}")
    return failed>0


if __name__ == "__main__":
    sys.exit(main())
