#!/usr/bin/env python3
"""Validate UI catalogue coverage and formatting for every selectable locale.

English is the source fallback. Check completed packs against the game
sources and all indirect keys as well as the shared baseline.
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


FULL_TRANSLATIONS = frozenset(available_languages()[1:])
CJK = frozenset({"ja", "ko", "zh"})
# Expanded packs also cover short controls, the roll log and journal.
EXPANDED_PACKS = CJK | {"bg", "cs", "da", "fi", "hu", "it", "nb", "nl", "pl", "pt", "ro", "ru", "sv", "tr", "uk"}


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
            # Turkish puts the percent sign between the sign and the number.
            numeric_text = re.sub(r"([+-])%(?=\d)", r"\1", text) if code == "tr" else text
            assert sorted(re.findall(numbers, source)) == sorted(re.findall(numbers, numeric_text)), (code, source, text)
            assert source.count("%") == text.count("%"), (code, source, text)


def check_game_sources(code, catalogue):
    """Catch missing English keys even if every other pack lacks them."""
    messages = catalogue["messages"]
    labels = catalogue["strings"] | messages
    story = catalogue["narrative"]
    # The mixed-name wrappers in monster-desc.c and the Turkish frequency
    # adverb are chosen through variables. Check these even when the literal
    # scanner cannot see them.
    if code in ("fi", "tr"):
        for key in ("the creature %s (accusative)", "the creature %s (genitive)"):
            assert labels.get(key) not in (None, key), (code, "mixed monster name", key)
    if code == "tr":
        for key in (" most of the time", "something (accusative)", "%d%%", "%.0f%%", "%d.%d"):
            assert labels.get(key) not in (None, key), (code, "Turkish form", key)
    if code == "hu":
        for key in ("something (accusative)", "something (instrumental)",
                    "the creature %s (accusative)", "the creature %s (instrumental)",
                    "the item %s (accusative)", "the item %s (bare_accusative)",
                    "the item %s (instrumental)"):
            assert labels.get(key) not in (None, key), (code, key)
    if code in ("hu", "ro"):
        for row in (ROOT / "lib/edit/terrain.txt").read_text(encoding="utf-8-sig").splitlines():
            if row.startswith("N:"):
                _, serial, name = row.split(":", 2)
                if int(serial) in {3, 101} or 16 <= int(serial) <= 29:
                    assert f"{name} (trap object)" in labels, (code, name)
                if code == "ro" and name != "unused" and int(serial) not in (84, 85, 86, 87, 100, 102):
                    # Dynamic water, ice, lava and acid descriptions are mass nouns.
                    terrain = "unknown square" if int(serial) == 0 else name
                    assert f"{terrain} (location)" in labels, (code, terrain)
                    if not 76 <= int(serial) <= 79:  # The named forge is already definite.
                        assert f"{terrain} (in view)" in labels, (code, terrain)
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
            # Recall can compose a depth from two labels or translate
            # the whole location. Object case is a separate choice.
            if path.name == "monster-lore.c" and function == "ui_text":
                if key == "at %d feet" and code not in ("fi", "hu", "ro", "sv"):
                    continue
                if key == "the creature %s (accusative)" and code not in ("fi", "hu"):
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
    # "Normal" is also the speed label in several Latin-script languages.
    assert labels["Normal"] and (code in ("da", "de", "es", "fr", "nb", "pt", "ro", "sv", "tr")
                                  or labels["Normal"] != "Normal"), code
    for key in ("Darkness", "(pick)"):
        assert labels.get(key) not in (None, key), (code, "indirect label", key)
    # The touch pane renders two lines. Settings, the binding warning and
    # the illustrated tutorial all identify that same button.
    confirm = labels["Confirm (pick)"]
    assert confirm == f"{labels['Confirm']} {labels['(pick)']}", (code, confirm)
    assert confirm in labels["Bind Confirm (pick) to another main-panel button first."], code
    device = load(ROOT / f"lib/help/reference.{code}.json")["device"]
    assert device["(pick)"] == labels["(pick)"], (code, "touch pane", "(pick)")

    # Carry-limit names reach the log as arguments rather than format strings.
    # These diagnostics go through msg_print with a framing marker.
    # The oath text is used when a banned oath has no authored warning.
    monster = (ROOT / "src/monster/monster-attr.c").read_text(encoding="utf-8")
    for warning in re.findall(r'\bmsg_debug\("([^"]+)"\)', monster):
        framed = f"<< {warning} >>"
        assert framed in messages and messages[framed] != framed, (code, framed)
    fallback = "Thy oath lies shattered, and thy name is marked in shame for this age."
    assert fallback in story and story[fallback] != fallback, (code, fallback)
    limits = (ROOT / "src/object/object-inventory-limits.c").read_text(encoding="utf-8")
    names = set(re.findall(r'SDL_strlcpy\(carry_limit_last_label,\s*"([^"]+)"', limits))
    names.update(re.findall(r'return "([^"]+)";',
        limits.split("cptr inventory_limit_group_name(", 1)[1].split("\n}", 1)[0]))
    assert {"torches", "permanent lights", "oil container slots"} <= names
    assert not names - labels.keys(), (code, "capacity labels", names - labels.keys())
    assert "lesser jewels or Feanorian lamps" in catalogue["emberfall"]
    assert labels["no "].rstrip() == labels["no"], (code, "inconsistent settings toggle")

    # These screen labels are selected dynamically, before numbers,
    # vault names and quest names are interpolated.
    generation = ROOT / "src/level-generation"
    screen = (generation / "level-generation-screen.c").read_text(encoding="utf-8")
    level_labels = {"ready", "running", "Complete", "(waiting)", "(none)"}
    for array in ("level_gen_stage_debug_labels", "level_gen_stage_user_labels", "level_gen_stage_status"):
        body = screen.split(array + "[LEVEL_GEN_STAGE_COUNT] = {", 1)[1].split("};", 1)[0]
        level_labels.update(re.findall(r'"([^"]+)"', body))
    level_labels.update(re.findall(r'level_gen_screen_field\([^;]*?"([^"]+)"', screen))
    state = (generation / "level-generation-state.c").read_text(encoding="utf-8")
    modes = state.split("const char* level_gen_partition_mode_name(", 1)[1].split("\n}", 1)[0]
    level_labels.update(re.findall(r'return "([^"]+)"', modes))
    planning = (generation / "level-generation.c").read_text(encoding="utf-8")
    level_labels.update(re.findall(r'cptr (?:progress|plan|summary|pending|breakdown) = "([^"]+)"',
                                   screen + state + planning))
    assert not level_labels - labels.keys(), (code, "generation screen", level_labels - labels.keys())
    # wizard2.c prints the next bit-field at column +32. Term cells
    # store bytes, so an accented heading can otherwise overwrite it.
    for key in ("+------------FLAGS1------------+", "+------------FLAGS2------------+",
                "+------------FLAGS3------------+", "AFFECT..........SLAY.......BRAND",
                "SUST.......IMM..RESIST........."):
        assert len(labels[key].encode("utf-8")) <= 32, (code, "wide flag heading", key)
    # prt_state() has COL_SPEED - COL_STATE bytes. Spaces used for
    # padding can fall outside the field, but the label and count must fit.
    for key in ("Stealth   ", "Smithing  ", "Fletching ", "Rage      ", "Entranced!", "Pack %5d"):
        text = labels[key] % 3 if key == "Pack %5d" else labels[key].rstrip()
        assert len(text.encode("utf-8")) <= 13, (code, "wide status", key, text)
    assert len({labels[key] for key in ("St", "St (stun)", "St (starving)")}) == 3, (
        code, "ambiguous status")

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
    if code in FULL_TRANSLATIONS:
        assert catalogue.get("hint_terms"), (code, "missing inflected hint terms")
    if code in ("cs", "da", "fi", "hu", "nb", "nl", "pl", "ro", "sv"):
        cases = catalogue["item_cases"]
        assert {"You see %s.", "You cannot lift %s.", "You no longer have the %s (%c)."} <= cases.keys()
        if code == "sv":
            for key in ("Kills", " dead", "alive"):
                assert len(catalogue["strings"][key].encode("utf-8")) <= 5, key
            assert catalogue["strings"][" (%d%%)"] == " (%d %%)"
        if code in ("da", "nb", "sv"):
            assert catalogue["strings"]["Wield %s? "].count("%s") == 1
            assert catalogue["strings"]["%d of your"].endswith(" ")
            pack, harness = {
                "da": ("rygsækken", "bæreremmen"),
                "nb": ("ryggsekken", "bærereima"),
                "sv": ("ryggsäcken", "bärremmen"),
            }[code]
            assert catalogue["strings"]["Pack (definite)"] == pack
            assert catalogue["strings"]["Harness (definite)"] == harness
        if code in ("da", "hu", "nb", "nl", "ro", "sv"):
            assert "Your %s glows softly." in catalogue["string_item_cases"]
        if code in ("da", "fi", "hu", "nb", "nl", "ro", "sv"):
            assert "There is no more %s here." in cases
            assert cases.keys() & catalogue["emberfall"].keys() == catalogue["emberfall_item_cases"].keys()
        for group, rules in (("messages", cases), ("emberfall", catalogue.get("emberfall_item_cases", {})),
                             ("strings", catalogue.get("string_item_cases", {}))):
            for key, fields in rules.items():
                assert key in catalogue[group] and isinstance(fields, list), key
                slots = list(re.finditer(r"%\^?s", catalogue[group][key]))
                assert len(slots) == len(fields), (key, fields)
                for match, form in zip(slots, fields):
                    if form is None:
                        continue
                    if code == "hu":
                        assert form in ("accusative", "instrumental", "subject",
                                        "nominative", "bare", "bare_accusative"), (key, form)
                        continue
                    if code == "fi":
                        assert form in ("genitive", "partitive", "nominative"), (key, form)
                        continue
                    if code == "ro":
                        assert form in ("definite", "indefinite", "subject", "bare", "storage", "target"), (key, form)
                        if form == "target":
                            assert re.search(r"[a-zăâîșț]+ $", match.string[:match.start()], re.I), key
                        continue
                    if code in ("da", "nb", "sv") and form in (
                            "plural_subject", "plural_definite", "plural_possessive"):
                        continue
                    if code in ("da", "nb", "nl", "sv"):
                        assert form in ("definite", "indefinite", "subject", "possessive", "bare", "storage")
                        continue
                    assert form in ("accusative", "genitive", "instrumental", "nominative", "storage")
                    assert match.start() and match.string[match.start() - 1] == " ", (key, form)
    if code in ("cs", "pl"):
        storage = "destination" if code == "cs" else "genitive"
        for key in (f"Pack ({storage})", f"Harness ({storage})", "Weak (hero)",
                    "something (instrumental)", "something (dative)"):
            assert catalogue["strings"][key] != key, key
    counts = catalogue.get("count_forms", {})
    assert counts.keys() <= catalogue["strings"].keys(), (code, "unknown count label")
    if code == "ro":
        for key in ("Before you stands ", "You are here ", "It is here ", "They are here ",
                    "She is here ", "He is here ", "resisted (plural)"):
            assert key in catalogue["strings"], (code, key)
        for key in catalogue["strings"]:
            if key.startswith("forge 'Orodruth'") and key.endswith(" (location)"):
                assert key in catalogue["emberfall"], key
        required = {"arrows", "charges", "oil flasks", "wolves", "spiders",
                    "serpents", "vampires", "starting curse stacks", "curses",
                    "turns", "sanctity targets"}
        assert required <= counts.keys(), (code, required - counts.keys())
        assert all(many == "de " + few for one, few, many in counts.values()), code
        for key in ("Kills", " dead", "alive"):
            assert len(catalogue["strings"][key].encode()) <= 5, (code, key)
        for word in ("creature", "horror", "dragon", "demon", "orc", "troll", "spider",
                     "wolf", "hound", "human", "elf", "spirit", "up shaft", "down shaft",
                     "up staircase", "down staircase"):
            article = "o" if word in ("creature", "horror", "up staircase", "down staircase") else "un"
            assert catalogue["narrative"][word] == article + " " + catalogue["strings"][word], word
    if code in ("hu", "tr"):
        # In both languages a noun following a cardinal number stays singular.
        required = {"arrows", "charges", "oil flasks", "wolves", "spiders",
                    "serpents", "vampires", "starting curse stacks", "curses",
                    "turns", "sanctity targets"}
        assert required <= counts.keys(), (code, required - counts.keys())
        assert all(len(set(forms)) == 1 for forms in counts.values()), code
        # The monster browser shares a five-byte column between the kill
        # count and the life status of a unique creature.
        for key in ("Kills", " dead", "alive"):
            label = catalogue["strings"][key]
            assert len(label.encode("utf-8")) <= 5, (code, key, label)
    if code in ("bg", "cs", "pl", "ru", "uk"):
        required = {"arrows", "charges", "oil flasks", "wolves", "spiders",
                    "serpents", "vampires", "starting curse stacks", "curses"}
        if code in ("bg", "cs", "pl", "uk"):
            required.update(("turns", "sanctity targets"))
        assert required <= counts.keys(), (code, "missing count forms", required - counts.keys())
    for key, forms in counts.items():
        assert isinstance(forms, list) and len(forms) == 3, (code, key, forms)
        for form in forms:
            assert isinstance(form, str) and form == form.strip() and form.isprintable()
            assert form and not re.search(r"[%|\ufffd]", form), (code, key, form)
    if "hint_terms" in catalogue:
        rules = (ROOT / "src/sdl/ui/sdl-hint-quest-menu.c").read_text(encoding="utf-8")
        rules = rules.split("sdl_hint_quest_context_rules[] = {")[1].split("};")[0]
        sheets = (ROOT / "src/sdl/ui/sdl-screens.c").read_text(encoding="utf-8")
        rules += sheets.split("static void sdl_char_sheet_tooltip_attrs(")[1].split("};")[0]
        terms = set(re.findall(r'\{ "([^"]+)", TERM_', rules))
        terms.add("Cost to raise now:")
        variants = catalogue["hint_terms"]
        assert variants and variants.keys() <= terms, (code, variants.keys() - terms)
        forms = [part for value in variants.values() for part in value.split("|")]
        assert len(forms) <= 256, (code, "too many hint forms")
        for key, form in ((key, form) for key, value in variants.items() for form in value.split("|")):
            assert form.strip() == form and 0 < len(form.encode()) < 256, (code, form)
            # These are literal substrings, never printf templates.
            percent = "%150" if code == "tr" else "150%"
            assert form.isprintable() and "%" not in (
                form.replace(percent, "") if key == "above 150%" else form), (code, form)
    check_effects(code, catalogue["effects"])
    if code in FULL_TRANSLATIONS:
        check_game_sources(code, catalogue)
        # All packs must cover the original core, including new indirect
        # keys. Compare expanded packs with an independent peer as well.
        peers = ["fr"] if code == "de" else []
        if code in EXPANDED_PACKS:
            peers.append("ja" if code == "ru" else "ru")
        for peer in peers:
            shared = load(ROOT / f"lib/help/ui.{peer}.json")
            for section in ("strings", "messages", "narrative", "emberfall"):
                gaps = shared[section].keys() - catalogue[section].keys()
                assert not gaps, (code, section, "missing game entries", sorted(gaps)[:5])
    for key in welcome_translation_keys():
        assert key in catalogue["strings"], (code, "missing welcome translation", key)
        assert catalogue["strings"][key] != key, (code, "untranslated welcome text", key)
    # These can disappear from every catalogue at once, including the reference.
    # The message printer looks up the cave warning only in the messages table.
    for key in ("Blind", "Bl", "Status", "Monster", "Carriage", "Scancode %d",
                "%d Silmaril", "%d Silmarils", "Morgoth", "an unknown doom",
                "Seek help", "Easy: On", "Prologue", "Reveal"):
        assert key in catalogue["strings"], (code, "missing interface label", key)
    # These are independently selectable locations with different capacities
    # and access costs. In particular the belt holds one eligible item.
    locations = ("Pack", "Harness", "Belt", "Quiver")
    assert len({catalogue["strings"][key].strip().casefold() for key in locations}) == len(locations), (
        code, "ambiguous storage locations")
    cave = "In the natural caves here, torch and lamp drink their fuel twice as fast."
    assert catalogue["messages"].get(cave) not in (None, cave), (code, "cave warning")
    missing = dungeon_message_keys() - catalogue["messages"].keys()
    assert not missing, (code, "missing dungeon log entries", sorted(missing)[:5])
    for key in ("Message log language", "Choose the language for new messages in the game log.",
                "Choose the language for menus, controls, and status text.", "Follow interface language"):
        assert catalogue["strings"].get(key) not in (None, key), (code, "log setting", key)
    # These messages reach the printer through variables or composed arguments.
    # Losing a key in every locale would otherwise pass a catalogue comparison.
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
    if code in CJK:
        # A compact HUD slot is five bytes wide, even when SDL subsequently
        # paints the field in a proportional font.
        labels = catalogue["strings"]
        for key in ("Fa", "Sl", "VS", "Pt", "Wb", "Sn", "Rm", "Ru", "Cv", "BC", "Lb", "Ch", "Bl"):
            assert len(labels[key].encode()) <= 5, (code, "HUD collision", key, labels[key])
        assert len({labels[k] for k in ("Fa", "Sl", "VS")}) == 3, code
        assert labels["Focused"] != labels["Concentration"], code
        assert labels["Disp"] not in (labels["Exam"], labels["Ex"]), code
        # Term_putstr has one byte per cell. Keep both gestures in the
        # 45-column phone footer before it falls back to a tap-only hint.
        for key in ("Swipe tabs, drag to scroll", "Swipe tabs; tap to recall"):
            assert len(labels[key].encode()) <= 45, (code, key, labels[key])
        for action in ("use", "drop", "delete", "inspect", "equip", "take off"):
            hint = labels["Swipe tabs; tap row: %s"] % labels[action]
            assert len(hint.encode()) <= 45, (code, action, hint)
        assert catalogue["narrative"].get("Are you certain you wish to break your Oath of Silence?"), code
        for key in (
                "Varda blessed me with the radiant %s and unlocked the Oath of Light.",
                "Sils", " *Tale    Score     Sil  Dth  Res  Last played", "A Dream Upon the Dark Lord",
                "One Jewel Is Enough", "A Map of the Iron Hells",
                "...and land somewhere deeper in the Iron Hells.",
                "You hear a cry of vengeance echo through the iron hells.",
                "A Forge of the Enemy", "An Enchanted Forge of the Enemy", "II - Blessings of the West",
                "*** DEBUG: Tale debug - a:add-curse  c:clear-all  e:+death  1-3:+sils  any:key:exit ***",
                "the Chambers of Thu", "Kheled-Zaram"):
            assert variants.get(key) not in (None, key), (code, "alternate setting", key)
    for key in ("You have freed a Silmaril!", "Morgoth", "Main Quest: The Silmaril"):
        assert key in variants and variants[key] != catalogue["strings"].get(
            key, catalogue["messages"].get(key)), (code, key)
    groups = ("strings", "messages", "narrative", "emberfall")
    for group in groups:
        entries = catalogue[group]
        # A locale may cover additional English source strings before the
        # rest catch up. Require every shared key and check all extra values.
        missing = reference[group].keys() - entries.keys()
        assert not missing, (code, group, "missing", missing)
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
                # Turkish prefixes a percent sign to the same number.
                # Keep the consuming fields in the exact source order.
                expected = FORMATS.findall(source)
                if code == "tr":
                    for i, match in enumerate(FORMATS.finditer(source)):
                        if match[0].endswith(("d", "f")) and source.startswith("%%", match.end()):
                            expected[i], expected[i + 1] = "%%", expected[i]
                assert tokens == expected, (*where, "format tokens", tokens)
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
