# TRUMAN

TRUMAN compiles the TRUMAN v1 structured language to TERRY v1 and, through TERRYC's library, to TAYLOR v1
programs.

## Contract

- `spec/truman.md`: the TRUMAN v1 language contract. Machine semantics come from TAYLOR's contract
  (`ternary-club/taylor`, `spec/contract.md` and `spec/isa.json`) and expression semantics from TERRY's
  (`ternary-club/terryc`, `spec/terry.md` and `spec/semantics.py`). Neither is repeated here.
- `spec/truman.qnt`: the Quint model of control flow and the calling convention. It imports TAYLOR's
  model (`../taylor/spec/taylor.qnt`) and runs the convention's machine code on it. `spec/truman_test.qnt`
  holds the scenarios and the negative controls (a callee that does not save `3f`, a callee that leaks
  its frame).
- `tests/programs/`: programs with expectations written from the contract, never recorded from the
  compiler. `tests/diagnostics/`: rejected programs, each headed by its exact `# error: line:column
  message` lines.
- Project requirements: `~/dev/projects/ternary-club/SPEC.md` (TRUMAN, Bootstrapping, Testing Decisions).

Language changes update `truman.md`, the model and the tests in the same change.

Coverage boundary: the model covers control flow selection (`if`, `when`, `for`), frames, arguments,
results, callee-saved rows, recursion depth and frame-stack overflow. Its machine code follows the
convention but is not the compiler's exact output; the program corpus is what checks the compiler.
Expression semantics are TERRY's and are checked by TERRYC's property tests.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
```

CMake fetches TAYLOR's and TERRYC's `v1` branches. To build against local checkouts:

```sh
cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_TAYLOR=$PWD/../taylor -DFETCHCONTENT_SOURCE_DIR_TERRYC=$PWD/../terryc
```

Add `-DTRUMAN_WARNINGS_AS_ERRORS=ON` to fail on warnings in TRUMAN's own code, as CI does.

```sh
build/truman prog.tru [-o prog.ter] [--emit-terry prog.try] [--json] [--check]
```

## Checks

The program runner needs a TAYLOR build at `../taylor/build/taylor` (or `TAYLOR=path`).

```sh
python3 tests/programs_test.py       # compile each program, run it on TAYLOR, compare stop and stdout
python3 tests/diagnostics_test.py    # exact diagnostics, human and JSON
quint typecheck spec/truman.qnt && quint test spec/truman_test.qnt
quint run spec/truman.qnt --invariant invariants --max-samples 10000 --max-steps 30
```

Each `witnessNo...` property in `truman.qnt` must be violated by some run (`quint run --invariant
witnessNoOverflow`, and so on), which shows overflow, deep recursion and returns are reachable.

Program expectation keys follow TAYLOR's `conformance/README.md`: `stop`, `stdout`, `input`, `memory`
(default 59049 trytes here, so the 6,561-tryte frame stack and the hardware stack fit) and `budget`
(default 1,000,000). `"files": true` runs the program with `--allow-files` in a fresh directory.

CI runs model checks when `spec/` changes and builds and runs both corpora and the bootstrap fixed point
on every push, against the `v1` heads of TAYLOR and TERRYC checked out side by side.

## Bootstrapping

Stage 0 is the native TERRYC and TRUMAN. Stage 1 is `bootstrap/terry.tru`, a TERRY assembler written in
TRUMAN. Stage 0 compiles it, and the resulting `.ter` runs on TAYLOR with file host calls:

```sh
build/truman bootstrap/terry.tru --emit-terry stage1.try -o stage1.ter
printf 'stage1.try\nstage1b.ter\n' | ../taylor/build/taylor run stage1.ter --allow-files --budget 4000000000
cmp stage1.ter stage1b.ter
```

Standard input holds two lines: the `.try` path to read and the `.ter` path to write. Errors print as
`file:line:column: error: message` with exit status `1`; the first error stops the run and nothing is
written. Exit status `2` means the paths were missing.

Whatever stage 1 accepts it assembles exactly as TERRYC does (lowering, relaxation, data layout, symbols,
source map, CRC). It rejects as "outside the TERRY subset" any number or constant value that needs more than
27 trits (TERRYC computes those with big integers), monadic `%|`, `%/` and `%-` folded at triple width,
names longer than 62 characters and statements starting past column 9000. Expressions nested deeper than
64 levels (40 for parentheses, prefix operators and quaternary outcomes) are rejected because TRUMAN's frame
stack is fixed. Its capacities (symbols, items, labels, data) are fixed array sizes in `terry.tru`; exceeding
one is an error, never a different program.

`sh bootstrap/fixed_point.sh` runs the whole check from clean: it builds stage 1, has it assemble its own
TERRY and compares the result with stage 0's `.ter`. Then it compares stage 1 with stage 0 on the TERRY that
truman emits for every program in `tests/programs/`, and on `bootstrap/stress.try` (hand-written TERRY
covering instruction statements, `store`/`load`, multi-line quaternaries, triples, data forms and BR3 stubs)
against the TERRYC command that truman's build produces. `triples.tru` (an 81-trit literal) and a
generated 200-term sum must be rejected without writing output. It prints instruction counts and wall time.
It needs `build/truman`, `build/_deps/terryc-build/terryc` and `../taylor/build/taylor` (or `TRUMAN=`,
`TERRYC=` and `TAYLOR=`); `JOBS=` sets the parallelism. CI runs it on every push.

The self-assembly is about 213 million TAYLOR instructions and takes about 5 minutes. TAYLOR's `ST` and
`PUSH` cost about 20 `ADD`s and its tritwise instructions about 1,000, so `terry.tru` computes its CRC with
byte tables and keeps `and`, `or` and `xor` out of hot paths (it writes conditions as sums of comparisons).
A TRUMAN assignment to a `tryte` array element evaluates at tryte width, so wide intermediate values go
through a `word` variable first.

## Branching

All v1 work lives on the `v1` branch. Nothing merges into `main` until every Ternary Club repository's
v1 work is done. Releases, image publishing and deploys happen only after that joint merge.

## Repository rules

The README is the product showcase. Update it and the GitHub description, topics and homepage whenever
a user-facing feature, the stack or the release status changes. No code comments; no em dashes.
