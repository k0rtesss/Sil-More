#!/usr/bin/env python3
"""Check shipped tutorial translations against the English catalogue."""
import hashlib
import json
from pathlib import Path
import re
import unicodedata

ROOT = Path(__file__).resolve().parents[1]
LANGUAGES = ("ru", "fr", "de", "es", "it", "pt", "uk", "pl", "nl",
             "tr", "ro", "cs", "hu", "sv", "bg", "da", "fi", "nb", "ja", "ko", "zh")
CJK_SCRIPTS = {
    "ja": ("CJK", "HIRAGANA", "KATAKANA", "IDEOGRAPHIC"),
    "ko": ("HANGUL",),
    "zh": ("CJK",),
}
DICE = re.compile(r"(?<![a-z0-9])(?:\d+d(?:\d+|X)|Xd1)(?![a-z0-9])", re.ASCII | re.IGNORECASE)
BAD_TEXT = re.compile(r"[\ufffd\u2047▁]|\?{3}")
HELP_KEY_BINDING = re.compile(r"\(\^?[!-~]\)$")
ATTACK_SUMMARY = (
    "Attack + d20 must exceed Evasion + d20; ties miss. "
    "On a hit, Protection is rolled and subtracted from damage."
)


def source_hash(lesson):
    text = "\0".join([lesson["title"], *(step["text"] for step in lesson["steps"])])
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def check_alphabet(language, value, location, source=""):
    alphabets = ("LATIN", "CYRILLIC") if language in ("ru", "uk", "bg") else ("LATIN",)
    alphabets += CJK_SCRIPTS.get(language, ())
    unexpected = {ch for ch in value if ch not in source
                  and unicodedata.category(ch) in ("Lu", "Ll", "Lt", "Lo")
                  and not unicodedata.name(ch, "").startswith(alphabets)}
    assert not unexpected, (language, location, "unexpected characters", sorted(unexpected))


def check(language, locale, english, keys):
    assert locale["version"] == 1 and locale["language"] == language
    assert set(locale["lessons"]) == {lesson["id"] for lesson in english["lessons"]}
    placeholders = lambda text: sorted(re.findall(r"\{[^}]*\}", text))
    story = dict(json.loads((ROOT / "lib/pref/generic_lore_help.json").read_bytes())["descriptions"])
    titles = {
        "status.song_elbereth_effect", "menu.halls", "tale.silmaril", "tale.escape",
        "monster.rf4_noldorbane", "monster.rf4_sindarbane"}
    titles.update(f"ability.{i}.preview" for i in (140, 154, 160, 161, 165))
    titles.update(f"effect.{i}" for i in (313, 316, 401))
    titles.update(f"terrain.{i}" for i in range(76, 80))
    titles.update(f"quest.{i}" for i in range(1, 7))
    count = 0
    for lesson in english["lessons"]:
        translated = locale["lessons"][lesson["id"]]
        assert translated["source_sha256"] == source_hash(lesson), (language, lesson["id"], "translation needs review")
        assert translated["title"].strip() and len(translated["title"].encode("utf-8")) < 320
        assert not BAD_TEXT.search(translated["title"]), (language, lesson["id"])
        check_alphabet(language, translated["title"], lesson["id"])
        alt = translated.get("emberfall", {})
        if lesson["id"] in titles:
            title = alt["title"]
            assert title.strip() and len(title.encode("utf-8")) < 320, (language, lesson["id"])
            check_alphabet(language, title, lesson["id"])
        if "steps" in alt:
            assert len(alt["steps"]) == len(lesson["steps"]), (language, lesson["id"])
        for i, step in enumerate(lesson["steps"]):
            if step["text"] not in story:
                continue
            text = alt["steps"][i]
            where = (language, lesson["id"], i, "Emberfall")
            source = story[step["text"]]
            assert text and text != source and not BAD_TEXT.search(text), where
            assert len(text.encode("utf-8")) < 3072, where
            check_alphabet(language, text, where)
            assert placeholders(text) == placeholders(source), where
            assert sorted(DICE.findall(text)) == sorted(DICE.findall(source)), where
        assert len(translated["steps"]) == len(lesson["steps"]), lesson["id"]
        for source, text in zip(lesson["steps"], translated["steps"]):
            assert text.strip(), lesson["id"]
            check_alphabet(language, text, lesson["id"])
            if language in ("ru", "uk", "bg"):
                assert re.search("[А-Яа-яЁё]", text), lesson["id"]
            elif language in CJK_SCRIPTS:
                assert any(unicodedata.name(ch, "").startswith(CJK_SCRIPTS[language])
                           for ch in text), (language, lesson["id"], "untranslated page")
            elif len(source["text"].split()) >= 5:
                assert text != source["text"], (language, lesson["id"], "untranslated page")
            assert placeholders(source["text"]) == placeholders(text), lesson["id"]
            assert sorted(DICE.findall(source["text"])) == sorted(DICE.findall(text)), (language, lesson["id"], "dice")
            # Leave room for the longest localized public runtime context.
            assert len(text.encode("utf-8")) < 3072, lesson["id"]
            if language not in CJK_SCRIPTS:
                assert max(len(word.encode("utf-8")) for word in text.split()) < 192
            assert not BAD_TEXT.search(text), (language, lesson["id"])
            count += 1
    for group in ("strings", "patterns"):
        expected = keys[group]
        if group == "strings":
            # The first-attack fallback can precede a detailed roll.
            summary = locale[group][ATTACK_SUMMARY]
            assert summary != ATTACK_SUMMARY and summary.count("d20") == 2, language
        assert set(locale[group]) == expected, (language, group)
        extra = locale["emberfall"][group]
        assert extra.keys() <= locale[group].keys(), (language, group)
        for source, text in (*locale[group].items(), *extra.items()):
            formats = lambda value: re.findall(r"%(?:%|[+\-.\d]*[dsuf])", value)
            assert formats(source) == formats(text), source
            assert source.count("%dd%d") == text.count("%dd%d"), (language, source, "damage dice")
            assert text.strip() and not BAD_TEXT.search(text), source
            check_alphabet(language, text, source)
    print(f"{language} tutorial catalogue: PASS ({len(locale['lessons'])} lessons, {count} pages)")


def main():
    help_dir = ROOT / "lib/help"
    english = json.loads((help_dir / "tutorials.json").read_text(encoding="utf-8"))
    locales = {code: json.loads((help_dir / f"tutorials.{code}.json").read_text(encoding="utf-8"))
               for code in LANGUAGES}
    keys = {group: set(locales["ru"][group]) for group in ("strings", "patterns")}
    references = {code: json.loads((help_dir / f"reference.{code}.json").read_text(encoding="utf-8"))
                  for code in LANGUAGES}
    # Include individually coloured phrases and keyboard-only captions.
    direction_labels = {"- Yellow", "N", "E", "S", "W"}
    full_help = set(references["ru"]["help"]) - direction_labels
    assert {"Inventory Browser", "use / equip", "preview details", "15 Silmarils",
            "does not create a checkpoint", "critical dice"} <= full_help
    expected_device = set(references["ru"]["device"]) | set(locales["ru"].get("device", {}))
    string_literal = r'"(?:\\.|[^"\\])*"'
    for path in ("src/birth/birth-skills.c", "src/sdl/input/sdl-touch-tutorial.c"):
        source_code = (ROOT / path).read_text(encoding="utf-8")
        calls = re.findall(r"tutorial_device_text\(\s*((?:" + string_literal + r"\s*)+)\)", source_code)
        used = {"".join(json.loads(part) for part in re.findall(string_literal, call)) for call in calls}
        assert used <= expected_device, (path, "missing control-guide strings", used - expected_device)
    formats = re.compile(r"%(?:%|[-+.0-9]*[csdiuf])")
    tags = re.compile(r"</?[atyngvru]>|</>")
    for code, locale in locales.items():
        check(code, locale, english, keys)
        for hint in ("Select the item, then choose %s.", "Select the required item and choose %s.",
                     "Choose a %s row, then confirm the change."):
            assert hint in locale["strings"], (code, "menu hint", hint)
        reference = references[code]
        assert reference["version"] == 1 and reference["language"] == code
        ui = json.loads((help_dir / f"ui.{code}.json").read_text(encoding="utf-8"))["strings"]
        active = "- Tab chooses among equipped/Harness gear; ready Pack weapons first."
        assert "Tab" in reference["help"][active], (code, "active gear shortcut")
        bindings = "Current bindings (Options > Input Options > Keyboard Input)"
        for menu in ("Options", "Input Options", "Keyboard Input"):
            assert ui[menu] in reference["help"][bindings], (code, "keyboard menu", menu)
        for action in ("Move to Harness", "Store in Pack"):
            label = ui[action]
            for lesson in english["lessons"]:
                for step, text in zip(lesson["steps"], locale["lessons"][lesson["id"]]["steps"]):
                    if action in step["text"]:
                        assert label in text, (code, lesson["id"], "inventory command", label)
            help_line = "- Inventory offers Move to Harness or Store in Pack for suitable gear."
            assert label in reference["help"][help_line], (code, "inventory help", label)
        device = {**reference.get("device", {}), **locale.get("device", {})}
        expected_help = full_help
        if code in CJK_SCRIPTS or code in ("bg", "cs", "da", "fi", "hu", "it", "nb", "nl", "pl", "pt", "ro", "ru", "sv", "tr", "uk"):
            expected_help = full_help | direction_labels
            for short, key in zip(("N", "NE", "E", "SE", "S", "SW", "W", "NW"),
                                  ("North", "Northeast", "East", "Southeast",
                                   "South", "Southwest", "West", "Northwest")):
                assert reference["help"][short] == ui[key], (code, short)
        if code in CJK_SCRIPTS:
            traits, = (value for key, value in device.items() if "<v>UNIQUE</v>" in key)
            assert "<v>" in traits and "UNIQUE" not in traits, code
        assert set(reference["help"]) == expected_help, (code, "help pages")
        assert set(device) == expected_device, (code, "device tutorials")
        for source, translated in reference["help"].items():
            binding = HELP_KEY_BINDING.search(source)
            assert not binding or binding[0] in translated, (code, source, "keyboard shortcut")
        themed = reference["emberfall"]["help"]
        assert themed.keys() == references["ru"]["emberfall"]["help"].keys(), code
        assert themed.keys() <= reference["help"].keys(), code
        for source, translated in (*reference["help"].items(), *themed.items(), *device.items()):
            check_alphabet(code, translated, source, source)
            assert translated.strip() and not BAD_TEXT.search(translated), (code, source)
            assert "▁" not in translated and "<unk>" not in translated, (code, source, "unconverted text")
            assert not re.search(r"\b([^\W\d_]{2,})(?:\s+\1){3,}\b", translated, re.IGNORECASE), (code, source, "repeated words")
            assert formats.findall(source) == formats.findall(translated), (code, source, "control bindings")
            if code in CJK_SCRIPTS and source in device:
                # Localized callouts can emphasize a shorter phrase or move a
                # control name. Every color span must still close on this card.
                active = None
                for tag in re.findall(r"<[^>]+>|</>", translated):
                    assert tags.fullmatch(tag), (code, source, tag)
                    if tag.startswith("</"):
                        assert active and tag in ("</>", f"</{active}>"), (code, source, tag)
                        active = None
                    else:
                        assert not active, (code, source, tag)
                        active = tag[1]
                assert not active, (code, source, "unclosed color span")
            else:
                assert sorted(tags.findall(source)) == sorted(tags.findall(translated)), (code, source, "markup")
        print(f"{code}: {len(expected_help)} help entries and {len(device)} control-guide entries")


if __name__ == "__main__":
    main()
