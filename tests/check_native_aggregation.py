#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Check native sum and count through the Tapis CLI.

Run with python3 tests/check_native_aggregation.py build/tapis.
"""

import argparse
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


BENCHMARKS = Path(__file__).resolve().parents[1] / "benchmarking/tapis/aggregation/iterative"


def verify(tapis, source, expected, *args):
    result = subprocess.run(
        [tapis, "--sanity-check", "--trace-passes", "--print-invs", "--stats",
         "--quantification", "none", *args, source],
        capture_output=True, text=True, timeout=15,
    )
    lines = result.stdout.splitlines()
    if result.returncode or not lines or lines[-1] != expected:
        raise SystemExit(f"{source.name} expected {expected}, exit {result.returncode}\n"
                         f"{result.stderr[-1000:]}\n{result.stdout[-1000:]}")
    if expected == "SAFE" and "Validated the original clauses" not in result.stderr:
        raise SystemExit(f"{source.name} missing validation")
    print(f"{source.name} {expected}")
    return lines[-2] if len(lines) > 1 else ""


def check_semantics(tapis, directory):
    cases = [
        ("signed", "SAFE", """
            (forall ((a (Array Int Int)))
              (= (sum a (- 2) 1) (+ (select a (- 2)) (select a (- 1)) (select a 0))))
        """),
        ("constant", "SAFE", """
            (let ((a (store ((as const (Array Int Int)) 2) (- 1) 7)))
              (and (= (sum a (- 3) 2) 15) (= (count a (- 3) 2 2) 4)
                   (= (sum a 5 2) 0) (= (count a (- 3) (- 3) 2) 0)))
        """),
        ("store", "SAFE", """
            (forall ((a (Array Int Int)) (l Int) (u Int) (i Int) (v Int))
              (=> (and (<= l i) (< i u))
                  (= (sum (store a i v) l u) (+ (sum a l u) (- v (select a i))))))
        """),
        ("uniform", "SAFE", """
            (forall ((a (Array Int Int)) (l Int) (u Int) (x Int))
              (=> (and (<= l u) (forall ((k Int)) (=> (and (<= l k) (< k u)) (= (select a k) x))))
                  (= (sum a l u) (* x (- u l)))))
        """),
        ("extensional", "SAFE", """
            (forall ((a (Array Int Int)) (b (Array Int Int)) (l Int) (u Int) (v Int))
              (=> (forall ((k Int)) (=> (and (<= l k) (< k u)) (= (select a k) (select b k))))
                  (= (count a l u v) (count b l u v))))
        """),
        ("split", "SAFE", """
            (forall ((a (Array Int Int)) (l Int) (m Int) (u Int))
              (=> (and (<= l m) (<= m u)) (= (sum a l u) (+ (sum a l m) (sum a m u)))))
        """),
        ("unreachable_sum", "UNSAFE", """
            (forall ((a (Array Int Int))) (exists ((q Int)) (= (sum a 0 q) 13)))
        """),
        ("unbounded_count", "UNSAFE", """
            (forall ((a (Array Int Int))) (=> (exists ((q Int)) (= (count a 0 q 1) 2)) false))
        """),
    ]
    for name, expected, formula in cases:
        source = directory / (name + ".smt2")
        source.write_text(f"(set-logic HORN)\n(assert {formula})\n(check-sat)\n")
        verify(tapis, source, expected, "--no-absint.perform")


def check_learning(tapis, directory):
    # The first hypothesis can ignore the argument of inv. The extracted
    # fact must still contain 6, even though no variable has array sort.
    source = directory / "argument.smt2"
    source.write_text("""(set-logic HORN)
(declare-fun inv (Int) Bool)
(assert (inv (sum ((as const (Array Int Int)) 2) (- 2) 1)))
(assert (forall ((x Int)) (=> (inv x) (inv x))))
(assert (not (inv 0)))
(check-sat)
""")
    verify(tapis, source, "SAFE", "--no-absint.perform")

    # Without a scalar parameter, the learner has to introduce its own cut.
    source = directory / "endpoint.smt2"
    source.write_text("""(set-logic HORN)
(declare-fun inv ((Array Int Int)) Bool)
(assert (inv ((as const (Array Int Int)) 1)))
(assert (forall ((a (Array Int Int))) (=> (inv a) (inv a))))
(assert (not (inv ((as const (Array Int Int)) 0))))
(check-sat)
""")
    invariant = verify(tapis, source, "SAFE", "--aggregation", "sum", "--no-absint.perform")
    if "(exists " not in invariant or "(sum " not in invariant:
        raise SystemExit(f"Expected an existentially quantified sum in {invariant}")


def check_exports(tapis, directory):
    # A negative swap index can change the count inside the array.
    # Both indices are unsigned in C, even though their SMT sort is Int.
    swap = subprocess.run(
        [tapis, "--engine", "c2smt2", BENCHMARKS / "array-count-swap.c"],
        capture_output=True, text=True, check=True, timeout=15,
    )
    initial = next(line for line in swap.stdout.splitlines() if line.startswith("(assert "))
    for index in ("left", "right"):
        if f"(>= |{index}@0| 0)" not in initial:
            raise SystemExit(f"Missing unsigned bound for {index} in the initial clause")

    for name, operators in [("array-sum-fwd", "sum"), ("array-count-zero", "count"),
                            ("array-sum-count", "sum,count"), ("array-sum-cancel-unsafe", "sum")]:
        source = directory / (name + ".smt2")
        export = subprocess.run(
            [tapis, "--engine", "c2smt2", BENCHMARKS / (name + ".c")],
            capture_output=True, text=True, check=True, timeout=15,
        )
        source.write_text(export.stdout)
        verdict = "UNSAFE" if name.endswith("-unsafe") else "SAFE"
        invariant = verify(tapis, source, verdict, "--aggregation", operators,
                           "--ice.learner.index_domains", "int.le+int.interval",
                           "--ice.learner.data_domains", "int.eq+int.interval")
        if verdict == "SAFE" and any(f"({op} " not in invariant for op in operators.split(",")):
            raise SystemExit(f"Expected {operators} in {invariant}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)
    with TemporaryDirectory() as directory:
        check_semantics(tapis, Path(directory))
        check_learning(tapis, Path(directory))
        check_exports(tapis, Path(directory))


if __name__ == "__main__":
    main()
