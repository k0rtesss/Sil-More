#!/usr/bin/env python3
"""Check translated races against the templates and, optionally, the real SDL engine."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
import unicodedata

from check_ui_translation import available_languages, load

ROOT = Path(__file__).resolve().parents[1]
NAME_FORMS = {"definite", "indefinite"}
LOG_NAME_LANGUAGES = {"bg", "da", "nb", "nl", "ro", "sv"}


def common_monsters():
    """Only non-unique races take an article in monster_desc()."""
    common = set()
    for line in (ROOT / "lib/edit/monster.txt").read_text(encoding="utf-8-sig").splitlines():
        if line.startswith("N:"):
            _, idx, name = line.split(":", 2)
            if name != "<player>":
                common.add(idx)
        elif line.startswith("F:") and re.search(r"\bUNIQUE\b", line):
            common.discard(idx)
    return common


def english_monsters():
    races = {}
    edit = ROOT / "lib/edit"
    for line in (edit / "monster.txt").read_text(encoding="utf-8-sig").splitlines():
        if line.startswith("N:"):
            _, idx, name = line.split(":", 2)
            race = {"name": name}
            if name != "<player>":
                races[idx] = race
        elif line.startswith("D:"):
            race["description"] = race.get("description", "") + line[2:]
    for line in (edit / "monster-minimum.txt").read_text(encoding="utf-8-sig").splitlines():
        if line.startswith("R:"):
            _, idx, short = line.split(":", 2)
            races[idx]["minimum"] = short
    return races


def recall_labels():
    # Full and compact recall choose many translations dynamically, including
    # labels in flag tables and the descriptions of learned player behaviour.
    directory = ROOT / "src/monster"
    combat = (directory / "monster-lore-combat.c").read_text(encoding="utf-8")
    lore = (directory / "monster-lore.c").read_text(encoding="utf-8")
    labels = set(re.findall(
        r'(?:vp\[vn\+\+\] = |\b[pq] = |\breturn |\{RF\w+, |compact_monster_flags\()"([^"]+)"',
        combat))
    for line in lore.splitlines():
        if line.strip().startswith("[MON_AI_"):
            labels.update(re.findall(r'"([^"]+)"', line))
    labels.update(("Monster language", "Choose the language for monster names and descriptions.",
                   " to %s", "her (possessive)", "%^s may attempt to ",
                   " (one or two)", " (up to %d)",
                   "It defends its lair but will not pursue you beyond it.  ",
                   "It can follow your scent within its lair.  ",
                   "Full details", "Compact", " (offscreen)", "weak", "moderate", "strong"))
    return labels


def check(code, source, variants, labels):
    root = ROOT / "lib/help"
    doc = load(root / f"monsters.{code}.json")
    assert doc["language"] == code and doc["version"] == 1, code
    rows = doc["monsters"]
    common = common_monsters()
    assert rows.keys() == source.keys(), (code, rows.keys() ^ source.keys())
    for idx, original in source.items():
        entry = rows[idx]
        alternate = entry["emberfall"]
        forms = NAME_FORMS if code in LOG_NAME_LANGUAGES and idx in common else set()
        if code in ("bg", "ru", "uk"):
            forms = forms | {"accusative"}
        assert entry.keys() - {"emberfall"} == original.keys() | forms, (code, idx, entry.keys())
        assert isinstance(alternate, dict) and alternate, (code, idx)
        assert alternate.keys() <= original.keys() | forms, (code, idx, alternate.keys())
        if "description" in original:
            assert "description" in alternate, (code, idx, "missing Emberfall lore")
        alternate_forms = forms if "name" in alternate else set()
        assert alternate.keys() == variants[idx]["emberfall"].keys() | alternate_forms, (code, idx)
        for layer in (entry, alternate):
            for field in layer.keys() - {"emberfall"}:
                text = layer[field]
                where = code, idx, field
                assert isinstance(text, str) and text and text == text.strip(), where
                assert not any(unicodedata.category(c).startswith("C") or c in "\ufffd|%"
                               for c in text), where
                if field in ("name", "accusative") or field in NAME_FORMS:
                    assert len(text.encode("utf-8")) < 80, (where, text)
                else:
                    assert text != original[field].strip(), (where, "untranslated")
                if layer is alternate and field == "description":
                    assert text != entry[field], (where, "repeated original lore")
    ui = load(root / f"ui.{code}.json")
    missing = labels - ui["strings"].keys() - ui["messages"].keys()
    assert not missing, (code, "missing recall labels", missing)
    assert "You attack your foe as it slips past." in ui["messages"], code
    if code == "bg":
        for key in ("open, unlock and bash down doors", "open and unlock doors",
                    "open and bash down doors", "unlock and bash down doors"):
            assert ui["strings"][key].count("врати") == 1, (code, key)
    assert rows["51"]["name"] != source["51"]["name"], code
    assert rows["6"]["name"] == rows["260"]["name"], code
    assert rows["6"]["emberfall"]["name"] == rows["260"]["emberfall"]["name"], code
    print(f"{code}: {len(rows)} names, "
          f"{sum('description' in row for row in rows.values())} full, "
          f"{sum('minimum' in row for row in rows.values())} compact")


RUNTIME = r'''
#include "ui/ui-language.h"
#include "ui/character-dump.h"
#include "ui/story_font.h"
#include "tutorial/tutorial.h"

static char recall[32768];
static void capture(byte color, cptr s)
{
    (void)color;
    assert(SDL_strlcat(recall, s, sizeof(recall)) < sizeof(recall));
}

/* The SDL fixture already includes externs.h, which lacks an include guard. */
void describe_monster_attack(int, const monster_lore *, const monster_type *);
void describe_monster_spells(int, const monster_lore *);
void describe_monster_drop(int, const monster_lore *);

static void check_attack_phrases(void)
{
    monster_race saved = r_info[51];
    monster_lore known = {0};
    memset(r_info[51].blow, 0, sizeof(r_info[51].blow));
    r_info[51].blow[0].method = RBM_BITE;
    known.blows[0] = 1;
    ui_set_language("ro");
    recall[0] = 0;
    r_info[51].blow[0].effect = RBE_POISON;
    describe_monster_attack(51, &known, NULL);
    assert(strstr(recall, "mușca pentru a te otrăvi"));
    assert(streq(ui_text(" to "), " la ") && streq(ui_text("poison"), "otravă"));
    ui_set_language("fr");
    recall[0] = 0;
    r_info[51].blow[0].effect = RBE_HURT;
    describe_monster_attack(51, &known, NULL);
    assert(strstr(recall, "mordre pour infliger des dégâts"));
    ui_set_language("en");
    recall[0] = 0;
    describe_monster_attack(51, &known, NULL);
    assert(strstr(recall, "bite to deal damage"));

    ui_set_language("tr");
    recall[0] = 0;
    r_info[51].level = 4;
    r_info[51].speed = 3;
    r_info[51].flags1 &= ~(RF1_FORCE_DEPTH | RF1_RAND_25 | RF1_RAND_50);
    describe_monster(51, true, NULL);
    assert(strstr(recall, "genellikle 200 fit derinlikte görülür ve hızlı hareket eder"));
    r_info[51] = saved;

    ui_set_language("de");
    recall[0] = 0;
    known.flags4 = RF4_EARTHQUAKE | RF4_SHRIEK;
    describe_monster_spells(51, &known);
    assert(strstr(recall, "kann Folgendes versuchen: Erdbeben auslösen oder um Hilfe rufen"));
    ui_set_language("cs");
    known.flags1 = RF1_DROP_CHEST;
    known.drop_item = 2;
    recall[0] = 0;
    describe_monster_drop(51, &known);
    assert(strstr(recall, "truhly (1–2)"));
    known.drop_item = 5;
    recall[0] = 0;
    describe_monster_drop(51, &known);
    assert(strstr(recall, "truhly (až 5)"));
    ui_set_language("en");
    r_info[51].flags1 |= RF1_FEMALE;
    r_info[51].flags2 |= RF2_TERRITORIAL;
    r_info[51].flags3 |= RF3_DRAGON;
    recall[0] = 0;
    describe_monster(51, true, NULL);
    assert(strstr(recall, "She defends her lair"));
    ui_set_language("da");
    recall[0] = 0;
    describe_monster(51, true, NULL);
    assert(strstr(recall, "Den forsvarer sin hule"));
    assert(strstr(recall, "følge dit duftspor"));
    monster_type sample = {0};
    sample.r_idx = 51;
    sample.ml = true;
    char word[80];
    log_set_language("sv");
    monster_desc(word, sizeof(word), &sample, 0x21);
    assert(streq(word, "henne"));
    monster_desc(word, sizeof(word), &sample, 0x22);
    assert(streq(word, "hennes"));
    assert(streq(ui_message_text("You attack your foe as it slips past."),
        "Du anfaller fienden när den slinker förbi."));
    log_set_language("ui");
    ui_set_language("en");
    r_info[51] = saved;
}

static void check_glyphs(TTF_Font *font, cptr s, int id)
{
    size_t left = strlen(s);
    while (left) {
        Uint32 cp = SDL_StepUTF8(&s, &left);
        if (cp == 0xfffd || !TTF_FontHasGlyph(font, cp)) {
            fprintf(stderr, "%s #%d: missing U+%04X\n", monster_language(), id, (unsigned)cp);
            abort();
        }
    }
}

static void check_pane(int id)
{
    term *saved = Term;
    term pane = {0};
    assert(!term_init(&pane, 53, 80, 16));
    Term_activate(&pane);
    op_ptr->opt[OPT_minimum_text_mode] = false;
    display_roff(id, NULL);
    cptr name = monster_display_name(id);
    assert(strlen(name) < (size_t)pane.wid);
    assert(!memcmp(pane.scr->c[0], name, strlen(name)));
    char body[53 * 80 + 1], expected[4096];
    int used = 0;
    for (int y = 1; y < pane.hgt; ++y) {
        cptr p = pane.scr->c[y];
        size_t remaining = pane.wid;
        while (remaining)
            assert(SDL_StepUTF8(&p, &remaining) != 0xfffd);
        for (int x = 0; x < pane.wid; ++x)
            if (pane.scr->c[y][x] != ' ') body[used++] = pane.scr->c[y][x];
    }
    body[used] = 0;
    used = 0;
    cptr description = monster_translated_description(id, false);
    assert(description && strlen(description) < sizeof(expected));
    for (cptr p = description; *p; ++p)
        if (*p != ' ') expected[used++] = *p;
    expected[used] = 0;
    assert(strstr(body, expected));
    Term_activate(saved);
    term_nuke(&pane);
}

static void check_monsters(bool alternate)
{
    const char *selected = SDL_getenv("CHECK_MONSTER_LANGUAGE");
    const char *canonical = r_name + r_info[51].name;
    monster_type sample = {0};
    sample.r_idx = 51;
    sample.image_r_idx = 11;
    sample.ml = true;
    char name[80], killer[80], english_killer[80];
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    void (*old_hook)(byte, cptr) = text_out_hook;
    text_out_hook = capture;
    assert(streq(canonical, "Orc archer"));
    ui_set_language("en");
    check_attack_phrases();
    tutorial_set_language("fr");
    monster_set_language("en");
    assert(lore_set_generic(alternate));
    monster_killer_desc(english_killer, sizeof(english_killer), &sample);
    for (size_t i = 1; i < count; ++i) {
        cptr code = locales[i].code;
        if (selected && !streq(selected, code)) continue;
        monster_set_language(code);
        assert(streq(monster_language(), code));
        assert(streq(ui_language(), "en") && streq(tutorial_language(), "fr"));
        TTF_Font *face = sdl_story_font_for_height_slot(18, STORY_FONT_SLOT_SECONDARY);
        assert(face);
        for (int id = 1; id < z_info->r_max; ++id) {
            if (!r_info[id].name || streq(r_name + r_info[id].name, "<player>")) continue;
            cptr translated = monster_display_name(id);
            assert(translated != r_name + r_info[id].name);
            assert(streq(lore_text(translated), translated));
            monster_desc_race(name, sizeof(name), id);
            assert(streq(translated, name));
            check_glyphs(face, name, id);
            if (r_info[id].flags1 & RF1_UNIQUE) {
                char stored[256], shown[512];
                static cptr const events[] = { "Encountered %s", "Slew %s", "Destroyed %s" };
                for (size_t j = 0; j < N_ELEMENTS(events); ++j) {
                    strnfmt(stored, sizeof(stored), events[j], r_name + r_info[id].name);
                    character_note_format(shown, sizeof(shown), stored);
                    assert(streq(shown, format(events[j], translated)));
                }
            }
            if (!r_info[id].text) continue;
            for (int compact = 0; compact < 2; ++compact) {
                cptr desc = monster_translated_description(id, compact);
                assert(desc && *desc);
                check_glyphs(face, desc, id);
                recall[0] = 0;
                op_ptr->opt[OPT_minimum_text_mode] = compact;
                describe_monster(id, false, NULL);
                assert(strstr(recall, desc));
            }
        }
        assert(streq(canonical, "Orc archer") && !streq(monster_display_name(51), canonical));
        monster_desc(name, sizeof(name), &sample, 0);
        assert(strstr(name, monster_display_name(51)) == name);
        monster_killer_desc(killer, sizeof(killer), &sample);
        assert(streq(killer, english_killer));
        if (streq(code, "bg")) {
            sample.r_idx = 11;
            /* A list uses the bare name, including in an English log. */
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, "Вълк"));
            log_set_language(code);
            assert(streq(monster_log_name(11, false, false), "вълкът"));
            assert(streq(monster_log_name(11, false, true), "вълка"));
            assert(streq(monster_log_name(11, true, true), "вълк"));
            monster_desc(name, sizeof(name), &sample, MDESC_IND2 | MDESC_OBJE);
            assert(prefix(name, "вълк"));
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, "вълка"));
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE | MDESC_HIDE);
            assert(streq(name, "него"));
            monster_desc(name, sizeof(name), &sample, 0);
            assert(prefix(format("%^s", name), "Вълкът"));
            monster_ui_desc(name, sizeof(name), &sample, 0);
            assert(prefix(name, "Вълк"));
            ui_set_language("bg");
            monster_lore wolf = l_list[11];
            op_ptr->opt[OPT_minimum_text_mode] = false;
            l_list[11].tkills = 1;
            l_list[11].ranged = MAX_UCHAR;
            l_list[11].flags2 = RF2_OPEN_DOOR | RF2_BASH_DOOR;
            recall[0] = 0;
            describe_monster(11, false, NULL);
            assert(strstr(recall, "Вид: вълк."));
            assert(strstr(recall, "Здраве: ") && strstr(recall, ", защита: ["));
            assert(strstr(recall, format("Воля: %d", r_info[11].wil)));
            assert(strstr(recall, "да отваря и разбива врати"));
            assert(!strstr(recall, "отключва"));
            l_list[11].flags2 |= RF2_UNLOCK_DOOR;
            recall[0] = 0;
            describe_monster(11, false, NULL);
            assert(strstr(recall, "да отваря, отключва и разбива врати"));
            l_list[11] = wolf;
            monster_lore dragon = l_list[402];
            l_list[402].flags1 |= RF1_UNIQUE;
            l_list[402].deaths = 1;
            l_list[402].psights = 1;
            l_list[402].tsights = 1;
            recall[0] = 0;
            describe_monster(402, false, NULL);
            assert(strstr(recall, "Това създание погуби 1 от предшествениците ти"));
            assert(strstr(recall, "Когато срещна Зеления голям дракон, получи"));
            assert(!strstr(recall, "с Зеления") && !strstr(recall, " ft."));
            l_list[402] = dragon;
            char stored[256], shown[512];
            strnfmt(stored, sizeof(stored), "Slew %s", r_name + r_info[126].name);
            character_note_format(shown, sizeof(shown), stored);
            assert(streq(shown, format(ui_text("Slew %s"), monster_ui_object_name(126))));
            if (!alternate) assert(strstr(shown, "най-малкия от балрозите"));
            ui_set_language("en");
            log_set_language("ui");
            sample.r_idx = 51;
        }
        if (language_is_east_slavic(code)) {
            bool uk = streq(code, "uk");
            /* The name setting and the log setting are independent. */
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, "Орк-лучник"));
            log_set_language(code);
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, "орка-лучника"));
            monster_desc(name, sizeof(name), &sample, 0);
            assert(prefix(name, "Орк-лучник"));
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE | MDESC_HIDE);
            assert(streq(name, uk ? "його" : "его"));
            p_ptr->image = 1;
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, uk ? "вовка" : "волка"));
            p_ptr->image = 0;
            sample.r_idx = 101;
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, uk ? "тінь-шептунку" : "шепчущую тень"));
            sample.r_idx = 251;
            monster_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, alternate ? "Варкеша," : (uk ? "Морґота," : "Моргота,")));
            monster_ui_desc(name, sizeof(name), &sample, MDESC_OBJE);
            assert(prefix(name, monster_display_name(251)));
            if (uk) {
                monster_lore saved = l_list[251];
                assert(streq(monster_ui_object_name(251), monster_display_name(251)));
                log_set_language("en");
                ui_set_language("uk");
                monster_lore wolf = l_list[11];
                op_ptr->opt[OPT_minimum_text_mode] = false;
                l_list[11].tkills = 1;
                l_list[11].ranged = MAX_UCHAR;
                l_list[11].flags1 |= RF1_RAND_25;
                recall[0] = 0;
                describe_monster(11, false, NULL);
                assert(strstr(recall, "Здоров’я: ") && strstr(recall, ", захист: ["));
                assert(strstr(recall, format("Воля: %d", r_info[11].wil)));
                assert(strstr(recall, format(", сприйняття: %d", r_info[11].per)));
                assert(strstr(recall, ". Рухається ") && !strstr(recall, "хаотично, а також"));
                l_list[11] = wolf;
                l_list[251].tsights = 1;
                l_list[251].flags1 |= RF1_UNIQUE;
                for (int known = 0; known < 2; ++known) {
                    l_list[251].psights = l_list[251].pkills = known;
                    recall[0] = 0;
                    describe_monster(251, false, NULL);
                    assert(strstr(recall, alternate ? "Зустрівши Варкеша," : "Зустрівши Морґота,"));
                    assert(strstr(recall, alternate ? "Убивши Варкеша," : "Убивши Морґота,"));
                    assert(strstr(recall, known ? "ви здобули" : "ви здобудете"));
                }
                ui_set_language("en");
                l_list[251] = saved;
            }
            sample.r_idx = 51;
            monster_killer_desc(killer, sizeof(killer), &sample);
            assert(streq(killer, english_killer));
            log_set_language("ui");
        }
        static const struct {
            cptr code, definite, indefinite, marsh, alternate_marsh;
        } phrases[] = {
            { "da", "orkbueskytten", "en orkbueskytte", "mewlippen", "slamlureren" },
            { "nl", "de orkse boogschutter", "een orkse boogschutter", "de mewlip", "de slibloerder" },
            { "nb", "orkebueskytteren", "en orkebueskytter", "mewlipen", "slamlureren" },
            { "ro", "orcul arcaș", "un orc arcaș", "mewlipul", "pândarul mâlului" },
            { "sv", "orchbågskytten", "en orchbågskytt", "mewlipen", "slamluraren" },
        };
        for (size_t j = 0; j < N_ELEMENTS(phrases); ++j) {
            if (!streq(code, phrases[j].code)) continue;
            log_set_language(code);
            monster_desc(name, sizeof(name), &sample, 0);
            assert(prefix(name, phrases[j].definite));
            monster_desc(name, sizeof(name), &sample, 0x88);
            assert(prefix(name, phrases[j].indefinite));
            monster_ui_desc(name, sizeof(name), &sample, 0);
            assert(prefix(name, monster_display_name(51)));
            sample.r_idx = 23;
            monster_desc(name, sizeof(name), &sample, 0);
            assert(prefix(name, alternate ? phrases[j].alternate_marsh : phrases[j].marsh));
            sample.r_idx = 51;
            monster_killer_desc(killer, sizeof(killer), &sample);
            assert(streq(killer, english_killer));
            log_set_language("ui");
        }
        monster_desc(name, sizeof(name), &sample, 0x40);
        assert(streq(name, "it"));
        p_ptr->image = 1;
        monster_desc(name, sizeof(name), &sample, 0);
        assert(strstr(name, monster_display_name(11)) == name);
        p_ptr->image = 0;
        check_pane(51);
        cptr before = monster_display_name(6);
        assert(lore_set_generic(!alternate));
        assert(!streq(before, monster_display_name(6)));
        assert(lore_set_generic(alternate));
        printf("%s %s: names, descriptions, visibility, killer and glyphs PASS\n",
            code, alternate ? "Emberfall" : "original");
    }
    monster_set_language("unsupported");
    assert(streq(monster_language(), "en") && monster_display_name(51) == canonical);
    assert(!monster_translated_description(51, false));
    text_out_hook = old_hook;
}

static void check_fallback(void)
{
    cptr help = ANGBAND_DIR_HELP;
    cptr original = r_name + r_info[51].name;
    char path[1024];
    static const char *fixtures[] = {
        NULL, "{",
        "{\"version\":1,\"language\":\"es\",\"monsters\":{\"51\":{\"name\":\"wrong\"}}}",
        "{\"version\":1,\"language\":\"fr\",\"monsters\":{\"51\":{\"name\":\"\",\"description\":42}}}"
    };
    assert(lore_set_generic(false));
    ANGBAND_DIR_HELP = SDL_getenv("CONTROL_TEST_PROFILE");
    assert(path_build(path, sizeof(path), ANGBAND_DIR_HELP, "monsters.fr.json"));
    for (size_t i = 0; i < N_ELEMENTS(fixtures); ++i) {
        ui_language_cleanup();
        if (fixtures[i]) assert(SDL_SaveFile(path, fixtures[i], strlen(fixtures[i])));
        monster_set_language("fr");
        assert(monster_display_name(51) == original);
        assert(!monster_translated_description(51, false));
        assert(!monster_translated_description(51, true));
    }
    monster_set_language("en");
    ui_language_cleanup();
    ANGBAND_DIR_HELP = help;
    puts("Missing, malformed, mislabelled and invalid monster translations fall back to English");
}
'''


def runtime(language):
    import qa9_sdl_fixture as fixture
    fixture.OUT = ROOT / "scripts/output/monster-translation"
    fixture.HARNESS = fixture.HARNESS.replace("static cptr make_path", RUNTIME + "\nstatic cptr make_path")
    fixture.HARNESS = fixture.HARNESS.replace("    int last = 0;",
        "    check_monsters(false);\n    check_monsters(true);\n    check_fallback();\n    int last = 0;")
    exe, env = fixture.build_harness()
    if language:
        env["CHECK_MONSTER_LANGUAGE"] = language
    with tempfile.TemporaryDirectory(dir=fixture.OUT) as profile:
        env["CONTROL_TEST_PROFILE"] = profile
        subprocess.run([str(exe), "--windowed", "--tiles"], env=env, cwd=ROOT, timeout=120, check=True)


def main():
    codes = available_languages()[1:]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--language", choices=codes)
    parser.add_argument("--runtime", action="store_true")
    args = parser.parse_args()
    source = english_monsters()
    variants = load(ROOT / "lib/help/monsters.de.json")["monsters"]
    labels = recall_labels()
    for code in [args.language] if args.language else codes:
        check(code, source, variants, labels)
    if args.runtime:
        runtime(args.language)


if __name__ == "__main__":
    main()
