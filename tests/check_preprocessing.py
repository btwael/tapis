#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Check pass selection, early verification and lifting through the Tapis CLI."""

import argparse
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


DEFAULT_PASSES = ["analysis.boolean-correspondence", "preprocessing.boolean-relations",
                  "preprocessing.acyclic-predicate-elimination"]
FACTORING = "--preprocessing.shared-predicate-factoring"


def run(tapis, source, *options):
    result = subprocess.run([tapis, "--trace-passes", *options, source],
                            capture_output=True, text=True, timeout=10)
    if result.returncode:
        raise AssertionError(f"{options} failed\n{result.stderr}\n{result.stdout[-1000:]}")
    passes = re.findall(r"^([a-z-]+)  \d+ predicates,", result.stderr, re.MULTILINE)
    return result.stdout.splitlines(), result.stderr, passes


def check_solution(tapis, source, early, sanity_check):
    options = [] if early else ["--no-absint.early-check", FACTORING]
    if sanity_check:
        options.append("--sanity-check")
    lines, trace, passes = run(tapis, source, "--print-invs", *options)
    if lines[-1:] != ["SAFE"]:
        raise AssertionError(f"Missing solution\n{trace}")
    if ("Validated the original clauses" in trace) != sanity_check:
        raise AssertionError(f"Unexpected solution validation with {options}\n{trace}")
    if ("Certified invariants discharge all queries" in trace) != early:
        raise AssertionError(f"Unexpected early result\n{trace}")
    if early:
        if passes[-1:] != ["absint"]:
            raise AssertionError(f"Processing continued after the early proof\n{trace}")
    else:
        required = [flag.split(".")[1] for flag in DEFAULT_PASSES]
        for name in required + ["shared-predicate-factoring", "invariant-strengthening", "predicate-argument-merging"]:
            if name not in passes:
                raise AssertionError(f"Missing {name}\n{trace}")
    for symbol in ("main@pre", "main@summary", "!inv0"):
        if not any(line.startswith(symbol + ": ") for line in lines):
            raise AssertionError(f"Missing original predicate {symbol}")
    invariant = next(line for line in lines if line.startswith("!inv0: "))
    if "i@0" not in invariant or "j@0" not in invariant:
        raise AssertionError(f"Missing a reconstructed argument in {invariant}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)
    with TemporaryDirectory() as temporary:
        source = Path(temporary) / "equal.c"
        source.write_text("""
            int main() {
              int n;
              assume(n > 0);
              int i = 0, j = 0;
              while(i < n) { i++; j++; }
              assert(i == j);
              return 0;
            }
        """)
        for early in (True, False):
            for sanity_check in (False, True):
                check_solution(tapis, source, early, sanity_check)
        for disabled in [None, *DEFAULT_PASSES]:
            options = [] if disabled is None else ["--no-" + disabled]
            lines, trace, passes = run(tapis, source, "--engine", "info", *options)
            if "shared-predicate-factoring" in passes or {"SAFE", "UNSAFE", "UNKNOWN"}.intersection(lines):
                raise AssertionError(f"Unexpected inspection result\n{trace}")
            for flag in DEFAULT_PASSES:
                if (flag.split(".")[1] in passes) != (flag != disabled):
                    raise AssertionError(f"Unexpected pass selection with {options}\n{trace}")
        lines, trace, passes = run(tapis, source, "--engine=c2smt2", FACTORING)
        if passes != ["predicate-pruning"] or lines[-1:] != ["(check-sat)"]:
            raise AssertionError(f"Unexpected export passes\n{trace}")
        source.write_text("int main() { assert(0 == 1); return 0; }")
        lines, trace, _ = run(tapis, source, FACTORING)
        if lines[-1:] != ["UNSAFE"]:
            raise AssertionError(f"Missed a predicate-free violation\n{trace}")
    print("Preprocessing, early proof, reconstruction and predicate-free query checks passed")


if __name__ == "__main__":
    main()
