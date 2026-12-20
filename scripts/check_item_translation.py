#!/usr/bin/env python3
"""Check all shipped item catalogues and run the real name and lore builders."""
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/item-translation"
HELP = ROOT / "lib/help"
EDIT = ROOT / "lib/edit"


def unique(pairs):
    result = dict(pairs)
    assert len(result) == len(pairs), "Duplicate translation key"
    return result


def sources():
    names = set()
    descriptions = {}
    for prefix, filename in (("K", "object"), ("E", "special"), ("A", "artefact"),
                             ("F", "flavor"), ("S", "set")):
        for line in (EDIT / (filename + ".txt")).read_text(encoding="utf-8-sig").splitlines():
            if line.startswith("N:"):
                key = prefix + line.split(":")[1]
                names.add(key)
            elif line.startswith("D:") and prefix in "KEA":
                descriptions[key] = descriptions.get(key, "") + line[2:]
    for line in (EDIT / "object-minimum.txt").read_text(encoding="utf-8-sig").splitlines():
        if line.startswith(("K:", "E:", "A:")):
            prefix, serial, description = line.split(":", 2)
            descriptions["M" + prefix + serial] = description
    alternate = dict(json.loads((ROOT / "lib/pref/generic_lore_items.json").read_bytes())["descriptions"])
    descriptions.update({"G" + k: alternate[v] for k, v in descriptions.items() if v in alternate})
    # English also replaces individual lore terms. Localized text bypasses
    # that pass, so a short description mentioning one needs its own variant.
    terms = json.loads((ROOT / "lib/pref/generic_lore.json").read_bytes())["terms"]
    patterns = [(re.compile(r"(?<!\w)" + re.escape(src) + r"(?!\w)",
                            0 if sensitive and sensitive[0] else re.IGNORECASE), dst)
                for src, dst, *sensitive in terms]
    for key, text in list(descriptions.items()):
        if key.startswith("M") and "G" + key not in descriptions:
            variant = text
            for pattern, replacement in patterns:
                variant = pattern.sub(replacement, variant)
            if variant != text:
                descriptions["G" + key] = variant
    return names, descriptions


def amounts(text, code):
    # A comma in "2,500 turns" would read as a decimal point in many
    # languages. Compare the integer values, keeping signs and dice intact.
    if code in ("en", "ja", "ko", "zh"):
        separator = ","
    elif code in ("da", "de", "nl", "ro", "tr"):
        separator = "."
    else:
        separator = " "
    text = re.sub(r"(?<=\d)" + re.escape(separator) + r"(?=\d{3}(?!\d))", "", text)
    return re.findall(r"[+-]?\d+(?:d\d+)?", text)


def check_catalogues():
    keys, descriptions = sources()
    locales = {f.stem.split(".")[1] for f in HELP.glob("ui.*.json")}
    assert {f.stem.split(".")[1] for f in HELP.glob("items.*.json")} == locales
    for code in sorted(locales):
        ui = json.loads((HELP / f"ui.{code}.json").read_bytes())["strings"]
        for label in ("Item language", "Choose the language for item names and descriptions, including artefacts and special items.",
                      "It grants you ", "It grants you the ability: ", "It grants you the abilities: "):
            assert ui[label] and ui[label] != label, (code, label)
        path = HELP / f"items.{code}.json"
        assert path.stat().st_size <= 2 * 1024 * 1024
        catalogue = json.loads(path.read_bytes(), object_pairs_hook=unique)
        assert catalogue["version"] == 1 and catalogue["language"] == code
        names, lore = catalogue["names"], catalogue["descriptions"]
        assert keys <= names.keys(), (code, keys - names.keys())
        assert descriptions.keys() <= lore.keys(), (code, descriptions.keys() - lore.keys())
        for key in ("Ring", "Amulet", "Staff", "Gem", "Horn", "Potion", "Herb", "Easter Egg",
                    "unknown", "not identified", "cursed", "charges", "turns", "uses", "discount",
                    "GK411", "bound by the Oath of Fëanor", "bound by the Furnace Covenant"):
            assert key in names, (code, key)
        assert names["GK411"] != names["K411"], code
        if code in ("ja", "ko", "zh"):
            for kind in ("item", "arrow", "bottle", "gem", "herb", "food", "torch", "weapon",
                         "pair", "boots", "bow", "metal", "horn", "ring", "staff", "helm",
                         "lamp", "shield", "mask", "axe", "spear", "jewel"):
                assert names.get("count:" + kind), (code, kind)
        if "proper_initials" in catalogue:
            proper = catalogue["proper_initials"]
            assert len(set(proper)) == len(proper) and all(word and " " not in word for word in proper)
        if code == "hu":
            nouns = {v for k, v in names.items() if re.fullmatch(r"G?K\d+", k)
                     or k in ("Ring", "Amulet", "Staff", "Gem", "Horn", "Potion", "Herb", "Easter Egg")}
            assert set(catalogue["articleless"]) <= nouns
            owned = catalogue["possessive"]
            assert owned.keys() <= nouns
            assert all(value and value.strip() == value and value.isprintable()
                       and not re.search(r"[%|#�]", value) for value in owned.values())
            nouns.update(owned.values())
            for form in ("accusative", "instrumental"):
                assert catalogue[form].keys() == nouns, (code, form)
                for key, word in catalogue[form].items():
                    assert word and word == word.strip() and word.isprintable(), (key, word)
                    assert not re.search(r"[%|#\ufffd]", word), (key, word)
        if code == "fi":
            assert {"Fëanorin", "Caedrenin", "Silmarilin"}.issubset(catalogue["proper_initials"])
            nouns = dict(value.split("|") for value in names.values() if "|" in value)
            assert catalogue["partitive"] == nouns
            assert catalogue["genitive"].keys() == nouns.keys()
            adjectives = catalogue["partitive_prefixes"]
            assert adjectives.keys() == catalogue["genitive_prefixes"].keys()
            assert all(key + " #" in names.values() for key in adjectives)
            for form in ("genitive", "partitive", "genitive_prefixes", "partitive_prefixes"):
                for key, word in catalogue[form].items():
                    assert word and word == word.strip() and word.isprintable(), (key, word)
                    assert not re.search(r"[%|#\ufffd]", word), (key, word)
        if code in ("da", "nb", "sv"):
            nouns = [v.split("|") for k, v in names.items() if "|" in v and (
                re.fullmatch(r"G?K\d+", k) or k in ("Ring", "Amulet", "Staff", "Gem",
                                                    "Horn", "Potion", "Herb", "Easter Egg"))]
            articles = catalogue["sentence_articles"]
            assert articles.keys() == catalogue["definite_forms"].keys() == {s for s, p in nouns}
            assert catalogue["plural_definite_forms"].keys() == {p for s, p in nouns}
            neuter = "ett" if code == "sv" else "et"
            assert set(articles.values()) == {"en", neuter, "-"}
            assert set(catalogue["genders"]) == {s for s, a in articles.items() if a == "-"}
            assert set(catalogue["genders"].values()) == {"en", neuter}
            assert catalogue["possessive_forms"].keys() <= articles.keys()
            for s, p in nouns:
                assert (catalogue["plural_definite_forms"][p].casefold() == p.casefold()) == (articles[s] == "-")
            tables = ("definite_forms", "plural_definite_forms", "possessive_forms")
            if code in ("nb", "sv"):
                tables += ("weak_forms", "plural_possessive_forms")
                assert catalogue["weak_forms"].keys() <= articles.keys()
                assert catalogue["possessive_forms"].keys() == {s for s, p in nouns if articles[s] != "-"}
                assert catalogue["plural_possessive_forms"].keys() == {p for s, p in nouns if articles[s] != "-"}
            for table in tables:
                for word, form in catalogue[table].items():
                    assert form and form.strip() == form and form.isprintable()
                    assert not re.search(r"[%|#\ufffd]", form), (word, form)
        if code == "nl":
            nouns = [v.split("|") for k, v in names.items() if "|" in v and (
                re.fullmatch(r"G?K\d+", k) or k in ("Ring", "Amulet", "Staff", "Gem",
                                                    "Horn", "Potion", "Herb", "Easter Egg"))]
            assert catalogue["definite_articles"].keys() == {s for s, p in nouns}
            assert catalogue["plural_articles"].keys() == {p for s, p in nouns}
            assert set(catalogue["definite_articles"].values()) == {"de", "het"}
            assert set(catalogue["plural_articles"].values()) == {"de"}
            for word, form in catalogue["definite_forms"].items():
                assert catalogue["definite_articles"][word] == "het"
                assert form.strip() == form and form.isprintable() and not re.search(r"[%|#\ufffd]", form)
        if code in ("cs", "pl"):
            singular = {forms.split("|")[0] for key, forms in names.items()
                        if (re.fullmatch(r"G?K\d+", key)
                            or key in ("Ring", "Amulet", "Staff", "Gem", "Horn", "Potion",
                                       "Herb", "Easter Egg")) and "|" in forms}
            if code == "cs":
                assert catalogue["genders"].keys() == singular
                assert set(catalogue["genders"].values()) == {"m", "f", "n"}
                assert {"Caedrenovu", "Fëanorovu"}.issubset(catalogue["proper_initials"])
            for form in ("accusative", "genitive", "instrumental"):
                table = catalogue[form]
                assert table.keys() == singular, (form, table.keys() ^ singular)
                for key, text in table.items():
                    assert text and text == text.strip() and text.isprintable(), (key, text)
                    assert not re.search(r"[%|#\ufffd]", text), (key, text)
        if code in ("de", "es", "fr", "it", "pt"):
            articles = catalogue["sentence_articles"]
            expected = {"de": {"ein", "eine", "einen"}, "es": {"un", "una"},
                        "fr": {"un", "une"}, "it": {"un", "uno", "una", "un’"},
                        "pt": {"um", "uma"}}
            assert set(articles.values()) == expected[code]
            if code in ("it", "pt"):
                plural_articles = catalogue["plural_articles"]
                assert set(plural_articles.values()) == ({"i", "gli", "le"} if code == "it"
                                                         else {"os", "as"})
                assert "Silmaril" in catalogue["proper_initials"]
            for key, forms in names.items():
                if key == "K0" or not (re.fullmatch(r"G?K\d+", key)
                        or key in ("Ring", "Amulet", "Staff", "Gem", "Horn", "Potion", "Herb", "Easter Egg")):
                    continue
                noun = forms.split("|")[0]
                matches = [word for word in articles if noun == word or noun.startswith(word + " ")]
                assert len(matches) == 1, (key, noun, matches)
                if code in ("it", "pt"):
                    plural = forms.split("|")[1]
                    matches = [word for word in plural_articles
                               if plural == word or plural.startswith(word + " ")]
                    assert len(matches) == 1, (key, plural, matches)
        if code == "tr":
            for kind in ("Ring", "Amulet", "Staff", "Gem", "Horn", "Potion", "Herb", "Easter Egg"):
                assert names["P:" + kind] and "|" not in names[kind]
            for key, value in names.items():
                if re.fullmatch(r"G?K\d+", key):
                    possessed = names[key.replace("K", "P")]
                    assert possessed.strip() and "|" not in value + possessed, key
        if code == "ro":
            forms = [v.split("|") for k, v in names.items()
                     if re.fullmatch(r"G?K\d+", k) or k in (
                         "Ring", "Amulet", "Staff", "Gem", "Horn", "Potion", "Herb", "Easter Egg")]
            articles = catalogue["sentence_articles"]
            assert set(articles.values()) == {"un", "o"}
            assert articles.keys() == catalogue["definite_forms"].keys() == {s for s, p in forms}
            assert catalogue["plural_definite_forms"].keys() == {p for s, p in forms}
            for table in ("definite_forms", "plural_definite_forms"):
                for key, word in catalogue[table].items():
                    assert word and word == word.strip() and word.isprintable(), (key, word)
                    assert not re.search(r"[%|#\ufffd]", word), (key, word)
            for key in names:
                if re.fullmatch(r"K\d+", key):
                    assert names["P" + key[1:]] in {"a", "al", "ai", "ale"}, key
                if re.fullmatch(r"GP\d+", key):
                    assert "GK" + key[2:] in names and names[key] in {"a", "al", "ai", "ale"}, key
        for key, text in names.items():
            assert text and all(text.split("|")) and text.count("|") <= 2, (code, key)
            template = re.fullmatch(r"G?[AE]\d+", key) or key in ("charges", "uses", "turns", "discount")
            assert text.count("#") == int(bool(template)), (code, key, text)
            assert "~" not in text and not text.startswith("& "), (code, key)
        for key, source in descriptions.items():
            text = lore[key]
            assert text and text != source, (code, key)
            tags = r"\[[a-z_, ]+\]|\|\|"
            assert re.findall(tags, text) == re.findall(tags, source), (code, key)
            tokens = amounts(source, "en")
            if tokens:
                translated = amounts(text, code)
                assert sorted(tokens) == sorted(translated), (code, key, tokens, translated)
            assert text.count("%") == source.count("%"), (code, key)
        # A compact rule can omit the subject or change word order. Its dice
        # and amounts must still be present in the full tooltip.
        for key, text in lore.items():
            if key.startswith("MK"):
                full = amounts(lore[key[1:]], code)
                for value in amounts(text, code):
                    assert value in full, (code, key, value)
        for key, text in [*names.items(), *lore.items()]:
            assert not any(bad in text for bad in ("\ufffd", "\0", "<unk>", "▁", "⁇")), (code, key)
    print(f"{len(locales)} catalogues cover {len(keys)} names and {len(descriptions)} descriptions each.")


CHECKS = r'''
#include "ui/ui-language.h"
#include "ui/character-dump.h"
#include "object/object-desc.h"
#include "spell/spell-damage.h"
#include "spell/spell-projection-internal.h"
#include "supplies.h"
#include "tutorial/tutorial.h"
#include "support/utf8.h"
static char captured[32768];

static void capture_text(byte attr, cptr s)
{
    (void)attr;
    SDL_strlcat(captured, s, sizeof(captured));
}

static cptr details(const object_type *o)
{
    captured[0] = '\0';
    text_out_hook = capture_text;
    screen_out_head(o);
    return captured;
}

static void verify_name(cptr text)
{
    assert(text[0] && !strpbrk(text, "#|~"));
    size_t left = strlen(text);
    while (left)
        assert(SDL_StepUTF8(&text, &left) != SDL_INVALID_UNICODE_CODEPOINT);
}

static void check_named_items(void)
{
    object_type o;
    char name[512], base[256], expected[512];
    op_ptr->opt[OPT_minimum_text_mode] = false;
    for (int id = 1; id < z_info->art_norm_max; ++id) {
        const artefact_type *art = &a_info[id];
        if (!art->text) continue;
        int k = lookup_kind(art->tval, art->sval);
        assert(k);
        object_prep(&o, k);
        o.name1 = id;
        o.ident = IDENT_KNOWN | IDENT_SPOIL;
        object_desc(name, sizeof(name), &o, true, 0);
        verify_name(name);
        assert(object_kind_translated_name(base, sizeof(base), k));
        cptr pattern = item_entry("A", id, false);
        assert(pattern);
        cptr slot = strchr(pattern, '#');
        assert(slot && !strncmp(name, pattern, slot - pattern));
        if ((language_uses_nordic_articles(item_language()) || streq(item_language(), "fi"))
                && slot != pattern && !slot[1]) {
            if (language_uses_nordic_articles(item_language())) {
                assert(item_inflect(base, sizeof(base), item_language(), "weak"));
                if (id >= 175 && id <= 178)
                    assert(streq(name, streq(item_language(), "sv") ? "Morgoths väldiga järnkrona"
                        : streq(item_language(), "nb") ? "Morgoths massive jernkrone"
                        : "Morgoths vældige jernkrone"));
            }
            item_lowercase_initial(base, sizeof(base));
            if (id == 1) {
                cptr ring = streq(item_language(), "fi") ? "Barahirin käärmesormus"
                    : streq(item_language(), "sv") ? "Barahirs ormring" : "Barahirs slangering";
                assert(streq(name, ring));
            }
        }
        if (streq(item_language(), "hu") && suffix(pattern, " #")) {
            if (!prefix(pattern, "„")) {
                assert(item_inflect(base, sizeof(base), "hu", "possessive"));
            }
            item_lowercase_initial(base, sizeof(base));
            if (id == 1) assert(streq(name, op_ptr->opt[OPT_generic]
                ? "Havren kígyós gyűrűje" : "Barahir kígyós gyűrűje"));
            char phrase[768];
            SDL_strlcpy(phrase, name, sizeof(phrase));
            assert(item_inflect(phrase, sizeof(phrase), "hu", "accusative"));
            if (id == 50) assert(streq(phrase, op_ptr->opt[OPT_generic]
                ? "Vrannik tőrét" : "Azaghâl tőrét"));
            if (id == 64) assert(streq(phrase, op_ptr->opt[OPT_generic]
                ? "a „Réstépő agyar” hosszúkardot" : "az „Orcrist” hosszúkardot"));
            SDL_strlcpy(phrase, name, sizeof(phrase));
            assert(item_inflect(phrase, sizeof(phrase), "hu", "instrumental"));
            if (id == 50) assert(streq(phrase, op_ptr->opt[OPT_generic]
                ? "Vrannik tőrével" : "Azaghâl tőrével"));
        }
        if (streq(item_language(), "tr") && suffix(pattern, " #")) {
            SDL_strlcpy(base, item_entry("P", k, false), sizeof(base));
            if (id == 1) assert(streq(name, "Barahir’in yılanlı yüzüğü"));
        }
        assert(streq(name + (slot - pattern), format("%s%s", base, slot + 1)));
        assert(strstr(details(&o), item_entry("A", id, true)));
    }

    op_ptr->opt[OPT_minimum_text_mode] = true;
    for (int id = 1; id < z_info->e_max; ++id) {
        const ego_item_type *e = &e_info[id];
        if (!e->text) continue;
        int k = 0;
        for (int j = 1; j < z_info->k_max && !k; ++j) {
            if (!k_info[j].name) continue;
            for (size_t s = 0; s < N_ELEMENTS(e->tval); ++s) {
                if (e->tval[s] == k_info[j].tval && k_info[j].sval >= e->min_sval[s]
                    && k_info[j].sval <= e->max_sval[s]) k = j;
            }
        }
        assert(k);
        object_prep(&o, k);
        if (ego_name_is_prefix(e_name + e->name)) object_set_ego_prefix(&o, id);
        else object_set_ego_suffix(&o, id);
        bool aware = k_info[k].aware;
        k_info[k].aware = false;
        o.ident = 0;
        cptr short_text = item_entry("ME", id, true);
        assert(short_text && !strstr(details(&o), short_text));
        o.ident = IDENT_KNOWN | IDENT_SPOIL;
        assert(object_kind_translated_name(base, sizeof(base), k));
        assert(object_special_translated_name(expected, sizeof(expected), id, base));
        object_desc(name, sizeof(name), &o, false, 0);
        assert(streq(name, expected));
        assert(strstr(details(&o), short_text));
        k_info[k].aware = aware;
    }
    op_ptr->opt[OPT_minimum_text_mode] = false;
}

static void check_elemental_rolls(void)
{
    /* A low damage percentile cannot damage equipment or advance the RNG.
     * Exercise both roll formats independently from the interface language. */
    const char* logs[] = { "cs", "da", "fi", "hu", "it", "ja", "ko", "nb", "nl", "pl", "pt", "ro", "ru", "sv", "tr", "uk", "zh", "en" };
    character_generated = true;
    show_elemental_item_rolls = true;
    for (size_t j = 0; j < N_ELEMENTS(logs); ++j) {
        log_set_language(logs[j]);
        u64b saved = Rand_state_export();
        sound_dam(1, 1, 6, 1);
        cptr sound = message_str(0);
        bool prefix_pct = streq(logs[j], "tr");
        bool spaced_pct = streq(logs[j], "fi") || streq(logs[j], "nb") || streq(logs[j], "sv");
        cptr percentile = prefix_pct ? "%16.7" : spaced_pct ? "16.7 %" : "16.7%";
        assert(strstr(sound, percentile));
        assert(strstr(sound, prefix_pct ? "%0.0000" : spaced_pct ? "0.0000 %" : "0.0000%"));
        if (streq(logs[j], "en")) {
            assert(prefix(sound, "[Elem sound]") && suffix(sound, "no trigger chance"));
        } else {
            assert(strstr(sound, log_text("Elemental roll: sound")));
            assert(!strstr(sound, "[Elem ") && !strstr(sound, "gate="));
            assert(suffix(sound, log_text("Elemental roll: no trigger chance")));
        }
        acid_damage_items(1, 1, 6, 1);
        assert(strstr(message_str(1), percentile));
        if (streq(logs[j], "en"))
            assert(streq(message_str(0), "[Elem acid] total=0 remaining=0 -> cdf<=50%"));
        else {
            assert(strstr(message_str(0), log_text("Elemental roll: acid")));
            assert(suffix(message_str(0), log_text("Elemental roll: cdf<=50%")));
            assert(!strstr(message_str(1), "[Elem "));
        }
        assert(saved == Rand_state_export() && streq(ui_language(), "en"));
    }
    log_set_language("ui");
    show_elemental_item_rolls = false;
    character_generated = false;
}

static void check_counted_nouns(void)
{
    const struct { int count; cptr arrow, charge; } examples[] = {
        {0, "стрел", "зарядов"}, {1, "стрелу", "заряд"}, {2, "стрелы", "заряда"},
        {5, "стрел", "зарядов"}, {11, "стрел", "зарядов"}, {12, "стрел", "зарядов"},
        {14, "стрел", "зарядов"}, {21, "стрелу", "заряд"}, {24, "стрелы", "заряда"},
        {25, "стрел", "зарядов"}, {111, "стрел", "зарядов"}, {112, "стрел", "зарядов"}
    };
    /* A Russian sentence can contain an English item name, and vice versa. */
    log_set_language("ru");
    for (size_t i = 0; i < N_ELEMENTS(examples); ++i) {
        int n = examples[i].count;
        assert(streq(log_count_text(n, "arrow", "arrows"), examples[i].arrow));
        assert(streq(log_count_text(n, "charge", "charges"), examples[i].charge));
        assert(streq(ui_count_text(n, "arrow", "arrows"), n == 1 ? "arrow" : "arrows"));
    }
    assert(streq(log_count_text(60, "serpents", "serpents"), "змеев"));
    assert(streq(log_count_text(2, "oil flask", "oil flasks"), "фляги с маслом"));
    ui_set_language("ru");
    log_set_language("en");
    assert(streq(ui_count_text(21, "arrow", "arrows"), "стрелу"));
    assert(streq(ui_text("arrow"), "стрела"));
    assert(streq(ui_count_text(3, "curse", "curses"), "проклятия"));
    assert(streq(log_count_text(5, "charge", "charges"), "charges"));
    log_set_language("ui");
    assert(streq(log_count_text(5, "charge", "charges"), "зарядов"));
    assert(streq(log_count_text(2, "item", "items"), log_text("items")));
    /* Two to four charges take the plural in Ukrainian. The quiver
     * prompt and the item list use different cases for one arrow. */
    ui_set_language("uk");
    assert(streq(ui_text("arrow"), "стріла"));
    assert(streq(ui_count_text(21, "arrow", "arrows"), "стрілу"));
    assert(streq(ui_count_text(22, "arrow", "arrows"), "стріли"));
    assert(streq(ui_count_text(12, "arrow", "arrows"), "стріл"));
    assert(streq(log_count_text(1, "charge", "charges"), "заряд"));
    assert(streq(log_count_text(24, "charge", "charges"), "заряди"));
    assert(streq(log_count_text(14, "charge", "charges"), "зарядів"));
    assert(streq(log_count_text(100, "wolves", "wolves"), "вовків"));
    assert(streq(log_count_text(2, "oil flask", "oil flasks"), "пляшки олії"));
    assert(streq(ui_count_text(5, "curse", "curses"), "проклять"));
    assert(streq(ui_count_text(1, "sanctity target", "sanctity targets"), "предмет"));
    assert(streq(ui_count_text(3, "sanctity target", "sanctity targets"), "предмети"));
    assert(streq(ui_count_text(11, "sanctity target", "sanctity targets"), "предметів"));
    assert(streq(ui_count_text(21, "turn", "turns"), "хід"));
    assert(streq(ui_count_text(12, "turn", "turns"), "ходів"));
    ui_set_language("pl");
    assert(streq(ui_count_text(1, "arrow", "arrows"), "strzałę"));
    assert(streq(ui_count_text(2, "arrow", "arrows"), "strzały"));
    assert(streq(ui_count_text(12, "arrow", "arrows"), "strzał"));
    assert(streq(ui_count_text(21, "arrow", "arrows"), "strzał"));
    assert(streq(ui_count_text(22, "arrow", "arrows"), "strzały"));
    assert(streq(log_count_text(24, "charge", "charges"), "ładunki"));
    assert(streq(log_count_text(114, "charge", "charges"), "ładunków"));
    assert(streq(log_count_text(1, "turn", "turns"), "turę"));
    assert(streq(log_count_text(100, "wolves", "wolves"), "wilków"));
    ui_set_language("ro");
    assert(streq(ui_count_text(1, "arrow", "arrows"), "săgeată"));
    assert(streq(ui_count_text(19, "arrow", "arrows"), "săgeți"));
    assert(streq(ui_count_text(20, "arrow", "arrows"), "de săgeți"));
    assert(streq(log_count_text(100, "wolves", "wolves"), "de lupi"));
    assert(streq(log_count_text(101, "charge", "charges"), "încărcături"));
    assert(streq(log_count_text(119, "turn", "turns"), "ture"));
    assert(streq(log_count_text(120, "turn", "turns"), "de ture"));
    cptr thrown = "can be thrown effectively (%d squares)";
    assert(suffix(ui_distance_format(thrown, 1), "%d pătrat"));
    assert(suffix(ui_distance_format(thrown, 19), "%d pătrate"));
    assert(suffix(ui_distance_format(thrown, 20), "%d de pătrate"));
    cptr bow = "It can shoot arrows %d squares (with your current strength).";
    assert(suffix(ui_distance_format(bow, 20), "%d de pătrate.  "));
    void (*old_hook)(byte, cptr) = text_out_hook;
    void (*old_flags)(const object_type *, u32b *, u32b *, u32b *) = object_info_out_flags;
    text_out_hook = capture_text;
    object_info_out_flags = object_flags;
    object_type amulet;
    object_prep(&amulet, 153);
    amulet.ident = IDENT_KNOWN | IDENT_SPOIL;
    captured[0] = 0;
    object_info_out(&amulet);
    assert(strstr(captured, "Protecție: foc, frig, otravă și întuneric."));
    text_out_hook = old_hook;
    object_info_out_flags = old_flags;
    char grouped[32];
    ui_grouped_number(grouped, sizeof(grouped), 1234567);
    assert(streq(grouped, "1.234.567"));
    ui_set_language("en");
}

static void check_items(void)
{
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    char buf[1024], base[256], suffix_name[256], expected[1024];
    object_type o;
    flavor_init();
    ui_set_language("en");
    item_set_language("en");
    assert(lore_set_generic(false));
    object_prep(&o, 64);
    object_desc(buf, sizeof(buf), &o, true, 0);
    assert(streq(buf, "a Longsword"));
    check_counted_nouns();
    check_elemental_rolls();
    object_prep(&o, 411);
    assert(lore_set_generic(true));
    object_desc_display(buf, sizeof(buf), &o, true, 0);
    assert(strstr(buf, "Resinwood Torch"));
    assert(lore_set_generic(false));
    for (size_t i = 1; i < count; ++i) {
        item_set_language(locales[i].code);
        assert(streq(item_language(), locales[i].code) && streq(ui_language(), "en"));
        assert(item_translation("Potion", false));
        op_ptr->opt[OPT_minimum_text_mode] = false;
        for (int k = 1; k < z_info->k_max; ++k) {
            if (!k_info[k].name) continue;
            object_prep(&o, k);
            assert(object_kind_translated_name(base, sizeof(base), k));
            object_desc_spoil(buf, sizeof(buf), &o, false, 0);
            verify_name(buf);
            assert(streq(buf, base));
        }
        check_named_items();

        object_prep(&o, 344);
        k_info[344].aware = false;
        o.ident = 0;
        assert(object_kind_translated_name(base, sizeof(base), 344));
        cptr appearance = item_entry("F", k_info[344].flavor, false);
        assert(appearance);
        object_desc(buf, sizeof(buf), &o, true, 0);
        assert(strstr(buf, appearance) && !strstr(buf, base));
        assert(!strstr(details(&o), item_entry("K", 344, true)));
        k_info[344].aware = true;
        object_desc(buf, sizeof(buf), &o, true, 0);
        assert(strstr(buf, appearance) && strstr(buf, base));
        assert(strstr(details(&o), item_entry("K", 344, true)));
        op_ptr->opt[OPT_minimum_text_mode] = true;
        assert(strstr(details(&o), item_entry("MK", 344, true)));
        o.number = 5;
        object_desc(buf, sizeof(buf), &o, true, 3);
        if (streq(item_language(), "ko"))
            assert(strstr(buf, " 5병") && prefix(buf, base));
        else
            assert(prefix(buf, streq(item_language(), "ja") ? "5本の"
                : streq(item_language(), "zh") ? "5瓶" : "5 "));
        verify_name(buf);

        object_prep(&o, 116);
        o.number = 22;
        object_desc(buf, sizeof(buf), &o, true, 0);
        if (streq(item_language(), "ko"))
            assert(streq(buf, "화살 22발"));
        else
            assert(prefix(buf, streq(item_language(), "ja") ? "22本の"
                : streq(item_language(), "zh") ? "22支" : "22 "));
        static const struct {
            cptr code;
            cptr expected[9];
        } arrows[] = {
            { "ja", { "矢", "2本の矢", "5本の矢", "11本の矢", "12本の矢",
                      "14本の矢", "21本の矢", "24本の矢", "25本の矢" } },
            { "ko", { "화살", "화살 2발", "화살 5발", "화살 11발",
                      "화살 12발", "화살 14발", "화살 21발",
                      "화살 24발", "화살 25발" } },
            { "zh", { "箭", "2支箭", "5支箭", "11支箭", "12支箭",
                      "14支箭", "21支箭", "24支箭", "25支箭" } },
            { "ru", { "Стрела", "2 стрелы", "5 стрел", "11 стрел", "12 стрел",
                      "14 стрел", "21 стрела", "24 стрелы", "25 стрел" } },
            { "uk", { "Стріла", "2 стріли", "5 стріл", "11 стріл", "12 стріл",
                      "14 стріл", "21 стріла", "24 стріли", "25 стріл" } },
            { "bg", { "Стрела", "2 стрели", "5 стрели", "11 стрели", "12 стрели",
                      "14 стрели", "21 стрели", "24 стрели", "25 стрели" } },
            { "cs", { "Šíp", "2 šípy", "5 šípů", "11 šípů", "12 šípů",
                      "14 šípů", "21 šípů", "24 šípů", "25 šípů" } },
            { "da", { "Pil", "2 pile", "5 pile", "11 pile", "12 pile",
                      "14 pile", "21 pile", "24 pile", "25 pile" } },
            { "de", { "Pfeil", "2 Pfeile", "5 Pfeile", "11 Pfeile", "12 Pfeile",
                      "14 Pfeile", "21 Pfeile", "24 Pfeile", "25 Pfeile" } },
            { "es", { "Flecha", "2 flechas", "5 flechas", "11 flechas", "12 flechas",
                      "14 flechas", "21 flechas", "24 flechas", "25 flechas" } },
            { "fr", { "Flèche", "2 flèches", "5 flèches", "11 flèches", "12 flèches",
                      "14 flèches", "21 flèches", "24 flèches", "25 flèches" } },
            { "it", { "Freccia", "2 frecce", "5 frecce", "11 frecce", "12 frecce",
                      "14 frecce", "21 frecce", "24 frecce", "25 frecce" } },
            { "hu", { "Nyílvessző", "2 nyílvessző", "5 nyílvessző", "11 nyílvessző",
                      "12 nyílvessző", "14 nyílvessző", "21 nyílvessző", "24 nyílvessző",
                      "25 nyílvessző" } },
            { "nl", { "Pijl", "2 pijlen", "5 pijlen", "11 pijlen", "12 pijlen",
                      "14 pijlen", "21 pijlen", "24 pijlen", "25 pijlen" } },
            { "nb", { "Pil", "2 piler", "5 piler", "11 piler", "12 piler",
                      "14 piler", "21 piler", "24 piler", "25 piler" } },
            { "pl", { "Strzała", "2 strzały", "5 strzał", "11 strzał", "12 strzał",
                      "14 strzał", "21 strzał", "24 strzały", "25 strzał" } },
            { "pt", { "Flecha", "2 flechas", "5 flechas", "11 flechas", "12 flechas",
                      "14 flechas", "21 flechas", "24 flechas", "25 flechas" } },
            { "ro", { "Săgeată", "2 săgeți", "5 săgeți", "11 săgeți", "12 săgeți",
                      "14 săgeți", "21 de săgeți", "24 de săgeți", "25 de săgeți" } },
            { "fi", { "Nuoli", "2 nuolta", "5 nuolta", "11 nuolta", "12 nuolta",
                      "14 nuolta", "21 nuolta", "24 nuolta", "25 nuolta" } },
            { "sv", { "Pil", "2 pilar", "5 pilar", "11 pilar", "12 pilar",
                      "14 pilar", "21 pilar", "24 pilar", "25 pilar" } },
            { "tr", { "Ok", "2 ok", "5 ok", "11 ok", "12 ok",
                      "14 ok", "21 ok", "24 ok", "25 ok" } },
        };
        for (size_t a = 0; a < N_ELEMENTS(arrows); ++a) {
            if (!streq(item_language(), arrows[a].code)) continue;
            const int counts[] = {1, 2, 5, 11, 12, 14, 21, 24, 25};
            for (size_t j = 0; j < N_ELEMENTS(counts); ++j) {
                o.number = counts[j];
                object_desc(buf, sizeof(buf), &o, true, 0);
                assert(streq(buf, arrows[a].expected[j]));
                if (counts[j] > 1 && streq(item_language(), "cs")) {
                    object_desc(buf, sizeof(buf), &o, false, 0);
                    assert(streq(buf, "šípy"));
                }
            }
        }

        if (streq(item_language(), "fi")) {
            object_type poisoned;
            object_prep(&poisoned, 116);
            object_set_ego_prefix(&poisoned, 46);
            poisoned.number = 3;
            poisoned.ident = IDENT_KNOWN;
            object_desc(buf, sizeof(buf), &poisoned, true, 0);
            assert(streq(buf, "3 myrkytettyä nuolta"));
            object_prep(&poisoned, 116);
            poisoned.number = 24;
            poisoned.name1 = 129;
            poisoned.ident = IDENT_KNOWN;
            object_desc(buf, sizeof(buf), &poisoned, true, 0);
            assert(streq(buf, "24 nuolta ”Mornpilin”"));
        }
        if (streq(item_language(), "ro")) {
            const int counts[] = {19, 20, 99, 100, 101, 119, 120};
            const char *names[] = {"19 săgeți", "20 de săgeți", "99 de săgeți",
                                   "100 de săgeți", "101 săgeți", "119 săgeți",
                                   "120 de săgeți"};
            for (size_t j = 0; j < N_ELEMENTS(counts); ++j) {
                o.number = counts[j];
                object_desc(buf, sizeof(buf), &o, true, 0);
                assert(streq(buf, names[j]));
            }
        }
        static const struct { cptr code, lamps; } lamps[] = {
            { "bg", "2 лампи на Феанор" },
            { "cs", "2 Fëanorovy lampy" }, { "da", "2 Fëanors lamper" },
            { "hu", "2 Fëanor-lámpás" }, { "nb", "2 Fëanors lamper" },
            { "fi", "2 Fëanorin lamppua" },
            { "sv", "2 Fëanors lampor" },
            { "tr", "2 Fëanor lambası" },
        };
        for (size_t j = 0; j < N_ELEMENTS(lamps); ++j) {
            if (!streq(item_language(), lamps[j].code)) continue;
            object_prep(&o, 130);
            o.number = 2;
            object_desc(buf, sizeof(buf), &o, true, 0);
            assert(streq(buf, lamps[j].lamps));
        }
        if (streq(item_language(), "tr")) {
            assert(object_kind_translated_name(buf, sizeof(buf), 4));
            item_lowercase_initial(buf, sizeof(buf));
            assert(streq(buf, "inci"));
            assert(object_kind_translated_name(buf, sizeof(buf), 193));
            item_lowercase_initial(buf, sizeof(buf));
            assert(streq(buf, "ışık mücevheri"));
        }
        object_prep(&o, 128);
        o.timeout = 123;
        o.ident = IDENT_KNOWN;
        o.obj_note = quark_add("Keep me");
        object_desc(buf, sizeof(buf), &o, true, 3);
        assert(strstr(buf, "123") && !strstr(buf, " turns)"));
        object_desc_without_fuel(buf, sizeof(buf), &o);
        assert(!strstr(buf, "123") && strstr(buf, "Keep me"));

        object_prep(&o, 60);
        object_set_ego_prefix(&o, 47);
        object_set_ego_suffix(&o, 21);
        o.ident = 0;
        assert(object_kind_translated_name(base, sizeof(base), 60));
        assert(object_special_translated_name(suffix_name, sizeof(suffix_name), 21, base));
        assert(object_special_translated_name(expected, sizeof(expected), 47, suffix_name));
        object_desc_floor_display(buf, sizeof(buf), &o, false, 0);
        assert(streq(buf, base));
        assert(!strstr(details(&o), item_entry("ME", 47, true)));
        o.ident = IDENT_KNOWN;
        object_desc(buf, sizeof(buf), &o, false, 0);
        assert(streq(buf, expected));
        assert(strstr(details(&o), item_entry("ME", 47, true)));
        assert(strstr(captured, item_entry("ME", 21, true)));
        op_ptr->opt[OPT_minimum_text_mode] = false;
        assert(!strstr(details(&o), "[short_sword]") && !strstr(captured, "||"));
        o.obj_note = quark_add("Zoë ꕤ");
        object_desc(buf, sizeof(buf), &o, false, 4);
        verify_name(buf);
        assert(strstr(buf, "Zoë ꕤ"));
        for (size_t n = 1; n <= 80; ++n) {
            buf[n] = '*';
            object_desc_display(buf, n, &o, false, 4);
            assert(buf[n] == '*' && strlen(buf) < n);
            if (*buf) verify_name(buf);
        }

        object_prep(&o, 1);
        o.name1 = 1;
        o.ident = 0;
        k_info[1].aware = false;
        assert(!strstr(details(&o), item_entry("A", 1, true)));
        o.ident = IDENT_KNOWN;
        k_info[1].aware = true;
        object_desc(buf, sizeof(buf), &o, false, 0);
        verify_name(buf);
        assert(strstr(details(&o), item_entry("A", 1, true)));
        assert(lore_set_generic(true));
        assert(strstr(details(&o), item_translation("GA1", true)));
        op_ptr->opt[OPT_minimum_text_mode] = true;
        object_prep(&o, 131);
        o.ident = IDENT_KNOWN | IDENT_SPOIL;
        assert(strstr(details(&o), item_translation("GMK131", true)));
        assert(!strstr(captured, item_translation("MK131", true)));
        assert(streq(item_entry("ME", 21, true), item_translation("GME21", true)));
        assert(streq(item_entry("MA", 176, true), item_translation("GMA176", true)));
        assert(lore_set_generic(false));
        assert(strstr(details(&o), item_translation("MK131", true)));
        op_ptr->opt[OPT_minimum_text_mode] = false;

        /* Look up the format before inserting the live dice and depth values.
         * Exercise both language selectors independently of the world switch. */
        ui_set_language(item_language());
        object_prep(&o, 64);
        o.ident = IDENT_KNOWN | IDENT_SPOIL | IDENT_CURSED;
        o.skill_bonus[S_MEL] = -2;
        o.pd = 1;
        captured[0] = 0;
        assert(describe_secondary(&o, TR1_MEL));
        assert(strstr(captured, ui_text("Melee")) && strstr(captured, "2"));
        assert(!strstr(captured, "It worsens"));
        captured[0] = 0;
        assert(describe_misc_magic(&o, TR2_FEAR, TR3_PERMA_CURSE,
            TR4_DEPTH_SCALE_PS | TR4_DEEP_CALL));
        assert(strstr(captured, ui_text("causes you to panic in combat")));
        assert(!strstr(captured, "gains protection as") && !strstr(captured, "bears a Deep Call"));
        assert(strstr(captured, "1d") && strstr(captured, "+3"));
        assert(strstr(captured, format(ui_text("%d.5"), 1)));
        assert(!strstr(captured, "It is bound by the Oath"));
        char original[4096];
        SDL_strlcpy(original, captured, sizeof(original));
        if (streq(item_language(), "fi")) {
            captured[0] = 0;
            assert(describe_misc_magic(&o, 0, 0, TR4_PROT_FIRE | TR4_PROT_COLD
                | TR4_PROT_POIS | TR4_PROT_DARK));
            assert(strstr(captured, "Suoja: tuli, kylmä, myrkky ja pimeys."));
            captured[0] = 0;
            assert(describe_misc_magic(&o, TR2_FREE_ACT | TR2_FEAR, TR3_THROWING, 0));
            assert(strstr(captured, "Edut: liikkumisvapaus.  Saa sinut paniikkiin taistelussa."));
            object_type bow;
            object_prep(&bow, 110);
            captured[0] = 0;
            assert(describe_archery(&bow));
            assert(describe_weapon_damage(&bow));
            assert(strstr(captured, "ruutua.  Nuolten vahinko "));
        }
        if (streq(item_language(), "tr")) {
            captured[0] = 0;
            assert(describe_misc_magic(&o, 0, 0, TR4_PROT_FIRE | TR4_PROT_COLD
                | TR4_PROT_POIS | TR4_PROT_DARK));
            assert(strstr(captured, "Koruma: ateş, soğuk, zehir ve karanlık."));
            captured[0] = 0;
            assert(describe_misc_magic(&o, TR2_FREE_ACT | TR2_FEAR, TR3_THROWING, 0));
            assert(strstr(captured, "Kazandırdıkları: hareket özgürlüğü.  Dövüşte paniğe kapılmana yol açar."));
        }
        if (streq(item_language(), "uk")) {
            captured[0] = 0;
            assert(describe_misc_magic(&o, 0, 0, TR4_PROT_FIRE | TR4_PROT_COLD
                | TR4_PROT_POIS | TR4_PROT_DARK));
            assert(strstr(captured, "Захист: вогонь, холод, отрута та темрява."));
            captured[0] = 0;
            assert(describe_misc_magic(&o, TR2_FREE_ACT | TR2_FEAR, TR3_THROWING, 0));
            assert(strstr(captured, "Дає вам свободу дій.  Викликає у вас паніку в бою."));
        }
        if (streq(item_language(), "bg")) {
            captured[0] = 0;
            assert(describe_misc_magic(&o, 0, 0, TR4_PROT_FIRE | TR4_PROT_COLD
                | TR4_PROT_POIS | TR4_PROT_DARK));
            assert(strstr(captured, "Защита: огън, студ, отрова и мрак."));
            captured[0] = 0;
            assert(describe_misc_magic(&o, TR2_FREE_ACT | TR2_FEAR, TR3_THROWING, 0));
            assert(strstr(captured, "Дава ти свобода на движение.  В бой те обзема паника."));
        }
        if (streq(item_language(), "cs")) {
            captured[0] = 0;
            assert(describe_misc_magic(&o, 0, 0, TR4_PROT_FIRE | TR4_PROT_COLD
                | TR4_PROT_POIS | TR4_PROT_DARK));
            assert(strstr(captured, "Ochrana: oheň, chlad, jed a temnota."));
            captured[0] = 0;
            assert(describe_misc_magic(&o, TR2_FREE_ACT | TR2_FEAR, TR3_THROWING, 0));
            assert(strstr(captured, "Propůjčuje ti volnost pohybu.  V boji propadáš panice."));
        }
        if (streq(item_language(), "pl")) {
            captured[0] = 0;
            assert(describe_misc_magic(&o, 0, 0, TR4_PROT_FIRE | TR4_PROT_COLD
                | TR4_PROT_POIS | TR4_PROT_DARK));
            assert(strstr(captured, "Ochrona: ogień, zimno, trucizna oraz ciemność."));
            captured[0] = 0;
            assert(describe_misc_magic(&o, TR2_FREE_ACT | TR2_FEAR, TR3_THROWING, 0));
            assert(strstr(captured, "Zapewnia ci swobodę poruszania się.  W walce wpadasz w panikę."));
            object_type bow;
            object_prep(&bow, 110);
            captured[0] = 0;
            assert(describe_archery(&bow));
            assert(describe_weapon_damage(&bow));
            assert(strstr(captured, ".  Strzały z tego łuku zadają "));
        }
        assert(lore_set_generic(true));
        captured[0] = 0;
        assert(describe_misc_magic(&o, TR2_FEAR, TR3_PERMA_CURSE,
            TR4_DEPTH_SCALE_PS | TR4_DEEP_CALL));
        assert(!streq(original, captured) && !strstr(captured, "It is bound by the Furnace"));
        assert(!strstr(captured, "Silmaril") && !strstr(captured, "Fëanor"));
        assert(streq(item_entry("K", 411, false), item_translation("GK411", false)));
        u32b old_flags = k_info[64].flags3;
        k_info[64].flags3 |= TR3_PERMA_CURSE;
        object_desc(buf, sizeof(buf), &o, false, 3);
        assert(strstr(buf, item_translation("bound by the Furnace Covenant", false)));
        assert(lore_set_generic(false));
        object_desc(buf, sizeof(buf), &o, false, 3);
        assert(strstr(buf, item_translation("bound by the Oath of Fëanor", false)));
        k_info[64].flags3 = old_flags;
        ui_set_language("en");

        object_prep(&o, 64);
        o.ident = IDENT_KNOWN;
        o.name1 = z_info->art_rand_max;
        SDL_strlcpy(a_info[o.name1].name, "Étoile", sizeof(a_info[o.name1].name));
        object_desc(buf, sizeof(buf), &o, false, 0);
        assert(strstr(buf, "Étoile"));
        static const struct { cptr code, sword; } crafted[] = {
            { "cs", "Dlouhý meč Amroda" },
            { "da", "Amrods langsværd" },
            { "de", "Amrods Langschwert" },
            { "es", "Espada larga de Amrod" },
            { "fr", "Épée longue d’Amrod" },
            { "it", "Spada lunga di Amrod" },
            { "ja", "アムロドの長剣" },
            { "ko", "암로드의 장검" },
            { "zh", "安罗德之长剑" },
            { "hu", "Amrod hosszúkardja" },
            { "nl", "Lang zwaard van Amrod" },
            { "nb", "Amrods langsverd" },
            { "pl", "Długi miecz Amroda" },
            { "pt", "Espada longa de Amrod" },
            { "ro", "Sabie lungă a lui Amrod" },
            { "fi", "Amrodin pitkämiekka" },
            { "sv", "Amrods långsvärd" },
            { "tr", "Amrod’un uzun kılıcı" },
        };
        for (size_t c = 0; c < N_ELEMENTS(crafted); ++c) {
            if (!streq(item_language(), crafted[c].code)) continue;
            character_set_language(item_language());
            p_ptr->pcharacter = 38;
            SDL_strlcpy(op_ptr->full_name, "Amrod", sizeof(op_ptr->full_name));
            SDL_strlcpy(a_info[o.name1].name, "of Amrod", sizeof(a_info[o.name1].name));
            object_desc(buf, sizeof(buf), &o, false, 0);
            assert(streq(buf, crafted[c].sword));
            assert(streq(a_info[o.name1].name, "of Amrod"));
            if (streq(item_language(), "hu")) {
                assert(item_inflect(buf, sizeof(buf), "hu", "accusative"));
                assert(streq(buf, "Amrod hosszúkardját"));
                SDL_strlcpy(buf, "Gyűrű (arany)", sizeof(buf));
                object_append_forged_name(buf, sizeof(buf), 1, "of Amrod");
                assert(streq(buf, "Amrod gyűrűje (arany)"));
                assert(item_inflect(buf, sizeof(buf), "hu", "instrumental"));
                assert(streq(buf, "Amrod gyűrűjével (arany)"));
                SDL_strlcpy(buf, "Hosszúkard", sizeof(buf));
                object_append_forged_name_for(buf, sizeof(buf), 64,
                    "of 100% Én", 38, "100% Én");
                assert(streq(buf, "Hosszúkard (100% Én)"));
            }
            if (streq(item_language(), "tr")) {
                SDL_strlcpy(buf, "Kısa kılıç", sizeof(buf));
                object_append_forged_name(buf, sizeof(buf), 60, "of Amrod");
                assert(streq(buf, "Amrod’un kısa kılıcı"));
                SDL_strlcpy(buf, "Yılanlı yüzük (altın)", sizeof(buf));
                object_append_forged_name(buf, sizeof(buf), 1, "of Amrod");
                assert(streq(buf, "Amrod’un yılanlı yüzüğü (altın)"));
                SDL_strlcpy(buf, "Yüzük (altın)", sizeof(buf));
                object_append_forged_name(buf, sizeof(buf), 1, "of Amrod");
                assert(streq(buf, "Amrod’un yüzüğü (altın)"));
            }
            if (streq(item_language(), "ro")) {
                SDL_strlcpy(buf, "Pumnal", sizeof(buf));
                object_append_forged_name(buf, sizeof(buf), 56, "of Amrod");
                assert(streq(buf, "Pumnal al lui Amrod"));
                SDL_strlcpy(buf, "Pumnal", sizeof(buf));
                object_append_forged_name(buf, sizeof(buf), 56, "Aurora");
                assert(streq(buf, "Pumnal Aurora"));
            }
            const char journal[] = "Made The Longsword of Amrod (+1,2d5) [+1]  3.0 lb";
            ui_set_language(item_language());
            character_note_format(buf, sizeof(buf), journal);
            assert(strstr(buf, crafted[c].sword) && strstr(buf, " (+1,2d5) [+1]"));
            character_note_format(buf, sizeof(buf), "Made a Longsword (+2,2d5)  3.0 lb");
            assert(object_kind_translated_name(base, sizeof(base), 64));
            assert(strstr(buf, base) && strstr(buf, " (+2,2d5)"));
            character_note_format(buf, sizeof(buf), "Made The Longsword of Amrod II %  3.0 lb");
            assert(strstr(buf, "The Longsword of Amrod II %"));
            if (language_is_cjk(item_language())) {
                /* Read historical, already-formatted journal entries. The
                 * visible name must match the inventory in both worlds. */
                static const struct { cptr name; int kind, count, pre, post; } notes[] = {
                    { "Leather Armour", 23, 1, 0, 0 },
                    { "Protective Leather Armour of Brethil", 23, 1, 1, 4 },
                    { "a Defender Longsword of Gondolin", 64, 1, 48, 21 },
                    { "24 Arrows", 116, 24, 0, 0 },
                    { "3 Spears", 71, 3, 0, 0 },
                    { "a Ring of Strength", 154, 1, 0, 0 },
                };
                for (int world = 0; world <= 1; ++world) {
                    assert(lore_set_generic(world));
                    for (size_t j = 0; j < N_ELEMENTS(notes); ++j) {
                        object_type old;
                        object_prep(&old, notes[j].kind);
                        old.number = notes[j].count;
                        object_set_ego_prefix(&old, notes[j].pre);
                        object_set_ego_suffix(&old, notes[j].post);
                        object_desc_spoil(expected, sizeof(expected), &old, true, 0);
                        char saved[256];
                        strnfmt(saved, sizeof(saved), "Made %s [+1]  2.4 lb", notes[j].name);
                        k_info[old.k_idx].everseen = false;
                        character_note_format(buf, sizeof(buf), saved);
                        char rendered[1024], labelled[768];
                        strnfmt(labelled, sizeof(labelled), "%s [+1]", expected);
                        strnfmt(rendered, sizeof(rendered), ui_text("Made %s  %d.%d lb"), labelled, 2, 4);
                        assert(streq(buf, rendered));
                        strnfmt(saved, sizeof(saved), "Made %s [+1] 2.4 lb", notes[j].name);
                        character_note_format_for_hero(buf, sizeof(buf), saved, 38, "Amrod");
                        assert(streq(buf, rendered));
                        assert(!k_info[old.k_idx].everseen);
                    }
                    character_note_format(buf, sizeof(buf),
                        "Made a Golden Ring of Strength <+1>  0.1 lb");
                    assert(strstr(buf, item_entry("K", 154, false)) && !strstr(buf, "Golden"));
                    character_note_format(buf, sizeof(buf),
                        "Made a Brass Lantern (5000 turns)  3.0 lb");
                    assert(strstr(buf, "5000") && !strstr(buf, "turns"));
                    character_note_format(buf, sizeof(buf),
                        "Varda blessed me with the radiant artefact of Fëanor and unlocked the Oath of Light.");
                    cptr noun = item_translation("artefact", false);
                    cptr gift = strstr(buf, noun);
                    assert(gift && !strstr(gift + strlen(noun), noun) && !strstr(buf, "of Fëanor"));

                    /* Save the existing English notation only when it can
                     * be read back as the exact visible inventory name. */
                    char canonical[1024], visible[1024], saved[1152];
                    object_type arrows, relic;
                    object_prep(&arrows, 116);
                    arrows.ident = IDENT_KNOWN | IDENT_SPOIL;
                    arrows.number = 12;
                    arrows.name1 = z_info->art_rand_max;
                    object_desc(visible, sizeof(visible), &arrows, true, 3);
                    cptr name = character_note_item_name(canonical, sizeof(canonical),
                        &arrows, visible, true);
                    assert(prefix(name, "12 Arrows of Amrod"));
                    strnfmt(saved, sizeof(saved), "Made %s  1.2 lb", name);
                    character_note_format(buf, sizeof(buf), saved);
                    assert(strstr(buf, visible));
                    item_set_language("en");
                    character_note_format(buf, sizeof(buf), saved);
                    assert(strstr(buf, "12 Arrows of Amrod"));
                    item_set_language(crafted[c].code);
                    SDL_strlcpy(a_info[arrows.name1].name, "of Amrod II %",
                        sizeof(a_info[arrows.name1].name));
                    object_desc(visible, sizeof(visible), &arrows, true, 3);
                    assert(character_note_item_name(canonical, sizeof(canonical),
                        &arrows, visible, true) == visible);
                    assert(strstr(visible, "of Amrod II %"));
                    character_note_format_for_hero(buf, sizeof(buf),
                        "Made The Longsword of Amrod II % 3.0 lb", 38, "Amrod");
                    assert(streq(buf, "Made The Longsword of Amrod II % 3.0 lb"));
                    SDL_strlcpy(a_info[arrows.name1].name, "of Amrod",
                        sizeof(a_info[arrows.name1].name));
                    assert(make_fake_artefact(&relic, 9));
                    relic.ident |= IDENT_KNOWN | IDENT_SPOIL;
                    object_desc(visible, sizeof(visible), &relic, true, 0);
                    name = character_note_item_name(canonical, sizeof(canonical),
                        &relic, visible, false);
                    assert(streq(name, "The Crown of Fëanor"));
                    strnfmt(saved, sizeof(saved), "Found %s (from 600 ft)", name);
                    character_note_format(buf, sizeof(buf), saved);
                    assert(strstr(buf, visible) && strstr(buf, "600"));
                    assert(streq(item_language(), crafted[c].code));
                }
                assert(lore_set_generic(false));
            }
            ui_set_language("en");
            item_set_language("en");
            character_note_format(buf, sizeof(buf), journal);
            assert(streq(buf, journal));
            item_set_language(crafted[c].code);
            character_set_language("en");
        }
        printf("%s item names, identification, lore, specials and custom names PASS\n", item_language());
    }
    item_set_language("invalid");
    object_prep(&o, 64);
    object_desc(buf, sizeof(buf), &o, true, 0);
    assert(streq(item_language(), "en") && streq(buf, "a Longsword"));

    /* A sound attack shatters one bottle. The name must agree with the
     * loss, even when the original stack of five took a different form. */
    object_type bottles;
    object_prep(&bottles, 318);
    object_known(&bottles);
    k_info[bottles.k_idx].aware = true;
    bottles.number = 5;
    item_set_language("ru");
    log_set_language("ru");
    character_generated = true;
    /* A complete translated ring description exceeds the old 80-byte limit. */
    object_type *ring = &o_list[1];
    object_prep(ring, 163);
    k_info[ring->k_idx].aware = true;
    object_known(ring);
    ring->obj_note = quark_add("проверить после кузни");
    cave_o_idx[p_ptr->py][p_ptr->px] = 1;
    op_ptr->opt[OPT_show_smithing_difficulty_look] = false;
    char description[1024];
    extern void describe_floor_object(void);
    inventory[0] = *ring;
    for (size_t i = 0; i < count; ++i) {
        item_set_language(locales[i].code);
        object_desc_floor(description, sizeof(description), ring, false, 4);
        assert(strstr(description, "после кузни"));
        object_desc_floor(description, sizeof(description), ring, true, 3);
        assert(strstr(description, "после кузни") && strlen(description) < OBJECT_DESC_LOG_SIZE);
        for (size_t j = 0; j < count; ++j) {
            log_set_language(locales[j].code);
            assert(streq(log_language(), locales[j].code));
            char phrase[sizeof(description)];
            SDL_strlcpy(phrase, description, sizeof(phrase));
            if (streq(item_language(), "bg") && streq(log_language(), "bg")) {
                assert(prefix(description, "Пръстен "));
                utf8_initial_case(phrase, false);
                assert(prefix(phrase, "пръстен "));
            }
            if (streq(item_language(), "es") && streq(log_language(), "es")) {
                assert(prefix(description, "Anillo "));
                strnfmt(phrase, sizeof(phrase), "un anillo%s", description + strlen("Anillo"));
            }
            if (streq(item_language(), "fr") && streq(log_language(), "fr")) {
                assert(prefix(description, "Anneau "));
                strnfmt(phrase, sizeof(phrase), "un anneau%s", description + strlen("Anneau"));
            }
            if (streq(item_language(), "de") && streq(log_language(), "de")) {
                assert(prefix(description, "Ring "));
                strnfmt(phrase, sizeof(phrase), "einen %s", description);
            }
            if (streq(item_language(), "it") && streq(log_language(), "it")) {
                assert(prefix(description, "Anello "));
                strnfmt(phrase, sizeof(phrase), "un anello%s", description + strlen("Anello"));
            }
            if (language_uses_nordic_articles(item_language()) && streq(log_language(), item_language())) {
                assert(prefix(description, "Ring "));
                strnfmt(phrase, sizeof(phrase), "en ring%s", description + strlen("Ring"));
            }
            if (streq(item_language(), "nl") && streq(log_language(), "nl")) {
                assert(prefix(description, "Ring "));
                strnfmt(phrase, sizeof(phrase), "een ring%s", description + strlen("Ring"));
            }
            if (streq(item_language(), "cs") && streq(log_language(), "cs")) {
                assert(prefix(description, "Prsten "));
                strnfmt(phrase, sizeof(phrase), "prsten%s", description + strlen("Prsten"));
            }
            if (streq(item_language(), "pl") && streq(log_language(), "pl")) {
                assert(prefix(description, "Pierścień "));
                strnfmt(phrase, sizeof(phrase), "pierścień%s", description + strlen("Pierścień"));
            }
            if (streq(item_language(), "pt") && streq(log_language(), "pt")) {
                assert(prefix(description, "Anel "));
                strnfmt(phrase, sizeof(phrase), "um anel%s", description + strlen("Anel"));
            }
            if (streq(item_language(), "ro") && streq(log_language(), "ro")) {
                assert(prefix(description, "Inel "));
                strnfmt(phrase, sizeof(phrase), "un inel%s", description + strlen("Inel"));
            }
            /* Seeing a Finnish ring takes a total object (sormuksen).
             * Possession uses the nominative (sormus). */
            char carried[sizeof(description)];
            SDL_strlcpy(carried, phrase, sizeof(carried));
            if (streq(log_language(), "fi")) {
                if (streq(item_language(), "fi")) {
                    assert(prefix(description, "Angbandin ahjon sormus "));
                    strnfmt(phrase, sizeof(phrase), "Angbandin ahjon sormuksen%s",
                        description + strlen("Angbandin ahjon sormus"));
                } else {
                    strnfmt(phrase, sizeof(phrase), "esineen ”%s”", description);
                }
            }
            if (streq(log_language(), "hu")) {
                if (streq(item_language(), "hu")) {
                    cptr base = "Angband kovácsműhelyének gyűrűje";
                    assert(prefix(description, base));
                    strnfmt(phrase, sizeof(phrase), "Angband kovácsműhelyének gyűrűjét%s",
                        description + strlen(base));
                } else {
                    strnfmt(phrase, sizeof(phrase), "ezt a tárgyat (%s)", description);
                }
            }
            strnfmt(expected, sizeof(expected), ui_message_text("You see %s%s."), phrase, "");
            if (streq(item_language(), "ru") && streq(log_language(), "ru")) {
                assert(strlen(description) > 80 && prefix(expected, "Перед вами "));
            }
            /* Separate identical messages so history doesn't add a repeat count. */
            msg_print("----");
            describe_floor_object();
            assert(streq(message_str(0), expected));
            inven_item_describe(0);
            assert(strstr(message_str(0), carried));
            strnfmt(expected, sizeof(expected), ui_message_text("You see %s."), phrase);
            floor_item_describe(1);
            assert(streq(message_str(0), expected));
        }
    }
    printf("%zu item/log language pairs retain floor and inventory descriptions PASS.\n", count * count);
    item_set_language("fi");
    log_set_language("fi");
    msg_format("You see %s.", "Kevyt pitkämiekka (+1) {50% %s}");
    assert(streq(message_str(0), "Näet kevyen pitkämiekan (+1) {50% %s}."));
    msg_format("You see %s.", "Fëanorin lamppu");
    assert(streq(message_str(0), "Näet Fëanorin lampun."));
    msg_format("You see %s.", "Amrodin pitkämiekka");
    assert(streq(message_str(0), "Näet Amrodin pitkämiekan."));
    character_set_language("fi");
    p_ptr->pcharacter = 9;
    SDL_strlcpy(op_ptr->full_name, "Finrod Felagund", sizeof(op_ptr->full_name));
    SDL_strlcpy(description, "Pitkämiekka", sizeof(description));
    object_append_forged_name(description, sizeof(description), 64, "of Finrod Felagund");
    msg_format("You see %s.", description);
    assert(streq(message_str(0), "Näet Finrod Felagundin pitkämiekan."));
    character_set_language("en");
    msg_format("You cannot lift %s.", "Ruosteinen kevyt tikari ”Tikari”");
    assert(streq(message_str(0), "Et jaksa nostaa ruosteista kevyttä tikaria ”Tikari”."));
    msg_format("You cannot lift %s.", "Juoma (sininen) {Tikari}");
    assert(streq(message_str(0), "Et jaksa nostaa juomaa (sininen) {Tikari}."));
    msg_format("You drop %s (%c).", "3 myrkytettyä nuolta", 'e');
    assert(streq(message_str(0), "Pudotat 3 myrkytettyä nuolta (e)."));
    msg_format("You begin searching your Pack for %s.", "3 myrkytettyä nuolta");
    assert(streq(message_str(0), "Alat etsiä repustasi 3 myrkytettyä nuolta."));
    msg_format("Power Throw! You hurl your %s, then strike with your %s.",
        "Keihäs", "Tikari");
    assert(streq(message_str(0), "Voimaheitto! Sinkoat keihään, ja heti perään iskee tikari."));
    msg_format("%^s picks up %s.", "örkki", "Silmaril");
    assert(streq(message_str(0), "Örkki poimii Silmarilin."));
    char tiny_fi[] = "Tikari";
    assert(!item_inflect(tiny_fi, sizeof(tiny_fi), "fi", "genitive"));
    assert(streq(tiny_fi, "Tikari"));
    object_prep(&inventory[0], 116);
    inventory[0].number = 0;
    inven_item_describe(0);
    assert(prefix(message_str(0), "Sinulla ei ole enää nuolta") && !inventory[0].number);
    o_list[1] = inventory[0];
    floor_item_describe(1);
    assert(prefix(message_str(0), "Täällä ei enää ole nuolta") && !o_list[1].number);
    item_set_language("en");
    msg_format("You see %s.", "Short Sword");
    assert(streq(message_str(0), "Näet esineen ”Short Sword”."));
    msg_format("You cannot lift %s.", "Short Sword");
    assert(streq(message_str(0), "Et jaksa nostaa esinettä ”Short Sword”."));
    puts("Finnish item cases, modifiers, last items and mixed languages PASS.");
    item_set_language("hu");
    log_set_language("hu");
    msg_format("You see %s.", "Rozsdás könnyű hosszúkard (+1) {50% %s}");
    assert(streq(message_str(0), "Megpillantod a rozsdás könnyű hosszúkardot (+1) {50% %s}."));
    msg_format("You cannot lift %s.", "Áldott tőr (Amrod)");
    assert(streq(message_str(0), "Nem bírod felemelni az áldott tőrt (Amrod)."));
    msg_format("You see %s.", "Fëanor-lámpás");
    assert(streq(message_str(0), "Megpillantod a Fëanor-lámpást."));
    msg_format("You see %s.", "Morgoth súlyos vaskoronája");
    assert(streq(message_str(0), "Megpillantod Morgoth súlyos vaskoronáját."));
    msg_format("You see %s.", "Gyűrű (arany) {Tőr}");
    assert(streq(message_str(0), "Megpillantod a gyűrűt (arany) {Tőr}."));
    msg_format("You see %s.", "Ékkő");
    assert(streq(message_str(0), "Megpillantod az ékkövet."));
    msg_format("You see %s.", "50 mérgezett nyílvessző");
    assert(streq(message_str(0), "Megpillantod az 50 mérgezett nyílvesszőt."));
    msg_format("Power Throw! You hurl your %s, then strike with your %s.", "Tőr", "Hosszúkard");
    assert(streq(message_str(0), "Erődobás! Elhajítod a tőrt, majd lesújtasz a hosszúkarddal."));
    msg_format("The %s hits %s%s", "Nyílvessző", "az ork íjászt", "!");
    assert(streq(message_str(0), "A nyílvessző eltalálja az ork íjászt!"));
    char tiny_hu[] = "Tőr";
    assert(!item_inflect(tiny_hu, sizeof(tiny_hu), "hu", "instrumental"));
    assert(streq(tiny_hu, "Tőr"));
    inven_item_describe(0);
    assert(prefix(message_str(0), "Már nincs nálad a nyílvessző") && !inventory[0].number);
    floor_item_describe(1);
    assert(prefix(message_str(0), "Itt már nincs több nyílvessző") && !o_list[1].number);
    item_set_language("en");
    msg_format("You cannot lift %s.", "Short Sword");
    assert(streq(message_str(0), "Nem bírod felemelni ezt a tárgyat (Short Sword)."));
    puts("Hungarian item cases, articles, visible names, last items and mixed languages PASS.");
    item_set_language("it");
    log_set_language("it");
    static const struct { int kind; cptr phrase; } italian[] = {
        {64, "una spada lunga"}, {76, "un’accetta"}, {81, "una grande ascia"},
        {43, "uno scudo rotondo"}, {101, "un grande elmo"}, {131, "un Silmaril"},
        {26, "un’armatura di cuoio borchiato"}, {122, "un paio di stivali"}
    };
    for (size_t j = 0; j < N_ELEMENTS(italian); ++j) {
        assert(object_kind_translated_name(description, sizeof(description), italian[j].kind));
        item_sentence_case(description, sizeof(description), "it");
        assert(streq(description, italian[j].phrase));
    }
    log_format(description, sizeof(description), "Il %s, il %s, il %s e il %s.",
        "Pugnale", "Scudo", "Spada", "Anello");
    assert(streq(description, "Il pugnale, lo scudo, la spada e l’anello."));
    log_format(description, sizeof(description), "Del %s, del %s e del tuo %s.",
        "Scudo", "Armatura", "Grande lancia");
    assert(streq(description, "Dello scudo, dell’armatura e della tua grande lancia."));
    log_format(description, sizeof(description), "Del %s, del %s e del %s.",
        "Scudi", "Uova di Pasqua", "3 pozioni");
    assert(streq(description, "Degli scudi, delle uova di Pasqua e di 3 pozioni."));
    log_format(description, sizeof(description), "Il tuo %s e il tuo %s.",
        "Accetta (+1) {Il tuo %s}", "Silmaril");
    assert(streq(description, "La tua accetta (+1) {Il tuo %s} e il tuo Silmaril."));
    log_format(description, sizeof(description), "%s %s.", "Il tuo", "Spada");
    assert(streq(description, "Il tuo Spada."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Lanterna");
    assert(streq(description, "La tua lanterna emana un tenue bagliore."));
    msg_format("One of your %s (%c) was stolen!", "Pozioni della guarigione", 'b');
    assert(streq(message_str(0), "Ti hanno rubato una delle tue pozioni della guarigione (b)!"));
    msg_format("One of your %s (%c) was stolen!", "Pugnali", 'a');
    assert(streq(message_str(0), "Ti hanno rubato uno dei tuoi pugnali (a)!"));
    msg_format("Your last %s (%c) was eaten!", "Erba del sostentamento", 'd');
    assert(streq(message_str(0), "Hanno divorato la tua ultima erba del sostentamento (d)!"));
    msg_format("Your %s (%c) resist disenchantment!", "Paia di stivali", 'b');
    assert(streq(message_str(0), "Le tue paia di stivali (b) resistono al disincanto!"));
    char tiny_it[] = "Accetta";
    item_sentence_case(tiny_it, sizeof(tiny_it), "it");
    assert(streq(tiny_it, "Accetta"));
    object_prep(&inventory[0], 116);
    inventory[0].number = 0;
    inven_item_describe(0);
    assert(prefix(message_str(0), "Non hai più la freccia"));
    assert(!inventory[0].number);
    object_prep(&inventory[0], 64);
    object_desc_log_subject(description, sizeof(description), &inventory[0], false, 0);
    assert(prefix(description, "Una spada lunga"));
    printf("Italian possessives, elision, articles and lost items PASS.\n");
    item_set_language("pt");
    log_set_language("pt");
    static const struct { int kind; cptr phrase; } portuguese[] = {
        {64, "uma espada longa"}, {76, "uma machadinha"}, {81, "um machado grande"},
        {43, "um escudo redondo"}, {101, "um elmo grande"}, {131, "um Silmaril"},
        {26, "uma armadura de couro tachonado"}, {122, "um par de botas"}
    };
    for (size_t j = 0; j < N_ELEMENTS(portuguese); ++j) {
        assert(object_kind_translated_name(description, sizeof(description), portuguese[j].kind));
        item_sentence_case(description, sizeof(description), "pt");
        assert(streq(description, portuguese[j].phrase));
    }
    log_format(description, sizeof(description), "Do %s, do %s e do %s.",
        "Anéis", "Flechas", "3 poções");
    assert(streq(description, "Dos anéis, das flechas e de 3 poções."));
    log_format(description, sizeof(description), "Seu %s e seu %s.",
        "Espada (+1) {Seu %s}", "Silmaril");
    assert(streq(description, "Sua espada (+1) {Seu %s} e seu Silmaril."));
    log_format(description, sizeof(description), "%s %s.", "Seu", "Espada");
    assert(streq(description, "Seu Espada."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Lanterna");
    assert(streq(description, "Sua lanterna emite um brilho suave."));
    msg_format("One of your %s (%c) was stolen!", "Poções de cura", 'b');
    assert(streq(message_str(0), "Roubaram uma das suas poções de cura (b)!"));
    msg_format("One of your %s (%c) was stolen!", "Anéis", 'a');
    assert(streq(message_str(0), "Roubaram um dos seus anéis (a)!"));
    msg_format("Your last %s (%c) was eaten!", "Erva de sustento", 'd');
    assert(streq(message_str(0), "Devoraram sua última erva de sustento (d)!"));
    msg_format("Your %s (%c) resist disenchantment!", "Flechas", 'b');
    assert(streq(message_str(0), "Suas flechas (b) resistem ao desencantamento!"));
    char tiny_pt[] = "Adaga";
    item_sentence_case(tiny_pt, sizeof(tiny_pt), "pt");
    assert(streq(tiny_pt, "Adaga"));
    object_prep(&inventory[0], 116);
    inventory[0].number = 0;
    inven_item_describe(0);
    assert(prefix(message_str(0), "Você não tem mais a flecha"));
    assert(!inventory[0].number);
    o_list[1] = inventory[0];
    floor_item_describe(1);
    assert(prefix(message_str(0), "A flecha") && suffix(message_str(0), "não está mais aqui."));
    assert(!o_list[1].number);
    object_prep(&inventory[0], 64);
    object_desc_log_subject(description, sizeof(description), &inventory[0], false, 0);
    assert(prefix(description, "Uma espada longa"));
    printf("Portuguese possessives, singular, plural and lost items PASS.\n");
    item_set_language("cs");
    log_set_language("cs");
    msg_format("You see %s.", "Léčivá bylina (1d4) {Bylina %s}");
    assert(streq(message_str(0), "Vidíš léčivou bylinu (1d4) {Bylina %s}."));
    object_type cs_arrows;
    object_prep(&cs_arrows, 116);
    cs_arrows.number = 22;
    object_desc_log_subject(description, sizeof(description), &cs_arrows, false, 0);
    assert(streq(description, "Šípy"));
    msg_format("The %s are destroyed!", description);
    assert(streq(message_str(0), "Šípy berou za své!"));
    msg_format("You see %s.", "Fëanorova lampa");
    assert(streq(message_str(0), "Vidíš Fëanorovu lampu."));
    msg_format("You cannot lift %s.", "Velká sekera (+1)");
    assert(streq(message_str(0), "Nedokážeš zvednout velkou sekeru (+1)."));
    msg_format("Power Throw! You hurl your %s, then strike with your %s.",
        "Dýka", "Dlouhý meč Amroda");
    assert(streq(message_str(0), "Silný hod! Vrháš dýku a vzápětí udeříš dlouhým mečem Amroda."));
    msg_format("You move %s to your %s and %s to your %s.",
        "Kulatý štít", log_text("Harness"), "Lopata", log_text("Pack"));
    assert(streq(message_str(0), "Přesouváš kulatý štít na řemení a lopatu do batohu."));
    msg_format("You channel %d %s into your %s (now %d).", 22,
        log_count_text(22, "charge", "charges"), "Hůl majestátu", 25);
    assert(streq(message_str(0), "Přenášíš 22 nábojů do hole majestátu (nyní 25)."));
    msg_format("You cannot lift %s.", "2 sekyrky (+1) {50%}");
    assert(streq(message_str(0), "Nedokážeš zvednout 2 sekyrky (+1) {50%}."));
    cptr sanctify = "The elven thrall murmurs words of ancient grace over %s. Its curse is lifted.";
    assert(lore_set_generic(true));
    msg_format(sanctify, "Dřevěná pochodeň");
    assert(prefix(message_str(0), "Zajatec se skloní nad dřevěnou pochodní"));
    assert(lore_set_generic(false));
    msg_format(sanctify, "Dřevěná pochodeň");
    assert(prefix(message_str(0), "Elfí zajatec šeptá nad dřevěnou pochodní"));
    assert(streq(item_noun_gender("léčivá bylina"), "f"));
    assert(streq(item_noun_gender("Velké kopí (+2)"), "n"));
    assert(streq(item_noun_gender("Krátký luk"), "m"));
    assert(!item_noun_gender("Krátký lukostřelec"));
    char tiny_cs[] = "Dýka";
    assert(!item_inflect(tiny_cs, sizeof(tiny_cs), "cs", "instrumental"));
    assert(streq(tiny_cs, "Dýka"));
    object_prep(&inventory[0], 383);
    inventory[0].number = 0;
    inventory[0].ident |= IDENT_KNOWN;
    object_aware(&inventory[0]);
    inven_item_describe(0);
    assert(prefix(message_str(0), "Už nemáš léčivou bylinu") && !inventory[0].number);
    o_list[1] = inventory[0];
    floor_item_describe(1);
    assert(prefix(message_str(0), "Už tu není léčivá bylina") && !o_list[1].number);
    printf("Czech item cases, plural subjects, both settings and lost items PASS.\n");
    item_set_language("en");
    msg_format("You see %s.", "Léčivá bylina");
    assert(streq(message_str(0), "Vidíš Léčivá bylina."));
    item_set_language("nl");
    log_set_language("nl");
    msg_format("You see %s.", "Kort zwaard (+1) {50% %s}");
    assert(streq(message_str(0), "Je ziet een kort zwaard (+1) {50% %s}."));
    msg_format("You cannot lift %s.", "Kort zwaard (+1) {50% %s}");
    assert(streq(message_str(0), "Je kunt het korte zwaard (+1) {50% %s} niet optillen."));
    msg_format("The %s breaks.", "Lang zwaard ‘Orcrist’");
    assert(streq(message_str(0), "Het lange zwaard ‘Orcrist’ breekt."));
    msg_format("You see %s.", "Silmaril");
    assert(streq(message_str(0), "Je ziet een Silmaril."));
    msg_format("You see %s.", "2 paar laarzen");
    assert(streq(message_str(0), "Je ziet 2 paar laarzen."));
    msg_format("You see %s.", "Drank (rood)");
    assert(streq(message_str(0), "Je ziet een drank (rood)."));
    msg_format("You move %s to your %s and %s to your %s.", "Dolk", log_text("Pack"),
        "Rond schild", log_text("Harness"));
    assert(streq(message_str(0),
        "Je verplaatst de dolk naar je rugzak en het ronde schild naar je draagriem."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Rond schild");
    assert(streq(description, "Je ronde schild licht zacht op."));
    msg_format(sanctify, "Dolk");
    assert(strstr(message_str(0), "de dolk"));
    assert(lore_set_generic(true));
    msg_format(sanctify, "Kort zwaard");
    assert(strstr(message_str(0), "het korte zwaard"));
    assert(lore_set_generic(false));
    char tiny_nl[] = "Dolk";
    assert(!item_inflect(tiny_nl, sizeof(tiny_nl), "nl", "definite"));
    assert(streq(tiny_nl, "Dolk"));
    inven_item_describe(0);
    assert(prefix(message_str(0), "Je hebt het geneeskruid") && !inventory[0].number);
    floor_item_describe(1);
    assert(prefix(message_str(0), "Hier ligt geen geneeskruid") && !o_list[1].number);
    item_set_language("en");
    msg_format("You see %s.", "Short Sword");
    assert(streq(message_str(0), "Je ziet Short Sword."));
    puts("Dutch articles, adjective agreement, both settings and mixed item languages PASS.");
    item_set_language("da");
    log_set_language("da");
    msg_format("You see %s.", "Kortsværd (+1) {50% %s}");
    assert(streq(message_str(0), "Du ser et kortsværd (+1) {50% %s}."));
    msg_format("You cannot lift %s.", "Kortsværd (+1) {50% %s}");
    assert(streq(message_str(0), "Du kan ikke løfte kortsværdet (+1) {50% %s}."));
    msg_format("The %s breaks.", "Langsværd ‘Orcrist’");
    assert(streq(message_str(0), "Langsværdet ‘Orcrist’ går i stykker."));
    msg_format("You see %s.", "Silmaril");
    assert(streq(message_str(0), "Du ser en Silmaril."));
    msg_format("One of your %s (%c) was stolen!", "kortsværd", 'c');
    assert(streq(message_str(0), "1 af dine kortsværd (c) blev stjålet!"));
    msg_format("You see %s.", "2 par støvler");
    assert(streq(message_str(0), "Du ser 2 par støvler."));
    msg_format("You see %s.", "Drik (rød)");
    assert(streq(message_str(0), "Du ser en drik (rød)."));
    msg_format("You move %s to your %s and %s to your %s.", "Dolk", log_text("Pack"),
        "Rundskjold", log_text("Harness"));
    assert(streq(message_str(0), "Du flytter dolken til rygsækken og rundskjoldet til bæreremmen."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Vældig jernkrone");
    assert(streq(description, "Din vældige jernkrone lyser svagt."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Fëanors lampe");
    assert(streq(description, "Fëanors lampe lyser svagt."));
    msg_format(sanctify, "Dolk");
    assert(strstr(message_str(0), "dolken"));
    assert(lore_set_generic(true));
    msg_format(sanctify, "Kortsværd");
    assert(strstr(message_str(0), "kortsværdet"));
    assert(lore_set_generic(false));
    char tiny_da[] = "Dolk";
    assert(!item_inflect(tiny_da, sizeof(tiny_da), "da", "definite"));
    assert(streq(tiny_da, "Dolk"));
    inven_item_describe(0);
    assert(prefix(message_str(0), "Du har ikke længere helbredelsens urt") && !inventory[0].number);
    floor_item_describe(1);
    assert(prefix(message_str(0), "Helbredelsens urt") && !o_list[1].number);
    item_set_language("en");
    msg_format("You see %s.", "Short Sword");
    assert(streq(message_str(0), "Du ser Short Sword."));
    puts("Danish noun endings, gender, possessives, named items and mixed languages PASS.");
    item_set_language("nb");
    log_set_language("nb");
    msg_format("You see %s.", "Kortsverd (+1) {Ørn 50% %s}");
    assert(streq(message_str(0), "Du ser et kortsverd (+1) {Ørn 50% %s}."));
    msg_format("You cannot lift %s.", "Kortsverd");
    assert(streq(message_str(0), "Du kan ikke løfte kortsverdet."));
    msg_format("You see %s.", "Langsverd «Orcrist»");
    assert(streq(message_str(0), "Du ser langsverdet «Orcrist»."));
    msg_format("You see %s.", "Drikk (rød)");
    assert(streq(message_str(0), "Du ser en drikk (rød)."));
    msg_format("One of your %s (%c) was stolen!", "kortsverd", 'c');
    assert(streq(message_str(0), "Én av kortsverdene dine (c) ble stjålet!"));
    msg_format("You move %s to your %s and %s to your %s.", "Dolk", log_text("Pack"),
        "Rundskjold", log_text("Harness"));
    assert(streq(message_str(0), "Du flytter dolken til ryggsekken og rundskjoldet til bærereima."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Krumt sverd");
    assert(streq(description, "Det krumme sverdet ditt lyser svakt."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Fëanors lampe");
    assert(streq(description, "Fëanors lampe lyser svakt."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Par støvler");
    assert(streq(description, "Støvlene dine lyser svakt."));
    msg_format(sanctify, "Dolk");
    assert(strstr(message_str(0), "dolken"));
    assert(lore_set_generic(true));
    msg_format(sanctify, "Kortsverd");
    assert(strstr(message_str(0), "kortsverdet"));
    assert(lore_set_generic(false));
    char tiny_nb[] = "Dolk";
    assert(!item_inflect(tiny_nb, sizeof(tiny_nb), "nb", "definite"));
    assert(streq(tiny_nb, "Dolk"));
    inven_item_describe(0);
    assert(prefix(message_str(0), "Du har ikke lenger helbredelsens urt") && !inventory[0].number);
    floor_item_describe(1);
    assert(prefix(message_str(0), "Helbredelsens urt") && !o_list[1].number);
    item_set_language("en");
    msg_format("You see %s.", "Short Sword");
    assert(streq(message_str(0), "Du ser Short Sword."));
    puts("Bokmål double definiteness, possessives, plurals, known and unknown items PASS.");
    item_set_language("sv");
    log_set_language("sv");
    msg_format("You see %s.", "Kortsvärd (+1) {Örn 50% %s}");
    assert(streq(message_str(0), "Du ser ett kortsvärd (+1) {Örn 50% %s}."));
    msg_format("You see %s.", "Långsvärd ”Orcrist”");
    assert(streq(message_str(0), "Du ser långsvärdet ”Orcrist”."));
    msg_format("You see %s.", "Dryck (röd)");
    assert(streq(message_str(0), "Du ser en dryck (röd)."));
    msg_format("You cannot lift %s.", "Väldig järnkrona");
    assert(streq(message_str(0), "Du kan inte lyfta den väldiga järnkronan."));
    msg_format("One of your %s (%c) was stolen!", "kortsvärd", 'c');
    assert(streq(message_str(0), "Någon har stulit 1 av dina kortsvärd (c)!"));
    msg_format("You move %s to your %s and %s to your %s.", "Dolk", log_text("Pack"),
        "Rundsköld", log_text("Harness"));
    assert(streq(message_str(0), "Du flyttar dolken till ryggsäcken och rundskölden till bärremmen."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Väldig järnkrona");
    assert(streq(description, "Din väldiga järnkrona ger ifrån sig ett milt sken."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Kortsvärd");
    assert(streq(description, "Ditt kortsvärd ger ifrån sig ett milt sken."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Fëanors lampa");
    assert(streq(description, "Fëanors lampa ger ifrån sig ett milt sken."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Par stövlar");
    assert(streq(description, "Dina stövlar ger ifrån sig ett milt sken."));
    msg_format(sanctify, "Dolk");
    assert(strstr(message_str(0), "dolken"));
    assert(lore_set_generic(true));
    msg_format(sanctify, "Alvsvärd av ljussilver");
    assert(strstr(message_str(0), "alvsvärdet av ljussilver"));
    assert(lore_set_generic(false));
    char tiny_sv[] = "Dolk";
    assert(!item_inflect(tiny_sv, sizeof(tiny_sv), "sv", "definite"));
    assert(streq(tiny_sv, "Dolk"));
    inven_item_describe(0);
    assert(prefix(message_str(0), "Du har inte längre läkeörten") && !inventory[0].number);
    floor_item_describe(1);
    assert(prefix(message_str(0), "Läkeörten") && suffix(message_str(0), " finns inte kvar här."));
    assert(!o_list[1].number);
    item_set_language("en");
    msg_format("You see %s.", "Short Sword");
    assert(streq(message_str(0), "Du ser Short Sword."));
    puts("Swedish articles, named equipment, possessives, inscriptions and stack counts PASS.");
    item_set_language("ro");
    log_set_language("ro");
    msg_format("You see %s.", "Sabie lungă (+1) {Ține 50% %s}");
    assert(streq(message_str(0), "Vezi o sabie lungă (+1) {Ține 50% %s}."));
    msg_format("You see %s.", "Poțiune (albastru)");
    assert(streq(message_str(0), "Vezi o poțiune (albastru)."));
    msg_format("You see %s.", "Silmaril");
    assert(streq(message_str(0), "Vezi un Silmaril."));
    msg_format("You see %s.", "Sabie lungă „Orcrist”");
    assert(streq(message_str(0), "Vezi sabia lungă „Orcrist”."));
    msg_format("You cannot lift %s.", "Pumnal al lui Amrod");
    assert(streq(message_str(0), "Nu poți ridica pumnalul lui Amrod."));
    msg_format("You cannot lift %s.", "Sabie lungă a lui Amrod");
    assert(streq(message_str(0), "Nu poți ridica sabia lungă a lui Amrod."));
    msg_format("You move %s to your %s and %s to your %s.", "Sabie lungă", log_text("Pack"),
        "Scut rotund", log_text("Harness"));
    assert(streq(message_str(0), "Muți sabia lungă în rucsac, iar scutul rotund în harnașament."));
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Lampă a lui Fëanor");
    assert(streq(description, "Lampa lui Fëanor lucește blând."));
    msg_format("The %s shatter!", "Poțiuni de vindecare");
    assert(streq(message_str(0), "Poțiunile de vindecare se fac țăndări!"));
    msg_format("You see %s.", "20 de săgeți");
    assert(streq(message_str(0), "Vezi 20 de săgeți."));
    assert(lore_set_generic(true));
    msg_format(sanctify, "Sabie elfică de argint luminos");
    assert(strstr(message_str(0), "sabia elfică de argint luminos"));
    assert(lore_set_generic(false));
    char tiny_ro[] = "Pumnal";
    assert(!item_inflect(tiny_ro, sizeof(tiny_ro), "ro", "definite"));
    assert(streq(tiny_ro, "Pumnal"));
    item_set_language("en");
    msg_format("You see %s.", "Short Sword");
    assert(streq(message_str(0), "Vezi Short Sword."));
    puts("Romanian definite, indefinite and counted items, owners and inscriptions PASS.");
    item_set_language("pl");
    log_set_language("pl");
    msg_format("You see %s.", "Mikstura lecznicza (1d4) {Mikstura %s}");
    assert(streq(message_str(0), "Widzisz miksturę leczniczą (1d4) {Mikstura %s}."));
    msg_format("You see %s.", "Mikstura (szkarłatna)");
    assert(streq(message_str(0), "Widzisz miksturę (szkarłatna)."));
    msg_format("You see %s.", "Silmaril");
    assert(streq(message_str(0), "Widzisz Silmaril."));
    msg_format("You cannot lift %s.", "Wielka włócznia (+1)");
    assert(streq(message_str(0), "Nie możesz podnieść wielkiej włóczni (+1)."));
    msg_format("Power Throw! You hurl your %s, then strike with your %s.",
        "Wielka włócznia", "Długi miecz Amroda");
    assert(streq(message_str(0), "Potężny rzut! Najpierw ciskasz wielką włócznię, potem uderzasz długim mieczem Amroda."));
    msg_format("You move %s to your %s and %s to your %s.",
        "Okrągła tarcza", log_text("Harness"), "Łopata", log_text("Pack"));
    assert(streq(message_str(0), "Przekładasz okrągłą tarczę do uprzęży, a łopatę do plecaka."));
    msg_format("You channel %d %s into your %s (now %d).", 22,
        log_count_text(22, "charge", "charges"), "Kostur majestatu", 25);
    assert(streq(message_str(0), "Przenosisz 22 ładunki do kostura majestatu (teraz 25)."));
    msg_format("You see %s.", "2 strzały (+1) {50%}");
    assert(streq(message_str(0), "Widzisz 2 strzały (+1) {50%}."));
    msg_format("You cannot lift %s.", "2 strzały (+1) {50%}");
    assert(streq(message_str(0), "Nie możesz podnieść 2 strzał (+1) {50%}."));
    msg_format("You cannot lift %s.", "22 mikstury lecznicze");
    assert(streq(message_str(0), "Nie możesz podnieść 22 mikstur leczniczych."));
    msg_format("You cannot lift %s.", "12 strzał");
    assert(streq(message_str(0), "Nie możesz podnieść 12 strzał."));
    log_format(description, sizeof(description), "%s %s.", "Widzisz", "Mikstura lecznicza");
    assert(streq(description, "Widzisz Mikstura lecznicza."));
    char tiny_pl[] = "Miecz";
    assert(!item_inflect(tiny_pl, sizeof(tiny_pl), "pl", "instrumental"));
    assert(streq(tiny_pl, "Miecz"));
    object_prep(&inventory[0], 116);
    inventory[0].number = 0;
    inven_item_describe(0);
    assert(prefix(message_str(0), "Nie masz już strzały") && !inventory[0].number);
    o_list[1] = inventory[0];
    floor_item_describe(1);
    assert(prefix(message_str(0), "Nie ma tu już strzały") && !o_list[1].number);
    item_set_language("en");
    msg_format("You see %s.", "Mikstura lecznicza");
    assert(streq(message_str(0), "Widzisz Mikstura lecznicza."));
    puts("Polish item cases, visible appearances, inscriptions and mixed languages PASS.");
    item_set_language("de");
    log_set_language("de");
    static const struct { int kind; cptr phrase; } german[] = {
        {64, "ein Langschwert"}, {76, "eine Handaxt"}, {19, "einen mächtigen Hammer"},
        {116, "einen Pfeil"}, {26, "eine beschlagene Lederrüstung"},
        {69, "ein elbisches Mithrilschwert"}, {131, "einen Silmaril"}
    };
    for (size_t j = 0; j < N_ELEMENTS(german); ++j) {
        assert(object_kind_translated_name(description, sizeof(description), german[j].kind));
        item_sentence_case(description, sizeof(description), "de");
        assert(streq(description, german[j].phrase));
    }
    log_format(description, sizeof(description),
        "Dein %s trifft. Du greifst nach deinem %s und ziehst deinen %s.",
        "Handaxt", "Großer Speer", "Langschwert");
    assert(streq(description,
        "Deine Handaxt trifft. Du greifst nach deinem großen Speer und ziehst dein Langschwert."));
    log_format(description, sizeof(description), "Der %^s und der %s.",
        "Elbisches Mithrilschwert", "Mächtiger Hammer");
    assert(streq(description, "Das elbische Mithrilschwert und der mächtige Hammer."));
    log_format(description, sizeof(description), "Mit deinem %s.",
        "Beschlagene Lederrüstung [0,1d4] {Dein %s}");
    assert(streq(description, "Mit deiner beschlagenen Lederrüstung [0,1d4] {Dein %s}."));
    log_format(description, sizeof(description), "Dein %s. Du siehst einen %s.",
        "Amrods Langschwert", "3 Pfeile");
    assert(streq(description, "Amrods Langschwert. Du siehst 3 Pfeile."));
    log_format(description, sizeof(description), "%s %s.", "Dein", "Handaxt");
    assert(streq(description, "Dein Handaxt."));
    char tiny_de[] = "Dolch";
    item_sentence_case(tiny_de, sizeof(tiny_de), "de");
    assert(streq(tiny_de, "Dolch"));
    /* This effect is composed with log_text rather than automatic messages. */
    log_format(description, sizeof(description), log_text("Your %s glows softly."), "Handaxt");
    assert(streq(description, "Deine Handaxt leuchtet sanft auf."));
    msg_format("Your %s (%c) was stolen!", "Langschwert", 'b');
    assert(streq(message_str(0), "Dein Langschwert (b) wurde gestohlen!"));
    object_prep(&inventory[0], 116);
    inventory[0].number = 0;
    inven_item_describe(0);
    assert(prefix(message_str(0), "Du hast keine Pfeile"));
    assert(strstr(message_str(0), " mehr ("));
    assert(inventory[0].number == 0);
    o_list[1] = inventory[0];
    floor_item_describe(1);
    assert(prefix(message_str(0), "Du siehst keine Pfeile"));
    assert(strstr(message_str(0), " mehr."));
    assert(o_list[1].number == 0);
    item_set_language("fr");
    static const struct { int kind; cptr phrase; } french[] = {
        {64, "une épée longue"}, {76, "une hachette"}, {81, "une grande hache"},
        {116, "une flèche"}, {130, "une lampe de Fëanor"}, {131, "un Silmaril"}
    };
    for (size_t j = 0; j < N_ELEMENTS(french); ++j) {
        assert(object_kind_translated_name(description, sizeof(description), french[j].kind));
        item_sentence_case(description, sizeof(description), "fr");
        assert(streq(description, french[j].phrase));
    }
    log_set_language("fr");
    object_type noun = { 0 };
    object_prep(&noun, 64);
    object_desc_log_phrase(description, sizeof(description), &noun, false, 0);
    assert(streq(description, "épée longue"));
    object_desc_log_phrase(description, sizeof(description), &noun, true, 0);
    assert(streq(description, "une épée longue"));
    object_desc_log_subject(description, sizeof(description), &noun, false, 0);
    assert(streq(description, "Une épée longue"));
    object_desc(description, sizeof(description), &noun, true, 0);
    assert(streq(description, "Épée longue"));
    object_prep(&noun, 116);
    noun.number = 2;
    object_desc_log_subject(description, sizeof(description), &noun, false, 0);
    assert(streq(description, "2 flèches"));
    object_desc_log_phrase(description, sizeof(description), &noun, true, 0);
    assert(streq(description, "2 flèches"));
    object_prep(&noun, 131);
    object_desc_log_phrase(description, sizeof(description), &noun, false, 0);
    assert(streq(description, "Silmaril"));
    log_set_language("en");
    object_prep(&noun, 64);
    object_desc_log_phrase(description, sizeof(description), &noun, true, 0);
    assert(streq(description, "Épée longue"));
    log_set_language("fr");
    item_set_language("en");
    object_desc_log_subject(description, sizeof(description), &noun, false, 0);
    assert(streq(description, "Longsword"));
    item_set_language("es");
    static const struct { int kind; cptr phrase; } spanish[] = {
        {64, "una espada larga"}, {76, "un hacha de mano"}, {81, "una gran hacha"},
        {101, "un gran yelmo"}, {130, "una lámpara de Fëanor"}, {131, "un Silmaril"}
    };
    for (size_t j = 0; j < N_ELEMENTS(spanish); ++j) {
        assert(object_kind_translated_name(description, sizeof(description), spanish[j].kind));
        item_sentence_case(description, sizeof(description), "es");
        assert(streq(description, spanish[j].phrase));
    }
    char small[] = "Daga";
    item_sentence_case(small, sizeof(small), "es");
    assert(streq(small, "Daga"));
    SDL_strlcpy(description, "2 flechas", sizeof(description));
    item_sentence_case(description, sizeof(description), "es");
    assert(streq(description, "2 flechas"));
    item_set_language("ru");
    log_set_language("ru");
    object_wipe(&inventory[0]);
    cave_o_idx[p_ptr->py][p_ptr->px] = 0;
    object_wipe(ring);

    /* A translated message may exceed 1 KiB even before a repeat suffix. */
    char long_message[2048] = "";
    for (int i = 0; i < 36; ++i)
        SDL_strlcat(long_message, "Кольцо кузни Ангбанда ", sizeof(long_message));
    assert(strlen(long_message) > 1024);
    msg_format("%s", long_message);
    assert(streq(message_str(0), long_message));
    msg_format("%s", long_message);
    assert(prefix(message_str(0), long_message) && strstr(message_str(0), "<2x>"));

    /* A single loss takes an indefinite article until the last item. */
    supplies_reset_store();
    item_set_language("ro");
    log_set_language("ro");
    object_type ro_potions = bottles;
    object_desc_log_loss(description, sizeof(description), &ro_potions, 1, 0);
    assert(prefix(description, "Poțiune de vindecare") && ro_potions.number == 5);
    msg_format("One of your %s (%c) was stolen!", description, 'a');
    assert(prefix(message_str(0), "Cineva ți-a furat o poțiune de vindecare"));
    object_desc_log_loss(description, sizeof(description), &ro_potions, 3, 0);
    assert(prefix(description, "3 poțiuni de vindecare") && ro_potions.number == 5);
    msg_format("Some of your %s in supply were destroyed!", description);
    assert(prefix(message_str(0), "Din provizii ai pierdut 3 poțiuni de vindecare"));
    ro_potions.number = 2;
    assert(supplies_absorb_object(&ro_potions));
    for (int remaining = 1; remaining >= 0; --remaining) {
        msg_print("----");
        sound_dam(6, 1, 6, 1000000);
        assert(supplies_entry_count() == remaining);
        assert(prefix(message_str(0), remaining ? "O poțiune de vindecare" : "Poțiunea de vindecare"));
        assert(suffix(message_str(0), " din provizii s-a distrus!"));
    }

    /* A single loss must not use the stack's partitive or change its size. */
    supplies_reset_store();
    item_set_language("fi");
    log_set_language("fi");
    object_type fi_potions = bottles;
    object_desc_log_loss(description, sizeof(description), &fi_potions, 1, 0);
    assert(prefix(description, "Parannusjuoma") && fi_potions.number == 5);
    msg_format("One of your %s (%c) was stolen!", description, 'a');
    assert(prefix(message_str(0), "Sinulta varastettiin yksi parannusjuoma"));
    object_desc_log_loss(description, sizeof(description), &fi_potions, 3, 0);
    assert(prefix(description, "3 parannusjuomaa") && fi_potions.number == 5);
    fi_potions.number = 2;
    assert(supplies_absorb_object(&fi_potions));
    for (int remaining = 1; remaining >= 0; --remaining) {
        msg_print("----");
        sound_dam(6, 1, 6, 1000000);
        assert(supplies_entry_count() == remaining);
        assert(prefix(message_str(0), "Tarvikkeissasi 1 parannusjuoma"));
        assert(suffix(message_str(0), " tuhoutui!"));
    }
    /* Hungarian retains the singular noun and verb even after a number. */
    supplies_reset_store();
    item_set_language("hu");
    log_set_language("hu");
    object_type hu_potions = bottles;
    object_desc_log_loss(description, sizeof(description), &hu_potions, 1, 0);
    assert(prefix(description, "Gyógyító bájital") && hu_potions.number == 5);
    msg_format("One of your %s (%c) was stolen!", description, 'a');
    assert(prefix(message_str(0), "Elloptak egy gyógyító bájitalt"));
    hu_potions.number = 2;
    assert(supplies_absorb_object(&hu_potions));
    for (int remaining = 1; remaining >= 0; --remaining) {
        msg_print("----");
        sound_dam(6, 1, 6, 1000000);
        assert(supplies_entry_count() == remaining);
        assert(prefix(message_str(0), remaining ? "1 gyógyító bájital" : "Egy gyógyító bájital"));
        assert(suffix(message_str(0), " a készleteid közt megsemmisült!"));
    }
    /* Czech distinguishes a counted loss from the final individual item. */
    supplies_reset_store();
    item_set_language("cs");
    log_set_language("cs");
    object_type cs_potions = bottles;
    cs_potions.number = 2;
    assert(supplies_absorb_object(&cs_potions));
    for (int remaining = 1; remaining >= 0; --remaining) {
        msg_print("----");
        sound_dam(6, 1, 6, 1000000);
        assert(supplies_entry_count() == remaining);
        assert(prefix(message_str(0), remaining ? "1 léčivý lektvar" : "Tvůj léčivý lektvar"));
        assert(suffix(message_str(0), " v zásobách se rozpadá!"));
    }
    /* The action precedes the count, the noun is the object of the verb. */
    supplies_reset_store();
    item_set_language("pl");
    log_set_language("pl");
    object_type pl_potions = bottles;
    pl_potions.number = 2;
    assert(supplies_absorb_object(&pl_potions));
    for (int remaining = 1; remaining >= 0; --remaining) {
        msg_print("----");
        sound_dam(6, 1, 6, 1000000);
        assert(supplies_entry_count() == remaining);
        assert(prefix(message_str(0), "Zniszczono 1 miksturę leczniczą"));
        assert(suffix(message_str(0), " w zapasach!"));
    }
    /* Portuguese names one lost potion regardless of the initial stack. */
    supplies_reset_store();
    item_set_language("pt");
    log_set_language("pt");
    object_type potions = bottles;
    potions.number = 2;
    assert(supplies_absorb_object(&potions));
    for (int remaining = 1; remaining >= 0; --remaining) {
        msg_print("----");
        sound_dam(6, 1, 6, 1000000);
        assert(supplies_entry_count() == remaining);
        assert(prefix(message_str(0), "Provisões: 1 poção de cura"));
        assert(suffix(message_str(0), " se desintegrou!"));
    }
    item_set_language("ru");
    log_set_language("ru");
    supplies_reset_store();
    assert(supplies_absorb_object(&bottles));
    sound_dam(6, 1, 6, 1000000); /* Maximum roll and guaranteed trigger. */
    assert(supplies_entry_count() == 1 && supplies_entry_at(0)->number == 4);
    assert(strstr(message_str(0), "(1 зелье исцеления"));
    assert(strstr(message_str(0), ") в припасах уничтожено!"));
    assert(streq(ui_language(), "en"));
    log_set_language("ui");
    item_set_language("en");
    sound_dam(6, 1, 6, 1000000);
    assert(supplies_entry_count() == 1 && supplies_entry_at(0)->number == 3);
    assert(strstr(message_str(0), "1 of your ")
        && strstr(message_str(0), "Potions of Healing"));
    item_set_language("uk");
    log_set_language("uk");
    sound_dam(6, 1, 6, 1000000);
    assert(supplies_entry_count() == 1 && supplies_entry_at(0)->number == 2);
    assert(strstr(message_str(0), "(1 зілля зцілення"));
    assert(strstr(message_str(0), ") у припасах знищено!"));
    /* Bulgarian counts the lost item, both from a stack and on its own. */
    item_set_language("bg");
    log_set_language("bg");
    for (int remaining = 1; remaining >= 0; --remaining) {
        sound_dam(6, 1, 6, 1000000);
        assert(supplies_entry_count() == remaining);
        if (remaining) assert(supplies_entry_at(0)->number == remaining);
        assert(prefix(message_str(0), "1 отвара за изцеление"));
        assert(strstr(message_str(0), " от запасите ти не оцеля!"));
    }
    char label[128];
    assert(object_kind_translated_name(label, sizeof(label), 130));
    item_sentence_case(label, sizeof(label), "en");
    assert(streq(label, "Лампа на Феанор"));
    item_sentence_case(label, sizeof(label), "bg");
    assert(streq(label, "лампа на Феанор"));
    assert(object_kind_translated_name(label, sizeof(label), 131));
    item_sentence_case(label, sizeof(label), "bg");
    assert(streq(label, "Силмарил"));
    object_prep(&inventory[0], 116);
    inventory[0].number = 0;
    inven_item_describe(0);
    assert(prefix(message_str(0), "Вече нямаш стрела"));
    assert(inventory[0].number == 0);
    o_list[1] = inventory[0];
    floor_item_describe(1);
    assert(prefix(message_str(0), "На земята вече няма стрела"));
    assert(o_list[1].number == 0);
    object_wipe(&o_list[1]);
    object_wipe(&inventory[0]);
    log_set_language("ui");
    item_set_language("en");
    character_generated = false;

    /* A missing or mislabelled pack cannot supply a different item's name. */
    ui_language_cleanup();
    ANGBAND_DIR_HELP = ANGBAND_DIR_DATA;
    item_set_language("fr");
    object_desc(buf, sizeof(buf), &o, true, 0);
    assert(streq(buf, "a Longsword"));
    item_set_language("es");
    object_desc(buf, sizeof(buf), &o, true, 0);
    assert(streq(buf, "a Longsword"));
}
'''


def check_engine():
    OUT.mkdir(parents=True, exist_ok=True)
    fixture = (ROOT / "scripts/tests/generic-lore-runtime-test.c").read_text(encoding="utf-8")
    setup = fixture[:fixture.index("    u64b random_state;")].replace("assert(argc == 3)", "assert(argc == 4)")
    source = OUT / "check.c"
    frontend = (ROOT / "src/object/object-info.c").read_text(encoding="utf-8").replace('#include "externs.h"\n', "")
    intro, main = setup.split("int main(int argc, char** argv)")
    source.write_text(intro + frontend + CHECKS + "int main(int argc, char** argv)" + main + """
    ANGBAND_DIR_HELP = argv[3];
    check_items();
    ui_language_cleanup();
    lore_cleanup();
    SDL_Quit();
    return 0;
}
""", encoding="utf-8")
    flags = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((flags / "objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    response.write_text("\n".join(f'"{p}"' for p in objects if not p.endswith(
        ("/src/main.c.obj", "/src/object/object-info.c.obj"))), encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([*(str(BUILD / "_deps" / dep) for dep in
        ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-std=c17", "-DUSE_SDL", "-UNDEBUG",
        "@" + str(flags / "includes_C.rsp"), str(source), "@" + str(response),
        "@" + str(flags / "linkLibs.rsp"), "-Wl,--wrap=inkey,--wrap=save_pane_config_to_json",
        "-o", str(exe)], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="engine-", dir=OUT) as state:
        (Path(state) / "items.es.json").write_text(json.dumps({
            "version": 1, "language": "fr", "names": {"K64": "wrong"}, "descriptions": {}}))
        subprocess.run([str(exe), str(EDIT), state, str(HELP)], cwd=state, env=env, check=True, timeout=60)


if __name__ == "__main__":
    check_catalogues()
    check_engine()

