#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Check aggregate invariant synthesis and validation through the Tapis CLI.

Run with python3 tests/check_aggregation.py build/tapis.
"""

import argparse
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


BENCHMARKS = Path(__file__).resolve().parents[1] / "benchmarking/tapis/aggregation/iterative"


def check(tapis, source, aggregation, expected, quantification="none", **observations):
    result = subprocess.run(
        [tapis, "--sanity-check", "--print-invs", "--quantification", quantification,
         "--aggregation", aggregation, source],
        capture_output=True, text=True, timeout=10,
    )
    lines = result.stdout.splitlines()
    if result.returncode or not lines or lines[-1] != expected:
        raise SystemExit(f"{source.name} expected {expected}, exit {result.returncode}\n"
                         f"{result.stderr}\n{result.stdout[-1000:]}")
    if expected == "SAFE":
        # Inspect the learned invariant, excluding the input assertions in debug traces.
        if len(lines) < 2 or not lines[-2].startswith("!inv"):
            raise SystemExit(f"{source.name} missing invariant")
        invariant = lines[-2]
        terms = set(re.findall(r"\(SizedArray\.(sum|count) ([^@()\s]+)", invariant))
        if terms != set(observations.items()):
            raise SystemExit(f"{source.name} unexpected aggregates in {invariant}")
        if quantification == "none":
            if re.search(r"\((forall|exists)\b", invariant):
                raise SystemExit(f"{source.name} unexpected quantifier in {invariant}")
        else:
            binder = re.search(r"\(forall \(\(([^()\s]+) Int\)", invariant)
            if not binder or not re.search(r"\(SizedArray\.sum \S+ 0 " + re.escape(binder[1]) + r"\)", invariant):
                raise SystemExit(f"{source.name} expected a quantified prefix in {invariant}")
    print(f"{source.name} {expected}")


def check_filters(tapis, directory):
    source = directory / "filters.c"
    source.write_text("""
        int main() {
          int a[2], b[2];
          assume_exp("(= (sum a 0 2) (count b 0 2 0))");
          bool again;
          while(again) { again = false; }
          assert_exp("(and (= (sum a (- 2) 4) (count b (- 1) 3 0)) "
                     "(= (sum a 2 0) 0) (= (count b 2 0 0) 0))");
          return 0;
        }
    """)
    check(tapis, source, "sum[a],count[b]", "SAFE", sum="a", count="b")

    for mode in ("", "average", "sum,", "sum|count", "sum,sum", "sum[]", "count[a,]", "sum[a,a]",
                 "sum[a", "sum[a][b]", "sum[a],count[missing]", "count[again]"):
        result = subprocess.run(
            [tapis, "--quantification", "none", f"--aggregation={mode}", source],
            capture_output=True, text=True, timeout=10,
        )
        if not result.returncode or "for --aggregation" not in result.stderr:
            raise SystemExit(f"Expected rejection of invalid aggregation {mode!r}\n{result.stderr}")
    print("Invalid aggregation options rejected")


def check_specification(tapis, directory):
    source = directory / "local.c"
    source.write_text("""
        int main() {
          int a[2];
          a[0] = -3; a[1] = 0;
          assert_exp("(and (= (sum a (- 1) 3) (- 3)) (= (count a (- 1) 3 0) 1))");
          return 0;
        }
    """)
    # Specifications are always active. Local arrays can also be named in
    # filters, even when there is no loop predicate to learn.
    for options in ([], ["--aggregation", "sum[a],count[a]"]):
        result = subprocess.run([tapis, "--sanity-check", *options, source],
                                capture_output=True, text=True, timeout=10)
        if result.returncode or result.stdout.splitlines()[-1:] != ["SAFE"]:
            raise SystemExit(f"Failed to check local aggregates with {options}\n{result.stderr}")
    print("Local aggregate specifications passed")


def check_endpoints(tapis, directory):
    source = directory / "shift.c"
    for operator, initial, step, target in (
        ("sum", "int total = a[0];", "total = total + a[i];", ""),
        ("count", "int total = 0; if(a[0] == 0) ++total;", "if(a[i] == 0) ++total;", " 0"),
    ):
        source.write_text(f"""
            int main() {{
              int n;
              assume(n > 0);
              int a[n];
              int i = 0;
              {initial}
              while(i + 1 < n) {{
                ++i;
                {step}
              }}
              assert_exp("(= total ({operator} a 0 n{target}))");
              return 0;
            }}
        """)
        # These domains omit difference equalities. The learner must still
        # discover the shifted endpoint and eliminate it during lifting.
        result = subprocess.run(
            [tapis, "--sanity-check", "--print-invs", "--quantification", "none", "--aggregation", operator,
             "--ice.learner.index_domains", "int.le+int.interval", "--ice.learner.data_domains", "int.eq+int.interval",
             "--absint-domain", "oct", source],
            capture_output=True, text=True, timeout=15,
        )
        lines = result.stdout.splitlines()
        term = f"(SizedArray.{operator} a@0 0 (+ i@0 1){target})"
        if result.returncode or len(lines) < 2 or lines[-1] != "SAFE" or term not in lines[-2] or "!q!" in lines[-2]:
            raise SystemExit(f"Failed to eliminate {operator} endpoint\n{result.stderr}\n{result.stdout[-1000:]}")
        print(f"{operator} with q = i + 1 passed")

    args = [tapis, "--engine", "info", "--stats", "--aggregation", "count", "--quantification", "none"]
    for width in (0, 1, 2):
        run = subprocess.run([*args, "--qdt.aggregators", str(width), source], check=True,
                             text=True, capture_output=True, timeout=10)
        if ("endpoints per array" in run.stdout) != bool(width) or (
                width and f"endpoints per array = {width}" not in run.stdout):
            raise SystemExit(f"Unexpected endpoint width in {run.stdout}")
    for option in ("--qdt.aggregators=-1", "--qdt.aggregators=x", "--qdt.aggregation-scope=invalid"):
        if not subprocess.run([*args, option, source], capture_output=True, timeout=10).returncode:
            raise SystemExit(f"Expected rejection of {option}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)
    check(tapis, BENCHMARKS / "array-sum-fwd.c", "sum", "SAFE", sum="array")
    check(tapis, BENCHMARKS / "array-sum-range-unsafe.c", "sum", "UNSAFE")
    check(tapis, BENCHMARKS / "array-count-zero.c", "count", "SAFE", count="array")
    check(tapis, BENCHMARKS / "array-count-first-unsafe.c", "count", "UNSAFE")
    check(tapis, BENCHMARKS / "array-sum-count.c", "sum,count", "SAFE", sum="array", count="array")
    check(tapis, BENCHMARKS / "array-prefix-sum-fwd.c", "sum[source]", "SAFE", "none&forall[prefix]", sum="source")
    with TemporaryDirectory() as temporary:
        check_filters(tapis, Path(temporary))
        check_specification(tapis, Path(temporary))
        check_endpoints(tapis, Path(temporary))


if __name__ == "__main__":
    main()
