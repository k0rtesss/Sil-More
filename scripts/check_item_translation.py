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
#include "tutorial/tutorial.h"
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

static void check_items(void)
{
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    char buf[1024], base[256], suffix[256], expected[1024];
    object_type o;
    flavor_init();
    ui_set_language("en");
    item_set_language("en");
    assert(lore_set_generic(false));
    object_prep(&o, 64);
    object_desc(buf, sizeof(buf), &o, true, 0);
    assert(streq(buf, "a Longsword"));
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
        assert(prefix(buf, "5 "));
        verify_name(buf);

        object_prep(&o, 116);
        o.number = 22;
        object_desc(buf, sizeof(buf), &o, true, 0);
        assert(prefix(buf, "22 "));
        if (streq(locales[i].code, "ru") || streq(locales[i].code, "uk") || streq(locales[i].code, "bg")) {
            const int counts[] = {1, 2, 5, 11, 12, 14, 21, 24, 25};
            const char *ru[] = {"Стрела", "2 стрелы", "5 стрел", "11 стрел", "12 стрел",
                                "14 стрел", "21 стрела", "24 стрелы", "25 стрел"};
            const char *uk[] = {"Стріла", "2 стріли", "5 стріл", "11 стріл", "12 стріл",
                                "14 стріл", "21 стріла", "24 стріли", "25 стріл"};
            const char *bg[] = {"Стрела", "2 стрели", "5 стрели", "11 стрели", "12 стрели",
                                "14 стрели", "21 стрели", "24 стрели", "25 стрели"};
            const char **names = streq(locales[i].code, "uk") ? uk :
                                 streq(locales[i].code, "bg") ? bg : ru;
            for (size_t j = 0; j < N_ELEMENTS(counts); ++j) {
                o.number = counts[j];
                object_desc(buf, sizeof(buf), &o, true, 0);
                assert(streq(buf, names[j]));
            }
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
        assert(object_special_translated_name(suffix, sizeof(suffix), 21, base));
        assert(object_special_translated_name(expected, sizeof(expected), 47, suffix));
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
        printf("%s item names, identification, lore, specials and custom names PASS\n", item_language());
    }
    item_set_language("invalid");
    object_prep(&o, 64);
    object_desc(buf, sizeof(buf), &o, true, 0);
    assert(streq(item_language(), "en") && streq(buf, "a Longsword"));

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

