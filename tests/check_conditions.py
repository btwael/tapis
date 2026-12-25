#
# Copyright (c) 2022-2026 Wael-Amine Boutglay
#

"""Check C truth conversions through verification. Run with python3 tests/check_conditions.py build/tapis."""

import argparse
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tapis", type=Path)
    tapis = parser.parse_args().tapis.resolve(strict=True)

    with TemporaryDirectory() as directory:
        def check(name, body, expected="SAFE", declarations=""):
            source = Path(directory) / (name + ".c")
            source.write_text(f"{declarations}\nint main() {{ {body} return 0; }}\n")
            result = subprocess.run([tapis, "--sanity-check", source], capture_output=True, text=True, timeout=10)
            if result.returncode or result.stdout.splitlines()[-1:] != [expected]:
                raise SystemExit(f"{name} expected {expected}\n{result.stderr}\n{result.stdout[-1000:]}")
            print(name, expected)

        check("if_else", "int x; if(x) assert(x != 0); else assert(x == 0);")
        check("assert_exp_after_branch", """
            int b, x = 0;
            if(b) x = 1; else x = 2;
            assert_exp("(or (= x 1) (= x 2))");
        """)
        check("assume_exp_after_branch", """
            int b, x = 0;
            if(b) x = 1; else x = 2;
            assume_exp("(= x 2)");
            assert(!b);
        """)
        check("negative", "int x = -2; if(x) assert(0);", "UNSAFE")
        check("unsigned", "unsigned x; if(x) assert(x > 0);")
        check("while", "int i = -3; while(i) i++; assert(!i);")
        check("while_zero", "while(0) { assert(0); } assert(1);")
        check("while_postfix", "int i = 3; while(i--); assert(i == -1);")
        check("for", "int i; for(i = 3; i; i--) {} assert(i);", "UNSAFE")
        check("for_break", "int i = 0; for(; 1; i++) { if(i) break; } assert(i == 1);")
        check("do_once", "int i = 0; do { i++; } while(0); assert(i == 0);", "UNSAFE")
        check("do_guard", "int i = -3; do { ++i; } while(i); assert(!i);")
        check("do_break", "int i = 1; do { break; } while(i--); assert(i == 1);")

        # A skipped operand must leave its side effects out of the selected path.
        check("and_skip", "int x = 0, i = 0; if(x && i++) assert(0); assert(!i);")
        check("and_evaluate", "int x = -2, i = 0; if(x && ++i) assert(i == 1); else assert(0);")
        check("or_skip", "int x = -1, i = 0; if(x || i++) assert(!i); else assert(0);")
        check("or_evaluate", "int x = 0, i = 0; if(x || i++) assert(0); assert(i == 1);")
        check("conditional", "int x; int y = x ? 2 : 3; if(x) assert(y == 2); else assert(y == 3);")
        check("conditional_effects", """
            int x = -2, i = 0, j = 0;
            int y = x++ ? ++i : ++j;
            assert(x == -1 && i == 1 && !j && y == 1);
        """)

        check("assume", "int x; assume(x); assert(!!x == 1);")
        check("assume_negative", "assume(-2); assert(0);", "UNSAFE")
        check("assume_zero", "assume(0); assert(0);")
        check("logical_result", "int x = -3; int y = x && 7; int z = !x; assert(y == 1 && z == 0);")
        check("boolean_store", "int x = -3; const bool b = x; _Bool a[1]; a[0] = x; assert(b == 1 && a[0]);")
        check("boolean_update", "_Bool b = 0; if(b++) assert(0); assert(b);")
        check("boolean_length", "bool b = true; int a[b]; a[0] = 2; assert(a[0]);")
        check("logical_length", "int x = -3; int a[!!x]; a[0] = 2; assert(a[0]);")
        check("boolean_call", "assert(f(-2) && !f(0));", declarations="bool f(_Bool b) { return b; }")
        check("boolean_return", "assert(f(-2) && !f(0));", declarations="_Bool f(int x) { return x; }")
        check("quantified_assert", """
            int a[2]; a[0] = -1; a[1] = 0;
            for(int i = 0; i < 2; i++) assert(a[i]);
        """, "UNSAFE")
        check("quantified_assume", "int a[2]; for(int i = 0; i < 2; i++) assume(a[i]); assert(a[1] != 0);")
        check("quantified_lower_bound", "int x = -1; for(int i = !!x; i < 3; i++) assert(i);")
        check("quantified_formula", "int i; assert(_exists(i, i)); assert(_forall(i, _implies(i, i)));")


if __name__ == "__main__":
    main()
