#!/usr/bin/env python3
"""Exercise the Run History terminal tables with all live translations."""
import os
from pathlib import Path
import shlex
import subprocess
from check_phone_run_history import HARNESS as PHONE

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/run-history-localization"
WRITE_DB = PHONE[PHONE.index("static void write_db(void)"):PHONE.index("int main(int argc,char **argv)")]

HARNESS = r'''
#include "score/score_ui.c"
#include "tutorial/tutorial.h"
#include <assert.h>

#define fixture_assert assert
''' + WRITE_DB + r'''
static int visits;
static char *line(int y)
{
    static char buf[256];
    memcpy(buf, Term->scr->c[y], Term->wid);
    buf[Term->wid] = 0;
    for (int i = 0; i < Term->wid; ) {
        int n = utf8_sequence_len_n(buf + i, Term->wid - i);
        if (!n || (n == 1 && (unsigned char)buf[i] >= 128)) {
            fprintf(stderr, "%s width %d row %d byte %d: %s\n", ui_language(), Term->wid, y, i, buf);
            assert(false);
        }
        i += n;
    }
    return buf;
}

char __wrap_inkey(void)
{
    ++visits;
    char title[256];
    strnfmt(title, sizeof(title), ui_text("=== Run History (%d entries) === Page %d of %d ==="), 2, 1, 1);
    if (Term->wid < 70 || (int)strlen(title) > Term->wid)
        assert(strstr(line(0), "1/1"));
    char *header = line(3);
    if (Term->wid >= 120) {
        const char *labels[] = {"Date", "Status", "Depth", "Score", "Sils", "Player", "Fate"};
        for (size_t i = 0; i < N_ELEMENTS(labels); ++i)
            assert(strstr(header, ui_text(labels[i])));
    }
    assert(strstr(line(4), "950'"));
    assert(strstr(line(4), "Fi"));
    return ESCAPE;
}

int main(int argc, char **argv)
{
    static term t;
    static player_type player;
    static maxima limits;
    static monster_race races[2];
    static char names[]="\0Azog the Orc Captain\0";
    log_set_quiet(true);
    assert(argc == 2);
    assert(!term_init(&t, 80, 24, 256));
    Term_activate(&t);
    term_screen = &t;
    p_ptr = &player;
    z_info = &limits;
    r_info = races;
    r_name = names;
    races[1].name = 1;
    limits.r_max = 2;
    ANGBAND_DIR_HELP = argv[1];
    ANGBAND_DIR_APEX = ".";
    ANGBAND_DIR_METARUN = "." PATH_SEP "metaruns";
    player.is_dead = true;
    score_record_v1 live = {.status=SCORE_RECORD_ALIVE};
    SDL_strlcpy(live.cause_of_death, "(alive and well)", sizeof(live.cause_of_death));
    write_db();
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    int widths[] = {30, 40, 48, 68, 70, 80, 120};
    for (size_t i = 0; i < count; ++i) {
        ui_set_language(locales[i].code);
        assert(streq(run_history_fate(&live), ui_text("Living")));
        for (size_t w = 0; w < N_ELEMENTS(widths); ++w) {
            Term_resize(widths[w], 24);
            do_cmd_run_history();
            bool available[RUN_PANEL_COUNT] = {true};
            for (int panel = 0; panel < RUN_PANEL_COUNT; panel++) {
                Term_clear();
                ui_menu_click_begin();
                run_history_draw_panel_tabs(panel, available);
                assert(strchr(line(0), '[') && strchr(line(0), ']'));
            }
            score_run_monster_v1 monster = {.r_idx=1, .seen=17, .killed=2};
            score_run_detail_block details = {.monsters=&monster};
            details.header.monster_count = details.header.monster_capacity = 1;
            run_detail_list_state state = {0};
            run_history_draw_monster_panel(&details, &state, RUN_MON_GROUP_ENCOUNTERS,
                RUN_MON_SORT_APPEARANCE, 24);
            char *header = line(4);
            if (Term->wid >= 68)
                assert(strstr(header, ui_text("Monster")) && strstr(header, ui_text("Seen"))
                    && strstr(header, ui_text("Slain")));
            assert(strstr(line(5), "17") && strchr(line(5), '2'));
        }
    }
    assert(visits == count * N_ELEMENTS(widths));
    printf("Run History and Monster Encounters: %d layouts passed\n", visits);
    return 0;
}
'''

def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    source.write_text(HARNESS, encoding="utf-8")
    objects = shlex.split((BUILD / "CMakeFiles/sil-more.dir/objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    response.write_text("\n".join(f'"{obj}"' for obj in objects
                                  if not obj.endswith(("/src/main.c.obj", "/src/score/score_ui.c.obj",
                                                       "/src/ui/ui-language.c.obj"))))
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0", "-g",
                    "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source),
                    str(ROOT / "src/ui/ui-language.c"), "@" + str(response),
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl,--wrap=inkey", "-o", str(exe)],
                   cwd=BUILD, env=env, check=True)
    subprocess.run([str(exe), str(ROOT / "lib/help")], cwd=OUT, env=env, check=True, timeout=60)


if __name__ == "__main__":
    main()
