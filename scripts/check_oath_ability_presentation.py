#!/usr/bin/env python3
"""Check classic oath effects and living/dead ability-browser presentation.

Uses production browser code, shipped templates and isolated engine data.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

from check_monster_scent_save import ENGINE_FIXTURE, fixture_function

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/oath-ability-presentation"

CHECKS = r'''
#include "tutorial/tutorial.h"
/* birth-internal.h would bring in the fixture's unguarded externs.h twice. */
void birth_format_ability_hint(int skill, int ability, char* buf, size_t buflen);
#undef assert
#define assert(expr) do { if (!(expr)) { fprintf(stderr, "%s line %d\n", #expr, __LINE__); exit(1); } } while (0)

static bool description_has(const ability_browser_desc_line *lines, int count,
    cptr text)
{
    for (int i = 0; i < count; i++)
        if (strstr(lines[i].text, text)) return true;
    return false;
}

static ability_browser_entry special_entry(int ability)
{
    ability_browser_entry entry = {0};
    entry.abilitynum = ability;
    entry.b_ptr = &b_info[ability_index(S_SPC, ability)];
    SDL_strlcpy(entry.name, ability_display_name(entry.b_ptr), sizeof(entry.name));
    p_ptr->have_ability[S_SPC][ability] = true;
    p_ptr->innate_ability[S_SPC][ability] = true;
    return entry;
}

static void check_oaths(void)
{
    extern bool death_spectator_mode;
    const int oaths[] = {OATH_MERCY, OATH_SILENCE, OATH_IRON, OATH_VALOROUS};
    const int abilities[] = {SPC_OATH_MERCY, SPC_OATH_SILENCE,
        SPC_OATH_IRON, SPC_OATH_VALOROUS};
    const cptr effects[] = {"+1 Grace", "+1 Dexterity", "+1 Constitution", "+1 Strength"};
    char state[32];
    p_ptr->new_exp = 12345;
    turn = 123; playerturn = 12;
    ability_browser_entry gift = special_entry(SPC_NIENA_MERCY);
    p_ptr->active_ability[S_SPC][gift.abilitynum] = true;
    ability_browser_entry_state(state, sizeof(state), S_SPC, &gift);
    assert(streq(state, "grant"));
    p_ptr->active_ability[S_SPC][gift.abilitynum] = false;
    ability_browser_entry_state(state, sizeof(state), S_SPC, &gift);
    assert(streq(state, "off"));
    for (int i = 0; i < 4; i++)
    {
        ability_browser_entry entry = special_entry(abilities[i]);
        assert(entry.b_ptr->effect && strstr(b_text + entry.b_ptr->effect, effects[i]));
        p_ptr->active_ability[S_SPC][abilities[i]] = false;
        p_ptr->oath_type = oaths[i];
        p_ptr->oaths_broken = 0;
        ability_browser_entry_state(state, sizeof(state), S_SPC, &entry);
        assert(streq(state, "off"));
        p_ptr->oaths_broken = (byte)(1U << (oaths[i] - 1));
        ability_browser_entry_state(state, sizeof(state), S_SPC, &entry);
        assert(streq(state, "lost"));
        char living[32], dead[32];
        strnfmt(living, sizeof(living), "%.24s", oath_permanent_message(oaths[i]));
        strnfmt(dead, sizeof(dead), "%.24s", oath_death_message(oaths[i]));
        assert(living[0] && dead[0] && !streq(living, dead));
        for (int mode = 0; mode < 3; mode++)
        {
            p_ptr->is_dead = mode == 1;
            death_spectator_mode = mode == 2;
            ability_browser_desc_line lines[ABILITY_BROWSER_DESC_MAX_LINES];
            int count = ability_browser_build_description(S_SPC, &entry, lines, 100);
            assert(description_has(lines, count, "Broken oath"));
            assert(description_has(lines, count, mode ? dead : living));
            assert(!description_has(lines, count, mode ? living : dead));
            minimum_text_mode = true;
            count = ability_browser_build_description(S_SPC, &entry, lines, 100);
            assert(description_has(lines, count, "forever broken in this age"));
            assert(!description_has(lines, count, living));
            assert(!description_has(lines, count, dead));
            minimum_text_mode = false;
        }
    }
    const cptr rewards[] = {"", "+1 Grace", "+1 Dexterity", "+1 Constitution",
        "+5 Smithing", "+1 Strength", "+1 light radius"};
    for (int id = OATH_MERCY; id <= OATH_LIGHT; ++id)
    {
        cptr full = oath_confirmation_prompt(id);
        cptr reward = oath_reward_text(id);
        assert(streq(oath_display_reward(id, false), reward));
        minimum_text_mode = true;
        cptr prompt = oath_confirmation_prompt(id);
        assert(strstr(prompt, oath_forbidden(id)));
        assert(strstr(prompt, "Banned in this tale") && strstr(prompt, "+1 Curse"));
        assert(!streq(prompt, full) && streq(oath_display_reward(id, false), rewards[id]));
        assert(streq(oath_display_reward(id, true), rewards[id]));
        if (id == OATH_IRON) assert(strstr(prompt, "Utumno"));
        run_mode_set_current(RUN_MODE_BLITZ);
        prompt = oath_confirmation_prompt(id);
        assert(!strstr(prompt, "Banned in this tale") && strstr(prompt, "+1 Curse"));
        assert(streq(oath_compact_broken_status(), "You are an oathbreaker."));
        run_mode_set_current(RUN_MODE_STORY);
        minimum_text_mode = false;
        assert(streq(oath_confirmation_prompt(id), full));
    }
    assert(p_ptr->new_exp == 12345 && turn == 123 && playerturn == 12);
    death_spectator_mode = false; p_ptr->is_dead = false;
    puts("Classic oath browser: four correct effects, gifts grant/off, intact oath off, broken oath lost, living/dead/Final Look text and free browsing PASS.");
}

static bool controller;
bool __wrap_steamdeck_controls_active(void) { return controller; }
void __wrap_controller_prompt_label_no_sticks(int key, cptr fallback, char *out, size_t size)
{
    SDL_strlcpy(out, key == 'z' ? "RB" : key == '-' ? "LT" : key == 'X' ? "RT" : fallback, size);
}

static void check_translated_descriptions(void)
{
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    const int commands[] = {4, 21, 63};
    const cptr buttons[] = {"RB/5", "LT", "RT"};
    for (size_t i = 1; i < count; ++i) {
        ability_set_language(locales[i].code);
        assert(streq(ui_language(), "en"));
        char song[384];
        cptr freedom = ability_text("Current effect: +1 free action while singing.");
        assert(!streq(freedom, "Current effect: +1 free action while singing."));
        assert(ability_browser_song_bonus_text(&b_info[143], song, sizeof(song)));
        assert(strstr(song, freedom) && strstr(song, ability_text("1 Voice per 3 turns")));
        char bane[96];
        ability_format_bane(bane, sizeof(bane), &b_info[85], "Spider");
        assert(strstr(bane, ability_display_name(&b_info[85])));
        assert(strstr(bane, ability_text("Spider")));
        controller = true;
        for (size_t n = 0; n < N_ELEMENTS(commands); ++n) {
            char text[2048];
            cptr effect = ability_display_effect(&b_info[commands[n]]);
            cptr adapted = ability_menu_controller_text(effect, text, sizeof(text));
            assert(strstr(adapted, buttons[n]));
            assert(strlen(adapted) + 10 >= strlen(effect));
        }
        controller = false;
        char hint[2048];
        birth_format_ability_hint(S_MEL, MEL_THROWING, hint, sizeof(hint));
        assert(strstr(hint, ability_display_name(&b_info[3])));
        assert(strstr(hint, ability_display_effect(&b_info[3])));

        for (int id = 0; id < z_info->b_max; ++id) {
            const ability_type *definition = &b_info[id];
            if (!definition->name || definition->skilltype != S_SPC) continue;
            int oath = ability_browser_oath_for_special(definition->abilitynum);
            if (!oath) continue;
            ability_browser_entry entry = special_entry(definition->abilitynum);
            p_ptr->oaths_broken = (byte)(1U << (oath - 1));
            for (int variant = 0; variant < 4; ++variant) {
                bool dead = (variant & 1) != 0;
                assert(lore_set_generic(variant >= 2));
                p_ptr->is_dead = dead;
                cptr message = ability_broken_oath_text(definition, oath, dead);
                cptr source = dead ? oath_death_message(oath) : oath_permanent_message(oath);
                assert(!streq(message, lore_text(source)));
                assert(streq(message, ability_story_text(source)));
                assert(streq(ui_story_text(source), lore_text(source)));
                assert(!streq(ability_story_text(oath_reward_text(oath)),
                    lore_text(oath_reward_text(oath))));
                ability_browser_desc_line lines[ABILITY_BROWSER_DESC_MAX_LINES];
                int n = ability_browser_build_description(S_SPC, &entry, lines, 100);
                char start[32];
                int bytes = utf8_safe_prefix_len(message, MIN(22, (int)strlen(message)));
                strnfmt(start, sizeof(start), "%.*s", bytes, message);
                assert(description_has(lines, n, start));
            }
            assert(lore_set_generic(false));
        }
        p_ptr->is_dead = false;
    }
    ui_language_cleanup();
    puts("Translated ability hints, controller substitutions and six living/dead oath descriptions PASS.");
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    prefix = ENGINE_FIXTURE[:ENGINE_FIXTURE.index("static const char* guids[]")]
    prefix += fixture_function("terminal_extra") + "\n"
    browser = (ROOT / "src/cmd/ui/cmd-ui-abilities.c").read_text(encoding="utf-8")
    # ENGINE_FIXTURE already includes this unguarded declaration header.
    browser = browser.replace('#include "externs.h"\n', "", 1)
    init = ENGINE_FIXTURE[ENGINE_FIXTURE.index("int main(int argc,char** argv)"):]
    init = init[:init.index("    check_templates();")].replace(
        "assert(argc==3);", "assert(argc==5); ANGBAND_DIR_HELP=argv[3];")
    source = OUT / "check.c"
    source.write_text(prefix + browser + "\n" + CHECKS + init +
                      "    ANGBAND_DIR_PREF=argv[4]; check_oaths(); check_translated_descriptions(); lore_cleanup(); SDL_Quit(); return 0;\n}\n", encoding="utf-8")
    objects = shlex.split((BUILD / "CMakeFiles/sil-more.dir/objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    response.write_text("\n".join('"' + obj + '"' for obj in objects
                                  if not obj.endswith(("/src/main.c.obj",
                                      "/src/cmd/ui/cmd-ui-abilities.c.obj"))), encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0",
                    "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source), "@" + str(response),
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl,--wrap=steamdeck_controls_active",
                    "-Wl,--wrap=controller_prompt_label_no_sticks", "-o", str(exe)],
                   cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="fixture-", dir=OUT) as state:
        subprocess.run([str(exe), str(ROOT / "lib/edit"), state, str(ROOT / "lib/help"), str(ROOT / "lib/pref")], cwd=state,
                       env=env, check=True, timeout=15)


if __name__ == "__main__":
    main()
