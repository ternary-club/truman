import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent


def limit(name):
    text = (HERE / "truman.tru").read_text()
    return int(re.search(rf"^const {name} = (\d+)$", text, re.M).group(1))


def nested(blocks, inner):
    heads = ["if i < {} then", "while i < {} do", "for i = 1 to 3 do", "when i is\n{indent}less:"]
    text = "var arr: word[4]\nfunc f(x: word, y: word): word\n    return x\nend\nfunc main()\n"
    text += "    var i: word = 0\n    var a: word = 1\n    var t: triple = 1\n"
    for k in range(blocks - 1):
        indent = "    " * (k + 1)
        text += indent + heads[k % 4].format(k, indent=indent) + "\n"
    indent = "    " * blocks
    text += indent + inner.replace("\n", "\n" + indent) + "\n"
    for k in reversed(range(blocks - 1)):
        text += "    " * (k + 1) + "end\n"
    return text + "end\n"


def chain(n, term="a"):
    return " + ".join([term] * n)


def cases(b, p, x):
    c = x - p + 1
    calls = "f(a, " * (p - 1)
    inner_calls = "f(a, " * (p - 2)
    return {
        "calls": (b, "a = " + calls + chain(c) + ")" * (p - 1)),
        "call_chain": (b, "a = " + inner_calls + chain(c, "f(a, a)") + ")" * (p - 2)),
        "builtin": (b, "print(" + inner_calls + chain(x - p, "f(a, a)") + ")" * (p - 2) + ")"),
        "parens": (b, "a = " + "(a + " * (p - 1) + chain(c) + ")" * (p - 1)),
        "index": (b, "a = " + "arr[" * (p - 1) + chain(c) + "]" * (p - 1)),
        "prefix": (b, "a = " + "-" * (p - 2) + "(" + chain(x - p + 2) + ")"),
        "nots": (b - 1, "if " + "not " * (p - 2) + "(" + " and ".join(["a < 1"] * (x - p + 1)) + ") then\n    a = 1\nend"),
        "condition": (b - 1, "while " + calls + chain(x - p) + ")" * (p - 1) + " < 3 do\n    a += 1\nend"),
        "triple": (b, "t = " + "(t + " * (p - 1) + chain(c, "t") + ")" * (p - 1)),
        "triple_constant": (b, "t = " + "(3812798742493 * " * (p - 1) + chain(c, "3812798742493") + ")" * (p - 1)),
        "compound": (b, "arr[" + calls + "a" + ")" * (p - 1) + "] += " + inner_calls + chain(c, "f(a, a)") + ")" * (p - 2)),
    }


def main():
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    b, p, x = limit("max_block_depth"), limit("max_parse_depth"), limit("max_expr_depth")
    for name, (blocks, inner) in cases(b, p, x).items():
        (out / f"limit_{name}.tru").write_text(nested(blocks, inner))
    (out / "over_blocks.tru").write_text(nested(b + 1, "a = 1"))
    (out / "over_parens.tru").write_text(nested(1, "a = " + "(" * p + "a" + ")" * p))
    (out / "over_calls.tru").write_text(nested(1, "a = " + "f(a, " * p + "a" + ")" * p))
    (out / "over_depth.tru").write_text(nested(1, "a = " + chain(x + 1)))


if __name__ == "__main__":
    main()
