#!/usr/bin/env python3
"""Verify the independently selectable ability catalogues against ability.txt."""

import re
import unicodedata
from pathlib import Path

from check_ui_translation import SCRIPTS, available_languages, load

ROOT = Path(__file__).resolve().parents[1]
HELP = ROOT / "lib/help"
COMMANDS = {"4": "(z/5)", "21": "'-'", "63": "'X'"}
ALTERNATE_NAMES = {"140", "154", "160", "161", "165"}
ALTERNATE_EFFECTS = {"128", "164"}
OATHS = {"162", "163", "164", "166", "167", "169"}


def definitions():
    result = {}
    for line in (ROOT / "lib/edit/ability.txt").read_text(encoding="utf-8").splitlines():
        if line.startswith("N:"):
            _, serial, name = line.split(":", 2)
            assert serial not in result, serial
            result[serial] = {"name": name, "effect": "", "lore": ""}
        elif line.startswith(("E:", "D:")):
            result[serial]["effect" if line.startswith("E:") else "lore"] += line[2:]
    return result


def check_text(code, serial, field, value, source):
    where = (code, serial, field)
    assert isinstance(value, str) and value.strip() == value and value, where
    assert len(value.encode("utf-8")) < (96 if field == "name" else 2048), where
    assert all(unicodedata.category(c) not in ("Cc", "Co", "Cs", "Cn")
               and c not in "\ufffd\u00ad\u2047▁" for c in value), where
    allowed = SCRIPTS.get(code, ("LATIN",))
    bad = {c for c in value if c.isalpha() and not unicodedata.name(c, "").startswith(allowed)}
    assert not bad, (*where, bad)
    if field == "effect":
        # A translation can change the order of the clauses, never the numbers.
        assert sorted(re.findall(r"\d+", value)) == sorted(re.findall(r"\d+", source)), where
        assert value.count("%") == source.count("%"), where
        dice = r"(?:\d+|X)d(?:\d+|X)"
        assert sorted(re.findall(dice, value)) == sorted(re.findall(dice, source)), where
        if serial in COMMANDS:
            assert value.count(COMMANDS[serial]) == 1, where
        if serial == "123":
            assert re.search(r"\{[^{}]+\}", value), where
    if field == "lore":
        assert value != source, where


def main():
    english = definitions()
    browser = (ROOT / "src/cmd/ui/cmd-ui-abilities.c").read_text(encoding="utf-8")
    templates = {key.replace("\\n", "\n") for key in re.findall(r'ability_text\("([^"]+)"\)', browser)}
    templates.update(("Ability language", "Follow interface language",
                      "Choose the language for ability names, effects, and lore."))
    locales = available_languages()[1:]
    assert {p.name.split(".")[1] for p in HELP.glob("abilities.*.json")} == set(locales)
    for code in locales:
        ui = load(HELP / f"ui.{code}.json")
        missing = templates - ui["strings"].keys() - ui["messages"].keys()
        assert not missing, (code, missing)
        catalog = load(HELP / f"abilities.{code}.json")
        assert catalog["version"] == 1 and catalog["language"] == code, code
        entries = catalog["abilities"]
        assert entries.keys() == english.keys(), (code, entries.keys() ^ english.keys())
        for serial, source in english.items():
            row = entries[serial]
            for field, text in source.items():
                check_text(code, serial, field, row[field], text)
            if serial in OATHS:
                for field in ("broken", "death"):
                    check_text(code, serial, field, row[field], "")
                assert row["broken"] != row["death"], (code, serial)
            alternate = row["emberfall"]
            assert ("name" in alternate) == (serial in ALTERNATE_NAMES), (code, serial)
            assert ("effect" in alternate) == (serial in ALTERNATE_EFFECTS), (code, serial)
            assert "lore" in alternate, (code, serial)
            for field, value in alternate.items():
                check_text(code, serial, field, value, source[field])
                assert value != row[field], (code, serial, field)
        assert entries["0"]["name"] != "Power", code
        print(f"{code}: {len(entries)} ability names, effects and both lore settings PASS")


if __name__ == "__main__":
    main()
