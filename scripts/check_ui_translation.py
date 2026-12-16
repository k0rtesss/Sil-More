#!/usr/bin/env python3
"""Validate UI catalogue coverage and formatting for every selectable locale.

English is the source fallback. German defines the shared baseline. Check
the Cyrillic packs against the game sources as well as that baseline.
"""
import argparse
import codecs
from functools import lru_cache
import json
from pathlib import Path
import re
import unicodedata
from check_first_start_welcome import welcome_translation_keys

ROOT = Path(__file__).resolve().parents[1]
FORMATS = re.compile(
    r"%(?:\d+\$)?[#0\- +'^I]*(?:\*(?:\d+\$)?|\d+)?"
    r"(?:\.(?:\*(?:\d+\$)?|\d*))?[hljztLqZ]*[diouxXfFeEgGaAcCsSpnrvbB%]|%"
)
# Keep in sync with uses_literal_percent() in src/ui/ui-language.c.
LITERAL_PERCENT_DESCRIPTIONS = {
    "Enlarge gameplay UI text by 50%. Each menu keeps its own font choice.",
    "Enlarge this menu's text by 50%. You can also tap B in its corner.",
    "More stairs (50% more; double max)",
    "Succeed at a skill check with a success chance of 10% or less.",
    "melting ice: grounded -2 attack and -2 Evasion; 20% break chance; may become deep water away from ground; cold reinforces it",
    "The Open anyway percentage is only the chance to pick the lock. If the lock is picked, the trap triggers with 100% certainty, then the chest opens.",
    "Slippery footing gives grounded creatures -2 attack and -2 Evasion. Movement costs normally. Each grounded entry or later turn on this ice has a 20% chance to break it into water. Flying monsters and successful leaps avoid breaking it. Near dry ground it becomes shallow water; deep water is possible only with water or ice on all eight neighboring squares, at least two tiles from ground. Deep water prevents attacks and costs four times normal movement energy. Fire also melts this ice; cold reinforces it into solid ice.",
    "Rings cost 30 percent less to create and ring slots are treated as major slots.",
}
SCRIPTS = {
    "bg": ("LATIN", "CYRILLIC"), "ru": ("LATIN", "CYRILLIC"),
    "uk": ("LATIN", "CYRILLIC"),
    "ja": ("LATIN", "CJK", "HIRAGANA", "KATAKANA", "IDEOGRAPHIC"),
    "ko": ("LATIN", "HANGUL", "CJK", "IDEOGRAPHIC"),
    "zh": ("LATIN", "CJK", "IDEOGRAPHIC"),
}


def unique_object(pairs):
    result = dict(pairs)
    assert len(result) == len(pairs), "duplicate JSON key"
    return result


def load(path):
    assert path.stat().st_size <= 2 * 1024 * 1024, (path, "runtime size limit")
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique_object)


def available_languages():
    source = (ROOT / "src/tutorial/tutorial.c").read_text(encoding="utf-8")
    array = source.split("static const tutorial_locale languages[] = {", 1)[1].split("};", 1)[0]
    return re.findall(r'\{"([a-z]+)",', array)


@lru_cache(maxsize=1)
def dungeon_message_keys():
    """Data-driven log entries include individual parts of area descriptions."""
    keys = set()
    edit = ROOT / "lib/edit"
    for row in (edit / "style.txt").read_text(encoding="utf-8-sig").splitlines():
        match = re.match(r"^(?:S|M[12]?):\s*(?:\d+:)?(.*)", row)
        if match:
            keys.add(match[1].split("#", 1)[0].strip().strip('"'))
    for row in (edit / "vault.txt").read_text(encoding="utf-8-sig").splitlines():
        if row.startswith("M:"):
            keys.add(row[2:].strip())
    return keys


@lru_cache(maxsize=1)
def effect_sources():
    """Names, lore and powers actually loaded from the curse template."""
    alternate = dict(load(ROOT / "lib/pref/generic_lore_descriptions.json")["descriptions"])
    titles = dict((src, dst) for src, dst, *_ in load(ROOT / "lib/pref/generic_lore.json")["terms"])
    fields = {}
    for line in (ROOT / "lib/edit/curses.txt").read_text(encoding="utf-8-sig").splitlines():
        if line.startswith("N:"):
            _, idx, name = line.split(":", 2)
            fields[idx, "N"] = name
        elif line.startswith(("B:", "D:", "P:", "E:", "H:")):
            key = idx, line[0]
            fields[key] = fields.get(key, "") + line[2:]
    result = {}
    for (idx, field), value in fields.items():
        result[value] = field
        if field in ("D", "E"):
            result[alternate[value]] = field
        elif field in ("N", "B"):
            for name in ("Angband", "Morgoth"):
                if name in value:
                    result[value.replace(name, titles[name])] = field
    return result


def check_effects(code, effects):
    sources = effect_sources()
    assert effects.keys() == sources.keys(), (code, effects.keys() ^ sources.keys())
    for source, field in sources.items():
        text = effects[source]
        assert text and text == text.strip() and "\ufffd" not in text, (code, source)
        assert len(text.encode("utf-8")) < (110 if field in ("N", "B") else 600), (code, source)
        if field in ("D", "E"):
            assert source != text, (code, "untranslated effect description", source)
        if field in ("P", "H"):
            numbers = r"[+-]?\d+"
            assert sorted(re.findall(numbers, source)) == sorted(re.findall(numbers, text)), (code, source, text)
            assert source.count("%") == text.count("%"), (code, source, text)


def check_cyrillic_sources(code, catalogue):
    """Catch missing English keys even if every other pack lacks them."""
    messages = catalogue["messages"]
    labels = catalogue["strings"] | messages
    story = catalogue["narrative"]
    # Remove comments without treating URLs or quotes inside strings as C.
    lexer = re.compile(r'''(?P<comment>//[^\n]*|/\*.*?\*/)|"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)+' ''',
                       re.S | re.X)
    calls = re.compile(
        r'\b(ui_text|log_text|ability_text|ui_story_text|ability_story_text|log_story_text|'
        r'ui_message_text|msg_print|msg_format|sdl_popup_notification_show|get_check)'
        r'\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)[,)]')
    for path in (ROOT / "src").rglob("*.c"):
        source = path.read_text(encoding="utf-8-sig")
        source = lexer.sub(lambda m: " " if m["comment"] else m[0], source)
        for function, literal in calls.findall(source):
            joined = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', literal))
            key = codecs.escape_decode(joined.encode())[0].decode()
            if not re.search(r"[a-zA-Z]{2}", key) or key in {"Enter", "Esc", "Alt+", "Meta+"}:
                continue
            table = story if "story" in function else (
                messages if function in {"msg_print", "msg_format", "ui_message_text"} else labels)
            assert key in table, (code, path.name, function, key)

    # These are data-driven. Neither call-site scanning nor comparing keys
    # across languages covers newly added deeds, terrain and archived clues.
    source = (ROOT / "src/achievements.c").read_text(encoding="utf-8")
    deeds = re.findall(r'\{\s*"[A-Z0-9_]+",\s*"([^"]+)",\s*"([^"]+)",\s*(?:true|false)', source)
    assert deeds
    for title, description in deeds:
        for key in (title, description):
            assert key in labels and labels[key] != key, (code, "achievement", key)
    # Menu labels from data tables reach ui_text through a variable.
    for filename, table in (("sdl-config.c", "menu_font_labels"),
                            ("cmd/ui/cmd-ui-knowledge.c", "monster_group_text"),
                            ("cmd/ui/cmd-ui-knowledge.c", "object_group_text")):
        source = (ROOT / "src" / filename).read_text(encoding="utf-8")
        array = re.search(rf"\b{table}\s*\[.*?\]\s*=\s*\{{([^}}]+)\}}", source, re.S)
        assert array, (filename, table)
        for key in re.findall(r'"([^"]+)"', array[1]):
            assert key in labels, (code, filename, table, key)
    for key in ("Normal", "Darkness", "(pick)"):
        assert labels.get(key) not in (None, key), (code, "indirect label", key)
    # The touch pane renders two lines. Settings, the binding warning and
    # the illustrated tutorial all identify that same button.
    confirm = labels["Confirm (pick)"]
    assert confirm == f"{labels['Confirm']} {labels['(pick)']}", (code, confirm)
    assert confirm in labels["Bind Confirm (pick) to another main-panel button first."], code
    device = load(ROOT / f"lib/help/reference.{code}.json")["device"]
    assert device["(pick)"] == labels["(pick)"], (code, "touch pane", "(pick)")

    edit = ROOT / "lib/edit"
    for line in (edit / "terrain.txt").read_text(encoding="utf-8-sig").splitlines():
        if line.startswith("N:"):
            key = line.split(":", 2)[2].strip()
            assert key == "unused" or key in labels, (code, "terrain", key)
    alternate = dict(load(ROOT / "lib/pref/generic_lore_environment.json")["descriptions"])
    for name in ("skeleton_note", "vault"):
        for row in (edit / f"{name}.txt").read_text(encoding="utf-8-sig").splitlines():
            if row.startswith(("M:", "C:", "O:") if name == "skeleton_note" else "H:"):
                for key in row.split(":", {"H": 1, "M": 4}.get(row[0], 3))[-1].split("||"):
                    for text in (key, alternate[key]):
                        assert text in story and story[text] != text, (code, name, text)


def check(code, catalogue, reference):
    assert catalogue["version"] == 1, code
    if code != "de":
        assert catalogue["language"] == code, (code, "language metadata")
    assert catalogue["strings"].keys().isdisjoint(catalogue["messages"]), code
    check_effects(code, catalogue["effects"])
    if code in ("ru", "uk", "bg"):
        check_cyrillic_sources(code, catalogue)
        # Indirect formats and alternate story variants may have no literal
        # call site. Preserve the additional coverage of the completed packs.
        if code != "ru":
            russian = load(ROOT / "lib/help/ui.ru.json")
            for section in ("strings", "messages", "narrative", "emberfall"):
                gaps = russian[section].keys() - catalogue[section].keys()
                assert not gaps, (code, section, "missing Cyrillic entries", sorted(gaps)[:5])
    for key in welcome_translation_keys():
        assert key in catalogue["strings"], (code, "missing welcome translation", key)
        assert catalogue["strings"][key] != key, (code, "untranslated welcome text", key)
    # These can disappear from every catalogue at once, including the reference.
    # The message printer looks up the cave warning only in the messages table.
    for key in ("Blind", "Bl", "Status", "Monster", "Carriage", "Scancode %d",
                "%d Silmaril", "%d Silmarils", "Morgoth", "an unknown doom",
                "Seek help", "Easy: On", "Prologue", "Reveal"):
        assert key in catalogue["strings"], (code, "missing interface label", key)
    cave = "In the natural caves here, torch and lamp drink their fuel twice as fast."
    assert catalogue["messages"].get(cave) not in (None, cave), (code, "cave warning")
    missing = dungeon_message_keys() - catalogue["messages"].keys()
    assert not missing, (code, "missing dungeon log entries", sorted(missing)[:5])
    for key in ("Message log language", "Choose the language for new messages in the game log.",
                "Choose the language for menus, controls, and status text.", "Follow interface language"):
        assert catalogue["strings"].get(key) not in (None, key), (code, "log setting", key)
    # These messages reach the printer through variables or composed arguments.
    # Losing a key in every locale would otherwise pass comparison with German.
    for key in ("%^s holds its ground.", "%^s yields to %s.", "%^s dies of poisoning.",
                "The %s shatters!", "You are unable to break the quartz with your %s.",
                "You have freed a Silmaril!", "Choose a foe to challenge with your contest.",
                "The thrall speaks of %d ancient %s.", "There is a strange tension in the air.",
                "Achievement unlocked: %s", "Lamp oil stored: %d/%d turns."):
        assert catalogue["messages"].get(key) not in (None, key), (code, "log message", key)
    # The 12-byte HUD field has six bytes left after a value like 41/41
    # and its separator. Longer abbreviations used to fall back to English.
    for key in ("Hth", "Vce"):
        assert len(catalogue["strings"][key].encode("utf-8")) <= 6, (code, key)
    # ability_browser_state_heading() splits at the first pair of spaces.
    heading = catalogue["strings"]["Lvl Ability                       State"]
    columns = re.split(r" {2,}", heading)
    assert len(columns) == 2 and all(columns), (code, "ability headings", heading)
    assert catalogue["strings"]["Ability"] in columns[0], (code, heading)
    assert columns[1] != "State", (code, heading)
    # These ordinary UI labels are not names, abbreviations or shared
    # vocabulary in any supported locale. Key coverage alone must not let an
    # English copy-through catalogue pass as translated.
    for label in ("Configure movement", "World Generation", "Compact Health Bar",
                  "Weapon", "Arrows", "Rename", "Enabled"):
        assert catalogue["strings"][label] != label, (code, "untranslated UI label", label)
    unchanged = 0
    variants = catalogue["emberfall"]
    assert variants.keys() <= (catalogue["strings"].keys() | catalogue["messages"].keys())
    for key in ("You have freed a Silmaril!", "Morgoth", "Main Quest: The Silmaril"):
        assert key in variants and variants[key] != catalogue["strings"].get(
            key, catalogue["messages"].get(key)), (code, key)
    groups = ("strings", "messages", "narrative", "emberfall")
    for group in groups:
        entries = catalogue[group]
        # A locale may cover additional English source strings before the
        # rest catch up. Require every shared key and check all extra values.
        assert reference[group].keys() <= entries.keys(), (
            code, group, "missing", reference[group].keys() - entries.keys())
        for source, text in entries.items():
            where = (code, group, source)
            assert isinstance(text, str) and text.strip(), (*where, "empty translation")
            assert not any(char in text for char in ("\ufffd", "\u2047", "\x00", "▁")), (*where, "invalid text")
            assert not any(unicodedata.category(ch) in ("Co", "Cs", "Cn")
                           or (unicodedata.category(ch) == "Cc" and ch not in "\n\t")
                           for ch in text), (*where, "invalid Unicode character")
            assert "<unk>" not in text, (*where, "unconverted token")
            for artifact in ("Wikipedia", "Wayback Machine"):
                assert artifact not in text or artifact in source, (*where, "model artifact")
            if group == "narrative":
                markers = r"\[(?:newpage|highlight|monster name|artifact name)\]|\{[A-Z_]+\}|[+-]?\d+"
                # The hyphens in a 1-in-6 probability are not minus signs.
                english = re.sub(r"(\d)-in-(\d)", r"\1 in \2", source)
                assert sorted(re.findall(markers, english)) == sorted(re.findall(markers, text)), where
                if source.startswith("[Press any key"):
                    assert text.startswith("[") and text.endswith("]"), where
                for a, b in zip(source.split("\n"), text.split("\n"), strict=True):
                    if a in ("", "[highlight]", "[newpage]"):
                        assert a == b, (*where, "page markers and blank lines")
                    assert len(b.encode()) < 2048, (*where, "paragraph too long")
            if source not in LITERAL_PERCENT_DESCRIPTIONS:
                tokens = FORMATS.findall(text)
                assert tokens == FORMATS.findall(source), (*where, "format tokens", tokens)
                assert all(not token.endswith("n") for token in tokens), (*where, "unsafe format")
            assert source.count("\n") == text.count("\n"), (*where, "newlines")
            # Proper names may retain source orthography. Other alphabetic
            # characters must belong to the target script (or Latin bindings).
            allowed = SCRIPTS.get(code, ("LATIN",))
            unexpected = {ch for ch in text if ch not in source
                          and unicodedata.category(ch) in ("Lu", "Ll", "Lt", "Lo")
                          and not unicodedata.name(ch, "").startswith(allowed)}
            assert not unexpected, (*where, "wrong script", sorted(unexpected))
            unchanged += text == source
    count = sum(len(catalogue[group]) for group in groups)
    assert unchanged < count // 10, (code, "too many unchanged source entries", unchanged)
    print(f"{code}: PASS; {count} entries; {unchanged} unchanged labels/names")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--language", choices=available_languages()[1:])
    args = parser.parse_args()
    help_dir = ROOT / "lib/help"
    reference = load(help_dir / "ui.de.json")
    codes = [args.language] if args.language else available_languages()[1:]
    for code in codes:
        check(code, load(help_dir / f"ui.{code}.json"), reference)


if __name__ == "__main__":
    main()
