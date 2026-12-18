#include "angband.h"
#include "ui/ui-language.h"
#include "externs.h"
#include "log/log.h"
#include "player/killer.h"
#include "metarun.h"
#include "sdl-config.h"
#include "quest/quest-internal.h"
#include "fs/path.h"
#include "ui/story_font.h"
#include "ui/question.h"
#include "support/utf8.h"

/* Forward declarations for quest text helpers used before their definitions */
static cptr get_quest_title(int quest_idx);
cptr get_oath_name_from_id(byte oath_id);

/* Prepend a repeat-attempt context line when returning to a Valar quest under an oath */
cptr* prepend_repeat_context(int quest_idx, cptr* texts, int* count, bool is_completion)
{
    if (!texts || !count || quest_idx <= 0 || quest_idx >= z_info->quest_max) return texts;

    quest_type* q_ptr = &quest_info[quest_idx];
    if (!q_ptr || q_ptr->oath_id <= 0) return texts;
    if (!p_ptr || p_ptr->oath_type != q_ptr->oath_id || oath_invalid(q_ptr->oath_id)) return texts;

    u32b metarun_flag = get_metarun_quest_flag(quest_idx);
    int previous = metarun_flag ? metarun_quest_completion_count(metarun_flag) : 0;
    if (previous <= 0) return texts; /* First attempt - no alternate text */

    cptr quest_title = get_quest_title(quest_idx);
    cptr oath_name = get_oath_name_from_id(q_ptr->oath_id);

    char repeat_line[768];
    strnfmt(repeat_line, sizeof(repeat_line), "%s%s - %s (%s %d)",
        is_completion ? ui_text("Completed. ") : "", quest_title, oath_name,
        ui_text("Previously Completed in This Tale:"), previous);

    cptr* new_texts = mem_alloc_array(*count + 1, cptr);
    if (!new_texts) return texts;
    new_texts[0] = str_dup(repeat_line);
    for (int i = 0; i < *count; i++) new_texts[i + 1] = texts[i];
    mem_free_null(texts); /* free only the array container; strings move to new_texts */
    (*count)++;
    return new_texts;
}

/*
 * Get quest title from quest data
 */
static cptr get_quest_title(int quest_idx)
{
    log_trace("QUEST TITLE: quest_idx=%d, z_info->quest_max=%d", quest_idx, z_info ? z_info->quest_max : -1);

    if (!z_info || quest_idx <= 0 || quest_idx >= z_info->quest_max || !quest_info) {
        log_trace("QUEST TITLE: Invalid bounds check, returning Unknown Quest");
        return "Unknown Quest";
    }

    quest_type* q_ptr = &quest_info[quest_idx];
    if (!q_ptr) {
        log_trace("QUEST TITLE: q_ptr is NULL, returning Unknown Quest");
        return "Unknown Quest";
    }

    if (q_ptr->title_text && q_text) {
        log_trace("QUEST TITLE: Using title_text");
        return ui_story_text(q_text + q_ptr->title_text);
    }

    /* Fallback to quest name */
    if (q_ptr->name && quest_name_text) {
        log_trace("QUEST TITLE: Using quest name fallback");
        return ui_story_text(quest_name_text + q_ptr->name);
    }

    log_trace("QUEST TITLE: No valid text found, returning Unknown Quest");
    return "Unknown Quest";
}

/*
 * Get quest challenge description from quest data
 */
static cptr get_quest_challenge(int quest_idx)
{
    log_trace("QUEST CHALLENGE: quest_idx=%d, z_info->quest_max=%d", quest_idx, z_info ? z_info->quest_max : -1);

    if (!z_info || quest_idx <= 0 || quest_idx >= z_info->quest_max || !quest_info) {
        log_trace("QUEST CHALLENGE: Invalid bounds check, returning Unknown challenge");
        return "Unknown challenge";
    }

    quest_type* q_ptr = &quest_info[quest_idx];
    if (!q_ptr) {
        log_trace("QUEST CHALLENGE: q_ptr is NULL, returning Unknown challenge");
        return "Unknown challenge";
    }

    if (q_ptr->challenge_text && q_text) {
        log_trace("QUEST CHALLENGE: Using challenge_text");
        return ui_story_text(q_text + q_ptr->challenge_text);
    }

    log_trace("QUEST CHALLENGE: No valid text found, returning default");
    return ui_text("Unknown challenge");
}

/*
 * Get oath name from oath ID using oath_info data
 */
cptr get_oath_name_from_id(byte oath_id)
{
    static cptr fallback[] = {
        "", "Oath of Mercy", "Oath of Silence", "Oath of Iron",
        "Oath of the Smith", "Oath of Valour", "Oath of Light"
    };
    if (!oath_id) return ui_text("No oath");
    if (oath_info && oath_name_text && z_info && oath_id < z_info->oath_max
        && oath_info[oath_id].name)
        return ui_story_text(oath_name_text + oath_info[oath_id].name);
    return oath_id < N_ELEMENTS(fallback)
        ? ui_story_text(fallback[oath_id]) : ui_text("Unknown oath");
}

/*
 * Display wrapped text for quest status - simple word wrapping
 */
void display_wrapped_text(int col, int *row, cptr text, byte color, int max_width)
{
    char line_buf[256];
    int line_pos = 0;
    int effective_width = max_width - col - 4; /* Leave margin for indentation */
    int text_len = strlen(text);
    int word_start = 0;
    int i = 0;
    int loop_count = 0; /* Safety counter for this function call */

    if (effective_width < 20) effective_width = 20; /* Minimum width */

    line_buf[0] = '\0';

    while (i <= text_len) {
        /* Safety check to prevent infinite loop */
        loop_count++;
        if (loop_count > 1000) {
            log_warn("display_wrapped_text: safety break, possible infinite loop (text_len=%d, i=%d)", text_len, i);
            break;
        }

        /* End of string or found a space */
        if (i == text_len || text[i] == ' ') {
            /* Extract the current word */
            int word_len = i - word_start;
            char word[128];

            if (word_len > 0 && word_len < (int)sizeof(word)) {
                /* Copy the word manually to avoid buffer issues */
                int copy_len = word_len;
                if (copy_len >= (int)sizeof(word)) copy_len = (int)sizeof(word) - 1;

                /* Manual copy to avoid strncpy issues */
                int j;
                for (j = 0; j < copy_len; j++) {
                    word[j] = text[word_start + j];
                }
                word[copy_len] = '\0';

                /* Check if adding this word would exceed the line width */
                int new_line_len = line_pos + (line_pos > 0 ? 1 : 0) + copy_len;

                if (new_line_len > effective_width && line_pos > 0) {
                    /* Output current line and start new line with this word */
                    Term_putstr(col + 2, (*row)++, -1, color, line_buf);

                    /* Check if the word itself is too long for a line */
                    if (copy_len > effective_width) {
                        /* Break the word across multiple lines */
                        int word_pos = 0;
                        while (word_pos < copy_len) {
                            int chunk_len = effective_width;
                            if (word_pos + chunk_len > copy_len) {
                                chunk_len = copy_len - word_pos;
                            }

                            /* Extract chunk of the word */
                            char chunk[256];
                            int k;
                            for (k = 0; k < chunk_len && word_pos + k < copy_len; k++) {
                                chunk[k] = word[word_pos + k];
                            }
                            chunk[k] = '\0';

                            /* Output this chunk */
                            Term_putstr(col + 2, (*row)++, -1, color, chunk);
                            word_pos += chunk_len;
                        }

                        /* Reset line buffer */
                        line_buf[0] = '\0';
                        line_pos = 0;
                    } else {
                        /* Word fits on a new line */
                        SDL_strlcpy(line_buf, word, sizeof(line_buf));
                        line_pos = copy_len;
                    }
                } else {
                    /* Add word to current line */
                    if (line_pos > 0) {
                        SDL_strlcat(line_buf, " ", sizeof(line_buf));
                        line_pos++;
                    }
                    SDL_strlcat(line_buf, word, sizeof(line_buf));
                    line_pos += copy_len;
                }
            }

            /* Skip spaces and move to next word */
            while (i < text_len && text[i] == ' ') {
                i++;
            }
            word_start = i;
        } else {
            i++;
        }
    }

    /* Output any remaining text in the buffer */
    if (line_pos > 0) {
        Term_putstr(col + 2, (*row)++, -1, color, line_buf);
    }
}

static bool quest_status_tabs_focus = false;
static int quest_status_content_col = 0;

static bool hint_quest_tab_key(char ch)
{
    return (ch == '\t');
}

static bool quest_status_handle_body_navigation(char ch)
{
    /* SDL normalizes Page Up/Down and Home/End to diagonal keypad keys.
     * Handle them before horizontal tab navigation can change chapters. */
    if (ch == '1' || ch == '3' || ch == '7' || ch == '9')
    {
        quest_status_tabs_focus = false;
        (void)sdl_hint_quest_menu_scroll((ch == '1' || ch == '3') ? 1 : -1,
            true);
        return true;
    }
    if (quest_status_tabs_focus)
        return false;
    if (ch == '2')
    {
        (void)sdl_hint_quest_menu_scroll(1, false);
        return true;
    }
    if (ch == '8')
    {
        if (!sdl_hint_quest_menu_scroll(-1, false))
            quest_status_tabs_focus = true;
        return true;
    }
    /* Horizontal directions belong to the tabs once Up returns focus there. */
    return ch == '4' || ch == '6';
}

static bool hint_quest_handle_tab_navigation(char ch, bool* tabs_focus,
    bool can_focus_tabs, hint_quest_page* next_page)
{
    int d = target_dir(ch);

    if (!tabs_focus || !next_page)
        return false;

    if (!*tabs_focus)
    {
        if (can_focus_tabs && d && !ddx[d] && (ddy[d] < 0))
        {
            *tabs_focus = true;
            return true;
        }

        return false;
    }

    if (d)
    {
        if (ddx[d])
        {
            *next_page = (ddx[d] < 0)
                ? HINT_QUEST_PAGE_HINTS : HINT_QUEST_PAGE_THRALLS;
            return true;
        }
        if (ddy[d] > 0)
        {
            *tabs_focus = false;
            return true;
        }
        if (ddy[d] < 0)
            return true;
    }

    return false;
}

static void quest_status_reset_page(int col, int *row)
{
    quest_status_content_col = col;
    ui_menu_click_begin();
    ui_menu_click_set_hover_enabled(true);
    ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);
    sdl_hint_quest_menu_begin(HINT_QUEST_PAGE_QUESTS,
        ui_text("Hints & Quests"), ui_text("Quest Status"), true, false, 0);
    if (row)
        *row = 0;
}

static void quest_status_put_line(int col, int hgt, int *row, byte color, cptr text)
{
    int indent = MAX(0, (col - quest_status_content_col) / 2);

    (void)hgt;
    sdl_hint_quest_menu_add_block(text ? ui_text(text) : "", color, indent, 0);
    if (row)
        (*row)++;
}

static void quest_status_put_wrapped(int col, int wid, int hgt, int *row,
    byte color, cptr text)
{
    int indent = MAX(0, (col - quest_status_content_col) / 2);

    (void)wid;
    (void)hgt;
    sdl_hint_quest_menu_add_block(text ? ui_text(text) : "", color, indent, 0);
    if (row)
        (*row)++;
}

static void quest_status_put_main_step(int col, int hgt, int *row,
    cptr text, bool complete, bool current)
{
    char line[160];
    byte color = TERM_SLATE;

    if (complete)
        color = TERM_L_GREEN;
    else if (current)
        color = TERM_WHITE;

    strnfmt(line, sizeof(line), "%s %s",
        complete ? ui_text("[done]") : (current ? ">" : "[ ]"), ui_text(text));
    quest_status_put_line(col, hgt, row, color, line);
}

static void quest_status_put_main_quest(int col, int wid, int hgt, int *row)
{
    char objective[160];
    bool escaped = p_ptr->escaped != 0;
    bool has_silmaril = escaped || (silmarils_possessed() > 0);
    bool found_throne = has_silmaril || p_ptr->morgoth_hall_entered;
    bool reached_morgoth = found_throne
        || (p_ptr->max_depth >= MORGOTH_DEPTH)
        || (p_ptr->depth >= MORGOTH_DEPTH);

    quest_status_put_line(col, hgt, row, TERM_ORANGE,
        "Main Quest: The Silmaril");

    if (!reached_morgoth)
    {
        strnfmt(objective, sizeof(objective),
            ui_text("Current objective: Reach Morgoth's level at %d ft."),
            MORGOTH_DEPTH * 50);
    }
    else if (!found_throne)
    {
        SDL_strlcpy(objective,
            "Current objective: Find Morgoth's throne room.",
            sizeof(objective));
    }
    else if (!has_silmaril)
    {
        SDL_strlcpy(objective,
            "Current objective: Steal a Silmaril from the Iron Crown.",
            sizeof(objective));
    }
    else if (!escaped)
    {
        SDL_strlcpy(objective,
            "Current objective: Escape Angband with the Silmaril.",
            sizeof(objective));
    }
    else
    {
        SDL_strlcpy(objective,
            "Complete - You escaped Angband with a Silmaril.",
            sizeof(objective));
    }

    quest_status_put_wrapped(col, wid, hgt, row,
        escaped ? TERM_L_GREEN : TERM_WHITE, objective);
    quest_status_put_main_step(col + 2, hgt, row,
        "Reach Morgoth's level.", reached_morgoth, !reached_morgoth);
    quest_status_put_main_step(col + 2, hgt, row,
        "Find Morgoth's throne room.", found_throne,
        reached_morgoth && !found_throne);
    quest_status_put_main_step(col + 2, hgt, row,
        "Steal a Silmaril from the Iron Crown.", has_silmaril,
        found_throne && !has_silmaril);
    quest_status_put_main_step(col + 2, hgt, row,
        "Escape Angband with the Silmaril.", escaped,
        has_silmaril && !escaped);
    quest_status_put_line(col, hgt, row, TERM_WHITE, "");
}

static cptr get_quest_reward_text(int quest_idx);

/* A translated paragraph can put either token first and can be longer
 * than the English source. Never treat a player-facing name as a format. */
static cptr process_quest_placeholders(cptr text, int quest_idx)
{
    static char expanded[2048];
    if (!text || quest_idx != QUEST_ID_TULKAS)
        return text ? text : "";
    if (!strstr(text, "[monster name]") && !strstr(text, "[artifact name]"))
        return text;

    cptr target = ui_text("the named foe");
    cptr prize = ui_text("the promised artefact");
    if (p_ptr && z_info && p_ptr->tulkas_target_r_idx > 0
        && p_ptr->tulkas_target_r_idx < z_info->r_max && r_info && r_name)
        target = monster_display_name(p_ptr->tulkas_target_r_idx);
    if (strstr(text, "[artifact name]") && p_ptr && z_info
        && p_ptr->tulkas_prize_a_idx > 0 && p_ptr->tulkas_prize_a_idx < z_info->art_max)
        prize = get_quest_reward_text(QUEST_ID_TULKAS);

    size_t used = 0;
    while (*text && used + 1 < sizeof(expanded)) {
        cptr part;
        size_t bytes;
        if (prefix(text, "[monster name]")) {
            part = target;
            bytes = strlen(part);
            text += strlen("[monster name]");
        } else if (prefix(text, "[artifact name]")) {
            part = prize;
            bytes = strlen(part);
            text += strlen("[artifact name]");
        } else {
            part = text;
            bytes = 1 + strcspn(text + 1, "[");
            text += bytes;
        }
        if (bytes >= sizeof(expanded) - used) {
            bytes = utf8_safe_prefix_len(part, (int)(sizeof(expanded) - used - 1));
            memcpy(expanded + used, part, bytes);
            used += bytes;
            break;
        }
        memcpy(expanded + used, part, bytes);
        used += bytes;
    }
    expanded[used] = '\0';
    return expanded;
}

void quest_story_replace_tulkas(cptr* texts, int count)
{
    for (int i = 0; texts && i < count; ++i) {
        if (!texts[i]) continue;
        cptr expanded = process_quest_placeholders(texts[i], QUEST_ID_TULKAS);
        if (expanded == texts[i]) continue;
        char* copy = str_dup(expanded);
        if (!copy) continue;
        str_free((char*)texts[i]);
        texts[i] = copy;
    }
}

/*
 * Get quest reward description for status display using actual quest data
 */
static cptr get_quest_reward_text(int quest_idx)
{
    static char reward_buf[768];
    char temp_buf[256];

    if (quest_idx <= 0 || quest_idx >= z_info->quest_max) return ui_text("Unknown reward");

    quest_type* q_ptr = &quest_info[quest_idx];
    reward_buf[0] = '\0';

    /* Handle special Tulkas artifact reward */
    if (quest_idx == QUEST_ID_TULKAS && p_ptr->tulkas_prize_a_idx > 0 && p_ptr->tulkas_prize_a_idx < z_info->art_max) {
        artefact_type* a_ptr = &a_info[p_ptr->tulkas_prize_a_idx];
        if (a_ptr->name[0] != '\0') {
            /* Create a temporary object to get proper description */
            object_type temp_obj;
            object_wipe(&temp_obj);

            /* Set up the object as the artifact */
            s16b k_idx = lookup_kind(a_ptr->tval, a_ptr->sval);
            if (k_idx > 0) {
                u64b saved_rng = Rand_state_export();
                object_prep(&temp_obj, k_idx);
                temp_obj.name1 = p_ptr->tulkas_prize_a_idx;
                temp_obj.ident |= IDENT_KNOWN;

                /* Get the full artifact description */
                object_desc_display(reward_buf, sizeof(reward_buf), &temp_obj, true, 0);
                Rand_state_pop(saved_rng);
                return reward_buf;
            } else {
                SDL_strlcpy(reward_buf, a_ptr->name, sizeof(reward_buf));
                return reward_buf;
            }
        }
    }

    /* Varda reward description */
    if (quest_idx == QUEST_ID_VARDA) {
        if (p_ptr->varda_quest == VARDA_QUEST_REWARDED)
            return ui_text("Quest experience and the Oath of Light");
        SDL_strlcpy(reward_buf, ui_text("Choose one radiant artefact and unlock the Oath of Light (+1 light radius)"), sizeof(reward_buf));
        return reward_buf;
    }

    /* Build reward description from quest data */
    bool has_rewards = false;

    for (int stat = 0; stat < A_MAX; ++stat) {
        if (!q_ptr->stat_bonuses[stat]) continue;
        if (has_rewards) SDL_strlcat(reward_buf, " | ", sizeof(reward_buf));
        strnfmt(temp_buf, sizeof(temp_buf), "%+d %s", q_ptr->stat_bonuses[stat],
            ui_text(stat_names_full[stat]));
        SDL_strlcat(reward_buf, temp_buf, sizeof(reward_buf));
        has_rewards = true;
    }

    if (q_ptr->skill_bonus && q_ptr->skill_type < S_MAX) {
        if (has_rewards) SDL_strlcat(reward_buf, " | ", sizeof(reward_buf));
        strnfmt(temp_buf, sizeof(temp_buf), "%+d %s", q_ptr->skill_bonus,
            ui_text(skill_names_full[q_ptr->skill_type]));
        SDL_strlcat(reward_buf, temp_buf, sizeof(reward_buf));
        has_rewards = true;
    }

    /* Check special abilities */
    if (q_ptr->ability_type && q_ptr->ability_id < ABILITIES_MAX) {
        if (has_rewards) SDL_strlcat(reward_buf, " | ", sizeof(reward_buf));
        has_rewards = true;

        /* Get ability name from ability database */
        cptr ability_name = ui_text("Special ability");
        if (q_ptr->ability_type == S_SPC) { /* Special abilities type */
            /* Use ability_index to find the ability and get its name */
            int idx = ability_index(S_SPC, q_ptr->ability_id);
            if (idx >= 0 && idx < z_info->b_max) {
                ability_type* b_ptr = &b_info[idx];
                if (b_ptr->name) {
                    ability_name = ability_display_name(b_ptr);
                }
            }
        }

        SDL_strlcat(reward_buf, ability_name, sizeof(reward_buf));
    }

    /* Check oath association */
    if (q_ptr->oath_id) {
        if (has_rewards) SDL_strlcat(reward_buf, " | ", sizeof(reward_buf));
        has_rewards = true;
        SDL_strlcat(reward_buf, get_oath_name_from_id(q_ptr->oath_id), sizeof(reward_buf));
    }

    if (!has_rewards) {
        SDL_strlcpy(reward_buf, ui_text("Unknown reward"), sizeof(reward_buf));
    }

    return reward_buf;
}

/* Concise objectives live beside the normal quest template, while rewards are
 * derived from the same data that actually grants them. */
static cptr quest_minimum_objective(int quest_idx, char* out, size_t size)
{
    static bool attempted;
    static char* catalog;
    char path[1024];
    size_t length = 0;
    cptr line;

    if (!out || !size) return "";
    out[0] = '\0';
    if (!attempted)
    {
        attempted = true;
        if (ANGBAND_DIR_EDIT && path_build(path, sizeof(path), ANGBAND_DIR_EDIT,
                "quest-minimum.txt"))
            catalog = SDL_LoadFile(path, &length);
        if (!catalog)
            log_warn("Minimum quest text unavailable; using the normal objective");
    }
    line = catalog;
    while (line && *line)
    {
        cptr end = strchr(line, '\n');
        char* after;
        long id;
        if (!end) end = line + strlen(line);
        if (line[0] == 'Q' && line + 2 < end && line[1] == ':')
        {
            id = strtol(line + 2, &after, 10);
            if (after > line + 2 && after < end && *after == ':'
                && id == quest_idx)
            {
                size_t n = (size_t)(end - after - 1);
                while (n && (after[n] == '\r' || after[n] == ' ')) n--;
                n = MIN(n, size - 1);
                memcpy(out, after + 1, n);
                out[n] = '\0';
                break;
            }
        }
        line = *end ? end + 1 : end;
    }
    if (!out[0]) {
        SDL_utf8strlcpy(out, get_quest_challenge(quest_idx), size);
    } else {
        cptr translated = ui_story_text(out);
        if (translated != out) SDL_utf8strlcpy(out, translated, size);
    }

    if (quest_idx == QUEST_ID_TULKAS)
    {
        if (p_ptr && p_ptr->tulkas_target_r_idx > 0 && z_info
            && p_ptr->tulkas_target_r_idx < z_info->r_max && r_info && r_name)
        {
            cptr expanded = process_quest_placeholders(out, quest_idx);
            if (expanded != out) SDL_utf8strlcpy(out, expanded, size);
        }
        else
        {
            SDL_utf8strlcpy(out, ui_story_text("Defeat the named target and return to Tulkas."), size);
        }
    }
    return out;
}

static void quest_minimum_reward_add(char* out, size_t size, cptr text)
{
    if (!text || !text[0]) return;
    if (out[0]) SDL_strlcat(out, ", ", size);
    SDL_strlcat(out, text, size);
}

static void quest_minimum_reward(int quest_idx, char* out, size_t size)
{
    static cptr stat_names[] = {"Str", "Dex", "Con", "Gra"};
    const quest_type* quest;
    char part[320];

    if (!out || !size) return;
    out[0] = '\0';
    if (!z_info || !quest_info || quest_idx <= 0 || quest_idx >= z_info->quest_max)
    {
        SDL_utf8strlcpy(out, ui_text("unknown"), size);
        return;
    }
    quest = &quest_info[quest_idx];
    if (quest_idx == QUEST_ID_TULKAS && (!p_ptr
        || p_ptr->tulkas_quest != TULKAS_QUEST_REWARDED
        || p_ptr->tulkas_prize_a_idx > 0))
    {
        cptr prize = (p_ptr && p_ptr->tulkas_prize_a_idx > 0
            && p_ptr->tulkas_prize_a_idx < z_info->art_max)
            ? get_quest_reward_text(quest_idx) : "an artefact";
        quest_minimum_reward_add(out, size, ui_text(prize));
    }
    if (quest_idx == QUEST_ID_VARDA && (!p_ptr
        || p_ptr->varda_quest != VARDA_QUEST_REWARDED))
        quest_minimum_reward_add(out, size, ui_text("choose a radiant artefact"));
    for (int i = 0; i < A_MAX; i++)
        if (quest->stat_bonuses[i])
        {
            strnfmt(part, sizeof(part), ui_text("+%d %s (up to cap)"),
                quest->stat_bonuses[i], ui_text(stat_names[i]));
            quest_minimum_reward_add(out, size, part);
        }
    if (quest->skill_bonus && quest->skill_type < S_MAX)
    {
        strnfmt(part, sizeof(part), "+%d %s", quest->skill_bonus,
            ui_text(skill_names_full[quest->skill_type]));
        quest_minimum_reward_add(out, size, part);
    }
    if (quest->ability_type == S_SPC && quest->ability_id < ABILITIES_MAX
        && b_info && b_name)
    {
        int index = ability_index(S_SPC, quest->ability_id);
        if (index >= 0 && index < z_info->b_max && b_info[index].name)
            quest_minimum_reward_add(out, size, ability_display_name(&b_info[index]));
    }
    if (quest->oath_id && oath_info && oath_name_text
        && quest->oath_id < z_info->oath_max)
    {
        strnfmt(part, sizeof(part), ui_text("unlock %s for future characters"),
            get_oath_name_from_id(quest->oath_id));
        quest_minimum_reward_add(out, size, part);
    }
    strnfmt(part, sizeof(part), ui_text("%d XP"), QUEST_COMPLETION_EXP);
    quest_minimum_reward_add(out, size, part);
}

void quest_minimum_summary(int quest_idx, bool complete, char* out, size_t size)
{
    char objective[768], reward[768];
    u64b saved_rng;
    if (!out || !size) return;
    if (!z_info || !quest_info || quest_idx <= 0 || quest_idx >= z_info->quest_max)
    {
        out[0] = '\0';
        return;
    }
    /* Artefact name previews call object_prep(), which rolls cosmetic data and
     * weight. A read-only quest summary must not advance the gameplay RNG. */
    saved_rng = Rand_state_export();
    quest_minimum_objective(quest_idx, objective, sizeof(objective));
    quest_minimum_reward(quest_idx, reward, sizeof(reward));
    strnfmt(out, size, ui_text("%sObjective: %s  Reward: %s."),
        complete ? ui_text("Completed. ") : "", ui_text(objective), reward);
    Rand_state_pop(saved_rng);
}

/*
 * Free quest text array returned by extract functions
 */
void free_quest_texts(cptr* texts, int count)
{
    if (!texts) return;

    if (count < 0) count = 0;
    if (count > 50) count = 50; /* hard cap safety */

    for (int i = 0; i < count; i++) {
        if (texts[i]) {
            str_free((char*)texts[i]);
        }
    }

    mem_free_null(texts);
}

/* The compact journal keeps progress and failure states visible alongside the
 * objective/reward brief, rather than losing the useful parts of the journal. */
static int quest_minimum_state(int quest_idx)
{
    if (!p_ptr) return 0;
    switch (quest_idx)
    {
    case QUEST_ID_TULKAS: return p_ptr->tulkas_quest;
    case QUEST_ID_AULE: return p_ptr->aule_quest;
    case QUEST_ID_MANDOS: return p_ptr->mandos_quest;
    case QUEST_ID_NIENA: return p_ptr->niena_quest;
    case QUEST_ID_OROME: return p_ptr->orome_quest;
    case QUEST_ID_VARDA: return p_ptr->varda_quest;
    default: return 0;
    }
}

static bool quest_minimum_failed(int quest_idx, int state)
{
    return (quest_idx == QUEST_ID_AULE && state == AULE_QUEST_FAILED)
        || (quest_idx == QUEST_ID_NIENA && state == NIENA_QUEST_FAILED)
        || (quest_idx == QUEST_ID_VARDA && state == VARDA_QUEST_FAILED);
}

static bool quest_minimum_completed(int quest_idx, int state)
{
    if (quest_minimum_failed(quest_idx, state)) return false;
    if (quest_idx == QUEST_ID_AULE)
        return state == AULE_QUEST_SUCCESS || state == AULE_QUEST_REWARDED;
    return state == 3 || state == 4;
}

static bool quest_minimum_rewarded(int quest_idx, int state)
{
    return quest_idx == QUEST_ID_AULE ? state == AULE_QUEST_REWARDED
        : state == 4;
}

static cptr quest_minimum_name(int quest_idx)
{
    if (z_info && quest_info && quest_name_text && quest_idx > 0
        && quest_idx < z_info->quest_max && quest_info[quest_idx].name)
        return ui_story_text(quest_name_text + quest_info[quest_idx].name);
    return ui_text("Quest");
}

static bool quest_status_put_minimum(int col, int wid, int hgt, int* row)
{
    bool any = false;
    bool escaped = p_ptr->escaped != 0;
    bool sil = escaped || silmarils_possessed() > 0;
    bool throne = sil || p_ptr->morgoth_hall_entered;
    bool depth = throne || p_ptr->max_depth >= MORGOTH_DEPTH
        || p_ptr->depth >= MORGOTH_DEPTH;
    cptr main_objective = !depth ? "Reach Morgoth's level"
        : !throne ? "Find Morgoth's throne room"
        : !sil ? "Take a Silmaril from the Iron Crown"
        : !escaped ? "Escape Angband with a Silmaril"
        : "Escaped with a Silmaril";
    char line[768];

    quest_status_put_line(col, hgt, row, TERM_ORANGE, "Main Quest: The Silmaril");
    strnfmt(line, sizeof(line), ui_text("Objective: %s. Reward: a Silmaril and victory."),
        ui_text(main_objective));
    quest_status_put_wrapped(col, wid, hgt, row, TERM_WHITE, line);
    quest_status_put_line(col, hgt, row, TERM_WHITE, "");

    for (int id = QUEST_ID_TULKAS; id <= QUEST_ID_VARDA; id++)
    {
        int state = quest_minimum_state(id);
        bool failed, completed, rewarded;
        cptr status;
        if (state <= 1 || !z_info || id >= z_info->quest_max) continue;
        any = true;
        failed = quest_minimum_failed(id, state);
        completed = quest_minimum_completed(id, state);
        rewarded = quest_minimum_rewarded(id, state) && !failed;
        status = failed ? "Failed" : rewarded ? "Reward claimed"
            : completed ? "Complete; return for reward" : ui_story_text("Active");
        strnfmt(line, sizeof(line), "%s - %s", quest_minimum_name(id), ui_text(status));
        quest_status_put_line(col, hgt, row, failed ? TERM_RED
            : completed ? TERM_L_GREEN : TERM_YELLOW, line);
        quest_minimum_summary(id, false, line, sizeof(line));
        quest_status_put_wrapped(col, wid, hgt, row, TERM_WHITE, line);
        if (id == QUEST_ID_NIENA
            && (state == NIENA_QUEST_ACTIVE || state == NIENA_QUEST_FAILED))
        {
            strnfmt(line, sizeof(line), ui_text("Seen: %d; killed: %d."),
                p_ptr->niena_monsters_seen, p_ptr->niena_monsters_killed);
            quest_status_put_line(col, hgt, row, TERM_SLATE, line);
        }
        if (id == QUEST_ID_OROME && state == OROME_QUEST_ACTIVE)
        {
            strnfmt(line, sizeof(line), ui_text("Wolves %d/100; spiders %d/80; serpents %d/60; vampires %d/30."),
                p_ptr->orome_wolves_killed, p_ptr->orome_spiders_killed,
                p_ptr->orome_serpents_killed, p_ptr->orome_vampires_killed);
            quest_status_put_wrapped(col, wid, hgt, row, TERM_SLATE, line);
        }
        if (id == QUEST_ID_VARDA && state == VARDA_QUEST_ACTIVE
            && varda_quest_bastion_level_active())
            quest_status_put_wrapped(col, wid, hgt, row, TERM_ORANGE,
                "Duruin's Bastion is on this level; do not leave before defeating him.");
        quest_status_put_line(col, hgt, row, TERM_WHITE, "");
    }
    if (!any)
        quest_status_put_line(col, hgt, row, TERM_SLATE,
            "No active or completed side quests this run.");
    if (z_info && quest_info)
    {
        bool heading = false;
        for (int id = QUEST_ID_TULKAS; id <= QUEST_ID_VARDA && id < z_info->quest_max; id++)
        {
            u32b flag = get_metarun_quest_flag(id);
            int previous = flag ? metarun_quest_completion_count(flag) : 0;
            if (!previous || quest_minimum_rewarded(id, quest_minimum_state(id)))
                continue;
            if (!heading)
            {
                quest_status_put_line(col, hgt, row, TERM_SLATE, "Earlier Tale completions:");
                heading = true;
            }
            strnfmt(line, sizeof(line), "%s: %d", quest_minimum_name(id), previous);
            quest_status_put_line(col, hgt, row, TERM_SLATE, line);
        }
    }
    return any;
}

static void quest_status_show_story(void)
{
    ui_question_option choices[6];
    int ids[6], count = 0, selected, quest_idx, phase, text_count = 0;
    cptr* texts;
    const ui_question_option phases[] = {
        {'i', "Introduction", TERM_WHITE, false},
        {'c', "Completion", TERM_WHITE, false}
    };
    ui_question_option available_phases[2];

    for (int id = QUEST_ID_TULKAS; id <= QUEST_ID_VARDA; id++)
    {
        if (quest_minimum_state(id) <= 1 || !z_info || id >= z_info->quest_max)
            continue;
        ids[count] = id;
        choices[count] = (ui_question_option){(char)('a' + count),
            quest_minimum_name(id), TERM_WHITE, false};
        count++;
    }
    if (!count) return;
    selected = ui_question_ask_overlay("Quest stories", "Choose a quest.",
        choices, count, UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL, 0);
    if (selected < 0 || selected >= count) return;
    quest_idx = ids[selected];
    available_phases[0] = phases[0];
    available_phases[1] = phases[1];
    available_phases[1].disabled = !quest_minimum_completed(quest_idx,
        quest_minimum_state(quest_idx));
    phase = ui_question_ask_overlay(quest_minimum_name(quest_idx),
        "Choose which story to read.", available_phases, 2,
        UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL, 0);
    if (phase < 0 || phase > 1 || (phase == 1 && available_phases[1].disabled))
        return;
    texts = phase == 0 ? extract_quest_init_texts(quest_idx, &text_count)
                       : extract_quest_completion_texts(quest_idx, &text_count);
    if (!texts || !text_count)
    {
        if (texts) free_quest_texts(texts, text_count);
        msg_print("The quest story is unavailable.");
        return;
    }
    if (quest_idx == QUEST_ID_TULKAS)
        quest_story_replace_tulkas(texts, text_count);
    quest_typewriter_menu(quest_minimum_name(quest_idx), texts, text_count,
        TERM_WHITE, TERM_WHITE);
    free_quest_texts(texts, text_count);
}

#define QUEST_STATUS_CLICK_STORY (-20106)

/*
 * Show quest status for current metarun - only active and completed quests
 * Now uses quest.txt data instead of hardcoded values
 */
hint_quest_page do_cmd_quest_status_page(void)
{
    char buf[1024];
    int row = 0;
    int col = 0;
    bool any_quests = false;
    bool show_story = false;
    int wid = 0;
    int hgt = 0;
    hint_quest_page next_page = HINT_QUEST_PAGE_EXIT;

    log_trace("QUEST STATUS: SDL book page opened");

    /* Safety check: ensure we have a valid player and metarun */
    if (!p_ptr) {
        log_trace("QUEST STATUS: No player data available");
        msg_print("No character data available.");
        return HINT_QUEST_PAGE_EXIT;
    }

    log_trace("QUEST STATUS: Player exists, quest states - Tulkas: %d, Aulë: %d, Mandos: %d",
              p_ptr->tulkas_quest, p_ptr->aule_quest, p_ptr->mandos_quest);

    quest_status_tabs_focus = true;
    quest_status_reset_page(col, &row);

    if (minimum_text_mode)
    {
        any_quests = quest_status_put_minimum(col, wid, hgt, &row);
        goto quest_status_finish;
    }

    /* The purpose of every run remains visible even before a side quest is
     * discovered.  Existing endgame state supplies each milestone. */
    quest_status_put_main_quest(col, wid, hgt, &row);

    /* Check Tulkas quest */
    if (p_ptr->tulkas_quest > TULKAS_QUEST_GIVER_PRESENT) {
        any_quests = true;
        cptr tulkas_status;
        byte color;

        log_trace("QUEST STATUS: Getting title and challenge for Tulkas quest");
        cptr quest_title = get_quest_title(QUEST_ID_TULKAS);
        cptr quest_challenge = get_quest_challenge(QUEST_ID_TULKAS);
        log_trace("QUEST STATUS: Got title='%s', challenge='%s'", quest_title ? quest_title : "NULL", quest_challenge ? quest_challenge : "NULL");

        if (!quest_title) quest_title = "Tulkas Quest";
        if (!quest_challenge) quest_challenge = "Unknown challenge";

        quest_status_put_line(col, hgt, &row, TERM_YELLOW, quest_title);

        switch (p_ptr->tulkas_quest) {
            case TULKAS_QUEST_GIVER_PRESENT:
                log_trace("QUEST STATUS: Tulkas GIVER_PRESENT case");
                tulkas_status = "Available - Tulkas awaits";
                color = TERM_L_BLUE;
                quest_status_put_line(col + 2, hgt, &row, color, tulkas_status);
                {
                    log_trace("QUEST STATUS: About to call process_quest_placeholders");
                    cptr processed_challenge = process_quest_placeholders(quest_challenge, QUEST_ID_TULKAS);
                    log_trace("QUEST STATUS: process_quest_placeholders returned: '%s'", processed_challenge ? processed_challenge : "NULL");
                    quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, processed_challenge);
                }
                log_trace("QUEST STATUS: Calling get_quest_reward_text for TULKAS (GIVER_PRESENT)");
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_TULKAS));
                log_trace("QUEST STATUS: Reward text result: '%s'", buf);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case TULKAS_QUEST_ACTIVE:
                log_trace("QUEST STATUS: Tulkas ACTIVE case");
                {
                    /* Use processed challenge text instead of hardcoded status */
                    log_trace("QUEST STATUS: About to call process_quest_placeholders for ACTIVE");
                    cptr processed_challenge = process_quest_placeholders(quest_challenge, QUEST_ID_TULKAS);
                    log_trace("QUEST STATUS: process_quest_placeholders returned: '%s'", processed_challenge ? processed_challenge : "NULL");
                    quest_status_put_wrapped(col, wid, hgt, &row, TERM_WHITE, processed_challenge);
                    strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_TULKAS));
                    quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                    break;
                }
            case TULKAS_QUEST_COMPLETE:
                log_trace("QUEST STATUS: Tulkas COMPLETE case");
                tulkas_status = "Complete - Return for reward";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, tulkas_status);
                break;
            case TULKAS_QUEST_REWARDED:
                /* For Tulkas quest (not location-specific), completed by this character means
                 * the character progressed through the quest states to REWARDED */
                tulkas_status = "Completed by this character";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, tulkas_status);
                log_trace("QUEST STATUS: Calling get_quest_reward_text for TULKAS (REWARDED)");
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s received"), get_quest_reward_text(QUEST_ID_TULKAS));
                log_trace("QUEST STATUS: Reward text result: '%s'", buf);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            default:
                tulkas_status = "Unknown status";
                color = TERM_SLATE;
                quest_status_put_line(col + 2, hgt, &row, color, tulkas_status);
        }
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    }

    /* Check Aulë quest */
    if (p_ptr->aule_quest > AULE_QUEST_FORGE_PRESENT) {
        any_quests = true;
        cptr aule_status;
        byte color;

        cptr quest_title = get_quest_title(QUEST_ID_AULE);
        cptr quest_challenge = get_quest_challenge(QUEST_ID_AULE);

        quest_status_put_line(col, hgt, &row, TERM_YELLOW, quest_title);

        switch (p_ptr->aule_quest) {
            case AULE_QUEST_FORGE_PRESENT:
                aule_status = "Available - Enter the forge";
                color = TERM_L_BLUE;
                quest_status_put_line(col + 2, hgt, &row, color, aule_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_AULE));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case AULE_QUEST_ACTIVE:
                /* Use challenge text instead of hardcoded status */
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_WHITE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_AULE));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case AULE_QUEST_SUCCESS:
                aule_status = "Complete - Return for reward";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, aule_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_AULE));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case AULE_QUEST_REWARDED:
                /* Universal quest attribution logic:
                 * If quest state is REWARDED, it was completed by this character */
                aule_status = "Completed by this character";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, aule_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s received"), get_quest_reward_text(QUEST_ID_AULE));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            default:
                aule_status = "Unknown status";
                color = TERM_SLATE;
                quest_status_put_line(col + 2, hgt, &row, color, aule_status);
        }
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    }

    /* Check Mandos quest */
    if (p_ptr->mandos_quest > MANDOS_QUEST_GIVER_PRESENT) {
        any_quests = true;
        cptr mandos_status;
        byte color;

        cptr quest_title = get_quest_title(QUEST_ID_MANDOS);
        cptr quest_challenge = get_quest_challenge(QUEST_ID_MANDOS);

        quest_status_put_line(col, hgt, &row, TERM_YELLOW, quest_title);

        switch (p_ptr->mandos_quest) {
            case MANDOS_QUEST_GIVER_PRESENT:
                mandos_status = "Available - Enter the tomb";
                color = TERM_L_BLUE;
                quest_status_put_line(col + 2, hgt, &row, color, mandos_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_MANDOS));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case MANDOS_QUEST_ACTIVE:
                mandos_status = ui_story_text("Active");
                color = TERM_WHITE;
                quest_status_put_line(col + 2, hgt, &row, color, mandos_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_MANDOS));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case MANDOS_QUEST_SUCCESS:
                mandos_status = "Complete - Return for reward";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, mandos_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_MANDOS));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case MANDOS_QUEST_REWARDED:
                /* Universal quest attribution logic:
                 * If quest state is REWARDED, it was completed by this character */
                mandos_status = "Completed by this character";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, mandos_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s received"), get_quest_reward_text(QUEST_ID_MANDOS));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            default:
                mandos_status = "Unknown status";
                color = TERM_SLATE;
                quest_status_put_line(col + 2, hgt, &row, color, mandos_status);
        }
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    }

    /* Check Nienna quest */
    if (p_ptr->niena_quest > NIENA_QUEST_GIVER_PRESENT) {
        any_quests = true;
        cptr niena_status;
        byte color;

        cptr quest_title = get_quest_title(QUEST_ID_NIENA);
        cptr quest_challenge = get_quest_challenge(QUEST_ID_NIENA);

        quest_status_put_line(col, hgt, &row, TERM_YELLOW, quest_title);

        switch (p_ptr->niena_quest) {
            case NIENA_QUEST_GIVER_PRESENT:
                niena_status = "Available - Nienna offers mercy";
                color = TERM_L_BLUE;
                quest_status_put_line(col + 2, hgt, &row, color, niena_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_NIENA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case NIENA_QUEST_ACTIVE:
                strnfmt(buf, sizeof(buf), ui_text("Active: %d seen, %d killed"),
                        p_ptr->niena_monsters_seen, p_ptr->niena_monsters_killed);
                niena_status = buf;
                color = TERM_WHITE;
                quest_status_put_line(col + 2, hgt, &row, color, niena_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_NIENA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case NIENA_QUEST_SUCCESS:
                niena_status = "Complete - Return for reward";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, niena_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_NIENA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case NIENA_QUEST_REWARDED:
                /* Universal quest attribution logic:
                 * If quest state is REWARDED, it was completed by this character */
                niena_status = "Completed by this character";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, niena_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s received"), get_quest_reward_text(QUEST_ID_NIENA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case NIENA_QUEST_FAILED:
                strnfmt(buf, sizeof(buf), ui_text("Failed: %d seen, %d killed"),
                        p_ptr->niena_monsters_seen, p_ptr->niena_monsters_killed);
                color = TERM_RED;
                quest_status_put_line(col + 2, hgt, &row, color, buf);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE,
                    p_ptr->niena_monsters_killed
                        ? "You took a life and lost Nienna's mercy."
                        : "You left the level before completing Nienna's trial.");
                break;
            default:
                niena_status = "Unknown status";
                color = TERM_SLATE;
                quest_status_put_line(col + 2, hgt, &row, color, niena_status);
        }
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    }

    /* Check Oromë quest */
    if (p_ptr->orome_quest > OROME_QUEST_GIVER_PRESENT) {
        any_quests = true;
        cptr orome_status;
        byte color;

        cptr quest_title = get_quest_title(QUEST_ID_OROME);
        cptr quest_challenge = get_quest_challenge(QUEST_ID_OROME);

        quest_status_put_line(col, hgt, &row, TERM_YELLOW, quest_title);

        switch (p_ptr->orome_quest) {
            case OROME_QUEST_GIVER_PRESENT:
                orome_status = "Available - Oromë awaits";
                color = TERM_L_BLUE;
                quest_status_put_line(col + 2, hgt, &row, color, orome_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_OROME));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case OROME_QUEST_ACTIVE:
                {
                    strnfmt(buf, sizeof(buf), ui_text("Active: Hunt the fell kindreds"));
                    orome_status = buf;
                    color = TERM_WHITE;
                    quest_status_put_line(col + 2, hgt, &row, color, orome_status);

                    /* Show current kill counts for all monster types */
                    strnfmt(buf, sizeof(buf), ui_text("Wolves killed: %d/100"), p_ptr->orome_wolves_killed);
                    quest_status_put_wrapped(col + 4, wid, hgt, &row,
                        p_ptr->orome_wolves_killed >= 100 ? TERM_L_GREEN : TERM_SLATE, buf);
                    strnfmt(buf, sizeof(buf), ui_text("Spiders killed: %d/80"), p_ptr->orome_spiders_killed);
                    quest_status_put_wrapped(col + 4, wid, hgt, &row,
                        p_ptr->orome_spiders_killed >= 80 ? TERM_L_GREEN : TERM_SLATE, buf);
                    strnfmt(buf, sizeof(buf), ui_text("Serpents killed: %d/60"), p_ptr->orome_serpents_killed);
                    quest_status_put_wrapped(col + 4, wid, hgt, &row,
                        p_ptr->orome_serpents_killed >= 60 ? TERM_L_GREEN : TERM_SLATE, buf);
                    strnfmt(buf, sizeof(buf), ui_text("Vampires killed: %d/30"), p_ptr->orome_vampires_killed);
                    quest_status_put_wrapped(col + 4, wid, hgt, &row,
                        p_ptr->orome_vampires_killed >= 30 ? TERM_L_GREEN : TERM_SLATE, buf);

                    quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                    strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_OROME));
                    quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                }
                break;
            case OROME_QUEST_SUCCESS:
                orome_status = "Complete - Return for reward";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, orome_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_OROME));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case OROME_QUEST_REWARDED:
                /* For Oromë quest (not location-specific), completed by this character means
                 * the character progressed through the quest states to REWARDED */
                orome_status = "Completed by this character";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, orome_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s received"), get_quest_reward_text(QUEST_ID_OROME));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            default:
                orome_status = "Unknown status";
                color = TERM_SLATE;
                quest_status_put_line(col + 2, hgt, &row, color, orome_status);
        }
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    }

    /* Check Varda quest */
    if (p_ptr->varda_quest > VARDA_QUEST_GIVER_PRESENT) {
        any_quests = true;
        cptr varda_status;
        byte color;
        bool on_bastion_level = varda_quest_bastion_level_active();

        cptr quest_title = get_quest_title(QUEST_ID_VARDA);
        cptr quest_challenge = get_quest_challenge(QUEST_ID_VARDA);
        if (!quest_title) quest_title = "Varda Quest";
        if (!quest_challenge) quest_challenge = "Unknown challenge";

        quest_status_put_line(col, hgt, &row, TERM_YELLOW, quest_title);

        switch (p_ptr->varda_quest) {
            case VARDA_QUEST_GIVER_PRESENT:
                varda_status = "Available - Varda waits in sunlight";
                color = TERM_L_BLUE;
                quest_status_put_line(col + 2, hgt, &row, color, varda_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_VARDA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case VARDA_QUEST_ACTIVE:
                if (on_bastion_level) {
                    varda_status = "Active - Duruin's Bastion is on this level";
                    color = TERM_ORANGE;
                } else {
                    varda_status = "Active - Seek Duruin's Bastion";
                    color = TERM_WHITE;
                }
                quest_status_put_line(col + 2, hgt, &row, color, varda_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, quest_challenge);
                if (on_bastion_level) {
                    quest_status_put_wrapped(col, wid, hgt, &row, TERM_ORANGE,
                        "This is the first level you have reached after 500 ft. Slay Duruin before leaving, or Varda's quest is lost.");
                } else {
                    quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE,
                        "Duruin's Bastion will appear on the first level you reach after 500 ft.");
                }
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_VARDA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case VARDA_QUEST_SUCCESS:
                varda_status = "Complete - Claim Varda's blessing";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, varda_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s"), get_quest_reward_text(QUEST_ID_VARDA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case VARDA_QUEST_REWARDED:
                varda_status = "Completed by this character";
                color = TERM_L_GREEN;
                quest_status_put_line(col + 2, hgt, &row, color, varda_status);
                strnfmt(buf, sizeof(buf), ui_text("Reward: %s received"), get_quest_reward_text(QUEST_ID_VARDA));
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, buf);
                break;
            case VARDA_QUEST_FAILED:
                varda_status = "Failed - Duruin's Bastion was left behind";
                color = TERM_RED;
                quest_status_put_line(col + 2, hgt, &row, color, varda_status);
                quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE,
                    "Varda's trial was on the first level you reached after 500 ft; leaving it without slaying Duruin ended the quest.");
                break;
            default:
                varda_status = "Unknown status";
                color = TERM_SLATE;
                quest_status_put_line(col + 2, hgt, &row, color, varda_status);
        }
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    }

    /* Show previous tale completions */
    bool has_previous_completions = false;
    int tulkas_completed = metarun_quest_completion_count(METARUN_QUEST_TULKAS);
    if (tulkas_completed > 0 && p_ptr->tulkas_quest != TULKAS_QUEST_REWARDED) {
        if (!has_previous_completions) {
            quest_status_put_line(col, hgt, &row, TERM_L_DARK,
                "Previously Completed in This Tale:");
            has_previous_completions = true;
        }
        cptr quest_title = get_quest_title(QUEST_ID_TULKAS);
        cptr oath_name = get_oath_name_from_id(quest_info[1].oath_id);
        char status_text[768];
        strnfmt(status_text, sizeof(status_text), "%s - %s (x%d)", quest_title, oath_name, tulkas_completed);
        quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, status_text);
    }
    int aule_completed = metarun_quest_completion_count(METARUN_QUEST_AULE);
    if (aule_completed > 0 && p_ptr->aule_quest != AULE_QUEST_REWARDED) {
        if (!has_previous_completions) {
            quest_status_put_line(col, hgt, &row, TERM_L_DARK,
                "Previously Completed in This Tale:");
            has_previous_completions = true;
        }
        cptr quest_title = get_quest_title(QUEST_ID_AULE);
        cptr oath_name = get_oath_name_from_id(quest_info[2].oath_id);
        char status_text[768];
        strnfmt(status_text, sizeof(status_text), "%s - %s (x%d)", quest_title, oath_name, aule_completed);
        quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, status_text);
    }
    int mandos_completed = metarun_quest_completion_count(METARUN_QUEST_MANDOS);
    if (mandos_completed > 0 && p_ptr->mandos_quest != MANDOS_QUEST_REWARDED) {
        if (!has_previous_completions) {
            quest_status_put_line(col, hgt, &row, TERM_L_DARK,
                "Previously Completed in This Tale:");
            has_previous_completions = true;
        }
        cptr quest_title = get_quest_title(QUEST_ID_MANDOS);
        cptr oath_name = get_oath_name_from_id(quest_info[3].oath_id);
        char status_text[768];
        strnfmt(status_text, sizeof(status_text), "%s - %s (x%d)", quest_title, oath_name, mandos_completed);
        quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, status_text);
    }
    int niena_completed = metarun_quest_completion_count(METARUN_QUEST_NIENA);
    if (niena_completed > 0 && p_ptr->niena_quest != NIENA_QUEST_REWARDED) {
        if (!has_previous_completions) {
            quest_status_put_line(col, hgt, &row, TERM_L_DARK,
                "Previously Completed in This Tale:");
            has_previous_completions = true;
        }
        cptr quest_title = get_quest_title(QUEST_ID_NIENA);
        cptr oath_name = get_oath_name_from_id(quest_info[4].oath_id);
        char status_text[768];
        strnfmt(status_text, sizeof(status_text), "%s - %s (x%d)", quest_title, oath_name, niena_completed);
        quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, status_text);
    }
    int orome_completed = metarun_quest_completion_count(METARUN_QUEST_OROME);
    if (orome_completed > 0 && p_ptr->orome_quest != OROME_QUEST_REWARDED) {
        if (!has_previous_completions) {
            quest_status_put_line(col, hgt, &row, TERM_L_DARK,
                "Previously Completed in This Tale:");
            has_previous_completions = true;
        }
        cptr quest_title = get_quest_title(QUEST_ID_OROME);
        cptr oath_name = get_oath_name_from_id(quest_info[5].oath_id);
        char status_text[768];
        strnfmt(status_text, sizeof(status_text), "%s - %s (x%d)", quest_title, oath_name, orome_completed);
        quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, status_text);
    }
    int varda_completed = metarun_quest_completion_count(METARUN_QUEST_VARDA);
    if (varda_completed > 0 && p_ptr->varda_quest != VARDA_QUEST_REWARDED) {
        if (!has_previous_completions) {
            quest_status_put_line(col, hgt, &row, TERM_L_DARK,
                "Previously Completed in This Tale:");
            has_previous_completions = true;
        }
        cptr quest_title = get_quest_title(QUEST_ID_VARDA);
        cptr oath_name = get_oath_name_from_id(quest_info[6].oath_id);
        char status_text[768];
        strnfmt(status_text, sizeof(status_text), "%s - %s (x%d)", quest_title, oath_name, varda_completed);
        quest_status_put_wrapped(col, wid, hgt, &row, TERM_SLATE, status_text);
    }

    if (has_previous_completions) {
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    }

    /* If no quests are active or completed */
    if (!any_quests) {
        quest_status_put_line(col, hgt, &row, TERM_SLATE,
            "No active or completed side quests this run.");
        quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
        quest_status_put_line(col, hgt, &row, TERM_L_DARK,
            "Side-quest vaults may appear as you delve deeper...");
    }

quest_status_finish:
    quest_status_put_line(col, hgt, &row, TERM_WHITE, "");
    if (minimum_text_mode && any_quests)
        sdl_hint_quest_menu_add_button(QUEST_STATUS_CLICK_STORY,
            steamdeck_controls_active() ? ui_text("<X> Stories") : ui_text("s Stories"), TERM_L_BLUE);
    sdl_hint_quest_menu_add_button(HINT_QUEST_CLICK_RETURN,
        steamdeck_controls_active() ? ui_text("<B> Back") : ui_text("Back"),
        TERM_L_WHITE);
    sdl_hint_quest_menu_finish();
    Term_fresh();
    while (true) {
        char ch;
        bool saved_hide_cursor = hide_cursor;
        int clicked_choice = 0;
        int click_action = UI_MENU_CLICK_PRIMARY;

        hide_cursor = true;
        ch = inkey();
        hide_cursor = saved_hide_cursor;

        if (ui_menu_click_take_action(&clicked_choice, &click_action))
        {
            if (clicked_choice == QUEST_STATUS_CLICK_STORY && minimum_text_mode && any_quests)
            {
                if (click_action == UI_MENU_CLICK_HOVER) continue;
                show_story = true;
                break;
            }
            if (clicked_choice == HINT_QUEST_CLICK_RETURN)
            {
                if (click_action == UI_MENU_CLICK_HOVER)
                    continue;
                break;
            }
            if (clicked_choice == HINT_QUEST_CLICK_HINTS_TAB)
            {
                if (click_action == UI_MENU_CLICK_HOVER)
                {
                    quest_status_tabs_focus = false;
                    continue;
                }
                next_page = HINT_QUEST_PAGE_HINTS;
                break;
            }
            if (clicked_choice == HINT_QUEST_CLICK_QUESTS_TAB)
            {
                if (click_action == UI_MENU_CLICK_HOVER)
                {
                    quest_status_tabs_focus = false;
                }
                continue;
            }
            if (clicked_choice == HINT_QUEST_CLICK_THRALLS_TAB)
            {
                if (click_action == UI_MENU_CLICK_HOVER)
                {
                    quest_status_tabs_focus = false;
                    continue;
                }
                next_page = HINT_QUEST_PAGE_THRALLS;
                break;
            }
            if (click_action == UI_MENU_CLICK_HOVER)
            {
                quest_status_tabs_focus = false;
                continue;
            }
            break;
        }
        if (ch == UI_MENU_CLICK_WAKE_KEY)
            continue;
        if (minimum_text_mode && any_quests
            && (ch == 's' || ch == 'S'
                || (steamdeck_controls_active() && ch == steamdeck_alt_action_key())))
        {
            show_story = true;
            break;
        }
        ch = (char)steamdeck_menu_key(ch, 0, 0);
        if (quest_status_handle_body_navigation(ch))
            continue;
        if (ch == '[' || ch == ']')
        {
            next_page = (ch == '[') ? HINT_QUEST_PAGE_HINTS
                : HINT_QUEST_PAGE_THRALLS;
            break;
        }
        if (hint_quest_tab_key(ch))
        {
            next_page = HINT_QUEST_PAGE_THRALLS;
            break;
        }
        if (hint_quest_handle_tab_navigation(ch,
                &quest_status_tabs_focus, true, &next_page))
        {
            if (next_page != HINT_QUEST_PAGE_EXIT)
                break;
            continue;
        }
        break;
    }

    ui_menu_click_clear();
    if (show_story)
    {
        sdl_hint_quest_menu_hide();
        quest_status_show_story();
        quest_status_tabs_focus = false;
        return HINT_QUEST_PAGE_QUESTS;
    }
    if (next_page != HINT_QUEST_PAGE_EXIT)
        sdl_hint_quest_menu_prepare_page_turn(next_page);
    else
        sdl_hint_quest_menu_hide();
    quest_status_tabs_focus = false;
    return next_page;
}
