# TRUMAN

TRUMAN compiles the TRUMAN v1 structured language to TERRY v1 and, through TERRYC's library, to TAYLOR v1
programs.

## Contract

- `spec/truman.md`: the TRUMAN v1 language contract. Machine semantics come from TAYLOR's contract
  (`ternary-club/taylor`, `spec/contract.md` and `spec/isa.json`) and expression semantics from TERRY's
  (`ternary-club/terryc`, `spec/terry.md` and `spec/semantics.py`). Neither is repeated here.
- `spec/truman.tla`: the TLA+ model of control flow and the calling convention. It instantiates TAYLOR's
  model (`taylor.tla` and `trits.tla` from `../taylor/spec`) and runs the convention's machine code on it.
  `spec/random_calls.tla` checks random call sequences. `spec/truman_test.tla` holds the scenarios, and
  each `spec/truman_test_*.cfg` is a negative control (a callee that does not save `3f`, a callee that
  leaks its frame, frames that are not contiguous).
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

CMake fetches TAYLOR's and TERRYC's `v1.0.0` tags. To build against local checkouts:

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
npm install -g everystate@0.4.6
sh spec/check.sh                     # needs ../taylor/spec, or TAYLOR_SPEC=path
```

`check.sh` copies TAYLOR's `taylor.tla` and `trits.tla` next to a copy of `spec/` and asserts each exit
status: the scenarios pass (0), every negative control fails (12), the invariants hold over 10,000 random
call sequences of 30 steps (`-simulate num=10000 -seed 1 -depth 31`; the state space, with a saved `e`
per frame, is too large to enumerate), and each `witnesses/witnessNo...cfg` is violated (12) in the same
sample, which shows overflow, deep recursion and returns are reachable.

Program expectation keys follow TAYLOR's `conformance/README.md`: `stop`, `stdout`, `input`, `memory`
(default 59049 trytes here, so the 6,561-tryte frame stack and the hardware stack fit) and `budget`
(default 1,000,000). `"files": true` runs the program with `--allow-files` in a fresh directory.

CI runs model checks when `spec/` changes, against TAYLOR's model at the commit pinned in
`.github/workflows/spec.yml`, and builds and runs both corpora and the bootstrap fixed point on every
push, against the `v1.0.0` tags of TAYLOR and TERRYC checked out side by side.

## Bootstrapping

Stage 0 is the native TERRYC and TRUMAN. Stage 1 is `bootstrap/terry.tru`, a TERRY assembler written in
TRUMAN. Stage 2 is `bootstrap/truman.tru`, a TRUMAN compiler written in TRUMAN that emits TERRY. Stage 0
compiles both, and the resulting `.ter` programs run on TAYLOR with file host calls:

```sh
build/truman bootstrap/terry.tru -o stage1.ter
build/truman bootstrap/truman.tru --emit-terry stage2.try -o stage2.ter
printf 'bootstrap/truman.tru\nstage2b.try\n' | ../taylor/build/taylor run stage2.ter --allow-files --budget 4000000000
printf 'stage2b.try\nstage2b.ter\n' | ../taylor/build/taylor run stage1.ter --allow-files --budget 4000000000
cmp stage2.try stage2b.try && cmp stage2.ter stage2b.ter
```

Both stages read two lines from standard input: the source path and the output path. Errors print as
`file:line:column: error: message` with exit status `1`, and nothing is written. Exit status `2` means the
paths were missing.

Stage 1 stops at its first error. Whatever it accepts it assembles exactly as TERRYC does (lowering,
relaxation, data layout, symbols, source map, CRC). It rejects as "outside the TERRY subset" any number or
constant value that needs more than 27 trits (TERRYC computes those with big integers), monadic `%|`, `%/`
and `%-` folded at triple width, names longer than 62 characters and statements starting past column 9000.
Expressions nested deeper than 64 levels (40 for parentheses, prefix operators and quaternary outcomes) are
rejected because TRUMAN's frame stack is fixed. Like TERRYC, it rejects a program that does not fit in
14,348,907 trytes. Its capacities (symbols, items, labels, data) are fixed array sizes in `terry.tru`;
exceeding one is an error, never a different program.

Stage 2 is a port of `src/` (lexer, parser with its error recovery, generator) and emits the same TERRY as
`truman --emit-terry`, byte for byte. It keeps going after an error, as stage 0 does, and reports only the
first diagnostic in stage 0's order (line, column, message). Constants wider than a word (literals up to
162 trits, triple-width folding) are balanced-trit arrays, so the whole language is covered. Because the
frame stack is fixed it rejects, with "the program is nested deeper than this compiler supports",
expression trees deeper than 40 levels (a call counts as a level), more than 16 nested parentheses, calls,
indexes and prefix operators, and blocks nested more than 16 deep (`max_expr_depth`, `max_parse_depth` and
`max_block_depth` in `truman.tru`). The worst program at all three limits needs between 2,800 and 2,950 of
the 6,561 trytes, so the limits keep at least twice that in reserve. A limit or capacity error stops
stage 2 at once: it reports the earliest diagnostic found so far, which may then differ from stage 0's
first. Its capacities (source size, lines, names, nodes,
statements, output size) are fixed array sizes in `truman.tru`, about four times what compiling itself
needs; exceeding one is "the program exceeds a capacity of this compiler". It does not assemble its
output, so it cannot report an internal error from TERRYC's assembler as stage 0 would.

`sh bootstrap/fixed_point.sh` runs every check from clean:

- Stage 1 assembles its own TERRY and stage 2 compiles its own source, in parallel; each output must be
  byte-identical to stage 0's.
- Stage 1 assembles the TERRY that stage 2 produced for itself; the `.ter` must be byte-identical to stage
  0's, so the whole chain reproduces itself on TAYLOR.
- Stage 1 against stage 0 on the TERRY that truman emits for every program in `tests/programs/`, and on
  `bootstrap/stress.try` (hand-written TERRY covering instruction statements, `store`/`load`, multi-line
  quaternaries, triples with register and constant right operands, `<=>` against a wider register, data
  forms and BR3 stubs) against the TERRYC command that truman's build
  produces. `triples.tru` (an 81-trit literal) and a generated 200-term sum must be rejected without
  writing output.
- Stage 2 against stage 0 on every program in `tests/programs/` and on `bootstrap/terry.tru` (identical
  TERRY), on every program in `tests/diagnostics/` (the same first diagnostic, exit status `1`, nothing
  written), and on a generated 200-term sum and `bootstrap/limits.py`'s programs one past each nesting
  limit (rejected without output).
- A stage 2 whose frame stack is cut to half (3,280 trytes, by editing `truman_limit` in its TERRY) against
  stage 0 on `bootstrap/limits.py`'s worst cases, which sit exactly at all three nesting limits inside the
  deepest blocks (nested calls, call chains, built-in calls, parentheses, indexes, prefix operators, `not`,
  conditions, triples, triple constants, compound assignment). They must compile to identical TERRY, which
  shows the limits keep the frame stack at most half full.

It prints instruction counts and wall time. It needs `build/truman`, `build/_deps/terryc-build/terryc` and
`../taylor/build/taylor` (or `TRUMAN=`, `TERRYC=` and `TAYLOR=`); `JOBS=` sets the parallelism. CI runs it
on every push.

Stage 1 assembling itself is about 217 million TAYLOR instructions, stage 2 compiling itself about 157
million, and stage 1 assembling stage 2 about 336 million; the whole script takes about 4 minutes with
`JOBS=4` on an M4.

Writing TRUMAN for the bootstrap: an assignment to a `tryte` array element evaluates at tryte width, so wide
intermediate values go through a `word` variable first. `and` and `or` evaluate both operands, so guard an
array index with a nested `if`. Keep recursive functions' locals few: every frame comes out of the 6,561
trytes of frame stack.

## Branching and releases

`main` is the released line. Changes land through a branch and a pull request, and CI runs on pull
requests and on `main`. A release is a `vX.Y.Z` tag on `main`. Sibling Ternary Club repositories are
consumed at their release tags (currently `v1.0.0`).
Pushing a tag builds the `truman` binaries for Linux (x86-64) and macOS (arm64) and publishes them as a
GitHub release.

## Repository rules

The README is the product showcase. Update it and the GitHub description, topics and homepage whenever
a user-facing feature, the stack or the release status changes. No code comments; no em dashes.
