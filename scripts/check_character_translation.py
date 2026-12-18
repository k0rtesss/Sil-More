#!/usr/bin/env python3
"""Verify character catalogues and optionally exercise live SDL profile changes."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
import unicodedata

from check_ui_translation import available_languages, load, SCRIPTS

ROOT = Path(__file__).resolve().parents[1]
HELP = ROOT / "lib/help"


def check_catalogues():
    codes = available_languages()[1:]
    source = (ROOT / "lib/edit/character.txt").read_text(encoding="utf-8")
    heroes = dict(re.findall(r"^N:(\d+):(.+)$", source, re.M))
    assert {p.stem.split(".")[1] for p in HELP.glob("characters.*.json")} == set(codes)
    for code in codes:
        catalog = load(HELP / f"characters.{code}.json")
        assert catalog["version"] == 1 and catalog["language"] == code
        ui = load(HELP / f"ui.{code}.json")["strings"]
        for label in ("Character language", "Whose fate will you carry?",
                      "Choose the language for character names, titles and stories."):
            assert ui.get(label) not in (None, "", label), (code, label)
        entries = catalog["characters"]
        assert entries.keys() == heroes.keys(), (code, entries.keys() ^ heroes.keys())
        for alternate in (False, True):
            names = set()
            for serial, entry in entries.items():
                row = entry["emberfall"] if alternate else entry
                assert row["name"] not in names, (code, serial)
                names.add(row["name"])
                assert row["title"].count(row["name"]) == 1, (code, serial)
                limits = {"name": 96, "title": 88, "welcome": 512}
                if code in ("ru", "uk", "cs", "da", "de", "fr", "it", "nl", "nb", "pl", "ro", "fi", "sv", "tr"):
                    limits["genitive"] = 96
                if serial != "0":
                    limits["description"] = 2048
                    assert entry["description"] != entry["emberfall"]["description"]
                    assert entry["welcome"] != entry["emberfall"]["welcome"]
                for field, limit in limits.items():
                    where = code, alternate, serial, field
                    value = row[field]
                    assert value and value == value.strip(), where
                    assert len(value.encode()) < limit, where
                    assert not re.search(r"[{}%|\ufffd\u00ad\u2047▁]|\d{4}|<unk>", value), where
                    assert all(not unicodedata.category(c).startswith("C") for c in value), where
                    allowed = SCRIPTS.get(code, ("LATIN",))
                    bad = {c for c in value if c.isalpha()
                           and not unicodedata.name(c, "").startswith(allowed)}
                    assert not bad, (where, bad)
                    if field in ("welcome", "description") and serial != "0":
                        assert value not in source, where
    print(f"{len(codes)} languages, {len(heroes)} profiles in both stories PASS", flush=True)


RUNTIME = r'''
#include "ui/ui-language.h"
#include "ui/status/status-internal.h"
#include "tutorial/tutorial.h"

static void check_status_labels(void)
{
    const char* languages[] = { "en", "ja", "ko", "zh", "ru" };
    for (size_t i = 0; i < N_ELEMENTS(languages); ++i) {
        ui_set_language(languages[i]);
        for (int boosted = 1; boosted >= 0; --boosted) {
            p_ptr->tmp_str = p_ptr->tmp_dex = p_ptr->tmp_con = p_ptr->tmp_gra = boosted;
            for (int stat = 0; stat < A_MAX; ++stat) {
                char label[32];
                SDL_utf8strlcpy(label, ui_text(stat_names[stat]), sizeof(label));
                while (*label && label[strlen(label) - 1] == ' ') label[strlen(label) - 1] = 0;
                if (boosted) SDL_strlcat(label, "*", sizeof(label));
                p_ptr->stat_use[stat] = 3;
                prt_stat(stat);
                cptr row = Term->scr->c[ROW_STAT + stat] + COL_STAT;
                assert(!memcmp(row, label, strlen(label)));
                assert(row[strlen(label)] == ' ' && row[LEFT_PANEL_CONTENT_WID - 1] == '3');
            }
            p_ptr->new_exp = boosted ? 100000 : 45630;
            prt_exp();
            char row[LEFT_PANEL_CONTENT_WID + 1] = "";
            memcpy(row, Term->scr->c[ROW_EXP] + COL_EXP, LEFT_PANEL_CONTENT_WID);
            assert(suffix(row, boosted ? "100,000" : "45,630"));
            cptr p = row;
            while (*p) assert(SDL_StepUTF8(&p, NULL) != SDL_INVALID_UNICODE_CODEPOINT);
        }
    }
    ui_set_language("en");
}

static void check_profiles(void)
{
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    ui_set_language("en");
    tutorial_set_language("fr");
    item_set_language("de");
    monster_set_language("es");
    ability_set_language("it");
    assert(streq(character_language(), "en"));
    for (size_t i = 1; i < count; ++i) {
        character_set_language(locales[i].code);
        assert(streq(character_language(), locales[i].code));
        assert(streq(ui_language(), "en") && streq(tutorial_language(), "fr"));
        assert(streq(item_language(), "de") && streq(monster_language(), "es"));
        assert(streq(ability_language(), "it"));
        for (int id = 0; id < z_info->c_max; ++id) {
            if (!c_info[id].name) continue;
            const char *name = c_name + c_info[id].name;
            const char *bio = c_text + c_info[id].text;
            const char *previous = NULL;
            p_ptr->pcharacter = id;
            SDL_strlcpy(op_ptr->full_name, name, sizeof(op_ptr->full_name));
            SDL_strlcpy(p_ptr->history, bio, sizeof(p_ptr->history));
            for (int alternate = 0; alternate <= 1; ++alternate) {
                assert(lore_set_generic(alternate));
                const char *display = character_display_name(id, name);
                const char *welcome = character_display_welcome(id);
                const char *description = character_display_description(id);
                char title[128], actual[128], combined[2560];
                assert(display && *display && display != name);
                assert(welcome && *welcome && welcome != c_name + c_info[id].start_string);
                character_format_title(title, sizeof(title), id, NULL);
                sdl_char_sheet_title(actual, sizeof(actual));
                assert(streq(actual, title) && strstr(title, display));
                assert(streq(character_display_name(id, "Custom"), "Custom"));
                cptr at = strstr(title, display);
                char renamed[160];
                SDL_snprintf(renamed, sizeof(renamed), "%.*s%s%s", (int)(at - title),
                    title, "A%ster", at + strlen(display));
                character_format_title(actual, sizeof(actual), id, "A%ster");
                assert(streq(actual, renamed));
                if (language_has_full_translation(character_language())) {
                    char stored[128], actual_owner[128];
                    strnfmt(stored, sizeof(stored), "of %s", name);
                    item_set_language(character_language());
                    character_forged_name(actual_owner, sizeof(actual_owner), stored);
                    assert(*actual_owner && !prefix(actual_owner, "of "));
                    if (streq(character_language(), "bg"))
                        assert(prefix(actual_owner, "на ") && streq(actual_owner + strlen("на "), display));
                    else if (id == 38 && (streq(character_language(), "cs")
                            || streq(character_language(), "pl")))
                        assert(streq(actual_owner, alternate ? "Kethrena" : "Amroda"));
                    else if (id == 38 && streq(character_language(), "fr"))
                        assert(streq(actual_owner, alternate ? "de Kethren" : "d’Amrod"));
                    else if (id == 38 && streq(character_language(), "it"))
                        assert(streq(actual_owner, alternate ? "di Kethren" : "di Amrod"));
                    else if (id == 38 && streq(character_language(), "nl"))
                        assert(streq(actual_owner, alternate ? "van Kethren" : "van Amrod"));
                    else if (id == 38 && streq(character_language(), "ro"))
                        assert(streq(actual_owner, alternate ? "lui Kethren" : "lui Amrod"));
                    else if (id == 38 && streq(character_language(), "fi"))
                        assert(streq(actual_owner, alternate ? "Kethrenin" : "Amrodin"));
                    else if (id == 38 && streq(character_language(), "tr"))
                        assert(streq(actual_owner, alternate ? "Kethren’in" : "Amrod’un"));
                    else if (id == 38 && (streq(character_language(), "da")
                            || streq(character_language(), "de") || streq(character_language(), "nb")
                            || streq(character_language(), "sv")))
                        assert(streq(actual_owner, alternate ? "Kethrens" : "Amrods"));
                    else if (id == 38 && language_is_cyrillic(character_language()))
                        assert(streq(actual_owner, alternate ? "Кетрена" : "Амрода"));
                    character_forged_name(actual_owner, sizeof(actual_owner), "of Dawn");
                    assert(streq(actual_owner, "of Dawn"));
                    item_set_language("en");
                    character_forged_name(actual_owner, sizeof(actual_owner), stored);
                    assert(streq(actual_owner, stored));
                    item_set_language("de");
                }
                assert(!previous || !streq(previous, display));
                previous = display;
                if (!id) continue;
                assert(*description && description != bio);
                assert(streq(character_display_history(), description));
                assert(streq(op_ptr->full_name, name));
                assert(!strncmp(p_ptr->history, bio, sizeof(p_ptr->history) - 1));
                SDL_snprintf(combined, sizeof(combined), "%s\n\n%s", welcome, description);
                sdl_character_sheet_screen_begin_select(0, "Hero");
                sdl_character_sheet_screen_add_select_row(0, display, TERM_WHITE, "");
                sdl_character_sheet_screen_set_select_title_detail(title, "", TERM_WHITE);
                sdl_character_sheet_screen_add_select_welcome(combined);
                sdl_character_sheet_screen_set_select_description(combined);
                const sdl_character_sheet_screen_state *state = &g_sdl_character_sheet_screen;
                assert(streq(state->select_rows[0].label, display));
                assert(streq(state->select_focus_title, title));
                assert(streq(state->select_welcome[0], welcome));
                if (!streq(state->select_desc_candidates[0], description)) {
                    fprintf(stderr, "%s #%d alternate=%d\nExpected %s\nGot %s\n",
                        character_language(), id, alternate, description,
                        state->select_desc_candidates[0]);
                    abort();
                }
                assert(streq(state->select_description, combined));
                sdl_character_sheet_screen_hide();
            }
        }
        SDL_strlcpy(p_ptr->history, "Custom history", sizeof(p_ptr->history));
        assert(streq(character_display_history(), "Custom history"));
        printf("%s: selection, titles, histories and story changes PASS\n", locales[i].code);
    }
    assert(lore_set_generic(false));
    character_set_language("invalid");
    assert(streq(character_language(), "en"));
    assert(streq(character_display_name(1, NULL), c_name + c_info[1].name));
    check_status_labels();
    cptr saved = ANGBAND_DIR_HELP;
    ANGBAND_DIR_HELP = SDL_getenv("CONTROL_TEST_PROFILE");
    char path[1024];
    assert(path_build(path, sizeof(path), ANGBAND_DIR_HELP, "characters.fr.json"));
    const char *fixtures[] = { NULL, "{",
        "{\"version\":1,\"language\":\"es\",\"characters\":{\"1\":{\"name\":\"wrong\"}}}",
        "{\"version\":1,\"language\":\"fr\",\"characters\":{\"1\":{\"name\":42,\"description\":\"\"}}}" };
    character_set_language("fr");
    for (size_t i = 0; i < N_ELEMENTS(fixtures); ++i) {
        ui_language_cleanup();
        if (fixtures[i]) assert(SDL_SaveFile(path, fixtures[i], strlen(fixtures[i])));
        assert(streq(character_display_name(1, NULL), c_name + c_info[1].name));
        assert(streq(character_display_welcome(1), c_name + c_info[1].start_string));
        assert(streq(character_display_description(1), c_text + c_info[1].text));
        assert(lore_set_generic(true));
        assert(streq(character_display_name(1, NULL), "Caedren"));
        assert(lore_set_generic(false));
    }
    ANGBAND_DIR_HELP = saved;
    ui_language_cleanup();
    puts("Missing, malformed, mislabelled and invalid catalogues PASS");
}
'''


def runtime():
    import qa9_sdl_fixture as fixture
    fixture.OUT = ROOT / "scripts/output/character-translation"
    fixture.HARNESS = fixture.HARNESS.replace(
        "static cptr make_path", RUNTIME + "\nstatic cptr make_path").replace(
        "    int last = 0;", "    check_profiles();\n    int last = 0;")
    exe, env = fixture.build_harness()
    with tempfile.TemporaryDirectory(dir=fixture.OUT) as profile:
        env["CONTROL_TEST_PROFILE"] = profile
        subprocess.run([str(exe), "--windowed"], cwd=ROOT, env=env, check=True, timeout=120)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", action="store_true")
    args = parser.parse_args()
    check_catalogues()
    if args.runtime:
        runtime()
