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

/* The generation and score internals both import the unguarded externs.h. */
extern void level_gen_screen_format_depth_label(char* buf, size_t buflen);

#define fixture_assert assert
''' + WRITE_DB + r'''
static int visits;
static int reserved;
int __wrap_sdl_menu_font_button_available_columns(int row, int columns)
{
    return row < 2 ? columns - reserved : columns;
}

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

static void check_detail_rows(void)
{
    score_record_v1 record = {0};
    score_run_stat_v1 stat = {.stat_index=A_CON, .base=23, .drain=-2, .current=21};
    score_run_skill_v1 skill = {.skill_index=S_MEL, .base=14, .current=19,
        .stat_bonus=3, .item_bonus=2};
    score_run_milestone_v1 notes[8] = {0};
    score_run_ability_v1 ability = {.skill_index=S_MEL, .order=9,
        .player_turn=12345, .depth=4};
    score_run_detail_block details = {.stats=&stat, .stats_count=1,
        .skills=&skill, .skills_count=1, .milestones=notes,
        .milestone_count=N_ELEMENTS(notes), .abilities=&ability, .ability_count=1};
    Term_clear();
    int rows = run_history_draw_stats_panel(&details, 0, 24, Term->wid);
    for (int y = 3; y < MIN(22, 3 + rows); ++y) (void)line(y);
    if (Term->wid >= 80) {
        assert(strstr(line(5), ui_text(stat_names_full[A_CON])));
        assert(strstr(line(5), "-2") && strstr(line(5), "21"));
        assert(strstr(line(9), ui_text(skill_names_full[S_MEL])));
        assert(strstr(line(9), "14") && strstr(line(9), "19"));
    }

    run_detail_list_state state = {0};
    Term_clear();
    run_history_draw_timeline(&record, &details, RUN_PANEL_ABILITIES, &state, 24);
    bool found_turn = false;
    for (int y = 4; y < 22; ++y)
        if (strstr(line(y), "12345")) found_turn = true;
    assert(found_turn);

    SDL_strlcpy(notes[7].note,
        "Long milestone with several words and more than sixty bytes of text — конец END",
        sizeof(notes[7].note));
    state.highlight = 7;
    Term_clear();
    int shown = run_history_draw_timeline(&record, &details, RUN_PANEL_MILESTONES, &state, 24);
    assert(state.top + shown >= 8);
    bool found_tail = false;
    for (int y = 4; y < 22; ++y)
        if (strstr(line(y), "END")) found_tail = true;
    assert(found_tail);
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
    ui_set_language("ru");
    score_record_v1 fallen = {.status=SCORE_RECORD_DEAD};
    SDL_strlcpy(fallen.cause_of_death, "a fatal wound", sizeof(fallen.cause_of_death));
    assert(streq(run_history_fate(&fallen), "смертельная рана"));
    assert(streq(fallen.cause_of_death, "a fatal wound"));
    high_score sample = {0};
    SDL_strlcpy(sample.day, "@20260312", sizeof(sample.day));
    char date[64], card[512];
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "12 марта 2026"));
    ui_set_language("cs");
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "12. března 2026"));
    ui_set_language("da");
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "12. marts 2026"));
    ui_set_language("de");
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "12. März 2026"));
    ui_set_language("es");
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "12 de marzo de 2026"));
    ui_set_language("fr");
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "12 mars 2026"));
    ui_set_language("it");
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "12 marzo 2026"));
    ui_set_language("hu");
    score_ui_halls_date(&sample,date,sizeof(date));
    assert(streq(date, "2026. március 12."));
    ui_set_language("ja");
    score_ui_halls_date(&sample, date, sizeof(date));
    assert(streq(date, "2026年3月12日"));
    ui_set_language("ko");
    score_ui_halls_date(&sample, date, sizeof(date));
    assert(streq(date, "2026년 3월 12일"));
    ui_set_language("zh");
    score_ui_halls_date(&sample, date, sizeof(date));
    assert(streq(date, "2026年3月12日"));
    assert(streq(sample.day, "@20260312"));
    ui_set_language("ru");
    score_run_milestone_v1 notes[] = {
        {.depth_label="750 ft", .note="Fell into a chasm"},
        {.note="Gates   Broke your oath"}
    };
    score_run_detail_block journal = {.milestones=notes, .milestone_count=2};
    score_record_v1 record = {0};
    run_history_timeline_text(&record,&journal,RUN_PANEL_MILESTONES,0,card,sizeof(card));
    assert(strstr(card,"Падение в пропасть") && strstr(card,"750 фут."));
    run_history_timeline_text(&record,&journal,RUN_PANEL_MILESTONES,1,card,sizeof(card));
    assert(strstr(card,"Клятва нарушена") && strstr(card,"Врата"));
    assert(streq(notes[1].note,"Gates   Broke your oath"));
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    int widths[] = {30, 40, 48, 68, 70, 80, 96, 120};
    for (size_t i = 0; i < count; ++i) {
        ui_set_language(locales[i].code);
        char level[64];
        player.depth = 0;
        level_gen_screen_format_depth_label(level, sizeof(level));
        assert(streq(level, ui_text("The Gates of Angband")));
        player.depth = 15;
        level_gen_screen_format_depth_label(level, sizeof(level));
        assert(streq(level, i ? format(ui_text("%d feet"), 750) : "750 ft."));
        player.depth = 0;
        assert(streq(run_history_fate(&live), ui_text("Living")));
        for (size_t w = 0; w < N_ELEMENTS(widths); ++w) {
            Term_resize(widths[w], 24);
            do_cmd_run_history();
            /* 960px desktop captures have 80 or 96 columns, with the
             * rightmost 12 or 14 columns covered by the font controls. */
            reserved = widths[w] == 80 ? 12 : widths[w] == 96 ? 14 : 0;
            bool available[RUN_PANEL_COUNT] = {true};
            for (int panel = 0; panel < RUN_PANEL_COUNT; panel++) {
                Term_clear();
                ui_menu_click_begin();
                run_history_draw_panel_tabs(panel, available);
                assert(strchr(line(0), '[') && strchr(line(0), ']'));
                for (int row = 0; row < 2; ++row)
                    for (int x = Term->wid - reserved; x < Term->wid; ++x)
                        assert(line(row)[x] == ' ');
            }
            reserved = 0;
            check_detail_rows();
            Term_clear();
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
    /* A different live hero is open. The record carries its own owner,
     * and rejoining a hard-wrapped milestone can leave only one space. */
    static object_kind kinds[65];
    static char kind_names[] = "\0& Longsword~";
    static character_profile heroes[39];
    static char hero_names[] = "\0Amrod";
    static player_other options;
    k_info = kinds; k_name = kind_names;
    limits.k_max = N_ELEMENTS(kinds);
    kinds[64].name = 1;
    kinds[64].tval = TV_SWORD;
    c_info = heroes; c_name = hero_names;
    limits.c_max = N_ELEMENTS(heroes);
    heroes[38].name = 1;
    op_ptr = &options;
    SDL_strlcpy(options.full_name, "Another hero", sizeof(options.full_name));
    record.character_id = 38;
    SDL_strlcpy(record.player_name, "Amrod", sizeof(record.player_name));
    SDL_strlcpy(notes[0].note, "Made The Longsword of Amrod (+1,2d5) [+1] 3.0 lb",
        sizeof(notes[0].note));
    const char* codes[] = {"ja", "ko", "zh"};
    const char* swords[] = {"アムロドの長剣", "암로드의 장검", "安罗德之长剑"};
    for (size_t j = 0; j < N_ELEMENTS(codes); ++j) {
        ui_set_language(codes[j]);
        item_set_language(codes[j]);
        character_set_language(codes[j]);
        run_history_timeline_text(&record, &journal, RUN_PANEL_MILESTONES, 0, card, sizeof(card));
        assert(strstr(card, swords[j]) && strstr(card, "(+1,2d5) [+1]") && strstr(card, "3.0"));
        assert(!strstr(card, "Made ") && !strstr(card, "Another hero"));
        assert(streq(record.player_name, "Amrod") && streq(options.full_name, "Another hero"));
    }
    puts("Archived forge events: recorded owner, item language and wrapped weights PASS");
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
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl,--wrap=inkey",
                    "-Wl,--wrap=sdl_menu_font_button_available_columns", "-o", str(exe)],
                   cwd=BUILD, env=env, check=True)
    subprocess.run([str(exe), str(ROOT / "lib/help")], cwd=OUT, env=env, check=True, timeout=60)


if __name__ == "__main__":
    main()
