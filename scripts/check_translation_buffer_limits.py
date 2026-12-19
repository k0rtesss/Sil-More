#!/usr/bin/env python3
"""Flag literal translations too long for a fixed local C buffer.

This is a lower-bound check. It covers direct catalogue lookups passed to
common string helpers with a numeric local array size. Runtime tests cover
expanded item names, nested formatters, rendering and wrapping.
"""
import ast
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STRING = r'"(?:[^"\\]|\\.)*"'
FIELD = re.compile(r"%[-+^ 0-9.*]*l?[diusfcxXo]")
CALL = re.compile(
    r"\bchar\s+(?P<array>\w+)\[(?P<size>\d+)\]"
    r"|\b(?:strnfmt|snprintf|my_strcpy|SDL_(?:utf8)?strlcpy)\(\s*"
    r"(?P<dest>\w+),\s*(?:sizeof\(\s*(?P=dest)\s*\),\s*)?"
    r"(?:ui|item|log|character|ability|monster)_text\(\s*"
    rf"(?P<key>(?:{STRING}\s*)+)\)"
)


def main():
    longest = {}
    for path in sorted((ROOT / "lib/help").glob("ui.*.json")):
        for group in json.loads(path.read_text(encoding="utf-8-sig")).values():
            if not isinstance(group, dict):
                continue
            for key, text in group.items():
                if isinstance(text, str):
                    # Empty string arguments, single-digit counts, plus the NUL.
                    literal = FIELD.sub(lambda m: "" if m[0].endswith("s") else "0", text)
                    size = len(literal.replace("%%", "%").encode()) + 1
                    longest[key] = max(longest.get(key, (0, "")), (size, path.name))

    failures = []
    checked = 0
    for path in sorted((ROOT / "src").rglob("*.c")):
        source = path.read_text(encoding="utf-8-sig")
        arrays = {}
        for match in CALL.finditer(source):
            if match["array"]:
                arrays[match["array"]] = (int(match["size"]), match.start())
                continue
            if match["dest"] not in arrays:
                continue
            capacity, start = arrays[match["dest"]]
            if "\n}" in source[start:match.start()]:
                continue
            key = "".join(ast.literal_eval(s) for s in re.findall(STRING, match["key"]))
            if key not in longest:
                continue
            checked += 1
            size, catalog = longest[key]
            if size > capacity:
                line = source.count("\n", 0, match.start()) + 1
                failures.append(f"{path.relative_to(ROOT)}:{line} {match['dest']} "
                                f"needs {size} bytes for {catalog}, has {capacity}")
    if failures:
        raise SystemExit("\n".join(failures))
    assert checked, "No translated local buffers found"
    print(f"{checked} direct localized writes fit their literal text.")


if __name__ == "__main__":
    main()
