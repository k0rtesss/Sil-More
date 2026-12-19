#!/usr/bin/env python3
"""Exercise discovery and description banners with an injected SDL clock."""

import os
import shlex
import subprocess
import tempfile

from qa9_sdl_fixture import BUILD, HARNESS, ROOT


OUT = ROOT / "scripts/output/narrative-banner-sequence"
CHECKS = r'''
#include "ui/ui-language.h"
#include "support/utf8.h"
extern char g_active_partition_banner_text[1024];
void reset_level_entry_tracking(void);
void advance_narrative_banner_turn(void);
void handle_partition_entry(bool force_message, int narrative_mode);
void display_partition_narrative_banner(int old_style, int new_style,
    level_partition_kind kind, bool line_delay);

enum { SAVED_PARTITION_MODE_CHASM = 4, SAVED_PARTITION_MODE_BIG_CAVE = 5 };
void gain_discovery_exp(int amount);
void describe_greater_vault_entry(cptr name);
static Uint64 clock_ns;
static unsigned touch_cancels;
static bool trace_text;
static char rendered_text[1024];
static int texture_width, texture_height;

Uint64 __real_SDL_GetTicksNS(void);
Uint64 __wrap_SDL_GetTicksNS(void)
{
    return clock_ns ? clock_ns : __real_SDL_GetTicksNS();
}

void __real_SDL_Delay(Uint32 ms);
void __wrap_SDL_Delay(Uint32 ms)
{
    assert(!clock_ns || !ms);
    __real_SDL_Delay(ms);
}

void __real_sdl_touch_cancel_all_inputs(void);
void __wrap_sdl_touch_cancel_all_inputs(void)
{
    touch_cancels++;
    __real_sdl_touch_cancel_all_inputs();
}

SDL_Texture* __real_sdl_ui_text_texture(TTF_Font* font, cptr text,
    SDL_Color color, int* width, int* height);
SDL_Texture* __wrap_sdl_ui_text_texture(TTF_Font* font, cptr text,
    SDL_Color color, int* width, int* height)
{
    SDL_Texture* texture = __real_sdl_ui_text_texture(font, text, color, width, height);
    if (trace_text && texture) {
        texture_width = *width;
        texture_height = *height;
        if (rendered_text[0]) SDL_strlcat(rendered_text, " ", sizeof(rendered_text));
        SDL_strlcat(rendered_text, text, sizeof(rendered_text));
    }
    return texture;
}

void __real_sdl_ui_render_text_texture(SDL_Texture*, const SDL_FRect*, const SDL_FRect*);
void __wrap_sdl_ui_render_text_texture(SDL_Texture* texture, const SDL_FRect* src,
    const SDL_FRect* dst)
{
    if (trace_text && src) {
        assert(src->w + 0.01f >= texture_width && src->h + 0.01f >= texture_height);
        assert(dst && dst->x >= 0 && dst->y >= 0);
    }
    __real_sdl_ui_render_text_texture(texture, src, dst);
}

static void tick(unsigned ms)
{
    clock_ns += SDL_MS_TO_NS(ms);
    sdl_narrative_banner_update(clock_ns);
}

static Uint64 banner_pixels(void)
{
    SDL_Renderer* renderer = g_state.renderer;
    SDL_Texture* target = SDL_GetRenderTarget(renderer);
    assert(SDL_SetRenderTarget(renderer, NULL));
    assert(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255));
    assert(SDL_RenderClear(renderer));
    rendered_text[0] = '\0';
    trace_text = true;
    sdl_narrative_banner_render();
    trace_text = false;
    SDL_Surface* frame = SDL_RenderReadPixels(renderer, NULL);
    assert(frame);
    Uint64 brightness = 0;
    for (int y = 0; y < frame->h; ++y) {
        for (int x = 0; x < frame->w; ++x) {
            Uint8 r, g, b, a;
            assert(SDL_ReadSurfacePixel(frame, x, y, &r, &g, &b, &a));
            brightness += r + g + b;
        }
    }
    SDL_DestroySurface(frame);
    assert(SDL_SetRenderTarget(renderer, target));
    return brightness;
}

static void arm_discovery(byte turns, bool fade, bool initial_entry)
{
    reset_level_entry_tracking();
    p_ptr->discovery_lore_flags &= ~DISC_LORE_CHASM;
    op_ptr->narrative_banner_turns = turns;
    op_ptr->level_entry_narrative_mode = fade ? LEVEL_ENTRY_NARRATIVE_BANNER_DELAY
                                            : LEVEL_ENTRY_NARRATIVE_BANNER;
    p_ptr->command_cmd = initial_entry ? 0 : '6';
    s32b before = p_ptr->exp;
    if (initial_entry) {
        /* The level setup and initial prose are separate engine callbacks. */
        handle_partition_entry(true, PARTITION_NARRATIVE_OFF);
        display_partition_narrative_banner(-1, 0, LEVEL_PART_CHASM, fade);
    } else {
        handle_partition_entry(false, fade ? PARTITION_NARRATIVE_BANNER_DELAY
                                           : PARTITION_NARRATIVE_BANNER);
    }
    assert(p_ptr->exp == before + 300 && (p_ptr->discovery_lore_flags & DISC_LORE_CHASM));
    assert(strstr(active_narrative_banner_text(), "You gain 300 experience."));
    assert(active_narrative_banner_has_followup());
    assert(active_narrative_banner_consumes_input() == (turns == 0));
}

/* This is a real three-part small cave entry. On a portrait phone the
 * second and third Chinese fragments used to disappear under the X. */
static void check_localized_banners(void)
{
    static cptr const locales[] = { "en", "ja", "ko", "zh" };
    static cptr const fragments[] = {
        "The air grows close and frowsty in a cramped cave.",
        "Jagged grey stone arches overhead, a cavern untouched by chisel or craft.",
        "The mountain itself has shaped this hollow, indifferent to the evil that now shelters within."
    };
    for (size_t language = 0; language < N_ELEMENTS(locales); ++language) {
        ui_set_language(locales[language]);
        char text[1024] = "";
        for (size_t f = 0; f < N_ELEMENTS(fragments); ++f) {
            cptr part = ui_text(fragments[f]);
            if (language) assert(!streq(part, fragments[f]));
            if (f) SDL_strlcat(text, " ", sizeof(text));
            SDL_strlcat(text, part, sizeof(text));
        }
        for (int px = 18; px <= 42; px += 12) {
            TTF_Font* font = sdl_story_font_for_height_slot(px, SDL_STORY_FONT_SLOT_MENU);
            assert(font);
            int width = 13 * px;
            char rows[SDL_NARRATIVE_BANNER_MAX_LINES][SDL_NARRATIVE_BANNER_LINE_LEN];
            char prompt[SDL_TOUCH_YES_NO_MAX_LINES][SDL_TOUCH_YES_NO_LINE_LEN];
            int n = sdl_narrative_banner_wrap_lines(text, font, width, rows, N_ELEMENTS(rows));
            assert(n > 1 && n == sdl_touch_pane_wrap_prompt_lines(text, font,
                width, prompt, N_ELEMENTS(prompt)));
            cptr cursor = text;
            for (int j = 0; j < n; ++j) {
                int bytes = (int)strlen(rows[j]), actual;
                assert(bytes > 0 && utf8_safe_prefix_len(rows[j], bytes) == bytes);
                assert(streq(rows[j], prompt[j]));
                assert(TTF_GetStringSize(font, rows[j], 0, &actual, NULL) && actual <= width);
                cursor += strspn(cursor, " ");
                assert(prefix(cursor, rows[j]));
                cursor += bytes;
            }
            assert(!*cursor);
        }
        SDL_strlcpy(g_active_partition_banner_text, text, sizeof(g_active_partition_banner_text));
        g_banner_force_redraw_remaining = 2;
        sdl_narrative_banner_show(false, false);
        assert(sdl_narrative_banner_line_count() > 0 && banner_pixels() > 0);
        cptr source = text;
        for (cptr drawn = rendered_text; *drawn; ++drawn) {
            if (*drawn == ' ') continue;
            source += strspn(source, " ");
            assert(*source && *source++ == *drawn);
        }
        assert(!*source);
        clear_active_narrative_banner();
    }
    ui_set_language("en");
    puts("Cave banners and prompts in English, Japanese, Korean and Chinese retain every glyph PASS.");
}

static void check_compact_caves(void)
{
    const struct { int type, depth; cptr warning; } cases[] = {
        {BIG_CAVE_FIRE, 11, "This cave reduces fire, fear and stun resistance by 1."},
        {BIG_CAVE_ICE, 11, "This cave reduces cold, fear and stun resistance by 1."},
        {BIG_CAVE_POIS, 11, "This cave reduces poison, fear and stun resistance by 1."},
        {BIG_CAVE_FIRE, UTUMNO_DEPTH, "This cave reduces fear and stun resistance by 1."},
        {BIG_CAVE_ICE, UTUMNO_DEPTH, "This cave reduces fear and stun resistance by 1."},
        {BIG_CAVE_POIS, UTUMNO_DEPTH, "This cave reduces poison, fear and stun resistance by 1."},
    };
    partition_meta_save meta = {
        .grid_rows = 1, .grid_cols = 1, .partition_count = 1,
        .modes = { SAVED_PARTITION_MODE_BIG_CAVE },
    };
    op_ptr->level_entry_narrative_mode = LEVEL_ENTRY_NARRATIVE_OFF;
    for (size_t i = 0; i < N_ELEMENTS(cases); ++i) {
        reset_level_entry_tracking();
        p_ptr->depth = cases[i].depth;
        meta.big_cave_types[0] = cases[i].type;
        level_partition_meta_set(&meta);
        p_ptr->discovery_lore_flags = 0;
        s32b before = p_ptr->exp;
        handle_partition_entry(true, PARTITION_NARRATIVE_OFF);
        assert(streq(message_str(1), cases[i].warning));
        assert(streq(message_str(0), "You gain 300 experience."));
        if (cases[i].depth == UTUMNO_DEPTH)
            assert(streq(message_str(2),
                "Fire and cold resistance are reduced by 1 throughout this level."));
        message_discard_pending();
        int count = message_num();
        handle_partition_entry(false, PARTITION_NARRATIVE_BANNER);
        assert(message_num() == count && p_ptr->exp == before + 300);
        reset_level_entry_tracking();
        p_ptr->restoring = true;
        handle_partition_entry(true, PARTITION_NARRATIVE_OFF);
        p_ptr->restoring = false;
        assert(message_num() == count && p_ptr->exp == before + 300);
    }

    /* A distant unseen guardian gives one bearing, without being marked
     * or woken. Remaining in the same partition must not repeat the cue. */
    reset_level_entry_tracking();
    int saved_max = mon_max;
    monster_type saved_monster = mon_list[1];
    mon_max = 2;
    mon_list[1] = (monster_type){ .r_idx=monster_lookup_guid_text("7222d6d7c82f6571"),
        .fy=12, .fx=19, .alertness=-5 };
    handle_partition_entry(true, PARTITION_NARRATIVE_OFF);
    assert(streq(message_str(0), "You hear ice cracking under heavy footsteps to the east."));
    int heard = message_num();
    handle_partition_entry(false, PARTITION_NARRATIVE_OFF);
    assert(message_num()==heard && !mon_list[1].ml && mon_list[1].alertness==-5);
    mon_list[1] = saved_monster;
    mon_max = saved_max;
    message_discard_pending();

    reset_level_entry_tracking();
    p_ptr->depth = 11;
    p_ptr->discovery_lore_flags = 0;
    int count = message_num();
    cave_info[12][12] |= CAVE_G_VAULT;
    handle_partition_entry(false, PARTITION_NARRATIVE_BANNER);
    assert(message_num() == count && !p_ptr->discovery_lore_flags);
    op_ptr->partition_narrative_mode = PARTITION_NARRATIVE_BANNER;
    describe_greater_vault_entry("Test vault");
    assert(streq(message_str(0), "Test vault") && !active_narrative_banner_visible());
    log_set_language("ru");
    describe_greater_vault_entry("The Forge of Grond");
    assert(!streq(message_str(0), "The Forge of Grond"));
    assert(streq(message_str(0), log_text("The Forge of Grond")));
    log_set_language("ui");
    cave_info[12][12] &= ~CAVE_G_VAULT;
    message_discard_pending();
    op_ptr->opt[OPT_birth_fixed_exp] = true;
    handle_partition_entry(false, PARTITION_NARRATIVE_OFF);
    assert(streq(message_str(0), cases[2].warning));
    op_ptr->opt[OPT_birth_fixed_exp] = false;
    message_discard_pending();
    gain_discovery_exp(500);
    assert(streq(message_str(0), "You gain 500 experience."));
    message_discard_pending();
    puts("Compact cave penalties, Utumno, discovery XP, vaults and restoration PASS.");
}

static void check_sequence(void)
{
    assert(SDL_SetWindowSize(g_state.window, 720, 1000));
    assert(SDL_SyncWindow(g_state.window));
    sdl_apply_config_no_redraw();
    p_ptr->playing = true;
    p_ptr->py = p_ptr->px = 12;
    p_ptr->cur_map_hgt = p_ptr->cur_map_wid = 40;
    p_ptr->depth = p_ptr->max_depth = 11;
    p_ptr->chp = p_ptr->mhp = 100;
    rp_ptr = &p_info[0];
    current_character_profile = &c_info[0];
    character_generated = character_dungeon = true;
    character_icky = 0;
    turn = 331;
    playerturn = 33;
    cave_color[p_ptr->py][p_ptr->px] = 128;
    const partition_meta_save partition = {
        .grid_rows = 1, .grid_cols = 1, .partition_count = 1,
        .modes = { SAVED_PARTITION_MODE_CHASM },
    };
    level_partition_meta_set(&partition);
    assert(level_partition_kind_for_point(p_ptr->py, p_ptr->px) == LEVEL_PART_CHASM);

    clock_ns = SDL_MS_TO_NS(10000);
    arm_discovery(0, true, true);
    u64b rng = Rand_state_export();
    assert(sdl_narrative_banner_timeout_ms(clock_ns) == 0);
    tick(0);
    assert(banner_pixels() == 0);
    tick(SDL_NARRATIVE_BANNER_FADE_MS / 2);
    Uint64 partial = banner_pixels();
    assert(partial > 0);
    tick(SDL_NARRATIVE_BANNER_FADE_MS / 2);
    Uint64 discovery = banner_pixels();
    assert(discovery > partial && strstr(rendered_text, "You gain 300 experience."));
    assert(sdl_narrative_banner_timeout_ms(clock_ns) > 1000);

    /* A blocking foreground question hides the banner and suspends its
     * reading window. It must never advance behind this question. */
    sdl_touch_pane_begin_yes_no_prompt("Keep the question in front?");
    tick(10000);
    assert(sdl_narrative_banner_timeout_ms(clock_ns) == -1);
    assert(banner_pixels() == 0);
    assert(strstr(active_narrative_banner_text(), "You gain 300 experience."));
    sdl_touch_pane_end_yes_no_prompt();
    tick(0);
    assert(banner_pixels() == discovery);
    unsigned cancels = touch_cancels;
    int reading_ms = sdl_narrative_banner_timeout_ms(clock_ns);
    assert(reading_ms > 1000);
    tick(reading_ms - 1);
    assert(strstr(active_narrative_banner_text(), "You gain 300 experience."));
    tick(1);
    assert(strstr(active_narrative_banner_text(), "A vast darkness yawns below"));
    assert(!active_narrative_banner_has_followup());
    assert(active_narrative_banner_consumes_input() && cancels == touch_cancels);
    assert(banner_pixels() == 0);
    tick(SDL_NARRATIVE_BANNER_FADE_MS);
    assert(banner_pixels() > 0 && strstr(rendered_text, "A vast darkness yawns below"));
    assert(sdl_narrative_banner_timeout_ms(clock_ns) == -1);
    SDL_Event back = { .type = SDL_EVENT_KEY_DOWN };
    back.key.windowID = SDL_GetWindowID(g_state.window);
    back.key.key = SDLK_ESCAPE;
    back.key.scancode = SDL_SCANCODE_ESCAPE;
    sdl_handle_event(&g_state, &back);
    assert(!active_narrative_banner_consumes_input() && banner_pixels() == 0);
    assert(turn == 331 && playerturn == 33 && Rand_state_export() == rng);

    /* With a turn lifetime, the arrival action does not consume the notice.
     * One subsequent action advances it and a second removes it. */
    arm_discovery(1, false, false);
    assert(banner_pixels() > 0);
    advance_narrative_banner_turn();
    assert(active_narrative_banner_has_followup());
    advance_narrative_banner_turn();
    assert(strstr(active_narrative_banner_text(), "A vast darkness yawns below"));
    assert(!active_narrative_banner_consumes_input() && banner_pixels() > 0);
    advance_narrative_banner_turn();
    assert(!active_narrative_banner_visible());

    arm_discovery(0, false, true);
    tick(0);
    assert(banner_pixels() > 0 && strstr(rendered_text, "You gain 300 experience."));
    reading_ms = sdl_narrative_banner_timeout_ms(clock_ns);
    assert(reading_ms > 1000);
    tick(reading_ms);
    assert(banner_pixels() > 0 && strstr(rendered_text, "A vast darkness yawns below"));
    assert(active_narrative_banner_consumes_input());

    /* Dismissal and level reset discard both notices while the fade is active. */
    arm_discovery(0, true, true);
    assert(dismiss_active_narrative_banner());
    tick(10000);
    assert(!active_narrative_banner_has_followup() && banner_pixels() == 0);
    assert(sdl_narrative_banner_timeout_ms(clock_ns) == -1);
    arm_discovery(3, true, true);
    reset_level_entry_tracking();
    tick(10000);
    assert(!active_narrative_banner_has_followup() && banner_pixels() == 0);

    /* A restored character already credited for the discovery stays silent. */
    s32b experience = p_ptr->exp;
    p_ptr->restoring = true;
    handle_partition_entry(true, PARTITION_NARRATIVE_OFF);
    assert(p_ptr->exp == experience && !active_narrative_banner_visible());
    assert(!active_narrative_banner_has_followup());

    /* Less text keeps the discovery and interrupts auto-movement without
     * installing a banner or requiring a second input to dismiss it. */
    p_ptr->restoring = false;
    reset_level_entry_tracking();
    p_ptr->discovery_lore_flags &= ~DISC_LORE_CHASM;
    op_ptr->opt[OPT_minimum_text_mode] = true;
    p_ptr->command_cmd = '6';
    p_ptr->command_rep = 4;
    handle_partition_entry(false, PARTITION_NARRATIVE_BANNER_DELAY);
    assert(!p_ptr->command_rep && p_ptr->exp == experience + 300);
    assert(!active_narrative_banner_visible() && !active_narrative_banner_has_followup());
    assert(streq(message_str(0), "You gain 300 experience."));
    assert(streq(message_str(1), "Chasm"));
    message_discard_pending();
    reset_level_entry_tracking();
    op_ptr->level_entry_narrative_mode = LEVEL_ENTRY_NARRATIVE_OFF;
    int messages = message_num();
    handle_partition_entry(true, PARTITION_NARRATIVE_OFF);
    assert(message_num() == messages && p_ptr->exp == experience + 300);
    check_compact_caves();

    /* Style transition prose draws from the gameplay random stream. */
    rng = 123456;
    Rand_state_import(rng);
    display_partition_narrative_banner(0, 1, LEVEL_PART_CHASM, true);
    u64b compact_rng = Rand_state_export();
    assert(!active_narrative_banner_visible());
    op_ptr->opt[OPT_minimum_text_mode] = false;
    Rand_state_import(rng);
    display_partition_narrative_banner(0, 1, LEVEL_PART_CHASM, true);
    assert(Rand_state_export() == compact_rng);
    clear_active_narrative_banner();

    check_localized_banners();
    clock_ns = 0;
    puts("Discovery and description: async fade, readable pixels, modal priority, turn lifetime and dismissal PASS.");
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    start = HARNESS.index("static cptr make_path")
    init = HARNESS[start:HARNESS.index("    int last = ")]
    source = OUT / "check.c"
    source.write_text(HARNESS[:start] + CHECKS + init
                      + "    check_sequence(); sdl_quit_hook(NULL); return 0;\n}\n",
                      encoding="utf-8")
    sources = ("src/dungeon/dungeon-narrative.c", "src/sdl/ui/sdl-menus.c")
    cmake = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake / "objects1.rsp").read_text())
    excluded = ("/src/main.c.obj", *("/" + src + ".obj" for src in sources))
    response = OUT / "objects.rsp"
    response.write_text("\n".join(f'"{obj}"' for obj in objects if not obj.endswith(excluded)),
                        encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"],
    ])
    env.update(SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software", SDL_AUDIO_DRIVER="dummy",
               CONTROL_TEST_ASSETS=str(ROOT / "lib"))
    exe = OUT / "check.exe"
    subprocess.run([
        "C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O2",
        "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source), *(str(ROOT / src) for src in sources),
        "@" + str(response), "@CMakeFiles/sil-more.dir/linkLibs.rsp",
        "-Wl,--wrap=SDL_GetTicksNS,--wrap=SDL_Delay,--wrap=sdl_touch_cancel_all_inputs,"
        "--wrap=sdl_ui_text_texture,--wrap=sdl_ui_render_text_texture",
        "-o", str(exe),
    ], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(dir=OUT, prefix="profile-") as profile:
        subprocess.run([str(exe), "--windowed", "--tiles"], cwd=ROOT,
                       env=dict(env, CONTROL_TEST_PROFILE=profile), check=True, timeout=30)


if __name__ == "__main__":
    main()
