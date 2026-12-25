# Tapis
Tapis is a data-driven verification tool for iterative and recursive array-manipulating programs (with parametric size), based on the method presented in the CAV'25 paper _Data-driven Verification of Procedural Programs with Integer Arrays_.
This repository also includes all the benchmarks and scripts used in the experimental study presented in the paper.

> [!important]
> For the version used in our CAV'25 paper, check out this branch '[artifact/cav-25](https://github.com/btwael/tapis/tree/artifact/cav-25)'

**Table of content:**
 - [Overview](#overview)
 - [Installation](#installation)
   - [Dependencies](#dependencies)
   - [Build from source](#build)
 - [Usage](#usage)
 - [Contact](#contact)
 - [License](#license)

<a id="overview"></a>
## Overview

To illustrate Tapis's usage, consider the following program (available in `./benchmarking/tapis/tapis-bench/iterative/array-bubble-sort-fwd.c`), which performs a **bubble sort** and verifies that the output array is sorted.

```c
int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];

  //*-- computation
  bool swapped = true;
  while(swapped) {
    swapped = false;
    unsigned int i = 1;
    while(i < N) {
      if(array[i - 1] > array[i]) {
        int tmp = array[i];
        array[i] = array[i - 1];
        array[i - 1] = tmp;
        swapped = true;
      }
      i++;
    }
  }

  //*-- postcondition
  for(unsigned int k = 0; k < N - 1; k++) {
    for(unsigned int l = k + 1; l < N; l++) {
      assert(array[k] <= array[l]);
    }
  }

  return 0;
}
```

The nested `for` loops express a **universal assertion** over all pairs of indices `k < l`, ensuring that `array[k] <= array[l]`. This verifies that the array is sorted in non-decreasing order after the computation.

Tapis interprets such `for` loops as universally quantified assertions and attempts to prove them for all admissible values of `k` and `l`.

To verify the program above using Tapis, run the following command from the root of your build directory:

```bash
time ./tapis ../benchmarking/tapis/tapis-bench/iterative/array-bubble-sort-fwd.c
```

By default, Tapis begins verification using a single universally quantified variable. In this case, that’s insufficient to prove the correctness of the bubble sort, so Tapis will automatically increase the number of quantifiers to two before printing `SAFE`, indicating that the program satisfies its specification.

The `time` command is used to measure the verification duration.

You can speed up the process by directly specifying the required number of quantifier variables:

```bash
time ./tapis --qdt.quantifiers 2 ../benchmarking/tapis/tapis-bench/iterative/array-bubble-sort-fwd.c
```

This avoids the need for incremental adjustment and may reduce verification time.

If you also want to print the inferred loop invariants and procedure pre-/post-conditions, add the `--print-invs` option:

```bash
time ./tapis --qdt.quantifiers 2 --print-invs ../benchmarking/tapis/tapis-bench/iterative/array-bubble-sort-fwd.c
```


<a id="installation"></a>
## Installation

<a id="dependencies"></a>
### Dependencies
To build Tapis, the following dependencies are required:

- A C++ compiler with C++17 and C++23 support
- CMake (3.31 or newer)
- GNU Make
- Git and network access to fetch APRON during the first build
- GMP and MPFR (including their C++ library)
- [Z3](https://github.com/Z3Prover/z3/releases/tag/z3-4.13.4), preferably version 4.13.4  
- LLVM (tested under versions: 13 and v23), including Clang

<a id="build"></a>
### Build from source
Once all dependencies are correctly installed, building Tapis is straightforward using CMake and Make.

From the project's root directory, create a new folder for an out-of-source build and navigate into it:

```bash
git submodule update --init --recursive
mkdir build;
cd build
```
Then, configure the project using CMake and build it with Make:

```bash
cmake ..
make -j
```
This will compile Tapis and generate the executable binary (`./tapis`) in the `build` directory.

For detailed verification logs, reconfigure the build with `CMAKE_BUILD_TYPE=Debug`.


<a id="usage"></a>
## Usage

Once Tapis is built, it can be run from the command line to verify C programs. The tool supports a variety of command-line options to configure analysis behavior and customize learning parameters.

### Basic Usage

```bash
./tapis [OPTIONS] path/to/program.c
```

At a minimum, you must provide the path to a C source file as input.
Tapis accepts a subset of the C language with support for procedure calls. For examples of supported programs, see the files in `./benchmarking/tapis`.

### Options

- `--engine [qdt|info|c2smt2]`
  Verify the program with `qdt` (default), inspect the preprocessed clauses with `info`, or export SMT-LIB with `c2smt2`.

- `--stats`
  Show ICE iterations, teacher SMT queries, concrete datapoints and counterexamples during verification.
  With `--engine info`, show learning dimensions.

- `--trace-passes`
  Print the runtime and predicate, argument and clause counts for each pass.

- `--print-invs`
  If the program is verified as safe, this option prints the inferred loop invariants and procedure pre-/post-conditions.

- `--sanity-check`
  Recheck the lifted solution against the original clauses. This additional check is disabled by default.
  If it fails or is inconclusive, Tapis reports `UNKNOWN`.

- `--absint-domain [bool|box|oct|polka]`
  Select Boolean equality alone or combine it with an APRON numeric domain.
  The default `oct` and `box` use double precision. `polka` uses exact rationals.

- `--analysis.absint-iterations N`
  Limit abstract interpretation to N iterations. The default of 0 uses twice the number of clauses.

- `--analysis.absint-timeout N`
  Set the timeout in milliseconds per SMT check during invariant filtering and the early query check.
  The default is 1000.

- `--no-absint.perform`  
  Disable abstract interpretation pre-analysis entirely.

- `--no-absint.early-check`
  Skip the check for a complete proof from abstract invariants before learning.

- `--no-preprocessing.predicate-pruning`
  Keep unreachable predicates and clauses unrelated to queries.

- `--no-preprocessing.predicate-argument-slicing`
  Keep unused predicate arguments.

- `--no-preprocessing.invariant-strengthening`
  Disable clause strengthening with certified invariants and the argument merging that depends on it.

- `--no-preprocessing.predicate-argument-merging`
  Disable merging of equal, complementary or constant predicate arguments.

- `--no-analysis.boolean-correspondence`
  Disable inference of constants, equalities and complements among Boolean parameters.

- `--analysis.boolean-correspondence-budget N` and `--analysis.boolean-correspondence-timeout N`
  Set the total time budget and per-check timeout in milliseconds. The defaults are 1000 and 50.

- `--no-preprocessing.boolean-relations`
  Disable simplification of Boolean relations in clause guards.

- `--preprocessing.boolean-relations-budget N` and `--preprocessing.boolean-relations-timeout N`
  Set the total time budget and per-check timeout in milliseconds. The defaults are 1000 and 20.

- `--no-preprocessing.acyclic-predicate-elimination`
  Keep eligible nonrecursive predicates.

- `--preprocessing.acyclic-predicate-elimination-qe-timeout N`
  Set the quantifier elimination timeout in milliseconds. The default is 1000.

- `--preprocessing.shared-predicate-factoring`
  Factor stable parameter tuples into shared predicates. This pass is disabled by default.

- `--ice.learner.index_domains [domains]`  
  Set the attribute domains for index variables.  
  The default is `int.dbm`.

- `--ice.learner.data_domains [domains]`  
  Set the attribute domains for data variables.  
  The default is `int.dbm`.

- `--no-ice.learner.attr_from_program`  
  Disable automatic extraction of attribute patterns from the input program.

- `--ice.learner.mix_data_indexes`  
  Enable mixing of index and data domains for attribute generation.  
  In this mode, attributes are enumerated from the set specified by `--ice.learner.index_domains`.

- `--quantification <mode>`
  Choose the quantifiers for learned invariants and procedure contracts.
  The default is `forall`. Use `exists` to learn existentially quantified
  properties. Use `none` to omit quantified element indices. Aggregation
  endpoints have their own scope and can still be existentially quantified.
  Quantifiers in the input specification are unchanged.

  A dot nests quantifier blocks from outermost to innermost. The blocks
  share one classifier, which can compare indices and values across blocks.

  - `forall.exists` allows a different inner index for each outer index.
    For example, each position may have a distinct position with the same value.
  - `exists.forall` requires one outer choice to work for every inner index.
    For example, one position may hold a maximum of the array.
  - `'forall[source].exists[target]'` can express that every value in
    `source` occurs in `target`.

  Each block ranges over all observed arrays of the predicate unless you
  list array names in brackets, as in `'forall[a,b].exists[c]'`. A block
  with no matching array in a predicate is skipped. When a participating
  array is empty, the universal block holds and the existential block fails.

  Join two prefixes with `&` or `|` to learn two classifiers jointly.
  `'forall&exists'` requires both properties to hold, while
  `'forall|exists'` requires at least one. Either side can have nested
  blocks, as in `'forall&exists.forall'`. Quote arguments containing
  brackets, `&` or `|` to protect them from the shell.

- `--aggregation <operators>`
  Enable aggregate terms over integer arrays in learned invariants and
  procedure contracts. The default is disabled.

  - `--aggregation sum` allows sums of array elements.
  - `--aggregation count` allows counts of occurrences of a given value.
  - `--aggregation sum,count` allows both operators on all observed integer arrays.
  - `--aggregation 'sum[a],count[b]'` restricts sums to `a` and counts to `b`.

  Use `--aggregation 'sum[source]' --quantification 'none&forall[prefix]'`
  to combine an unquantified running total with a property relating each
  `prefix[k]` to the sum of the first `k` elements of `source`.

- `--qdt.aggregators <number>`
  Set the initial number of existential endpoints per selected array.
  The default is `1`. Each endpoint ranges from zero through the array
  length, inclusive. Even an empty array has the endpoint zero.
  When both operators are enabled they share the same endpoints.

  A single endpoint `q` provides the prefix `[0,q)`, suffix `[q,size(a))`
  and the full array. Two endpoints also provide intervals such as
  `[q1,q2)`. Tapis can increase the number of endpoints and replay the
  sample when the current observations cannot distinguish the examples.
  With `m` endpoints on an array of length `n`, there are `(n+1)^m`
  endpoint tuples. Set the option to `0` to use ranges derived directly
  from program indices and the specification instead.

  The learner prefers endpoint equalities compatible with the sample.
  For example, when it learns `q = i + 1` and `s = (sum a 0 q)`, the
  lifted invariant uses `(sum a 0 (+ i 1))` and retains the checks
  `0 <= i + 1 <= size(a)`. Endpoints without a definition remain
  existentially quantified.

- `--qdt.aggregation-scope inner|outer`
  Place endpoints inside (default) or outside the element quantifiers
  of each classifier. With `--quantification forall`, `inner` permits a
  different endpoint for each index (`∀k. ∃q`). With `outer` a single
  endpoint must work for every index (`∃q. ∀k`).

- `--qdt.quantifiers [number]`  
  Set the initial number of index variables per array in each block.
  Tapis increases this number for all blocks and both branches together
  when the projected sample becomes inconsistent and more indices can help.
  Indices are ordered only within a block for the same array.
  For example, `--quantification forall.exists --qdt.quantifiers 2`
  uses two outer and two inner indices per array. For one array of length
  `n`, this generates `(n(n+1)/2)²` tuples per concrete example.
  **Default:** `1`

- `--no-qdt.bounded_data_values`  
  Disable bounding of data values in generated counterexamples.


Attribute domains select the predicates enumerated for learning invariants.
Combine them with `+`, as in `int.le+int.interval`.

| Attribute domain | Predicates |
| --- | --- |
| `empty` | No numeric attributes |
| `int.eq` | Equality |
| `int.le` | Non-strict ordering |
| `int.lt` | Strict ordering |
| `int.interval` | Bounds on a single term |
| `int.diff` | Bounds on differences |
| `int.same-sign` | Bounds on sums and their negations |
| `int.dbm` | Intervals and differences |
| `int.diff+int.same-sign` | Pairwise octagonal bounds |
| `int.oct` | Intervals and pairwise octagonal bounds |
| `int.octh` | Octahedron |
| `int.poly` | Polyhedra |
| `int.kmod0` | Divisibility by integer constants |

Tapis will output `SAFE` if the program satisfies its specification and no counterexamples are found.
If a violation is detected, it will output `UNSAFE`.


<a id="contact"></a>
## Contact
Kindly write to boutglay@irif.fr for any feedback, suggestions, queries and issues.


<a id="license"></a>
## License
- The source code of Tapis is licensed under the terms of the GPL-3.0 License.  
- The TAPIS-Bench benchmark set, located in the `./benchmarking/*/tapis-bench` directories, is licensed under the MIT License.  
- The benchmarks in `./benchmarking/*/sv-comp` are adapted from SV-COMP; for licensing details, see the [SV-COMP benchmark repository](https://gitlab.com/sosy-lab/benchmarking/sv-benchmarks).
