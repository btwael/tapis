#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Check diagramization and automatic quantifier refinement through the Tapis CLI.

Run with python3 tests/check_diagramization.py build/tapis.
"""

import argparse
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


def check(tapis, directory, name, setup, assertions, expected, binders, quantification=None):
    # The loop forces a learned invariant while preserving the input values.
    source = directory / (name + ".c")
    source.write_text(f"""
        int main() {{
          {setup}
          bool again;
          while(again) {{ again = false; }}
          {assertions}
          return 0;
        }}
    """)
    options = ["--quantification", quantification] if quantification else []
    result = subprocess.run(
        [tapis, *options, "--sanity-check", "--print-invs", "--qdt.quantifiers", "1",
         "--ice.learner.index_domains", "ub", "--ice.learner.data_domains", "int+ub",
         "--no-ice.learner.attr_from_program", "--no-ice.learner.attr_from_spec", source],
        capture_output=True, text=True, timeout=10,
    )
    lines = result.stdout.splitlines()
    if result.returncode or not lines or lines[-1] != expected:
        raise SystemExit(f"{name} expected {expected}, exit {result.returncode}\n"
                         f"{result.stderr}\n{result.stdout[-1000:]}")
    if expected == "SAFE":
        # Inspect the final invariant in both debug and release builds.
        if len(lines) < 2 or not lines[-2].startswith("!inv"):
            raise SystemExit(f"{name} missing invariant")
        invariant = lines[-2]
        mixed = quantification in ("forall&exists", "forall|exists")
        kinds = ["forall", "exists"] if mixed else [quantification or "forall"]
        if binders and any(f"({kind} " not in invariant for kind in kinds):
            raise SystemExit(f"{name} unexpected quantifier in {invariant}")
        # Separate quantifiers may reuse the same bound name in disjoint scopes.
        indices = re.findall(r"\(([^()\s]+) Int\)", invariant)
        if len(indices) != binders or (not mixed and len(set(indices)) != binders):
            raise SystemExit(f"{name} expected {binders} bound indices in {invariant}")
    print(f"{name} {expected}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)
    with TemporaryDirectory() as temporary:
        directory = Path(temporary)
        check(tapis, directory, "scalar", "bool p; assume(p);", "assert(p);", "SAFE", 0)
        check(tapis, directory, "single_index",
              "int a[2]; assume(a[0] == 0); assume(a[1] == 0);",
              "assert(a[0] == 0); assert(a[1] == 0);", "SAFE", 1)

        # Equality of two arbitrary cells requires a second index. The learner
        # must re-project previous counterexamples when it adds this index.
        check(tapis, directory, "refinement",
              "int a[2]; assume(a[0] == a[1]);", "assert(a[0] == a[1]);", "SAFE", 2)

        # After refinement the index order is interleaved across the arrays.
        # The singleton array must have an independent index bound.
        check(tapis, directory, "two_arrays",
              "int a[2]; int c[1]; assume(a[0] == a[1]); assume(c[0] == 0);",
              "assert(a[0] == a[1]); assert(c[0] == 0);", "SAFE", 4)
        check(tapis, directory, "inconsistent",
              "int a[2];", "assert(a[0] == a[1]);", "UNSAFE", None)
        check(tapis, directory, "witness",
              "int a[2]; assume(a[0] == 0 || a[1] == 0);",
              "assert(a[0] == 0 || a[1] == 0);", "SAFE", 1, "exists")
        check(tapis, directory, "missing_witness",
              "int a[2]; assume(a[0] == 1 && a[1] == 1);",
              "assert(a[0] == 0 || a[1] == 0);", "UNSAFE", None, "exists")

        # A maximum must be attained as well as being an upper bound.
        maximum = "(a[0] <= 1 && a[1] <= 1 && (a[0] == 1 || a[1] == 1))"
        for name, mode, condition in (("conjunction", "forall&exists", maximum),
                                      ("disjunction", "forall|exists", "!" + maximum)):
            check(tapis, directory, name, f"int a[2]; assume({condition});",
                  f"assert({condition});", "SAFE", 2, mode)
            check(tapis, directory, name + "_violation", "int a[2];",
                  f"assert({condition});", "UNSAFE", None, mode)
        check(tapis, directory, "mixed_scalar", "bool p; assume(p);", "assert(p);", "SAFE", 0, "forall&exists")

        invalid = subprocess.run([tapis, "--quantification=fe", directory / "scalar.c"],
                                 capture_output=True, text=True, timeout=10)
        if not invalid.returncode or "for --quantification" not in invalid.stderr:
            raise SystemExit("Accepted an unsupported quantifier prefix")


if __name__ == "__main__":
    main()
