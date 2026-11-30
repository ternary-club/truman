# TRUMAN

**Structured programming for a ternary computer.** Part of [Ternary Club](https://ternary.cdias.dev).

TRUMAN (Ternary stRUctured prograMming lANguage) is a small structured language for the TAYLOR ternary
processor. Its compiler turns `.tru` programs into readable TERRY assembly, then into `.ter` programs that
TAYLOR runs. It's for people who want to write real algorithms on a balanced ternary machine without
dropping to assembly, and who still want to see exactly what the machine does.

```
func factorial(n: word): word
    if n <= 1 then
        return 1
    end
    return n * factorial(n - 1)
end

func main()
    print(factorial(12))
end
```

## Features

**Language**
- Ternary types: trits and trileans, trytes, words and 81-trit triples, with fixed-size arrays.
- Three-valued logic built in: `true`, `false` and `unknown`, with Kleene `and`, `or`, `xor` and `not`.
- A three-way `when` on less, equal and greater, beside `if`, `while` and counted `for` loops.
- Functions with parameters, results and recursion, and arrays passed by reference.
- Every TERRY operator, including consensus, accept-anything and the ternary sum.
- Built-in console and file input and output, strings and characters.

**Tooling**
- Emits readable TERRY, each block headed by the TRUMAN line it came from.
- Reports every error in one pass, with line and column, in plain text or JSON, in the same format as
  TERRYC.
- A documented calling convention shared with hand-written TERRY.
- Bootstrapping: a TERRY assembler and a TRUMAN compiler, both written in TRUMAN, that run on TAYLOR and
  reproduce their own builds byte for byte, so the whole toolchain rebuilds itself on the ternary machine.

**Contract**
- A written language contract, a Quint model of control flow and the calling convention linked to the
  TAYLOR machine model, and a corpus of programs whose expected output comes from the contract.

## Parts

| Part | What it is |
|---|---|
| `spec/` | The TRUMAN v1 language contract and its Quint model |
| `src/`, `include/` | The compiler library |
| `cli/` | The `truman` command |
| `tests/` | Programs run on TAYLOR, and rejected programs with their diagnostics |
| `bootstrap/` | Bootstrapping: a TERRY assembler (stage 1) and a TRUMAN compiler (stage 2) written in TRUMAN, and their fixed-point checks |

## Status

v1 in development on the `v1` branch.

Building, testing and contributing: see [AGENTS.md](AGENTS.md).
