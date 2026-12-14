/* File: spell/spell-utility.c */

#include "angband.h"
#include "ui/ui-language.h"
#include "object/object-info.h"
#include "achievements.h"
#include "externs.h"
#include "log/log.h"
#include "player/killer.h"
#include "metarun.h"
#include "sdl-config.h"
#include "supplies.h"
#include <math.h>

void spells2_prompt_label(int binding, const char* fallback, char* buf,
    size_t buflen)
{
    if (!buf || !buflen)
        return;

    sdl_gamepad_ui_prompt_label(binding, fallback, buf, buflen);
    if (!buf[0] || streq(buf, "(unbound)") || streq(buf, "Multiple"))
        SDL_strlcpy(buf, fallback ? fallback : "", buflen);
}

// Function declarations
void analyze_weapon_properties(int* count, char s[][200], char t[][1024], bool good[],
                              bool identify[], int slot, const char* weapon_name);
void display_attributes(char s[][200], char t[][1024], bool good[], int count);
void identify_revealed_items(bool identify[]);

typedef struct self_knowledge_capture
{
    int width;
    int height;
    byte* attrs;
    char* chars;
    byte* story;
} self_knowledge_capture;

static void self_knowledge_capture_free(self_knowledge_capture* capture);
static bool self_knowledge_capture_build(char s[][200], char t[][1024],
    bool good[], int count, self_knowledge_capture* capture);
static bool self_knowledge_capture_reflow(self_knowledge_capture* capture,
    int width);
static void self_knowledge_capture_view(self_knowledge_capture* capture);
static bool render_resistance_summary(const char* text);

static self_knowledge_capture pending_self_knowledge_capture;
static bool pending_self_knowledge_capture_active = false;
static int self_knowledge_defer_display_depth = 0;

#define SELF_KNOWLEDGE_CAPTURE_MARGIN_COLS 4

#define TR1 0
#define TR2 1
#define TR3 2
#define RF1 3
#define RF2 4
#define RF3 5
#define RF4 6
#define RHF 7
#define VLT 8
#define CUR 9
#define UNQ 10
#define MAX_FLAG_SETS 11

static int self_knowledge_capture_used_rows(term* t)
{
    if (!t || !t->scr)
        return 0;

    for (int y = t->hgt - 1; y >= 0; y--)
    {
        for (int x = 0; x < t->wid; x++)
        {
            if ((t->scr->c[y][x] != ' ')
                || (t->scr->a[y][x] != t->attr_blank)
                || (t->scr->story[y][x] != 0))
            {
                return y + 1;
            }
        }
    }

    return 0;
}

static void self_knowledge_capture_free(self_knowledge_capture* capture)
{
    if (!capture)
        return;

    mem_free_null(capture->attrs);
    mem_free_null(capture->chars);
    mem_free_null(capture->story);

    capture->width = 0;
    capture->height = 0;
}

void self_knowledge_defer_display_push(void)
{
    self_knowledge_defer_display_depth++;
}

void self_knowledge_defer_display_pop(void)
{
    if (self_knowledge_defer_display_depth > 0)
        self_knowledge_defer_display_depth--;
}

bool self_knowledge_display_pending(void)
{
    self_knowledge_capture capture;

    if (!pending_self_knowledge_capture_active)
        return false;

    capture = pending_self_knowledge_capture;
    SDL_memset(&pending_self_knowledge_capture, 0,
        sizeof(pending_self_knowledge_capture));
    pending_self_knowledge_capture_active = false;

    sdl_push_description_overlay_main_anchor();
    character_icky++;
    self_knowledge_capture_view(&capture);
    character_icky--;
    sdl_pop_description_overlay_main_anchor();

    self_knowledge_capture_free(&capture);
    return true;
}

static bool self_knowledge_capture_render_body(char s[][200], char t[][1024],
    bool good[], int count)
{
    int term_wid = 80;
    int term_hgt = 24;
    int line = 2;

    Term_get_size(&term_wid, &term_hgt);
    (void)term_hgt;
    if (term_wid < 20)
        term_wid = 20;

    Term_putstr(0, 0, -1, TERM_L_WHITE + TERM_SHADE, ui_text("Your Attributes:"));

    text_out_hook = text_out_to_screen;
    text_out_indent = 1;
    text_out_wrap = term_wid - 4;
    if (text_out_wrap < 10)
        text_out_wrap = 10;

    for (int j = 0; j < count; j++)
    {
        int cx;
        int cy;

        if (!Term || line >= Term->hgt - 1)
            return false;

        Term_gotoxy(1, line);

        if (t[j][0] == '\0' && render_resistance_summary(s[j]))
        {
            /* handled by helper */
        }
        else
        {
            text_out_c(TERM_WHITE, s[j]);
            if (t[j][0] != '\0')
            {
                text_out(" ");
                text_out_c(good[j] ? TERM_GREEN : TERM_L_RED, t[j]);
            }
        }

        Term_locate(&cx, &cy);
        line = cy + 1;
    }

    /* Leave a spare row so wrapping in the final entry cannot clip silently. */
    return Term && line < Term->hgt - 1;
}

static bool self_knowledge_capture_build(char s[][200], char t[][1024],
    bool good[], int count, self_knowledge_capture* capture)
{
    term scratch;
    term* saved_term = Term;
    void (*old_hook)(byte, cptr) = text_out_hook;
    int old_wrap = text_out_wrap;
    int old_indent = text_out_indent;
    bool scratch_ready = false;
    bool success = false;
    int term_wid = 80;
    int used_rows;

    if (!capture || !saved_term)
        return false;

    SDL_memset(capture, 0, sizeof(*capture));
    SDL_memset(&scratch, 0, sizeof(scratch));

    term_wid = sdl_description_overlay_max_cols();
    if (term_wid > SELF_KNOWLEDGE_CAPTURE_MARGIN_COLS)
        term_wid -= SELF_KNOWLEDGE_CAPTURE_MARGIN_COLS;
    if (term_wid < 20)
        term_wid = 20;

    if (term_init(&scratch, term_wid, MAX(24, count + 4), 16) != 0)
        goto cleanup;
    scratch_ready = true;

    Term_activate(&scratch);
    /* Ability-heavy reports and narrow layouts can need hundreds of rows.
     * Render again with more space whenever text reaches the bottom. */
    for (;;)
    {
        Term_clear();
        if (self_knowledge_capture_render_body(s, t, good, count))
            break;
        if (Term_resize(term_wid, scratch.hgt * 2) != 0)
            goto cleanup;
    }

    used_rows = self_knowledge_capture_used_rows(Term);
    if (used_rows < 1)
        used_rows = 1;

    capture->width = term_wid;
    capture->height = used_rows;
    capture->attrs = mem_alloc_array(capture->width * capture->height, byte);
    capture->chars = mem_alloc_array(capture->width * capture->height, char);
    capture->story = mem_alloc_array(capture->width * capture->height, byte);

    for (int y = 0; y < capture->height; y++)
    {
        for (int x = 0; x < capture->width; x++)
        {
            int idx = y * capture->width + x;
            capture->attrs[idx] = scratch.scr->a[y][x];
            capture->chars[idx] = scratch.scr->c[y][x];
            capture->story[idx] = scratch.scr->story[y][x];
        }
    }

    success = true;

cleanup:
    text_out_hook = old_hook;
    text_out_wrap = old_wrap;
    text_out_indent = old_indent;

    if (saved_term && Term != saved_term)
        Term_activate(saved_term);

    if (scratch_ready)
        term_nuke(&scratch);

    if (!success)
        self_knowledge_capture_free(capture);

    return success;
}

/*
 * The scratch terminal is sized before the SDL popup becomes active.  Some
 * layouts can reserve additional space once the popup is shown, leaving fewer
 * visible columns than the capture contains.  Rewrap each captured row before
 * it is displayed so the overlay never clips text on the right.
 */
static bool self_knowledge_capture_reflow(self_knowledge_capture* capture,
    int width)
{
    int max_rows;
    int out_row = 0;
    byte* attrs;
    char* chars;
    byte* story;

    if (!capture || !capture->attrs || !capture->chars || !capture->story
        || width < 2 || width >= capture->width)
    {
        return false;
    }

    max_rows = capture->height * (capture->width / (width - 1) + 2);
    attrs = mem_alloc_array(max_rows * width, byte);
    chars = mem_alloc_array(max_rows * width, char);
    story = mem_alloc_array(max_rows * width, byte);

    for (int row = 0; row < max_rows; row++)
    {
        for (int col = 0; col < width; col++)
        {
            int index = row * width + col;

            attrs[index] = TERM_WHITE;
            chars[index] = ' ';
            story[index] = 0;
        }
    }

    for (int row = 0; row < capture->height; row++)
    {
        int source = row * capture->width;
        int last = capture->width - 1;
        int pos = 0;
        bool first = true;

        while (last >= 0 && capture->chars[source + last] == ' '
            && capture->story[source + last] == 0)
        {
            last--;
        }

        if (last < 0)
        {
            out_row++;
            continue;
        }

        while (pos <= last)
        {
            int dest_col = first ? 0 : 1;
            int available = width - dest_col;
            int end = MIN(pos + available, last + 1);
            int next = end;

            if (end <= last)
            {
                int break_at = -1;

                for (int col = end - 1; col >= pos; col--)
                {
                    if (capture->chars[source + col] == ' ')
                    {
                        break_at = col;
                        break;
                    }
                }

                if (break_at >= pos)
                {
                    end = break_at;
                    next = break_at + 1;
                }
            }

            if (end > pos)
            {
                for (int col = pos; col < end; col++)
                {
                    int dest = out_row * width + dest_col + col - pos;

                    attrs[dest] = capture->attrs[source + col];
                    chars[dest] = capture->chars[source + col];
                    story[dest] = capture->story[source + col];
                }
                out_row++;
            }

            pos = next;
            while (pos <= last && capture->chars[source + pos] == ' ')
                pos++;
            first = false;
        }
    }

    mem_free_null(capture->attrs);
    mem_free_null(capture->chars);
    mem_free_null(capture->story);
    capture->attrs = attrs;
    capture->chars = chars;
    capture->story = story;
    capture->width = width;
    capture->height = out_row;

    return true;
}

static void self_knowledge_capture_view(self_knowledge_capture* capture)
{
    int scroll = 0;
    bool done = false;
    bool saved_hide_cursor = hide_cursor;

    if (!capture)
        return;

    hide_cursor = true;

    while (!done)
    {
        int term_hgt = 24;
        int prompt_row;
        int visible_rows = 1;
        int max_scroll = 0;
        int page_rows;
        int dir;
        char ch;
        char footer[256];

        Term_get_size(NULL, &term_hgt);
        if (term_hgt < 3)
            term_hgt = 3;

        prompt_row = term_hgt - 1;

        if (steamdeck_controls_active())
        {
            char back_label[16];
            char prompt_full[256];
            char prompt_short[128];
            const char* variants[2];

            spells2_prompt_label(steamdeck_back_key(), "B", back_label,
                sizeof(back_label));
            strnfmt(prompt_full, sizeof(prompt_full),
                ui_text("D-pad scroll  %s close"), back_label);
            strnfmt(prompt_short, sizeof(prompt_short), ui_text("%s close"),
                back_label);
            variants[0] = prompt_full;
            variants[1] = prompt_short;
            terminal_prompt_pick_variant(footer, sizeof(footer), 80, false,
                variants, N_ELEMENTS(variants));
        }
        else
        {
            const char* variants[] = {
                ui_text("Esc close  Dir scroll"),
                ui_text("Esc close")
            };
            terminal_prompt_pick_variant(footer, sizeof(footer), 80, false,
                variants, N_ELEMENTS(variants));
        }

        sdl_description_overlay_set_footer(footer, true);
        sdl_description_overlay_set_footer_gap(true);
        sdl_description_overlay_clear_footer_actions();
        sdl_description_overlay_add_footer_action(ESCAPE, ui_text("Esc close"));

        if (!sdl_description_overlay_present(capture->attrs, capture->chars,
                NULL, NULL, capture->story, NULL, capture->width,
                capture->height,
                capture->width, scroll, true, &visible_rows, &max_scroll))
        {
            break;
        }

        if (self_knowledge_capture_reflow(capture,
                sdl_description_overlay_visible_cols()))
        {
            scroll = 0;
            continue;
        }

        if (scroll < 0)
            scroll = 0;
        if (scroll > max_scroll)
            scroll = max_scroll;

        page_rows = (visible_rows > 1) ? visible_rows - 1 : 1;

        ui_scroll_area_begin(0, MAX(0, prompt_row),
            SDL_TOUCH_MENU_CATEGORY_OTHER);
        ui_scroll_area_set_keys('8', '2', '6', '4');
        ui_scroll_area_set_offset_target(&scroll, max_scroll);
        ui_scroll_area_set_tap_key(ESCAPE);

        ch = inkey();

        ui_menu_click_clear();
        ui_scroll_area_clear();

        if (steamdeck_controls_active())
        {
            if (ch == steamdeck_back_key() || ch == steamdeck_confirm_key())
                ch = ESCAPE;
        }

        dir = target_dir(ch);
        if (dir >= 1 && dir <= 9)
            ch = I2D(dir);

        switch (ch)
        {
        case UI_MENU_CLICK_WAKE_KEY:
            break;
        case ESCAPE:
        case 'q':
        case 'Q':
            done = true;
            break;
        case '8':
        case 'k':
        case 'K':
            if (scroll > 0)
                scroll--;
            break;
        case '2':
        case 'j':
        case 'J':
            if (scroll < max_scroll)
                scroll++;
            break;
        case '9':
        case '-':
        case 'p':
        case 'P':
        case '4':
            scroll -= page_rows;
            if (scroll < 0)
                scroll = 0;
            break;
        case '3':
        case 'n':
        case 'N':
        case '6':
            scroll += page_rows;
            if (scroll > max_scroll)
                scroll = max_scroll;
            break;
        case '7':
            scroll = 0;
            break;
        case '1':
            scroll = max_scroll;
            break;
        default:
            break;
        }
    }

    sdl_description_overlay_clear();
    sdl_description_overlay_clear_footer_actions();
    sdl_description_overlay_set_footer_gap(false);
    sdl_description_overlay_set_footer(NULL, false);
    hide_cursor = saved_hide_cursor;
    ui_menu_click_clear();
    ui_scroll_area_clear();
}

/* Keep the self-knowledge report in step with the descriptions on
 * the character sheet, including terms that change with the UI language. */
static const flag_name info_flags_desc[] = {
    { "Master Artisan", UNQ, UNQ_SMT_FEANOR },
    { "Creator of Galvorn", UNQ, UNQ_SMT_EOL },
    { "Chosen of Ulmo", UNQ, UNQ_WIL_TUOR },
    { "Indomitable Will", UNQ, UNQ_EARENDIL },
    { "Oromë Himself", UNQ, UNQ_WIL_FIN },
    { "Songs of Power", UNQ, UNQ_SNG_FIN },
    { "Elven Dance", UNQ, UNQ_SNG_LUT },
    { "Girdle of Melian", UNQ, UNQ_SNG_MEL },
    { "Creator of Angrist", UNQ, UNQ_SMT_TELCHAR },
    { "Old Master", UNQ, UNQ_SMT_GAMIL },
    { "Ring Master", UNQ, UNQ_SMT_CELEBRIMBOR },
    { "Aure entuluva", UNQ, UNQ_SNG_HURIN },
    { "Voice of the Girdle", UNQ, UNQ_SNG_THINGOL },
    { "Forgotten", UNQ, UNQ_MIM },
    { "One Handed", UNQ, UNQ_MEL_MAEDHROS },
    { "Agarwaen", UNQ, UNQ_WIL_TURIN },
    { "Shadow Walker", UNQ, UNQ_SNG_TURGON },
    { "Minstrel", UNQ, UNQ_MINSTREL },
    { "Woven Master", UNQ, UNQ_WOVEN_MASTER },
    { "Gift of Eru", RHF, RHF_GIFTERU },
    { "Seafarer", RHF, RHF_FREE },
    { "Dwarven Smithing", RHF, RHF_DWARVEN_SMITHING },
    { "Kinslayer", RHF, RHF_KINSLAYER },
    { "Treacherous", RHF, RHF_TREACHERY },
    { "Doom of Mandos", RHF, RHF_CURSE },
    { "Morgoth Curse", RHF, RHF_MOR_CURSE },
    { "Kheled-zâram", RHF, RHF_KHELED_ZARAM },
};

/*
 * Increase player's hit points by the given percentage of maximum, notice
 * effects
 */
bool hp_player(int x, bool percent, bool message)
{
    int points;

    if (percent)
        points = (p_ptr->mhp * x) / 100;
    else
        points = x;

    /* Healing needed */
    if ((p_ptr->chp < p_ptr->mhp) && (points > 0))
    {
        /* Gain hitpoints */
        p_ptr->chp += points;

        /* Enforce maximum */
        if (p_ptr->chp >= p_ptr->mhp)
        {
            p_ptr->chp = p_ptr->mhp;
            p_ptr->chp_frac = 0;
        }

        sil_achievements_on_healing();

        /* Redraw */
        p_ptr->redraw |= (PR_HP);

        /* Window stuff */
        p_ptr->window |= (PW_PLAYER_0);

        if (message)
        {
            /* Heal 0-4 */
            if (points < 5)
            {
                msg_print("You feel a little better.");
            }

            /* Heal 5-10 */
            else if (points < 10)
            {
                msg_print("You feel better.");
            }

            /* Heal 10-25 */
            else if (points < 25)
            {
                msg_print("You feel much better.");
            }

            /* Heal 35+ */
            else
            {
                msg_print("You feel very good.");
            }
        }

        /* Notice */
        return (true);
    }

    /* Ignore */
    return (false);
}

/*
 * Leave a "glyph of warding" which prevents monster movement
 */
void warding_glyph(void)
{
    int py = p_ptr->py;
    int px = p_ptr->px;

    /* XXX XXX XXX */
    if (!cave_clean_bold(py, px))
    {
        msg_print("The object resists the spell.");
        return;
    }

    /* Create a glyph */
    cave_set_feat(py, px, FEAT_GLYPH);
}

static const cptr stat_gain_messages[A_MAX] = {
    [A_STR] = "You feel strong!",
    [A_DEX] = "You feel dextrous!",
    [A_CON] = "You feel healthy!",
    [A_GRA] = "You feel attuned!",
};

static const cptr stat_loss_messages[A_MAX] = {
    [A_STR] = "You feel weak.",
    [A_DEX] = "You feel awkward.",
    [A_CON] = "You feel sickly.",
    [A_GRA] = "You feel drained.",
};

static const cptr stat_restore_messages[A_MAX] = {
    [A_STR] = "You feel less weak.",
    [A_DEX] = "You feel less awkward.",
    [A_CON] = "You feel less sickly.",
    [A_GRA] = "You feel less drained.",
};

static const cptr stat_sustain_messages[A_MAX] = {
    [A_STR] = "You feel weak for a moment, but it passes.",
    [A_DEX] = "You feel awkward for a moment, but it passes.",
    [A_CON] = "You feel sickly for a moment, but it passes.",
    [A_GRA] = "You feel drained for a moment, but it passes.",
};

void spell_report_stat_loss(int stat)
{
    msg_print(stat_loss_messages[stat]);
}

/*
 * Lose a "point"
 */
bool do_dec_stat(int stat, monster_type* m_ptr)
{
    bool resistance = false; // default to soothe compiler warnings

    /* Túrin character resistance check first */
    if (turin_resist_bad_effect())
        return (true);

    /* Get the "sustain" */
    switch (stat)
    {
    case A_STR:
        resistance = p_ptr->sustain_str;
        break;
    case A_DEX:
        resistance = p_ptr->sustain_dex;
        break;
    case A_CON:
        resistance = p_ptr->sustain_con;
        break;
    case A_GRA:
        resistance = p_ptr->sustain_gra;
        break;
    }

    /* Saving throw */
    if (saving_throw(m_ptr, resistance))
    {
        /* Message */
        msg_print(stat_sustain_messages[stat]);

        // possibly identify relevant items
        switch (stat)
        {
        case A_STR:
            ident_resist(TR2_SUST_STR);
            break;
        case A_DEX:
            ident_resist(TR2_SUST_DEX);
            break;
        case A_CON:
            ident_resist(TR2_SUST_CON);
            break;
        case A_GRA:
            ident_resist(TR2_SUST_GRA);
            break;
        }

        /* Notice effect */
        return (true);
    }

    /* Attempt to reduce the stat */
    if (dec_stat(stat, 1, false))
    {
        /* Message */
        spell_report_stat_loss(stat);

        /* Notice effect */
        return (true);
    }

    /* Nothing obvious */
    return (false);
}

/*
 * Restore lost "points" in a stat
 */
bool do_res_stat(int stat, int points)
{
    /* Attempt to increase */
    if (res_stat(stat, points))
    {
        /* Message */
        msg_print(stat_restore_messages[stat]);

        /* Notice */
        return (true);
    }

    /* Nothing obvious */
    return (false);
}

/*
 * Gain a "point" in a stat
 */
bool do_inc_stat(int stat)
{
    bool res;

    /* Restore stat */
    res = res_stat(stat, 20);

    /* Attempt to increase */
    if (inc_stat(stat))
    {
        /* Message */
        msg_print(stat_gain_messages[stat]);

        /* Notice */
        return (true);
    }

    /* Restoration worked */
    if (res)
    {
        /* Message */
        msg_print(stat_restore_messages[stat]);

        /* Notice */
        return (true);
    }

    /* Nothing obvious */
    return (false);
}

/*
 * Identify everything being carried.
 */
void identify_pack(void)
{
    int i;

    /* Simply identify and know every item */
    int extra = player_carried_extra_entry_count();
    int quiver = player_quiver_store_entry_count();
    int total = INVEN_TOTAL + extra + quiver + supplies_entry_count();
    for (i = 0; i < total; i++)
    {
        object_type* o_ptr;
        if (i < INVEN_TOTAL)
            o_ptr = &inventory[i];
        else if (i < INVEN_TOTAL + extra)
            o_ptr = player_carried_extra_entry_at(i - INVEN_TOTAL);
        else if (i < INVEN_TOTAL + extra + quiver)
            o_ptr = player_quiver_store_entry_at(i - INVEN_TOTAL - extra);
        else
            o_ptr = supplies_entry_at(i - INVEN_TOTAL - extra - quiver);

        /* Skip non-objects */
        if (!o_ptr || !o_ptr->k_idx)
            continue;

        /* Aware and Known */
        object_aware(o_ptr);
        object_known(o_ptr);
    }

    /* Recalculate bonuses */
    p_ptr->update |= (PU_BONUS);

    /* Combine / Reorder the pack (later) */
    p_ptr->notice |= (PN_COMBINE | PN_REORDER);

    /* Window stuff */
    p_ptr->window |= (PW_INVEN | PW_EQUIP | PW_PLAYER_0);
}

/*
 * Hack -- Removes curse from an object.
 */
void uncurse_object(object_type* o_ptr)
{
    /* Uncurse it */
    o_ptr->ident &= ~(IDENT_CURSED);
    o_ptr->ident |= IDENT_UNCURSED;

    /* Remove special inscription, if any */
    if (o_ptr->discount >= INSCRIP_NULL)
        o_ptr->discount = 0;

    /* The object has been "sensed" */
    o_ptr->ident |= (IDENT_SENSE);

    /* Newly compatible stacks should collapse on the next inventory pass. */
    p_ptr->notice |= (PN_COMBINE | PN_REORDER);

    if ((o_ptr >= inventory) && (o_ptr < inventory + INVEN_TOTAL))
    {
        int slot = (int)(o_ptr - inventory);

        if ((slot == INVEN_QUIVER1) || (slot == INVEN_BELT))
            p_ptr->redraw |= (PR_QUIVER);
        else if (slot == INVEN_LITE)
            p_ptr->redraw |= (PR_LIGHT);
    }
}

/*
 * Removes curses from items in inventory.
 *
 * Note that Items bound by the Oath of Fëanor (TR3_PERMA_CURSE)
 * can NEVER be uncursed by normal means - only the holy light
 * of items with the BREAKS_PERMA_CURSE flag can break such an oath.
 *
 * Note that if "all" is false, then Items which are
 * "Heavy-Cursed" (Mormegil, Calris, and Weapons of Morgul)
 * will not be uncursed.
 */
static int remove_curse_aux(bool star_curse)
{
    int i, cnt = 0;

    /* Attempt to uncurse items being worn */
    for (i = INVEN_WIELD; i < INVEN_TOTAL; i++)
    {
        u32b f1, f2, f3;

        object_type* o_ptr = &inventory[i];

        /* Skip non-objects */
        if (!o_ptr->k_idx)
            continue;
        if (!player_equipment_slot_counts_as_equipped(i))
            continue;

        /* Uncursed already */
        if (!cursed_p(o_ptr))
            continue;

        /* Extract the flags */
        object_flags(o_ptr, &f1, &f2, &f3);

        /* Heavily Cursed Items need a special spell */
        if (!star_curse && (f3 & (TR3_HEAVY_CURSE)))
            continue;

        /* Items bound by the Oath of Fëanor can only be freed by a Silmaril */
        if (f3 & (TR3_PERMA_CURSE))
            continue;

        /* Uncurse the object */
        uncurse_object(o_ptr);

        /* Recalculate the bonuses */
        p_ptr->update |= (PU_BONUS);

        /* Window stuff */
        p_ptr->window |= (PW_EQUIP);

        /* Count the uncursings */
        cnt++;
    }

    /* Return "something uncursed" */
    return (cnt);
}

/*
 * Remove most curses
 */
bool remove_curse(bool star_curse) { return (remove_curse_aux(star_curse)); }

static void append_resist_name(char* buf, size_t buf_len, const char* name)
{
    if (buf[0] != '\0')
        SDL_strlcat(buf, ", ", buf_len);
    SDL_strlcat(buf, name, buf_len);
}

static void append_resist_entry(char* buf, size_t buf_len, const char* name,
    int tier)
{
    if (tier <= 1) {
        append_resist_name(buf, buf_len, name);
        return;
    }

    char labeled[32];
    strnfmt(labeled, sizeof(labeled), "%s (x%d)", name, tier);
    append_resist_name(buf, buf_len, labeled);
}

static byte resist_color(const char* name)
{
    char base[32];
    size_t i = 0;

    while (name[i] && name[i] != ' ' && name[i] != '(' && i < sizeof(base) - 1) {
        base[i] = name[i];
        i++;
    }
    base[i] = '\0';

    if (streq(base, "fire"))
        return TERM_L_RED;
    if (streq(base, "cold"))
        return TERM_L_BLUE;
    if (streq(base, "poison"))
        return TERM_GREEN;
    if (streq(base, "bleeding"))
        return TERM_RED;
    if (streq(base, "fear"))
        return TERM_VIOLET;
    if (streq(base, "blindness"))
        return TERM_L_DARK;
    if (streq(base, "confusion"))
        return TERM_VIOLET;
    if (streq(base, "stunning"))
        return TERM_ORANGE;
    if (streq(base, "hallucination"))
        return TERM_VIOLET;

    return TERM_WHITE;
}

static bool render_resistance_summary(const char* text)
{
    const char* prefix_resist = "You resist ";
    const char* prefix_vuln = "You are vulnerable to ";
    const char* prefix_none = "You do not resist ";
    const char* prefix = NULL;

    if (strncmp(text, prefix_resist, strlen(prefix_resist)) == 0)
        prefix = prefix_resist;
    else if (strncmp(text, prefix_vuln, strlen(prefix_vuln)) == 0)
        prefix = prefix_vuln;
    else if (strncmp(text, prefix_none, strlen(prefix_none)) == 0)
        prefix = prefix_none;

    if (!prefix)
        return false;

    const char* list = text + strlen(prefix);
    if (!list[0])
        return false;

    text_out_hook = text_out_to_screen;
    text_out_indent = 1;
    text_out_wrap = Term->wid - 4;

    /* Parse the canonical list first. Translated names may contain
     * spaces or punctuation and must not determine a resistance's color. */
    text_out_c(TERM_WHITE, prefix == prefix_resist ? ui_text("Resists: ")
        : prefix == prefix_vuln ? ui_text("Vulnerable: ") : ui_text("No resistance: "));

    const char* p = list;
    while (*p)
    {
        const char* comma = strstr(p, ", ");
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        if (len > 0)
        {
            char token[32];
            size_t cap = sizeof(token) - 1;
            if (len > cap)
                len = cap;
            SDL_strlcpy(token, p, len + 1);
            byte color = resist_color(token);
            char* tier = strstr(token, " (x");
            if (tier) *tier = '\0';
            text_out_c(color, ui_text(token));
            if (tier)
            {
                *tier = ' ';
                text_out_c(color, tier);
            }
        }

        if (!comma)
            break;

        text_out(", ");
        p = comma + 2;
    }

    return true;
}

/*
 * Hack -- acquire self knowledge
 *
 * List various information about the player and/or his current equipment.
 *
 * Use the "roff()" routines, perhaps.  XXX XXX XXX
 *
 * Use the "show_file()" method, perhaps.  XXX XXX XXX
 *
 * This function uses page wrapping and column management to ensure content
 * stays within screen bounds. Long descriptions wrap to the next line.
 */
void self_knowledge(void)
{
    int i = 0, j, k;
    u32b f2 = 0L, f3 = 0L;
    object_type* o_ptr;

    /* All 64 character traits, every equipment-granted ability, and up to
     * 128 state/equipment/weapon rows can be reported at once. */
    enum { MAX_ROWS = 64 + S_MAX * ABILITIES_MAX + 128 };
    typedef struct {
        char summary[MAX_ROWS][200];
        char detail[MAX_ROWS][1024];
        bool good[MAX_ROWS];
    } knowledge_lines;
    knowledge_lines* lines = mem_alloc(knowledge_lines);
    if (!lines)
    {
        log_error("self_knowledge: unable to allocate report rows");
        return;
    }
    char (*s)[200] = lines->summary;
    char (*t)[1024] = lines->detail;
    bool* good = lines->good;
    bool identify[INVEN_TOTAL];

    int light = 0, mel = 0, arc = 0, stl = 0, medic = 0;

    if (p_ptr->update)
        update_stuff();

    if (level_partition_big_cave_type_for_point(p_ptr->py, p_ptr->px)
        != BIG_CAVE_NONE
        || ((cave_info[p_ptr->py][p_ptr->px]
            & (CAVE_G_VAULT | CAVE_MORGOTH_TUNNEL)) != 0))
    {
        log_partition_debug_for_point("self_knowledge", p_ptr->py, p_ptr->px);
        log_debug(
            "self_knowledge: base_fire=%d base_cold=%d base_pois=%d fear=%d stun=%d oppose_fire=%d oppose_cold=%d oppose_pois=%d effective_fire=%d effective_cold=%d effective_pois=%d",
            p_ptr->resist_fire, p_ptr->resist_cold, p_ptr->resist_pois,
            p_ptr->resist_fear, p_ptr->resist_stun, p_ptr->oppose_fire,
            p_ptr->oppose_cold, p_ptr->oppose_pois, resist_fire(),
            resist_cold(), resist_pois());
    }

    // Initialize arrays
    for (j = 0; j < MAX_ROWS; j++) {
        s[j][0] = '\0';
        t[j][0] = '\0';
        good[j] = true;
    }

    for (j = 0; j < INVEN_TOTAL; j++) {
        identify[j] = false;
    }

    /* One diagnosis attempt per use; the captured menu can reflow without
     * rerolling or forgetting discoveries from earlier uses. */
    if (p_ptr->diseased)
    {
        disease_identify();
        bool cure_known = (p_ptr->disease_knowledge & DISEASE_KNOWN_CURE) != 0;
        char remedies[768];
        disease_remedy_list(remedies, sizeof(remedies),
            cure_known ? disease_cure_name() : NULL, ui_text(" or "));
        strnfmt(s[i], sizeof(s[i]), ui_text("Disease: %s"),
            (p_ptr->disease_knowledge & DISEASE_KNOWN_NAME)
                ? ui_text(lore_text(disease_name())) : ui_text("Unknown"));

        size_t used = 0;
        if (!cure_known)
            strnfcat(t[i], sizeof(t[i]), &used, "%s ", ui_text("Herb cure: Unknown."));
        else if (disease_is_angband_plague())
        {
            char herb[256];
            if (!object_kind_translated_name(herb, sizeof(herb),
                    lookup_kind(TV_FOOD, SV_FOOD_HEALING)))
                strnfmt(herb, sizeof(herb), "Herb of Healing");
            strnfcat(t[i], sizeof(t[i]), &used, ui_text("Herb cure: %s only."), herb);
            strnfcat(t[i], sizeof(t[i]), &used, " ");
        }
        strnfcat(t[i], sizeof(t[i]), &used,
            cure_known ? ui_text("Cures: %s.") : ui_text("Remedies for all diseases: %s."), remedies);
        strnfcat(t[i], sizeof(t[i]), &used, " %s",
            ui_text("A healing herb restores only the attributes lost to the disease. "
                    "It provides no nourishment or other effects when used as a cure."));
        good[i] = false;
        i++;
    }

    if (p_ptr->disease_immunity)
    {
        int immune_count = 0;
        for (j = 0; j < DISEASE_NAME_COUNT; j++)
            if (p_ptr->disease_immunity & (1u << j))
                immune_count++;
        strnfmt(s[i], sizeof(s[i]), ui_text("Disease immunity: %d/%d"),
            immune_count, DISEASE_NAME_COUNT);
        strnfmt(t[i], sizeof(t[i]), "%s",
            ui_text("Cured diseases cannot infect you again during this run."));
        good[i] = true;
        i++;
    }

    // Get item flags from equipment
    for (k = INVEN_WIELD; k < INVEN_TOTAL; k++) {
        u32b t1, t2, t3, t4;
        o_ptr = &inventory[k];

        if (!o_ptr->k_idx) continue;

        if (!player_equipment_slot_counts_as_equipped(k))
            continue;

        object_flags4(o_ptr, &t1, &t2, &t3, &t4);

        {
            bool is_quiver1 = (k == INVEN_QUIVER1);
            bool is_belt = (k == INVEN_BELT);
            bool is_throwing_item = player_can_treat_as_throwing_flags(o_ptr, t3);

            if (is_quiver1)
                continue;
            if (is_belt && !is_throwing_item)
                continue;
        }
        f2 |= t2; f3 |= t3;

        if (t2 & TR2_LIGHT) light++;
        if (t2 & TR2_DARKNESS) light--;
        if (t4 & TR4_UNLIGHT) light--;
        if (t1 & TR1_MEL) mel += o_ptr->skill_bonus[S_MEL];
        if (t1 & TR1_ARC) arc += o_ptr->skill_bonus[S_ARC];
        if (t1 & TR1_STL) stl += o_ptr->skill_bonus[S_STL];
        if (t3 & TR3_MEDIC) medic++;
    }

    // Add curse information
    int active_ids[64], n_active = 0;

    for (int id = 0; id < (int)z_info->cu_max && id < 64; id++) {
        if (CURSE_GET(id) > 0) active_ids[n_active++] = id;
    }

    // Add race/character trait information
    u32b rhf_bits = p_info[p_ptr->prace].flags | c_info[p_ptr->pcharacter].flags;
    u32b unq_bits = c_info[p_ptr->pcharacter].flags_u;
    int cand[64], n = 0;

    for (size_t idx = 0; idx < N_ELEMENTS(info_flags_desc) && n < 64; idx++) {
        const flag_name *d = &info_flags_desc[idx];
        if ((d->set == RHF && (rhf_bits & d->flag)) ||
            (d->set == UNQ && (unq_bits & d->flag))) {
            cand[n++] = (int)idx;
        }
    }

    // Each use has an independent 1-in-6 chance to reveal an active curse.
    bool show_curse = (n_active > 0) && one_in_(6);

    if (show_curse) {
        int pick = active_ids[rand_int(n_active)];
        curse_type *c = &cu_info[pick];
        cptr cname = ui_effect_text(cu_name + c->name);
        cptr cdesc = ui_effect_text(cu_text + c->text);
        cptr cpower = ui_effect_text(cu_text + c->power);

        strnfmt(s[i], sizeof(s[i]), ui_text("A shadow upon you: %s"), cname);
        strnfmt(t[i], sizeof(t[i]), "%s  %s", cdesc, cpower);
        good[i] = false;
        i++;
        CURSE_SEEN_SET(pick);
    }

    // Character traits are self-knowledge, so always show every active trait.
    for (int trait = 0; trait < n; trait++) {
        const flag_name *d = &info_flags_desc[cand[trait]];
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("Character trait"));
        cptr description = d->set == RHF && d->flag == RHF_KHELED_ZARAM
            ? ui_text("Item identification +30")
            : character_sheet_trait_description(d->name);
        strnfmt(t[i], sizeof(t[i]), "%s", description);
        good[i] = true;
        i++;
    }

    // Equipment-based traits
    if (f2 & TR2_TRAITOR) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("You feel doom hastening toward you."));
        strnfmt(t[i], sizeof(t[i]), "%s", ui_text("(you will be betrayed)"));
        good[i++] = false;
    }

    if (f3 & TR3_CHEAT_DEATH) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("You are protected from a killing blow."));
        good[i++] = true;
    }

    if (f3 & TR3_AVOID_TRAPS) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("Your feet do not trigger traps."));
        strnfmt(t[i], sizeof(t[i]), "%s", ui_text("(Webs, roosts and pits still affect you.)"));
        good[i++] = true;
    }

    if (medic > 0) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("You gain extra health from healing items."));
        strnfmt(t[i], sizeof(t[i]), "(%d%%)", 33 * medic);
        good[i++] = true;
    }

    if (f3 & TR3_STAND_FAST) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("Enemy abilities cannot move you."));
        good[i++] = true;
    }

    if (p_ptr->see_inv > 0) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("You can see invisible creatures."));
        good[i++] = true;
    }

    if (p_ptr->free_act > 0) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("You move freely."));
        good[i++] = true;
    }

    if (p_ptr->regenerate > 0) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("You regenerate quickly."));
        good[i++] = true;
    }

    {
        char resist_buf[200];
        char no_resist_buf[200];
        char vuln_buf[200];
        int res;

        if (p_ptr->depth == UTUMNO_DEPTH)
        {
            strnfmt(s[i], sizeof(s[i]), "%s",
                ui_text("Fire and cold resistance are reduced by 1 throughout this level."));
            good[i++] = false;
        }

        resist_buf[0] = '\0';
        no_resist_buf[0] = '\0';
        vuln_buf[0] = '\0';

        res = resist_fire();
        if (res > 1) {
            append_resist_entry(resist_buf, sizeof(resist_buf), "fire",
                res - 1);
        }
        else if (res < 1) {
            int tier = (-res) - 1;
            if (tier < 1)
                tier = 1;
            append_resist_entry(vuln_buf, sizeof(vuln_buf), "fire", tier);
        }
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "fire");

        res = resist_cold();
        if (res > 1) {
            append_resist_entry(resist_buf, sizeof(resist_buf), "cold",
                res - 1);
        }
        else if (res < 1) {
            int tier = (-res) - 1;
            if (tier < 1)
                tier = 1;
            append_resist_entry(vuln_buf, sizeof(vuln_buf), "cold", tier);
        }
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "cold");

        res = resist_pois();
        if (res > 1) {
            append_resist_entry(resist_buf, sizeof(resist_buf), "poison",
                res - 1);
        }
        else if (res < 1) {
            int tier = (-res) - 1;
            if (tier < 1)
                tier = 1;
            append_resist_entry(vuln_buf, sizeof(vuln_buf), "poison", tier);
        }
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "poison");

        res = p_ptr->resist_bleed;
        if (res > 0)
            append_resist_name(resist_buf, sizeof(resist_buf), "bleeding");
        else if (res < 0)
            append_resist_name(vuln_buf, sizeof(vuln_buf), "bleeding");
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "bleeding");

        res = p_ptr->resist_fear;
        if (res > 0)
            append_resist_name(resist_buf, sizeof(resist_buf), "fear");
        else if (res < 0)
            append_resist_name(vuln_buf, sizeof(vuln_buf), "fear");
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "fear");

        res = p_ptr->resist_blind;
        if (res > 0)
            append_resist_name(resist_buf, sizeof(resist_buf), "blindness");
        else if (res < 0)
            append_resist_name(vuln_buf, sizeof(vuln_buf), "blindness");
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "blindness");

        res = p_ptr->resist_confu;
        if (res > 0)
            append_resist_name(resist_buf, sizeof(resist_buf), "confusion");
        else if (res < 0)
            append_resist_name(vuln_buf, sizeof(vuln_buf), "confusion");
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "confusion");

        res = p_ptr->resist_stun;
        if (res > 0)
            append_resist_name(resist_buf, sizeof(resist_buf), "stunning");
        else if (res < 0)
            append_resist_name(vuln_buf, sizeof(vuln_buf), "stunning");
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "stunning");

        res = p_ptr->resist_hallu;
        if (res > 0)
            append_resist_name(resist_buf, sizeof(resist_buf), "hallucination");
        else if (res < 0)
            append_resist_name(vuln_buf, sizeof(vuln_buf), "hallucination");
        else
            append_resist_name(no_resist_buf, sizeof(no_resist_buf), "hallucination");

        if (resist_buf[0] != '\0') {
            strnfmt(s[i], 200, "You resist %s", resist_buf);
            t[i][0] = '\0';
            good[i] = true; i++;
        }

        if (vuln_buf[0] != '\0') {
            strnfmt(s[i], 200, "You are vulnerable to %s", vuln_buf);
            t[i][0] = '\0';
            good[i] = false; i++;
        }

        if (no_resist_buf[0] != '\0') {
            strnfmt(s[i], 200, "You do not resist %s", no_resist_buf);
            t[i][0] = '\0';
            good[i] = false; i++;
        }
    }

    // Player state information
    if (p_ptr->pspeed != 2) {
        strnfmt(s[i], sizeof(s[i]), "%s", p_ptr->pspeed < 2
            ? ui_text("You are moving slowly.") : ui_text("You are moving quickly."));
        strnfmt(t[i], sizeof(t[i]), "(%s %d)", ui_text("Speed"), p_ptr->pspeed);
        good[i++] = p_ptr->pspeed > 2;
    }

    if (p_ptr->stealth_mode) {
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("You are moving carefully."));
        strnfmt(t[i], sizeof(t[i]), "(+5 %s)", ui_text("Stealth"));
        good[i++] = true;
    }

    if (p_ptr->hunger < 0) {
        strnfmt(s[i], sizeof(s[i]), "%s", p_ptr->hunger < -1
            ? ui_text("You grow hungry very slowly.") : ui_text("You grow hungry slowly."));
        strnfmt(t[i], sizeof(t[i]), ui_text("(1/%d of the normal rate)"), int_exp(3, -p_ptr->hunger));
        good[i++] = true;
    } else if (p_ptr->hunger > 0) {
        strnfmt(s[i], sizeof(s[i]), "%s", p_ptr->hunger > 1
            ? ui_text("You feel an overwhelming hunger.") : ui_text("You feel an unnatural hunger."));
        strnfmt(t[i], sizeof(t[i]), ui_text("(%d times the normal rate)"), int_exp(3, p_ptr->hunger));
        good[i++] = false;
    }

    const struct { bool active; cptr label; } statuses[] = {
        {p_ptr->blind, "Blind"},
        {p_ptr->image, "Hallucinating"},
        {p_ptr->confused, "Confused"},
        {p_ptr->afraid, "Afraid"},
        {p_ptr->cut, "Bleeding"},
        {p_ptr->poisoned, "Poisoned"},
        {p_ptr->rage, "Rage"},
    };
    for (size_t idx = 0; idx < N_ELEMENTS(statuses); ++idx) {
        if (!statuses[idx].active) continue;
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text(statuses[idx].label));
        good[i++] = false;
    }

    if (p_ptr->stun) {
        strnfmt(s[i], sizeof(s[i]), "%s", p_ptr->stun >= 50
            ? ui_text("You are heavily stunned.") : ui_text("You are stunned."));
        strnfmt(t[i], sizeof(t[i]), ui_text("(-%d to all skills)"), p_ptr->stun < 50 ? 2 : 4);
        good[i++] = false;
    }

    const struct { bool active; cptr text; cptr stat; int bonus; } boosts[] = {
        {p_ptr->tmp_str, "You feel stronger.", "Strength", 3},
        {p_ptr->tmp_dex, "You feel more agile.", "Dexterity", 3},
        {p_ptr->tmp_con, "You feel more resilient.", "Constitution", 3},
        {p_ptr->tmp_gra, "You feel more attuned to the world.", "Grace", 3},
        {p_ptr->tmp_per, "You feel your perceptions sharpen.", "Perception", 10},
    };
    for (size_t idx = 0; idx < N_ELEMENTS(boosts); ++idx) {
        if (!boosts[idx].active) continue;
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text(boosts[idx].text));
        strnfmt(t[i], sizeof(t[i]), "(%+d %s)", boosts[idx].bonus, ui_text(boosts[idx].stat));
        good[i++] = true;
    }

    const struct { cptr name; int bonus; } equipment[] = {
        {"Strength", p_ptr->stat_equip_mod[A_STR]},
        {"Dexterity", p_ptr->stat_equip_mod[A_DEX]},
        {"Constitution", p_ptr->stat_equip_mod[A_CON]},
        {"Grace", p_ptr->stat_equip_mod[A_GRA]},
        {"Melee", mel}, {"Archery", arc}, {"Stealth", stl},
    };
    for (size_t idx = 0; idx < N_ELEMENTS(equipment); ++idx) {
        if (!equipment[idx].bonus) continue;
        strnfmt(s[i], sizeof(s[i]), "%s", ui_text("Equipment modifier"));
        strnfmt(t[i], sizeof(t[i]), "(%+d %s)", equipment[idx].bonus, ui_text(equipment[idx].name));
        good[i++] = equipment[idx].bonus > 0;
    }
    if (light) {
        strnfmt(s[i], sizeof(s[i]), "%s", light > 0
            ? ui_text("Your equipment glows with an inner light.")
            : ui_text("Your equipment radiates an unnatural darkness."));
        strnfmt(t[i], sizeof(t[i]), ui_text("(%+d light radius)"), light);
        good[i++] = light > 0;
    }

    // Analyze weapons and equipment for special properties
    analyze_weapon_properties(&i, s, t, good, identify, INVEN_WIELD, "Weapon");
    if (p_ptr->mds2 > 0) {
        analyze_weapon_properties(&i, s, t, good, identify, INVEN_ARM, "Off-hand");
    }
    analyze_weapon_properties(&i, s, t, good, identify, INVEN_BOW, "Bow");

    // Add abilities from equipment
    for (j = 0; j < S_MAX; j++) {
        for (k = 0; k < ABILITIES_MAX; k++) {
            if (p_ptr->have_ability[j][k] && !p_ptr->innate_ability[j][k]) {
                strnfmt(s[i], sizeof(s[i]), ui_text("Your equipment grants you the ability: %s"),
                        ability_display_name(&b_info[ability_index(j, k)]));
                t[i][0] = '\0'; // No detail text
                good[i] = true;
                i++;
            }
        }
    }

    // Display the information
    display_attributes(s, t, good, i);

    // Identify items that revealed information
    identify_revealed_items(identify);
    mem_free(lines);
}

// Helper function to analyze weapon properties
void analyze_weapon_properties(int* count, char s[][200], char t[][1024], bool good[],
                              bool identify[], int slot, const char* weapon_name)
{
    object_type* o_ptr = &inventory[slot];
    if (!o_ptr->k_idx || !player_equipment_slot_counts_as_equipped(slot))
        return;

    u32b f1, f2, f3, f4;
    object_flags4(o_ptr, &f1, &f2, &f3, &f4);
    int i = *count;

    /* The weapon label is independent of the effect sentence. In many
     * languages "bow" and "weapon" need different articles or verb forms. */
    cptr label = ui_text(weapon_name);
    if (f1 & (TR1_SHARPNESS | TR1_SHARPNESS2)) {
        strnfmt(s[i], sizeof(s[i]), "%s — %s", label, ui_text("Sharpness"));
        strnfmt(t[i], sizeof(t[i]), ui_text("(ignores %d%% of Protection)"),
            (f1 & TR1_SHARPNESS2) ? 100 : 50);
        good[i++] = true;
    }
    if (f1 & TR1_VAMPIRIC) {
        strnfmt(s[i], sizeof(s[i]), "%s — %s", label, ui_text("Vampiric"));
        strnfmt(t[i], sizeof(t[i]), ui_text("(+%d health per living enemy killed)"), 7);
        good[i++] = true;
    }
    if (f3 & TR3_ACCURATE) {
        strnfmt(s[i], sizeof(s[i]), "%s", label);
        strnfmt(t[i], sizeof(t[i]), "%s", slot == INVEN_BOW
            ? ui_text("It fires arrows with unerring precision (misses are rerolled).  ")
            : ui_text("It is unusually well balanced (misses are rerolled).  "));
        good[i++] = true;
    }
    if (f3 & TR3_CUMBERSOME) {
        strnfmt(s[i], sizeof(s[i]), "%s", label);
        strnfmt(t[i], sizeof(t[i]), "%s",
            ui_text("It is cumbersome (it does not score critical hits).  "));
        good[i++] = false;
    }

    static const struct { u32b flag; cptr name; } brands[] = {
        { TR1_BRAND_ELEC, "lightning brand" },
        { TR1_BRAND_FIRE, "fire brand" },
        { TR1_BRAND_COLD, "cold brand" },
        { TR1_BRAND_POIS, "poison brand" },
    };
    for (size_t j = 0; j < N_ELEMENTS(brands); ++j) {
        if (!(f1 & brands[j].flag)) continue;
        strnfmt(s[i], sizeof(s[i]), "%s — %s", label, ui_text(brands[j].name));
        /* Poison deals delayed damage after protection, not an extra die. */
        cptr effect = brands[j].flag == TR1_BRAND_POIS
            ? object_venom_description()
            : brands[j].flag == TR1_BRAND_ELEC
                ? ui_text("(+1 damage die unless resisted)")
                : ui_text("(+1 damage die, +2 against vulnerable foes, none if resisted)");
        strnfmt(t[i], sizeof(t[i]), "%s", effect);
        good[i++] = true;
    }

    static const struct { u32b f1, f4; cptr name; } slays[] = {
        { TR1_SLAY_ORC, 0, "orcs" },
        { TR1_SLAY_TROLL, 0, "trolls" },
        { TR1_SLAY_WOLF, 0, "wolves" },
        { TR1_SLAY_SPIDER, 0, "spiders" },
        { TR1_SLAY_RAUKO, 0, "raukar" },
        { TR1_SLAY_DRAGON, 0, "dragons" },
        { TR1_SLAY_UNDEAD, 0, "undead" },
        { 0, TR4_SLAY_SERPENT, "serpents" },
        { 0, TR4_SLAY_VAMPIRE, "vampires" },
        { 0, TR4_SLAY_HORROR, "horrors" },
        { 0, TR4_SLAY_CAT, "cats" },
        { 0, TR4_SLAY_GIANT, "giants" },
        { TR1_SLAY_MAN_OR_ELF, 0, "men" },
        { TR1_SLAY_MAN_OR_ELF, 0, "elves" },
    };
    for (size_t j = 0; j < N_ELEMENTS(slays); ++j) {
        if (!(f1 & slays[j].f1) && !(f4 & slays[j].f4)) continue;
        strnfmt(s[i], sizeof(s[i]), "%s — %s", label, ui_text(slays[j].name));
        strnfmt(t[i], sizeof(t[i]), "%s", ui_text("(+1 damage die)"));
        good[i++] = true;
    }
    if (i != *count) identify[slot] = true;
    *count = i;
}

// Helper function to display attributes with scrolling.
void display_attributes(char s[][200], char t[][1024], bool good[], int count)
{
    self_knowledge_capture capture;

    SDL_memset(&capture, 0, sizeof(capture));
    ui_menu_click_clear();
    ui_scroll_area_clear();

    sdl_push_description_overlay_main_anchor();

    if (!self_knowledge_capture_build(s, t, good, count, &capture))
    {
        sdl_pop_description_overlay_main_anchor();
        return;
    }

    if (self_knowledge_defer_display_depth > 0)
    {
        if (pending_self_knowledge_capture_active)
            self_knowledge_capture_free(&pending_self_knowledge_capture);
        pending_self_knowledge_capture = capture;
        pending_self_knowledge_capture_active = true;
        sdl_pop_description_overlay_main_anchor();
        ui_menu_click_clear();
        ui_scroll_area_clear();
        return;
    }

    character_icky++;
    self_knowledge_capture_view(&capture);
    character_icky--;

    sdl_pop_description_overlay_main_anchor();
    self_knowledge_capture_free(&capture);
    ui_menu_click_clear();
    ui_scroll_area_clear();
}

// Helper function to identify revealed items
void identify_revealed_items(bool identify[])
{
    for (int i = 0; i < INVEN_TOTAL; i++) {
        if (identify[i]) {
            object_type* o_ptr = &inventory[i];
            if (object_uses_smithing_difficulty(o_ptr))
            {
                player_mark_object_experienced(o_ptr);
                continue;
            }

            if (!object_known_p(o_ptr))
            {
                char o_short_name[80], o_full_name[80];

                object_desc(o_short_name, sizeof(o_short_name), o_ptr, false, 0);
                ident(o_ptr);
                object_desc(o_full_name, sizeof(o_full_name), o_ptr, true, 3);

                msg_format(
                    "You realize that your %s is %s.", o_short_name, o_full_name);
            }
        }
    }
}
