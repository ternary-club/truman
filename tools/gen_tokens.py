import json
import pathlib
import re

root = pathlib.Path(__file__).resolve().parent.parent
contract = (root / "spec" / "truman.md").read_text()

keyword_block = re.search(r"- Keywords: (.*?)\.\n", contract, re.S).group(1)
keywords = keyword_block.replace("`", "").split()
types = ["trit", "tryte", "word", "triple"]
constants = ["true", "false", "unknown"]
builtin_section = contract.split("## Built-in functions")[1].split("##")[0]
first_columns = re.findall(r"^\| (.*?) \|", builtin_section, re.M)
builtins = sorted({name for column in first_columns for name in re.findall(r"`([a-z_]+)\(", column)})

tokens = {
    "language": "truman",
    "fileExtensions": [".tru"],
    "lineComment": "#",
    "keywords": [k for k in keywords if k not in types and k not in constants],
    "types": types,
    "constants": constants,
    "builtins": builtins,
    "patterns": {
        "name": r"\b[a-z_][a-z0-9_]*\b",
        "decimal": r"\b[0-9]+\b",
        "ternary": r"\b0t[0-2]+\b",
        "balanced": r"\b0b[N01]+\b",
        "heptavintimal": r"\b0h[0-9A-HKMNPRTVXZa-hkmnprtvxz]+\b",
        "char": r"'(?:[^'\\]|\\.)'",
        "string": r'"(?:[^"\\]|\\.)*"',
    },
    "operators": ["<=>", "=~&", "=~|", "=**", "=/%", "=/+", "~&=", "~|=", "**=", "/%=", "/+=", "=&", "=|", "=^",
                  "~&", "~|", "**", "/%", "/+", "+/", "-/", "%|", "%/", "%-", "/\\", "\\/", "<=", ">=", "==", "!=",
                  "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "+", "-", "*", "/", "%", "&", "|", "^", "~", "<",
                  ">", "=", ":"],
}
(root / "spec" / "tokens.json").write_text(json.dumps(tokens, indent=1) + "\n")
