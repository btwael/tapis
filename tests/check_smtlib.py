#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Check native array verification and C-to-SMT-LIB round trips.

Run with python3 tests/check_smtlib.py build/tapis.
"""

import argparse
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


BENCHMARKS = Path(__file__).resolve().parents[1] / "benchmarking" / "tapis"


def verify(tapis, source, mode, indices, *flags, expected="SAFE"):
    result = subprocess.run(
        [tapis, "--sanity-check", "--trace-passes", "--print-invs",
         "--quantification", mode, "--ice.learner.index_domains", indices, *flags, source],
        capture_output=True, text=True, timeout=15,
    )
    lines = result.stdout.splitlines()
    if result.returncode or not lines or lines[-1] != expected:
        raise SystemExit(f"{source.name} expected {expected}, exit {result.returncode}\n"
                         f"{result.stderr}\n{result.stdout[-1000:]}")
    if expected == "SAFE" and "Validated the original clauses" not in result.stderr:
        raise SystemExit(f"{source.name} missing validation")
    print(f"{source.name} {expected}")
    return "\n".join(lines[:-1])


def check_exports(tapis, directory):
    cases = [
        ("tapis-bench/iterative/array-init-0-fwd.c", "forall", 1, "int.le", "int.interval", "SAFE"),
        ("existential/iterative/array-find-fwd.c", "exists", 1, "int.le+int.interval", "int.eq", "SAFE"),
        ("sv-comp/array-examples/standard_copy1_ground-2.c", "forall", 2, "int.interval", "int.interval", "UNSAFE"),
    ]
    for path, mode, count, indices, data, expected in cases:
        program = BENCHMARKS / path
        source = directory / (program.stem + ".smt2")
        exported = subprocess.run(
            [tapis, "--engine", "c2smt2", program],
            check=True, capture_output=True, text=True, timeout=15,
        )
        if "(Array Int Int)" not in exported.stdout or "SizedArray" in exported.stdout:
            raise SystemExit(f"{program.name} expected a native array export")
        source.write_text(exported.stdout)
        verify(tapis, source, mode, indices, "--ice.learner.data_domains", data,
               "--absint-domain", "oct", "--qdt.quantifiers", str(count),
               "--no-ice.learner.attr_from_program", expected=expected)


def check_properties(tapis, directory):
    # Keep inv recursive so that preprocessing cannot inline the definition.
    cases = [
        ("forall", "a", "(select a (- 100))"),
        ("exists", "a", "(select a 100)"),
        ("forall&exists", "ab", "(and (forall ((i Int)) (select a i)) (exists ((j Int)) (select b j)))"),
        ("forall|exists", "ab", "(or (forall ((i Int)) (select a i)) (exists ((j Int)) (select b j)))"),
    ]
    for mode, names, prop in cases:
        source = directory / (mode + ".smtlib")
        sorts = " ".join("(Array Int Bool)" for _ in names)
        variables = " ".join(f"({name} (Array Int Bool))" for name in names)
        inv = f"(inv {' '.join(names)})"
        source.write_text(f"""(set-logic HORN)
(declare-fun inv ({sorts}) Bool)
(assert (forall ({variables}) (=> {prop} {inv})))
(assert (forall ({variables}) (=> {inv} {inv})))
(assert (forall ({variables}) (=> {inv} {prop})))
(check-sat)
""")
        verify(tapis, source, mode, "int.eq" if len(names) == 1 else "empty")


def check_nested(tapis, directory):
    # With no index tests, distinguishing constant arrays from nonconstant
    # arrays requires comparing two reads. Reverse the labels for the dual.
    constant = ["off", "on"]
    nonconstant = ["(store off (- 17) true)"]
    for mode, positive, negative in [
        ("forall.exists", nonconstant, constant),
        ("exists.forall", constant, nonconstant),
    ]:
        source = directory / (mode + ".smt2")
        facts = [f"(assert (inv {term}))" for term in positive]
        queries = [f"(assert (not (inv {term})))" for term in negative]
        source.write_text("""(set-logic HORN)
(define-fun off () (Array Int Bool) ((as const (Array Int Bool)) false))
(define-fun on () (Array Int Bool) ((as const (Array Int Bool)) true))
(declare-fun inv ((Array Int Bool)) Bool)
(assert (forall ((a (Array Int Bool))) (=> (inv a) (inv a))))
""" + "\n".join(facts + queries) + "\n(check-sat)\n")
        invariant = verify(tapis, source, mode, "empty")
        outer, inner = mode.split(".")
        if f"({inner} " not in invariant.partition(f"({outer} ")[2]:
            raise SystemExit(f"{source.name} expected {mode} in {invariant}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)
    with TemporaryDirectory() as directory:
        check_exports(tapis, Path(directory))
        check_properties(tapis, Path(directory))
        check_nested(tapis, Path(directory))


if __name__ == "__main__":
    main()
