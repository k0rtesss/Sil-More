#include "angband.h"
#include "ui/ui-language.h"
#include "metarun-internal.h"

int any_curse_flag_active(u32b flag)
{
    /* Intended for CUR flags such as CUR_NOCHOICE (curse-only, not blessings). */
    if (!z_info || !cu_info) return 0;
    int count = 0;
    for (int id = 0; id < z_info->cu_max; id++) {
        int stacks = CURSE_GET(id);
        if (stacks > 0 && (cu_info[id].flags_u & flag)) count += stacks;
    }
    return count;
}

static int roll_curse_offers(int offers[], int requested)
{
    if (!z_info || !cu_info) return 0;
    int limit = MIN(z_info->cu_max, METAR_CURSE_SLOTS);
    int weights[METAR_CURSE_SLOTS];
    int max_weight = 1;
    int available = 0;
    int total = 0;
    bool tilt = (p_info[p_ptr->prace].flags | c_info[p_ptr->pcharacter].flags) & RHF_CURSE;

    for (int id = 0; id < limit; id++)
        if (cu_info[id].name) max_weight = MAX(max_weight, cu_info[id].weight);

    for (int id = 0; id < limit; id++) {
        weights[id] = -1;
        int stacks = CURSE_CURSE_STACK(id);
        int cap = CURSE_CURSE_CAP(id);
        if (!cu_info[id].name || (cap && stacks >= cap)) continue;

        int weight = MAX(1, cu_info[id].weight);
        if (tilt)
            weight = weight == max_weight ? 0 : weight + (max_weight + 1 - weight) / 2;
        weights[id] = weight / (stacks + 1);
        total += weights[id];
        available++;
    }

    /* Draw without replacement. If every remaining weight is zero, draw
     * uniformly among the remaining legal entries. */
    int count = MIN(requested, available);
    for (int row = 0; row < count; row++) {
        int roll = rand_int(total ? total : available);
        for (int id = 0; id < limit; id++) {
            if (weights[id] < 0) continue;
            int tickets = total ? weights[id] : 1;
            if (roll < tickets) {
                offers[row] = id;
                total -= weights[id];
                weights[id] = -1;
                available--;
                break;
            }
            roll -= tickets;
        }
    }
    return count;
}

static void curse_menu_fade_title(void)
{
    const int duration_ms = 450;
    const int frame_ms = 16;

    sdl_poetry_screen_set_alpha(0, 0, 0, 0);
    for (int elapsed = 0; elapsed < duration_ms; elapsed += frame_ms)
    {
        byte alpha = (byte)((elapsed * 255) / duration_ms);

        sdl_poetry_screen_set_alpha(alpha, 0, 0, 0);
        Term_fresh();
        Term_xtra(TERM_XTRA_DELAY,
            MIN(frame_ms, duration_ms - elapsed));
    }
    sdl_poetry_screen_set_alpha(255, 0, 0, 0);
    Term_fresh();
}

static bool curse_menu_fade_choice(int choice, byte color)
{
    const int duration_ms = 600;
    const int frame_ms = 16;

    sdl_poetry_screen_set_choice_visible(choice, true,
        color, TERM_L_WHITE);
    sdl_poetry_screen_set_choice_alpha(choice, 0);
    for (int elapsed = 0; elapsed < duration_ms; elapsed += frame_ms)
    {
        char ch;
        byte alpha = (byte)((elapsed * 255) / duration_ms);

        if (Term_inkey(&ch, false, false) == 0 && ch == ESCAPE)
        {
            sdl_poetry_screen_set_choice_alpha(choice, 255);
            Term_fresh();
            return false;
        }
        sdl_poetry_screen_set_choice_alpha(choice, alpha);
        Term_fresh();
        Term_xtra(TERM_XTRA_DELAY,
            MIN(frame_ms, duration_ms - elapsed));
    }
    sdl_poetry_screen_set_choice_alpha(choice, 255);
    Term_fresh();
    return true;
}

void add_curse_stack(int idx)
{
    if (!z_info || !cu_info || idx < 0 || idx >= MIN(z_info->cu_max, METAR_CURSE_SLOTS)
        || !cu_info[idx].name) return;

    /* respect per-curse stack cap */
    if (CURSE_CURSE_CAP(idx) &&
        CURSE_CURSE_STACK(idx) >= CURSE_CURSE_CAP(idx))
    {
        log_debug("Curse %d (%s) already at max stacks", idx, cu_name + cu_info[idx].name);
        return;
    }

    CURSE_ADD(idx, 1);
    log_info("Added curse stack: %s (now %d stacks)", cu_name + cu_info[idx].name, CURSE_GET(idx));
    save_metaruns();
}

/* Affinities use the same colours as the ability browser. */
static byte blessing_choice_color(const curse_type *cu)
{
    static const byte stat_colors[A_MAX] = {
        TERM_ORANGE, TERM_L_BLUE, TERM_L_GREEN, TERM_VIOLET
    };
    static const u32b affinities[S_SPC] = {
        RHF_MEL_AFFINITY, RHF_ARC_AFFINITY, RHF_EVN_AFFINITY, RHF_STL_AFFINITY,
        RHF_PER_AFFINITY, RHF_WIL_AFFINITY, RHF_SMT_AFFINITY, RHF_SNG_AFFINITY
    };
    u32b flags = cu->blessing_flags_u;

    for (int s = 0; s < A_MAX; s++)
        if (cu->cu_adj[s]) return stat_colors[s];
    for (int s = 0; s < S_SPC; s++) {
        if (cu->blessing_flags & affinities[s]) {
            byte color = ability_skill_color(s);
            if (color == TERM_RED) return TERM_L_RED;
            if (color == TERM_GREEN) return TERM_L_GREEN;
            return color;
        }
    }
    if (flags & (CUR_RES_FIRE_SHIFT | CUR_MDS_SHIFT)) return TERM_ORANGE;
    if (flags & (CUR_LIGHTR | CUR_LIGHTP | CUR_CHEST_WOOD)) return TERM_YELLOW;
    if (flags & (CUR_RES_COLD_SHIFT | CUR_RES_STUN_SHIFT | CUR_MON_ARM_SIDE
            | CUR_ARMOR_SIDE_SHIFT)) return TERM_L_BLUE;
    if (flags & (CUR_RES_FEAR_SHIFT | CUR_RES_CONFU_SHIFT | CUR_RES_HALLU_SHIFT
            | CUR_MON_WIL | CUR_IDENT_DIFF)) return TERM_VIOLET;
    if (flags & (CUR_HUNGER | CUR_RES_POIS_SHIFT | CUR_WEAK)) return TERM_L_GREEN;
    return TERM_L_UMBER;
}

/* The draft edits a local set of offer rows until Confirm. A curse still
 * resolves to one row (including the historical first choice on Escape). */
static u16b menu_choose_effects(cptr title, const int *offers, int count, bool blessings)
{
    static const byte curse_colors[CURSE_MENU_LINES] = { TERM_L_RED, TERM_ORANGE, TERM_L_UMBER };
    bool steamdeck = steamdeck_controls_active();
    bool letters = sdl_menu_letters_enabled();
    int focus = 0;
    bool follow = false;
    u16b marked = 0;
    int marked_count = 0;

    screen_save();
    screen_push_supporting_panes_hidden();
    Term_clear();
    sdl_poetry_screen_begin_choices(title);
    if (!sdl_poetry_screen_active())
        quit(ui_text("Mandatory SDL effect menu renderer is unavailable"));

    for (int row = 0; row < count; row++) {
        int id = offers[row];
        const curse_type *cu = &cu_info[id];
        cptr name = blessings ? blessing_display_name(id) : ui_effect_text(cu_name + cu->name);
        u32b power = blessings ? cu->blessing_power : (CURSE_SEEN(id) ? cu->power : 0);
        cptr lore = metarun_effect_lore(cu, blessings, power != 0);
        char label[160];
        if (letters)
            strnfmt(label, sizeof(label), "%c) %s", 'a' + row, name);
        else
            SDL_strlcpy(label, name, sizeof(label));
        sdl_poetry_screen_add_choice(row, label, power ? ui_effect_text(cu_text + power) : "",
            lore ? lore : "");
        if (blessings || minimum_text_mode) {
            sdl_poetry_screen_set_choice_visible(row, true,
                blessings ? blessing_choice_color(cu) : curse_colors[row], TERM_L_WHITE);
            sdl_poetry_screen_set_choice_alpha(row, 255);
        }
    }

    if (blessings) {
        sdl_poetry_screen_update(true, TERM_YELLOW, false, TERM_WHITE, false, TERM_WHITE, false);
        sdl_poetry_screen_set_alpha(255, 0, 0, 255);
        sdl_poetry_screen_set_prompt("", true);
    } else if (minimum_text_mode) {
        sdl_poetry_screen_set_alpha(255, 0, 0, 255);
    } else {
        bool fast_forward = false;
        curse_menu_fade_title();
        Term_xtra(TERM_XTRA_DELAY, 1000);
        for (int row = 0; row < count; row++) {
            if (fast_forward) {
                sdl_poetry_screen_set_choice_visible(row, true, curse_colors[row], TERM_L_WHITE);
                sdl_poetry_screen_set_choice_alpha(row, 255);
            } else if (!curse_menu_fade_choice(row, curse_colors[row])) {
                fast_forward = true;
            }
            if (row + 1 < count) Term_xtra(TERM_XTRA_DELAY, 1000);
        }
    }
    if (!blessings) {
        char prompt[160];
        if (steamdeck) {
            char accept[16], back[16];
            metarun_prompt_label(steamdeck_confirm_key(), "A", accept, sizeof(accept));
            metarun_prompt_label(steamdeck_back_key(), "B", back, sizeof(back));
            strnfmt(prompt, sizeof(prompt),
                ui_text("D-pad navigate  [%s] accept  [%s] cancel"), accept, back);
        } else {
            SDL_strlcpy(prompt, ui_text(sdl_touch_only_device_active()
                ? "Tap the highlighted curse to accept"
                : letters ? "Arrows navigate  Enter accept  Letter selects" : "Arrows navigate  Enter accept"),
                sizeof(prompt));
        }
        sdl_poetry_screen_set_prompt(prompt, true);
    }

    for (;;) {
        int clicked = -1, action = UI_MENU_CLICK_PRIMARY;
        bool confirm_button = false;
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        if (blessings)
            sdl_poetry_screen_set_selection(marked, marked_count, RUN_BLESSING_COUNT);
        sdl_poetry_screen_set_highlight(focus, follow);
        follow = false;
        Term_fresh();
        int key = metarun_inkey_hidden();

        if (ui_menu_click_take_action(&clicked, &action)) {
            ui_menu_click_clear();
            if (clicked >= 0 && clicked < count) {
                bool was_focused = focus == clicked;
                focus = clicked;
                if (action == UI_MENU_CLICK_HOVER
                    || (blessings ? action != UI_MENU_CLICK_PRIMARY : !was_focused))
                    continue;
                key = ' ';
            } else if (action != UI_MENU_CLICK_PRIMARY) {
                continue;
            } else if (clicked == -1) {
                key = ESCAPE;
            } else if (clicked == -2) {
                confirm_button = true;
                key = '\r';
            } else {
                continue;
            }
        }
        if (key == ESCAPE || (steamdeck && key == steamdeck_back_key())) {
            marked = blessings ? 0 : 1;
            break;
        }
        if (blessings && (confirm_button || (steamdeck ? key == steamdeck_secondary_key()
                                                       : key == '\r' || key == '\n'))) {
            if (marked_count == RUN_BLESSING_COUNT) break;
            continue;
        }

        int letter = tolower((unsigned char)key) - 'a';
        if (letters && letter >= 0 && letter < count) {
            focus = letter;
            follow = true;
            key = ' ';
        }
        if (key == '8' || key == 'k' || key == '2' || key == 'j') {
            int direction = key == '8' || key == 'k' ? -1 : 1;
            focus = (focus + count + direction) % count;
            follow = true;
        } else if (key == ' ' || key == '\r' || key == '\n' || key == '6'
            || (steamdeck && key == steamdeck_confirm_key())) {
            u16b bit = (u16b)(1U << focus);
            if (!blessings) {
                marked = bit;
                break;
            }
            if (marked & bit) {
                marked &= ~bit;
                marked_count--;
            } else if (marked_count < RUN_BLESSING_COUNT) {
                marked |= bit;
                marked_count++;
            }
        }
    }
    ui_menu_click_clear();
    sdl_poetry_screen_hide();
    screen_pop_supporting_panes_hidden();
    screen_load();
    return marked;
}

static int menu_choose_one_curse_aux(int n, bool force_menu)
{
    int pick[CURSE_MENU_LINES];
    static const cptr titles[] = {
        "Choose a curse", "Choose the second curse",
        "Choose the third curse", "Choose the fourth curse"
    };

    bool automatic = !force_menu && any_curse_flag_active(CUR_NOCHOICE);
    int count = roll_curse_offers(pick, automatic ? 1 : CURSE_MENU_LINES);
    if (!count) {
        msg_print("You already bear every available curse.");
        return -1;
    }
    if (automatic) return pick[0];

    cptr title = titles[(n >= 0 && n < (int)N_ELEMENTS(titles)) ? n : 0];
    u16b choice = menu_choose_effects(ui_text(title), pick, count, false);
    for (int row = 0; row < count; row++)
        if (choice & (1U << row)) return pick[row];
    return -1;
}

static bool run_blessing_offers(const metarun *tale, int offers[RUN_BLESSING_OFFER_COUNT])
{
    int eligible[METAR_CURSE_SLOTS];
    int count = 0;
    for (int id = 0; id < MIN(z_info->cu_max, METAR_CURSE_SLOTS); id++) {
        if (cu_info[id].blessing_name && cu_info[id].blessing_power)
            eligible[count++] = id;
    }
    if (count < RUN_BLESSING_OFFER_COUNT) {
        log_warn("Too few blessing templates to offer %s", RUN_BLESSING_MODE_NAME);
        return false;
    }

    u64b seed = ((u64b)tale->id << 32) | tale->next_blessing_seed;
    u64b saved_rng = Rand_state_push(seed ? seed : 1);
    for (int row = 0; row < RUN_BLESSING_OFFER_COUNT; row++) {
        int index = rand_int(count);
        offers[row] = eligible[index];
        eligible[index] = eligible[--count];
    }
    Rand_state_pop(saved_rng);
    return true;
}

u64b metarun_choose_run_blessings(void)
{
    int offers[RUN_BLESSING_OFFER_COUNT];
    if (!run_blessing_offers(&metar, offers)) return 0;
    u16b marked = menu_choose_effects(ui_text(RUN_BLESSING_MODE_NAME " (Easy)"),
        offers, RUN_BLESSING_OFFER_COUNT, true);
    u64b chosen = 0;
    for (int row = 0; row < RUN_BLESSING_OFFER_COUNT; row++)
        if (marked & (1U << row)) chosen |= 1ULL << offers[row];
    return chosen;
}

int menu_choose_one_curse(int n)
{
    return menu_choose_one_curse_aux(n, false);
}

int metarun_debug_preview_curse_menu(void)
{
    return menu_choose_one_curse_aux(0, true);
}


/* ------------------------------------------------------------------ *
 *  Debug helper - wipe every active curse for the current meta-run.  *
 * ------------------------------------------------------------------ */
void metarun_clear_all_curses(void)
{
    log_info("Clearing all curses for current metarun");
    memset(metar.curse_stacks, 0, sizeof(metar.curse_stacks));
    metar.curses_seen = 0;
    if (!sync_current_metarun_slot(false)) {
        log_warn("metarun_clear_all_curses: unable to sync current slot");
    }
    save_metaruns();
}

static void show_escape_curse_intro(int n)
{
    static const cptr counts[] = {
        "a curse", "two curses", "three curses", "four curses"
    };
    char intro_text[1024];
    strnfmt(intro_text, sizeof(intro_text), ui_story_text(
        "The Valar watch silently as Morgoth's malice reaches out from shadow. "
        "Your triumph has drawn his wrath. His dark will twists fate, "
        "forcing upon you the final choice. You must bear %s."),
        ui_story_text(counts[(n >= 1 && n <= (int)N_ELEMENTS(counts)) ? n - 1 : 3]));

    metarun_show_poetry_scene(ui_story_text("Judgment of the Valar"), TERM_L_BLUE,
        intro_text, TERM_L_WHITE, "", TERM_SLATE,
        ui_text("[Press any key to face your destiny]"));
}

static int choose_escape_curses_ui_aux(int n, int out[4], bool preview)
{
    int taken = 0;

    screen_save();
    screen_push_supporting_panes_hidden();
    Term_clear();
    if (!minimum_text_mode) {
        show_escape_curse_intro(n);
        Term_clear();
    }

    for (int i = 0; i < n; i++)
    {
        int idx = preview ? menu_choose_one_curse_aux(i, true)
                          : menu_choose_one_curse(i);

        if (idx < 0)
            break;
        log_debug("Player selected curse %d: %s", idx, cu_name + cu_info[idx].name);
        if (!preview)
            add_curse_stack(idx);            /* gameplay side-effect */
        if (taken < 4) out[taken++] = idx;
    }

    /* Wipe the menu clutter so narrative starts clean */
    Term_clear();

    /* Restore screen state to fix character_icky imbalance */
    screen_pop_supporting_panes_hidden();
    screen_load();

    return taken;
}

int choose_escape_curses_ui(int n, int out[4])
{
    return choose_escape_curses_ui_aux(n, out, false);
}

int metarun_debug_choose_escape_curses(int n, int out[4])
{
    return choose_escape_curses_ui_aux(n, out, true);
}

static void show_oath_breaking_intro(int oath_id)
{
    /* Get oath-specific permanent message (E: field from oath.txt) */
    char* perm_msg = oath_permanent_message(oath_id);
    cptr consequence = (perm_msg && perm_msg[0])
        ? ui_story_text(perm_msg) : ui_story_text("Your oath is forever broken in this age.");

    /* Show Morgoth's attention text with fade in red */
    cptr intro_text = ui_story_text(
        "The breach of your sacred vow has drawn Morgoth's attention. "
        "His malice reaches out to compound your suffering with a curse you must bear.");

    metarun_show_poetry_scene(ui_story_text("The Sundering of Sacred Vows"), TERM_L_RED,
        consequence, TERM_L_RED, intro_text, TERM_RED,
        ui_story_text("[Press any key to face your judgment]"));
}

int choose_oath_breaking_curse_ui(int oath_id)
{
    screen_save();
    screen_push_supporting_panes_hidden();
    Term_clear();
    if (!minimum_text_mode) {
        show_oath_breaking_intro(oath_id);
        Term_clear();
    }

    /* Let the player choose 1 curse from 3 options */
    int idx = menu_choose_one_curse(0);
    log_debug("Player selected curse %d for oath breaking", idx);

    /* Wipe the menu clutter so narrative starts clean */
    Term_clear();

    /* Restore screen state */
    screen_pop_supporting_panes_hidden();
    screen_load();

    /* A forced break may have no prior warning, and a curse can be assigned
     * automatically. Report the actual result on the restored play screen. */
    if (minimum_text_mode) {
        msg_format("%s: %s%s. %s %s. %s: %s.",
            log_text("Broken oath"), log_story_text(oath_name_str(oath_id)),
            run_mode_is_blitz() ? "" : log_text(" (Banned in this tale)"),
            log_text("Reward:"), log_text("lost"), log_text("Curse"),
            idx >= 0 ? curse_display_name(idx) : log_text("None"));
    }

    return idx;
}
