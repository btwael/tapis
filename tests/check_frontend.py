#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Compile the Tapis C benchmarks and type-check the generated CHCs without solving.

Run with python3 tests/check_frontend.py build/tapis and the Z3 executable on PATH.
"""

import argparse
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


BENCHMARKS = Path(__file__).resolve().parents[1] / "benchmarking" / "tapis"


def compile_chcs(tapis, source):
    result = subprocess.run(
        [tapis, "--engine", "c2smt2", "--no-absint.perform", source],
        capture_output=True, text=True, timeout=30,
    )
    if result.returncode or "error:" in result.stderr:
        raise ValueError(result.stderr or f"Tapis exited with status {result.returncode}")

    lines = result.stdout.strip().splitlines()
    if not lines or lines[0] != "(set-logic HORN)" or lines[-1] != "(check-sat)":
        raise ValueError("Expected a complete SMT-LIB HORN script")

    # Pass only declarations, definitions and assertions. Never request a satisfiability check.
    lines.pop()
    if any(not line.startswith(("(declare-fun ", "(define-fun-rec ", "(assert ")) for line in lines[1:]):
        raise ValueError("Unexpected SMT-LIB command")
    text = "\n".join(lines) + "\n"
    if "(check-sat" in text:
        raise ValueError("Unexpected satisfiability check")
    parsed = subprocess.run(["z3", "-in"], input=text, capture_output=True, text=True, timeout=30)
    if parsed.returncode or parsed.stdout or parsed.stderr:
        raise ValueError(parsed.stdout + parsed.stderr)

    clauses = [line for line in lines if line.startswith("(assert ")]
    if not clauses or not any(re.search(r" false\)+$", clause) for clause in clauses):
        raise ValueError("No assertion violation clause")
    return clauses


def check_examples(tapis, directory):
    # Exercise control flow and bindings that the benchmark suite covers only indirectly.
    examples = [
        ("early_return", """
            int f(int x) { if (x < 0) return 1; return 2; }
            int main() { int x; int y = f(x); assert(y > 0); return 0; }
        """, 4, "(not (< |x@0| 0))"),
        ("break", """
            int main() { int i = 0; while (i < 1) { break; } assert(i >= 1); return 0; }
        """, 3, "(< |i@0| 1) (not (>= |i@0| 1))"),
        ("descending", """
            int main() { for (int k = 2; k >= 0; k--) assert(k >= 1); return 0; }
        """, 3, "(- |k@0| 1)"),
        ("array_argument", """
            void copy(int x[], int y[]) { y[0] = x[0]; }
            int main() { int x[5]; int y[3]; copy(x, y); assert(y[0] == x[0]); return 0; }
        """, 3, "(select |y@1| 0)"),
        ("scalar_argument", """
            void f(int x) { x = 1; }
            int main() { int x = 0; f(x); assert(x == 0); return 0; }
        """, 3, "(not (= |x@0| 0))"),
        ("specification", """
            int main() { int x; assert_exp("(exists ((j Int)) (= j x))"); return 0; }
        """, 1, "(exists ((j Int)) (= j |x@0|))"),
        ("prefix_sum", """
            int main() {
                int a[3]; a[1] = 4;
                assert_exp("(forall ((i Int)) (>= (sum a 0 i) 0))");
                return 0;
            }
        """, 1, "(ite (< i |a@1!size|) i |a@1!size|)"),
        ("count_range", """
            int main() {
                int a[3], l, u, v;
                assume_exp("(= (count a l u v) 0)");
                assert_exp("(= (count a u l v) 0)");
                return 0;
            }
        """, 1, "(ite (< |l@0| |u@0|) (- (!count.prefix"),
        ("prototype", """
            int f(int x);
            int f(int x) { return x; }
            int main() { int x = f(1); assert(x == 1); return 0; }
        """, 3, "(f@summary "),
        ("dependent_call", """
            void write(int a[]) { a[0] = 1; }
            void update(int a[]) { write(a); }
            int main() { int a[2]; update(a); assert(a[0] == 1); return 0; }
        """, 5, "(select |a@1| 0)"),
        ("short_circuit", """
            bool f(int a[]) { a[0] = 1; return true; }
            int main() { bool b; int a[2]; if (b && f(a)) assert(a[0] == 1); return 0; }
        """, 3, "(select |a@1| 0)"),
    ]
    for name, program, count, fragment in examples:
        source = directory / (name + ".c")
        source.write_text(program)
        clauses = compile_chcs(tapis, source)
        if len(clauses) != count or not any(fragment in clause for clause in clauses):
            raise ValueError(f"{name} produced unexpected clauses\n" + "\n".join(clauses))
    return len(examples)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)
    files = sorted(BENCHMARKS.rglob("*.c"))
    if not files:
        raise SystemExit(f"No C benchmarks found in {BENCHMARKS}")
    total = 0
    for source in files:
        try:
            total += len(compile_chcs(tapis, source))
        except ValueError as error:
            raise SystemExit(f"{source}: {error}") from error
    print(f"{len(files)} benchmarks, {total} clauses")
    with TemporaryDirectory() as directory:
        count = check_examples(tapis, Path(directory))
        print(f"{count} focused frontend checks passed")


if __name__ == "__main__":
    main()
