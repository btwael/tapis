#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Check equality projection and quantifier refinement through the Tapis CLI."""

import argparse
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


def run(tapis, source, *options):
    result = subprocess.run([tapis, *options, source], capture_output=True, text=True, timeout=10)
    if result.returncode:
        raise AssertionError(f"{source.name} exited with {result.returncode}\n"
                             f"{result.stderr}\n{result.stdout[-1000:]}")
    return result.stdout.splitlines()


def dimensions(tapis, source, *options):
    lines = run(tapis, source, "--engine", "info", "--stats", *options)
    if any(line in ("SAFE", "UNSAFE", "UNKNOWN") for line in lines):
        raise AssertionError("Inspection unexpectedly ran verification")
    return [line for line in lines if line.startswith("Dimensions ")]


def check_lengths(tapis):
    root = Path(__file__).resolve().parents[1]
    source = root / "benchmarking/tapis/tapis-bench/rec/array-init-0-fwd-rec.c"
    for domain in ("oct", "polka"):
        rows = dimensions(tapis, source, "--absint-domain", domain)
        if rows != [
            "Dimensions rec_init_0@pre: 5 -> 4 [size(array) = N]",
            "Dimensions rec_init_0@summary: 6 -> 4 [size(.array) = N] [size(array) = N]",
        ]:
            raise AssertionError(f"Expected three projected array lengths with {domain}, got {rows}")
    for options in (("--absint-domain", "box"), ("--no-absint.perform",), ("--no-diagramization.equality",)):
        rows = dimensions(tapis, source, *options)
        if rows != ["Dimensions rec_init_0@pre: 5 -> 5", "Dimensions rec_init_0@summary: 6 -> 6"]:
            raise AssertionError(f"Unexpected projection with {options}, got {rows}")
    print("Recursive array length and disabled projection checks passed")


def check_scalars(tapis, directory):
    cases = [
        ("equal", 0, "j++;", "i == j", "3 -> 2 [j = i]", "SAFE"),
        ("violation", 0, "j++;", "i < j", "3 -> 2 [j = i]", "UNSAFE"),
        ("offset", 1, "j++;", "i < j", "3 -> 3", "SAFE"),
        ("diverging", 0, "", "i == j", "3 -> 3", "UNSAFE"),
    ]
    for name, initial, update, assertion, shape, expected in cases:
        source = directory / (name + ".c")
        source.write_text(f"""
            int main() {{
              int n;
              assume(n > 0);
              int i = 0;
              int j = {initial};
              while(i < n) {{ i++; {update} }}
              assert({assertion});
              return 0;
            }}
        """)
        # Exercise view projection independently of the earlier signature reduction.
        rows = dimensions(tapis, source, "--no-preprocessing.predicate-argument-merging")
        if len(rows) != 1 or not rows[0].endswith(shape):
            raise AssertionError(f"{name} expected {shape}, got {rows}")
        merged = dimensions(tapis, source)
        expected_shape = "2 -> 2" if name in ("equal", "violation") else shape
        if len(merged) != 1 or not merged[0].endswith(expected_shape):
            raise AssertionError(f"{name} expected merged dimensions {expected_shape}, got {merged}")
        for options in ((), ("--no-diagramization.equality",), ("--no-preprocessing.predicate-argument-merging",)):
            lines = run(tapis, source, *options)
            if not lines or lines[-1] != expected:
                raise AssertionError(f"{name} expected {expected}, got {lines[-1:]}")
        print(name, expected)


def check_refinement(tapis, directory):
    source = directory / "refine.c"
    source.write_text("""
        int main() {
          int a[2];
          assume(a[0] == a[1]);
          bool again;
          int i = 0;
          int j = 0;
          while(again) { i++; j++; again = false; }
          assert(i == j);
          assert(a[0] == a[1]);
          return 0;
        }
    """)
    rows = dimensions(tapis, source, "--no-preprocessing.predicate-argument-merging")
    if len(rows) != 1 or not rows[0].endswith("6 -> 5 [j = i]"):
        raise AssertionError(f"Missing scalar projection in refinement case, got {rows}")
    lines = run(tapis, source, "--print-invs", "--qdt.quantifiers", "1",
                "--ice.learner.index_domains", "ub", "--ice.learner.data_domains", "int+ub",
                "--no-ice.learner.attr_from_program", "--no-ice.learner.attr_from_spec")
    if len(lines) < 2 or lines[-1] != "SAFE" or len(set(re.findall(r"\(([^()\s]+) Int\)", lines[-2]))) != 2:
        raise AssertionError(f"Expected a safe invariant with two quantified indices, got {lines[-2:]}")
    print("Refinement with a projected scalar passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)
    check_lengths(tapis)
    with TemporaryDirectory() as temporary:
        check_scalars(tapis, Path(temporary))
        check_refinement(tapis, Path(temporary))


if __name__ == "__main__":
    main()
