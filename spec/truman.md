# TRUMAN v1 language contract

TRUMAN (Ternary stRUctured prograMming lANguage) is a structured language for the TAYLOR v1 processor. The
TRUMAN compiler turns `.tru` source into readable TERRY v1 source and assembles it with TERRYC's library
into a `.ter` program.

Machine semantics come from TAYLOR's contract (`taylor/spec/contract.md`, `taylor/spec/isa.json`), and
expression semantics from TERRY's (`terryc/spec/terry.md`, `terryc/spec/semantics.py`). This document
defines only what TRUMAN adds. The executable parts of the contract are:

- `truman.tla`: a TLA+ model of control flow and the calling convention (frames, arguments, results,
  callee-saved rows, recursion, frame-stack overflow), linked to the TAYLOR model. `random_calls.tla`
  runs random call sequences against its invariants, and `truman_test.tla` holds its scenarios, with a
  negative control in each `truman_test_*.cfg`.
- `tests/programs/`: programs with expectations written from this contract, run on TAYLOR through the
  shared seam.
- `tests/diagnostics/`: programs TRUMAN rejects, each with its exact diagnostics.

## Lexical structure

- UTF-8 text. `#` starts a comment that runs to the end of the line. Newlines end statements, and
  indentation is free. A statement may also end where the keyword that closes its block (`end`, `elif`,
  `else` or a `when` arm) follows on the same line.
- Names: `[a-z_][a-z0-9_]*`, at most 48 characters. Keywords and the built-in function names are
  reserved.
- Literals: the TERRY forms (decimal, `0t`, `0b`, `0h`, `'c'`), `"strings"`, and `true`, `false`,
  `unknown`. A number literal may have at most 162 trits.
- Keywords: `const var func end return if then elif else while do for to step when is less equal greater
  break continue and or not xor true false unknown trit tryte word triple`.
- Columns in diagnostics count Unicode code points, as TERRYC's do.

## Types

| Type | Width | Notes |
|---|---|---|
| `trit` | 1 trit, stored in a tryte | |
| `tryte` | 9 trits | |
| `word` | 27 trits | The default type of expressions and of untyped constants. |
| `triple` | 81 trits | Storage, assignment, `+`, `-`, `*`, comparisons (including `<=>`) and `print` only. |
| `T[N]` | `N` elements of `T` (not `triple`) | Fixed-size arrays. |
| `T[]` | a word holding an address | Array parameters, passed by reference. |

Trileans are trits: `false` is `-1`, `unknown` is `0` and `true` is `1`.

Assignment wraps the value to the target's width, as the machine does. Arithmetic is evaluated at the
width of the value being produced, exactly as in TERRY:

- A `tryte`, `word` or `triple` target evaluates its expression at its own width.
- A `trit` target evaluates at tryte width, then wraps the result to one trit.
- Passing an argument is an assignment to the parameter. Returning a value is an assignment to the
  function's result.
- In a `triple` context, `+`, `-` (both forms) and `*` work at 81 trits. Every other operator takes
  operands that are not triples and works at word width.
- The operands of `<`, `<=`, `>`, `>=`, `==` and `!=` are evaluated as words, or as triples when
  either is a triple. `<=>` follows TERRY and works at the width being produced, or at 81 trits when
  either operand is a triple.
- Conditions and `when` subjects are words, or triples when their expression is a triple. Indexes and
  built-in arguments are words, except that `print` also takes a triple.

An array is never a value: it is indexed, passed to a `T[]` parameter or given to a built-in.

## Declarations

```
const limit = 100
var total: word = 0
var name: tryte[16] = "TRUMAN"
var table: word[4] = {1, 2, 3, 4}

func square(x: word): word
    return x * x
end
```

- `const` folds at compile time, as a word. Its expression may use literals, earlier constants, every
  operator and `len`.
- `var` needs a type. At top level it is global, and its initializer must be a constant expression.
  Inside a function it is local, and it is initialized each time its declaration runs (default zero).
  An array's initializer is a list of constants, or a string for a `tryte` array, and the remaining
  elements are zero.
- A local is visible from its declaration to the end of its block. Inside one function a name may not
  be declared again while it is visible. A local may hide a global.
- Functions take up to four parameters and may return a `trit`, `tryte` or `word`. Parameters are
  scalars other than `triple`, or `T[]` references. Passing an array where `T[]` is expected passes its
  address, and a string literal passes the address of a constant `tryte` array.
- Reaching the end of a function that returns a value returns `0`.
- Execution starts at `func main()`, which takes no parameters and returns no value. Returning from
  `main` exits with status `0`, and `exit(n)` exits with `n`.

## Statements

| Statement | Meaning |
|---|---|
| `x = e`, `x op= e` | Assignment to a variable, array element or parameter. `x op= e` is `x = x op (e)` with the element's index evaluated once. |
| `f(args)` | Call, discarding the result. |
| `return [e]` | Return from the function. |
| `if c then ... elif c then ... else ... end` | Runs the first branch whose condition is `true`. `false` and `unknown` both skip a branch. |
| `when e is less: ... equal: ... greater: ... end` | Three-way branch on the sign of `e`. Arms may be omitted and come in any order, each at most once. `false:`, `unknown:` and `true:` are synonyms. |
| `while c do ... end` | Loops while `c` is `true`. |
| `for i = a to b [step s] do ... end` | Counted loop. `i` must be a declared word variable, and `s` a nonzero constant (default `1`). `a` and then `b` are evaluated once, before the first test. It runs while `i <= b` (or `i >= b` for a negative step), adding `s` after each pass, so afterwards `i` holds the first value that failed the test. |
| `break`, `continue` | Leave or restart the innermost loop. `continue` in a `for` loop goes to the step. |

A condition is `true` when its value is positive, so a trilean condition runs only on `true`, and a
number runs when it is above zero.

## Expressions

TERRY's operators and precedence (`terry.md`) without the quaternary operator, `@`, memory and
registers (`when` is the three-way branch), plus, from tighter to looser binding:

| Level | Operators | Result |
|---|---|---|
| after `<=>` | `<` `<=` `>` `>=` `==` `!=` | trilean `true` or `false` (never `unknown`), from the exact comparison |
| | `not` | Kleene negation of a trilean |
| | `and` | Kleene AND (minimum) |
| | `or` `xor` | Kleene OR (maximum) and XOR |

Comparisons do not chain: `a < b < c` is an error. `not`, `and`, `or` and `xor` are TERRY's `-`, `&`, `|` and
`^`: on trileans they are the Kleene connectives, and on wider values they work trit by trit.

Function calls are expressions: `f(a, b)`. Arguments are evaluated left to right, and so are the calls
inside one expression. A value read to the left of a call is read before the call runs.

## Built-in functions

| Function | Effect |
|---|---|
| `print(e)` | Writes `e` in decimal (host call `WRITE_INT`, format 0). A triple is written in decimal one character at a time (`WRITE_CHAR`). |
| `print_trits(e)` | Writes the balanced trits of `e` (format 1). |
| `print_char(c)` | Writes one character. |
| `print_str(a)`, `print_str(a, n)` | Writes the characters of a tryte array or string literal: all of it, or the first `n`. A `T[]` parameter needs `n`. |
| `read_char()`, `read_int()` | Reads input. At the end of input they return `0`, and `eof()` returns `true` from then on. |
| `eof()` | `false` until a read meets the end of input. |
| `open(path, n, mode)` | Opens the file named by the first `n` trytes of `path` (mode `0` read, `1` write). Returns a handle, or a negative error. |
| `read(h, a, n)`, `write(h, a, n)` | Moves up to `n` bytes between a file and a tryte array. Returns the count, or a negative error. |
| `close(h)` | Closes a file. Returns `0`, or a negative error. |
| `len(a)` | The element count of an array variable (a constant). A `T[]` parameter has no known length. |
| `exit(n)` | Stops the program with status `n`. |

Errors are TAYLOR's host error codes (`isa.json`, `hostErrors`).

## Calling convention and frames

- Arguments go in `3a` to `3d` and the result in `3a`, as TAYLOR's contract defines. A `trit` or `tryte`
  argument or result is passed as a word. Rows `e` and `f` are callee-saved. Row `f` holds the current
  frame pointer.
- Locals and parameters live in a frame on a TRUMAN frame stack: a region of 6,561 trytes reserved after
  the data (`truman_frames`), with the next free address in the word `truman_top`. The hardware stack
  holds return addresses, the caller's `3f` and expression temporaries.
- A frame holds the parameters, then the locals, then the temporaries that carry call results and
  values read before a call. Every frame takes at least one word.
- On entry a function saves `3f`, takes a frame of its size from the frame stack and copies its
  parameters into the frame. On return it releases the frame and restores `3f`. Recursion therefore
  works to any depth the frame stack allows. A frame that would end past the region stops the program
  with exit status `98`. Each call also takes six trytes of hardware stack (the return address and the
  saved `3f`), so a host memory too small for that faults with `STACK` before the frame stack fills.
- TRUMAN code never writes row `e`.
- Function `name` is the TERRY label `F` followed by the name with each `_` written as `U` (`read_line`
  is `FreadUline`), and global `name` is the TERRY variable `v_name`. Hand-written TERRY combined with
  TRUMAN's output can call TRUMAN functions, and the reverse, by following the same convention.

## Output

- The TERRY output is readable and stable. Each TRUMAN statement's block of TERRY starts with a `#`
  comment quoting the source line.
- Diagnostics use the same format as TERRYC: `file:line:column: error: message`, all at once, or JSON
  with `--json`. Exit status is `1` when there are errors.
