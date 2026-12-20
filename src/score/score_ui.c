#include "score/score_ui.h"
#include "object/object-desc.h"

#include "angband.h"
#include "ui/ui-language.h"
#include "ui/character-dump.h"
#include "externs.h"
#include "fs/path.h"
#include "log/log.h"
#include "score/score_io.h"
#include "score/score_logic.h"
#include "score/score_runs.h"
#include "sdl-config.h"
#include "metarun.h"

#include <SDL3/SDL.h>
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Helper to build score/meta file path correctly for both portable and normal builds */
static bool build_meta_path(char* buf, size_t len, const char* filename)
{
#ifdef SIL_USE_LOCAL_DATA
    /* Portable build: in apex directory */
    return path_build(buf, len, ANGBAND_DIR_APEX, filename);
#else
    /* Normal build: in meta directory (parent of metaruns) */
    if (ANGBAND_DIR_METARUN && *ANGBAND_DIR_METARUN) {
        char meta_dir[1024];
        SDL_strlcpy(meta_dir, ANGBAND_DIR_METARUN, sizeof(meta_dir));
        char* last_sep = strrchr(meta_dir, PATH_SEP[0]);
        if (last_sep) *last_sep = '\0';
        return path_build(buf, len, meta_dir, filename);
    } else {
        return path_build(buf, len, ANGBAND_DIR_APEX, filename);
    }
#endif
}

#define RUN_HISTORY_MAX       256
#define RUN_HISTORY_ROWS       15

typedef struct run_history_entry {
    score_record_v1 record;
    s64b detail_offset;
    int rating;
} run_history_entry;

typedef enum run_detail_panel {
    RUN_PANEL_GENERAL = 0,
    RUN_PANEL_STATS,
    RUN_PANEL_ABILITIES,
    RUN_PANEL_MILESTONES,
    RUN_PANEL_ARTEFACTS,
    RUN_PANEL_MONSTERS,
    RUN_PANEL_COUNT
} run_detail_panel;

typedef enum run_monster_sort_mode {
    RUN_MON_SORT_APPEARANCE = 0,
    RUN_MON_SORT_DEPTH,
    RUN_MON_SORT_COUNT
} run_monster_sort_mode;

typedef enum run_monster_group {
    RUN_MON_GROUP_ENCOUNTERS = 0,
    RUN_MON_GROUP_UNIQUES,
    RUN_MON_GROUP_COUNT
} run_monster_group;

typedef struct run_detail_list_state {
    int top;
    int highlight;
} run_detail_list_state;

typedef struct run_detail_view_state {
    int general_top;
    int stats_top;
    run_detail_list_state abilities;
    run_detail_list_state milestones;
    run_detail_list_state artefacts;
    run_detail_list_state monsters;
    run_monster_group monster_group;
    run_monster_sort_mode monster_sort_mode;
} run_detail_view_state;

typedef struct run_history_monster_row {
    u16b r_idx;
    u16b seen;
    u16b killed;
    u16b deaths;
} run_history_monster_row;

typedef struct run_detail_text_view {
    int first_row;
    int visible_rows;
    int scroll_top;
    int logical_row;
    int term_wid;
} run_detail_text_view;

static void run_history_show_detail(const run_history_entry* entry);
static int collect_run_history(run_history_entry* out, int capacity);
static bool show_run_history_detail_for_score(const high_score* score);
static bool run_history_prepare_artefact_object(
    const score_run_artefact_v1* entry, object_type* out);
#if SIL_SDL_MOBILE_BUILD
static bool score_ui_native_detail_text;
static void run_history_show_native_list(run_history_entry* entries, int count);
static void run_history_show_native_detail(const run_history_entry* entry,
    const score_run_detail_block* details, bool current_run, const char* player,
    const char* race_name, const char* status, const char* created,
    const char* completed);

static void score_ui_native_text(byte attr, cptr text)
{
    char compact[256];
    size_t n = 0;
    for (size_t i = 0; text && text[i] && n + 1 < sizeof(compact); i++) {
        if (text[i] == ' ' && (n == 0 || compact[n - 1] == ' ')) continue;
        compact[n++] = text[i];
    }
    compact[n] = '\0';
    sdl_question_menu_add_text(compact, attr == TERM_L_DARK ? TERM_SLATE : attr);
}
#endif

/* Final Look deliberately presents live-game UI flags.  Score and run-history
 * code must use the finalized run state instead of those presentation flags. */
static bool score_ui_character_finalized(void)
{
    return p_ptr && (p_ptr->is_dead || death_spectator_active());
}

static void run_history_refresh_active_run(void)
{
    if (!character_generated || !p_ptr || score_ui_character_finalized())
        return;

    high_score preview;
    if (!build_live_preview_score(&preview))
        return;

    time_t now = time(NULL);
    if (now == (time_t)-1)
        now = 0;

    if (!score_runs_record_current_run(&preview, now, SCORE_RECORD_ALIVE)) {
        log_warn("run_history: unable to refresh live snapshot before viewing");
    }
}

static bool run_history_is_current(const run_history_entry* entry)
{
    if (!entry)
        return false;
    if (!character_generated || !p_ptr || score_ui_character_finalized())
        return false;
    if (entry->record.status != SCORE_RECORD_ALIVE)
        return false;
    return (entry->record.metarun_id == metar.id);
}

static high_score forced_highlight_entry;
static bool forced_highlight_active = false;
static bool score_last_layout_short = false;

static void score_prompt_label(int binding, const char* fallback, char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;

    sdl_gamepad_ui_prompt_label(binding, fallback, buf, buflen);
    if (streq(buf, "(unbound)") || streq(buf, "Multiple"))
        SDL_strlcpy(buf, fallback, buflen);
}

typedef enum
{
    SCORE_VIEW_ORDER_SCORE = 0,
    SCORE_VIEW_ORDER_CHRONOLOGY = 1
} score_view_order;

typedef enum
{
    RUN_HISTORY_SORT_DATE = 0,
    RUN_HISTORY_SORT_RATING = 1
} run_history_sort_order;

static const char* run_history_sort_label(run_history_sort_order order)
{
    return (order == RUN_HISTORY_SORT_RATING) ? ui_text("Rating") : ui_text("Date");
}

static void score_ui_get_term_size(int* wid, int* hgt)
{
    int local_wid = 80;
    int local_hgt = 24;

    if (Term)
        Term_get_size(&local_wid, &local_hgt);

    if (local_wid < 1)
        local_wid = 80;
    if (local_hgt < 1)
        local_hgt = 24;

    if (wid)
        *wid = local_wid;
    if (hgt)
        *hgt = local_hgt;
}

static bool score_ui_compact_width(int term_wid)
{
    return (term_wid < 70);
}

static void score_ui_put_fit(byte attr, cptr text, int row, int col, int term_wid)
{
    int max = term_wid - col;

    if (!text || row < 0 || col < 0 || max <= 0)
        return;

    Term_putstr(col, row, max, attr, text);
}

static void run_history_build_high_score(const score_record_v1* rec, high_score* out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!rec)
        return;

    strnfmt(out->what, sizeof(out->what), "%s", VERSION_STRING);
    strnfmt(out->pts, sizeof(out->pts), "%4d", rec->net_curses);
    strnfmt(out->turns, sizeof(out->turns), "%9lu", (unsigned long)rec->turns_spent);

    if (rec->completed_utc) {
        time_t ts = (time_t)rec->completed_utc;
        struct tm* tm_info = localtime(&ts);
        if (tm_info)
            strftime(out->day, sizeof(out->day), "@%Y%m%d", tm_info);
    }

    const char* who = rec->player_name[0] ? rec->player_name :
        (rec->savefile_hint[0] ? rec->savefile_hint : "<unknown>");
    strnfmt(out->who, sizeof(out->who), "%-.15s", who);

    strnfmt(out->p_r, sizeof(out->p_r), "%02u", (unsigned)rec->race_id);
    strnfmt(out->p_h, sizeof(out->p_h), "%02u", (unsigned)rec->character_id);
    strnfmt(out->cur_dun, sizeof(out->cur_dun), "%3u", (unsigned)rec->exit_depth);
    strnfmt(out->max_dun, sizeof(out->max_dun), "%3u", (unsigned)rec->max_depth);
    strnfmt(out->cur_lev, sizeof(out->cur_lev), "%3u", (unsigned)rec->uniques_killed);

    const char* how = (rec->status == SCORE_RECORD_ALIVE)
        ? "(alive and well)"
        : (rec->cause_of_death[0] ? rec->cause_of_death : "(unknown)");
    strnfmt(out->how, sizeof(out->how), "%-.49s", how);

    int sils = (rec->silmarils > 9) ? 9 : (int)rec->silmarils;
    strnfmt(out->silmarils, sizeof(out->silmarils), "%1d", sils);
    out->morgoth_slain[0] = (rec->run_flags & SCORE_RUN_FLAG_MORGOTH_SLAIN) ? 't' : 'f';
    out->escaped[0] = (rec->run_flags & SCORE_RUN_FLAG_ANGBAND_ESCAPED) ? 't' : 'f';
    if (rec->run_flags & SCORE_RUN_FLAG_BLESSED)
        out->unused[1] = SCORE_LEGACY_BLESSED_MARKER;
}

static int run_history_compute_rating(const score_record_v1* rec)
{
    if (!rec)
        return 0;
    high_score temp;
    run_history_build_high_score(rec, &temp);
    /* runs.db carries current score fields regardless of the score file
     * that happens to be open when its history is displayed. */
    score_file_ctx ctx = {0};
    ctx.version_major = SCORE_FILE_VERSION_MAJOR;
    ctx.version_minor = SCORE_FILE_VERSION_MINOR;
    ctx.version_patch = SCORE_FILE_VERSION_PATCH;
    ctx.version_extra = SCORE_FILE_VERSION_EXTRA;
    score_file_ctx* previous = score_file_set_active_ctx(&ctx);
    int rating = score_points(&temp);
    score_file_set_active_ctx(previous);
    return rating;
}

static int compare_scores_qsort(const void* va, const void* vb)
{
    const high_score* a = (const high_score*)va;
    const high_score* b = (const high_score*)vb;
    return score_compare(a, b);
}

static long score_day_key(const high_score* entry)
{
    if (!entry)
        return LONG_MIN;

    if (streq(entry->how, "(alive and well)"))
        return LONG_MAX;

    if (entry->day[0] != '@')
        return LONG_MIN + 1;

    char buf[32];
    SDL_strlcpy(buf, entry->day + 1, sizeof(buf));
    char* end = NULL;
    long value = strtol(buf, &end, 10);
    if (value <= 0 || !end || *end != '\0')
        return LONG_MIN + 1;

    return value;
}

static int compare_scores_chronological(const void* va, const void* vb)
{
    const high_score* a = (const high_score*)va;
    const high_score* b = (const high_score*)vb;

    long day_a = score_day_key(a);
    long day_b = score_day_key(b);
    if (day_a != day_b)
        return (day_a > day_b) ? -1 : 1;

    int cmp = strcmp(a->who, b->who);
    if (cmp != 0)
        return cmp;

    cmp = strcmp(a->how, b->how);
    if (cmp != 0)
        return cmp;

    return score_compare(a, b);
}

static int deduplicate_scores_by_name(high_score* entries, int count)
{
    if (count <= 1)
        return count;

    high_score unique[MAX_HISCORES + 1];
    int unique_scores[MAX_HISCORES + 1];
    int unique_count = 0;

    for (int i = 0; i < count; i++)
    {
        int pts = score_points(&entries[i]);
        bool merged = false;

        for (int j = 0; j < unique_count; j++)
        {
            if (streq(entries[i].who, unique[j].who))
            {
                if (pts > unique_scores[j]
                    || (pts == unique_scores[j] && strcmp(entries[i].day, unique[j].day) > 0)
                    || (pts == unique_scores[j] && streq(entries[i].day, unique[j].day)
                        && strcmp(entries[i].how, unique[j].how) > 0))
                {
                    unique[j] = entries[i];
                    unique_scores[j] = pts;
                }
                merged = true;
                break;
            }
        }

        if (!merged)
        {
            unique[unique_count] = entries[i];
            unique_scores[unique_count] = pts;
            unique_count++;
        }
    }

    for (int i = 0; i < unique_count; i++)
    {
        entries[i] = unique[i];
    }

    return unique_count;
}

static const char* score_view_order_label(score_view_order order)
{
    return (order == SCORE_VIEW_ORDER_CHRONOLOGY)
        ? ui_text("Date (newest first)")
        : ui_text("Score (highest first)");
}
static bool score_identity_matches(const high_score* a, const high_score* b)
{
    if (!a || !b)
        return false;
    return streq(a->who, b->who)
        && streq(a->day, b->day)
        && streq(a->how, b->how);
}
static int find_score_index(const high_score* entries, int count, const high_score* target)
{
    if (!target)
        return -1;
    for (int i = 0; i < count; i++)
    {
        if (score_identity_matches(&entries[i], target))
            return i;
    }
    return -1;
}
static void set_forced_highlight_entry(const high_score* entry)
{
    if (entry) {
        forced_highlight_entry = *entry;
        forced_highlight_active = true;
    } else {
        forced_highlight_active = false;
    }
}
static byte score_entry_color(const high_score* entry, bool highlight)
{
    if (highlight) return TERM_YELLOW;

    if (!entry) return TERM_SLATE;

    if (streq(entry->how, "(alive and well)"))
        return TERM_L_GREEN;

    if (entry->escaped[0] == 't')
        return TERM_GREEN;

    if (entry->morgoth_slain[0] == 't')
        return TERM_L_RED;

    int sil = atoi(entry->silmarils);
    if (sil > 0)
        return TERM_ORANGE;

    int depth = atoi(entry->max_dun);
    if (depth >= 10)
        return TERM_WHITE;
    if (depth >= 5)
        return TERM_L_WHITE;

    return TERM_SLATE;
}
static void truncate_preserving_words(const char* src, char* dst, size_t dst_size, int max_width)
{
    if (!dst || dst_size == 0)
        return;
    if (!src)
        src = "";
    if (max_width <= 0)
    {
        dst[0] = '\0';
        return;
    }

    size_t limit = dst_size - 1;
    if ((size_t)max_width > limit)
        max_width = (int)limit;

    int len = (int)strlen(src);
    if (len <= max_width)
    {
        strnfmt(dst, dst_size, "%s", src);
        return;
    }

    if (max_width <= 3)
    {
        int fill = MIN(max_width, (int)limit);
        for (int i = 0; i < fill; i++) dst[i] = '.';
        dst[fill] = '\0';
        return;
    }

    int cut = max_width - 3;
    int candidate = cut;
    while (candidate > 0 && !isspace((unsigned char)src[candidate - 1]))
        candidate--;
    if (candidate >= 3)
        cut = candidate;

    char head[64];
    strnfmt(head, sizeof(head), "%.*s", utf8_safe_prefix_len(src, cut), src);
    int head_len = (int)strlen(head);
    while (head_len > 0 && isspace((unsigned char)head[head_len - 1]))
        head[--head_len] = '\0';

    strnfmt(dst, dst_size, "%s...", head);
}
static void truncate_with_ellipsis(const char* src, char* dst, size_t dst_size,
                                   int max_width)
{
    if (!dst || dst_size == 0)
        return;
    if (!src)
        src = "";
    if (max_width <= 0) {
        dst[0] = '\0';
        return;
    }

    size_t limit = dst_size - 1;
    if ((size_t)max_width > limit)
        max_width = (int)limit;

    int len = (int)strlen(src);
    if (len <= max_width) {
        strnfmt(dst, dst_size, "%s", src);
        return;
    }

    if (max_width <= 3) {
        int fill = MIN(max_width, (int)limit);
        for (int i = 0; i < fill; i++)
            dst[i] = '.';
        dst[fill] = '\0';
        return;
    }

    strnfmt(dst, dst_size, "%.*s...", utf8_safe_prefix_len(src, max_width - 3), src);
}

static int run_history_detail_body_rows(int term_hgt, int first_row)
{
    int footer_row = term_hgt - 2;
    int last_content_row = footer_row - 1;
    int rows = last_content_row - first_row + 1;

    if (rows < 1)
        rows = 1;

    return rows;
}

static void run_history_clamp_scroll(int* top, int rows, int total_lines)
{
    int max_top;

    if (!top)
        return;

    if (rows < 1)
        rows = 1;
    if (total_lines < 0)
        total_lines = 0;

    max_top = total_lines - rows;
    if (max_top < 0)
        max_top = 0;

    if (*top < 0)
        *top = 0;
    if (*top > max_top)
        *top = max_top;
}

static bool run_history_handle_scroll_key(int* top, int ch, int rows,
                                          int total_lines)
{
    int delta = 0;

    if (!top)
        return false;

    if (rows < 1)
        rows = 1;

    switch (ch) {
    case '2':
    case 'j':
    case 'J':
#ifdef ARROW_DOWN
    case ARROW_DOWN:
#endif
        delta = 1;
        break;
    case '8':
    case 'k':
    case 'K':
#ifdef ARROW_UP
    case ARROW_UP:
#endif
        delta = -1;
        break;
    case '3':
    case 'n':
    case 'N':
        delta = rows;
        break;
    case '-':
    case '7':
    case 'p':
    case 'P':
        delta = -rows;
        break;
    default:
        return false;
    }

    *top += delta;
    run_history_clamp_scroll(top, rows, total_lines);
    return true;
}

static void run_detail_text_view_init(run_detail_text_view* view, int first_row,
                                      int visible_rows, int scroll_top,
                                      int term_wid)
{
    if (!view)
        return;

    view->first_row = first_row;
    view->visible_rows = (visible_rows < 1) ? 1 : visible_rows;
    view->scroll_top = (scroll_top < 0) ? 0 : scroll_top;
    view->logical_row = 0;
    view->term_wid = (term_wid < 1) ? 80 : term_wid;
}

/* Terminal cells hold UTF-8 bytes. Keep each sequence intact and prefer
 * breaking at a word boundary. The same iterator measures and draws rows. */
static bool run_detail_next_line(cptr* cursor, int width, char* line, size_t size)
{
    cptr start = *cursor;
    if (!start || !*start) return false;
    int limit = MIN(width, (int)size - 1);
    int end = utf8_safe_prefix_len(start, limit);
    if (!end) return false;
    cptr newline = memchr(start, '\n', end);
    if (newline) end = (int)(newline - start);
    else if (start[end] && start[end] != ' ' && start[end] != '\n') {
        int split = end;
        while (split > 0 && start[split] != ' ') --split;
        if (split) end = split;
    }
    memcpy(line, start, end);
    line[end] = '\0';
    start += end;
    while (*start == ' ') ++start;
    if (*start == '\n') ++start;
    *cursor = start;
    return true;
}

static void run_detail_text_view_put(run_detail_text_view* view, byte attr,
                                     const char* text)
{
    int relative_row;

    if (!view)
        return;
#if SIL_SDL_MOBILE_BUILD
    if (score_ui_native_detail_text) {
        score_ui_native_text(attr, text);
        view->logical_row++;
        return;
    }
#endif

    char line[256];
    while (run_detail_next_line(&text, view->term_wid, line, sizeof(line))) {
        relative_row = view->logical_row - view->scroll_top;
        if (relative_row >= 0 && relative_row < view->visible_rows)
            Term_putstr(0, view->first_row + relative_row, -1, attr, line);
        view->logical_row++;
    }
}

static int run_detail_text_view_row_y(const run_detail_text_view* view)
{
    int relative_row;

    if (!view)
        return -1;

    relative_row = view->logical_row - view->scroll_top;
    if (relative_row < 0 || relative_row >= view->visible_rows)
        return -1;

    return view->first_row + relative_row;
}

static void run_detail_text_view_advance(run_detail_text_view* view)
{
    if (!view)
        return;
    view->logical_row++;
}

static void run_detail_text_view_blank(run_detail_text_view* view)
{
    if (!view)
        return;
    view->logical_row++;
}
static void score_ui_halls_date(const high_score* entry, char* out,
    size_t out_len)
{
    const char* when;

    if (!out || out_len == 0)
        return;
    out[0] = '\0';
    if (!entry)
        return;

    when = entry->day;
    while (*when && isspace((unsigned char)*when))
        when++;
    if (*when == '@' && strlen(when) == 9)
    {
        char month[4], date[32];

        strnfmt(month, sizeof(month), "%.2s", when + 5);
        atomonth(atoi(month), month);
        strnfmt(date, sizeof(date), "%d %.3s %.4s", atoi(when + 7), month,
            when + 1);
        if (!character_note_date(out, out_len, date))
            SDL_strlcpy(out, date, out_len);
        return;
    }
    if (!character_note_date(out, out_len, when))
        SDL_utf8strlcpy(out, when, out_len);
}

static void score_ui_append_points_factor(char* out, size_t out_len,
    bool* have_factor, cptr label, int points)
{
    char factor[96];

    if (!out || out_len == 0 || !have_factor || !label || points <= 0)
        return;
    strnfmt(factor, sizeof(factor), ui_text("%s%s +%d pts"),
        *have_factor ? "  |  " : "", label, points);
    SDL_strlcat(out, factor, out_len);
    *have_factor = true;
}

static void score_ui_append_percent_factor(char* out, size_t out_len,
    bool* have_factor, cptr label, int delta_bp)
{
    char factor[96];
    int magnitude;

    if (!out || out_len == 0 || !have_factor || !label || delta_bp == 0)
        return;
    magnitude = ABS(delta_bp);
    strnfmt(factor, sizeof(factor), streq(ui_language(), "tr")
        ? "%s%s %c%%%d,%d" : "%s%s %c%d.%d%%",
        *have_factor ? "  |  " : "", label, delta_bp > 0 ? '+' : '-',
        magnitude / 10, magnitude % 10);
    SDL_strlcat(out, factor, out_len);
    *have_factor = true;
}

static void score_ui_build_score_factors(const score_breakdown* breakdown,
    char* increases, size_t increases_len, char* decreases,
    size_t decreases_len)
{
    bool have_increase = false;
    bool have_decrease = false;
    char label[64];
    char formula[96];

    if (!breakdown || !increases || increases_len == 0 || !decreases
        || decreases_len == 0)
    {
        return;
    }

    SDL_strlcpy(increases, ui_text("Score increases: "), increases_len);
    score_ui_append_points_factor(increases, increases_len, &have_increase,
        ui_text("descent"), breakdown->descent_points);
    score_ui_append_points_factor(increases, increases_len, &have_increase,
        ui_text("unique kills"), breakdown->unique_points);
    score_ui_append_points_factor(increases, increases_len, &have_increase,
        ui_text("ascent"), breakdown->ascent_points);
    score_ui_append_points_factor(increases, increases_len, &have_increase,
        ui_text("Silmarils"), breakdown->silmaril_points);
    score_ui_append_points_factor(increases, increases_len, &have_increase,
        ui_text("Morgoth"), breakdown->morgoth_points);
    score_ui_append_points_factor(increases, increases_len, &have_increase,
        breakdown->morgoth_slain && !breakdown->escaped
            ? ui_text("victory") : ui_text("escape"),
        breakdown->escape_points);
    if (breakdown->character_mult_bp > 0)
        score_ui_append_percent_factor(increases, increases_len,
            &have_increase, ui_text("character challenge"),
            breakdown->character_mult_bp);
    if (breakdown->curse_mult_bp > 0)
    {
        strnfmt(label, sizeof(label), breakdown->curses == 1 ? ui_text("%d net curse") : ui_text("%d net curses"), breakdown->curses);
        score_ui_append_percent_factor(increases, increases_len,
            &have_increase, label, breakdown->curse_mult_bp);
    }
    if (!have_increase)
        SDL_strlcat(increases, ui_text("none"), increases_len);

    SDL_strlcpy(decreases, ui_text("Score decreases: "), decreases_len);
    if (breakdown->character_mult_bp < 0)
        score_ui_append_percent_factor(decreases, decreases_len,
            &have_decrease, ui_text("character power"),
            breakdown->character_mult_bp);
    if (breakdown->curse_mult_bp < 0)
    {
        int blessings = -breakdown->curses;

        strnfmt(label, sizeof(label), blessings == 1 ? ui_text("%d net blessing") : ui_text("%d net blessings"), blessings);
        score_ui_append_percent_factor(decreases, decreases_len,
            &have_decrease, label, breakdown->curse_mult_bp);
    }
    if (!have_decrease)
        SDL_strlcat(decreases, ui_text("none"), decreases_len);

    strnfmt(formula, sizeof(formula),
        ui_text("  |  Formula: %d base x %d.%03d = %d pts"),
        breakdown->base_score, breakdown->mult_bp / 1000,
        breakdown->mult_bp % 1000, breakdown->total_score);
    SDL_strlcat(decreases, formula, decreases_len);
}

static byte score_ui_halls_honors_attr(const high_score* entry)
{
    int silmarils;
    bool morgoth;
    bool escaped;
    bool alive;

    if (!entry)
        return TERM_SLATE;

    silmarils = parse_score_int(entry->silmarils, sizeof(entry->silmarils), 0);
    morgoth = entry->morgoth_slain[0] == 't';
    escaped = entry->escaped[0] == 't';
    alive = streq(entry->how, "(alive and well)");

    /* Honors remain gold-orange; the plain outcome labels use status colors. */
    if (silmarils > 0 || morgoth)
        return TERM_ORANGE;
    if (alive)
        return TERM_L_GREEN;
    if (escaped)
        return TERM_L_BLUE;
    return TERM_L_RED;
}

static void score_ui_build_halls_card(const high_score* entry, int place,
    char* rank, size_t rank_len, char* name, size_t name_len,
    char* score, size_t score_len, char* outcome, size_t outcome_len,
    char* details, size_t details_len, char* honors, size_t honors_len,
    char* increases, size_t increases_len, char* decreases,
    size_t decreases_len)
{
    char score_commas[24];
    char turn_commas[24];
    char depth_commas[24];
    char deepest_commas[24];
    char date[32];
    int character = entry ? atoi(entry->p_h) : -1;
    int turns = entry ? atoi(entry->turns) : 0;
    int depth = entry ? atoi(entry->cur_dun) * 50 : 0;
    int deepest = entry ? atoi(entry->max_dun) * 50 : 0;
    int silmarils = entry
        ? parse_score_int(entry->silmarils, sizeof(entry->silmarils), 0) : 0;
    bool morgoth = entry && entry->morgoth_slain[0] == 't';
    bool escaped = entry && entry->escaped[0] == 't';
    bool alive = entry && streq(entry->how, "(alive and well)");
    cptr hero = (entry && entry->who[0]) ? entry->who : ui_text("Unknown hero");
    score_breakdown breakdown = score_calculate_breakdown(entry);

    strnfmt(rank, rank_len, "#%d", place);
    if (entry && z_info && c_info && c_name
        && character >= 0 && character < z_info->c_max)
    {
        character_format_title(name, name_len, character, hero);
    }
    else
        SDL_strlcpy(name, hero, name_len);

    ui_grouped_number(score_commas, sizeof(score_commas), breakdown.total_score);
    strnfmt(score, score_len, ui_text("%s pts"), score_commas);
    ui_grouped_number(turn_commas, sizeof(turn_commas), turns);
    ui_grouped_number(depth_commas, sizeof(depth_commas), depth);
    ui_grouped_number(deepest_commas, sizeof(deepest_commas), deepest);
    score_ui_halls_date(entry, date, sizeof(date));

    if (escaped)
    {
        if (silmarils > 0 || morgoth)
            SDL_strlcpy(outcome,
                ui_text("Escaped the iron hells and bore the light back to Valinor."),
                outcome_len);
        else
            SDL_strlcpy(outcome,
                ui_text("Escaped the iron hells of Angband empty-handed."),
                outcome_len);
    }
    else if (alive)
        SDL_strlcpy(outcome, ui_text("Lives still, deep within Angband's vaults."),
            outcome_len);
    else
    {
        char cause[512];
        character_death_cause(cause, sizeof(cause), entry && entry->how[0]
            ? entry->how : morgoth ? "unknown" : "an unknown doom");
        if (morgoth)
            strnfmt(outcome, outcome_len,
                ui_text("Victorious over Morgoth's illusion; fate: %s."), cause);
        else
            strnfmt(outcome, outcome_len, ui_text("Slain by %s at %s ft."),
                cause, depth_commas);
    }

    if (date[0])
        strnfmt(details, details_len,
            ui_text("%s turns  |  deepest descent %s ft  |  %s"), turn_commas,
            deepest_commas, date);
    else
        strnfmt(details, details_len,
            ui_text("%s turns  |  deepest descent %s ft"), turn_commas,
            deepest_commas);
    if (entry && entry->unused[1] == SCORE_LEGACY_BLESSED_MARKER)
        SDL_strlcat(details, ui_text("  |  " RUN_BLESSING_MODE_NAME), details_len);

    honors[0] = '\0';
    if (silmarils > 0)
        strnfmt(honors, honors_len,
            silmarils == 1 ? ui_text("%d Silmaril") : ui_text("%d Silmarils"),
            silmarils);
    if (morgoth)
    {
        if (honors[0])
            SDL_strlcat(honors, "  |  ", honors_len);
        SDL_strlcat(honors, ui_text("Morgoth"), honors_len);
    }
    if (escaped && !honors[0])
        SDL_strlcpy(honors, ui_text("Escaped"), honors_len);
    else if (alive && !honors[0])
        SDL_strlcpy(honors, ui_text("Living"), honors_len);
    else if (!honors[0] && entry)
        SDL_strlcpy(honors, ui_text("Dead"), honors_len);

    score_ui_build_score_factors(&breakdown, increases, increases_len,
        decreases, decreases_len);
}

static char score_ui_finish_halls(char response)
{
    ui_menu_click_clear();
    sdl_halls_screen_hide();
    return response;
}

static char display_scores_pages(const high_score* entries, int count,
                                 int* highlight_index, score_view_order order,
                                 bool detailed, int page_size)
{
    enum {
        SCORE_CLICK_ORDER = -1,
        SCORE_CLICK_LAYOUT = -2,
        SCORE_CLICK_EXIT = -3,
        SCORE_CLICK_OPEN = -4,
        SCORE_CLICK_PREV = -5,
        SCORE_CLICK_NEXT = -6,
        SCORE_CLICK_HISTORY = -7
    };
    bool steamdeck = steamdeck_controls_active();
    int start_index = 0;

    if (!entries || count <= 0)
    {
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_outside_cancel_enabled(true);
        sdl_halls_screen_begin(
            ui_text("Here are remembered the fates of those who entered Angband."),
            ui_text("No memorials have yet been inscribed."), false,
            SCORE_CLICK_EXIT);
        sdl_halls_screen_set_empty(ui_text("No recorded heroes yet."));
        sdl_halls_screen_add_action(SCORE_CLICK_HISTORY,
            steamdeck ? ui_text("<View> Run History") : ui_text("Run History"),
            TERM_L_BLUE, true);
        sdl_halls_screen_add_action(SCORE_CLICK_EXIT,
            steamdeck ? ui_text("<B> Back") : ui_text("Back"), TERM_L_WHITE,
            true);
        Term_fresh();
        while (true)
        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;
            char ch;
            bool saved_hide_cursor = hide_cursor;
            hide_cursor = true;
            ch = inkey();
            hide_cursor = saved_hide_cursor;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                ui_menu_click_clear();
                if (click_action == UI_MENU_CLICK_HOVER)
                    continue;
                if (clicked_choice == SCORE_CLICK_HISTORY)
                    return score_ui_finish_halls('r');
                return score_ui_finish_halls(0);
            }

            if (ch == UI_MENU_CLICK_WAKE_KEY)
                continue;
            ch = (char)steamdeck_menu_key(ch, 0, 0);
            if ((steamdeck && ch == steamdeck_info_key())
                || ch == 'r' || ch == 'R' || ch == 'h' || ch == 'H')
                return score_ui_finish_halls('r');
            return score_ui_finish_halls(0);
        }
    }

    if (!highlight_index)
        return score_ui_finish_halls(0);
    if (*highlight_index < 0 || *highlight_index >= count)
        *highlight_index = 0;

    while (true)
    {
        int entries_per_page;
        int max_start;
        int page;
        int total_pages;
        bool has_more;
        bool has_prev;

        entries_per_page = sdl_halls_screen_page_capacity(detailed);
        if (detailed && entries_per_page > page_size)
            entries_per_page = page_size;
        if (entries_per_page < 1) entries_per_page = 1;

        max_start = ((count - 1) / entries_per_page) * entries_per_page;
        if (max_start < 0)
            max_start = 0;
        if (start_index > max_start)
            start_index = max_start;
        if (*highlight_index < start_index)
            start_index = (*highlight_index / entries_per_page) * entries_per_page;
        if (*highlight_index >= start_index + entries_per_page)
            start_index = (*highlight_index / entries_per_page) * entries_per_page;
        if (start_index > max_start)
            start_index = max_start;

        page = (entries_per_page > 0) ? (start_index / entries_per_page) : 0;
        total_pages = (count + entries_per_page - 1) / entries_per_page;
        if (total_pages < 1)
            total_pages = 1;
        has_more = (start_index + entries_per_page < count);
        has_prev = (start_index > 0);

        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_outside_cancel_enabled(true);
        {
            char page_status[160];

            strnfmt(page_status, sizeof(page_status),
                ui_text("%s  |  %s memorials  |  page %d of %d"),
                score_view_order_label(order), detailed ? ui_text("full") : ui_text("brief"),
                page + 1, total_pages);
            sdl_halls_screen_begin(
                ui_text("Here are remembered the fates of those who entered Angband."),
                page_status, detailed, SCORE_CLICK_EXIT);
        }

        for (int row = 0; row < entries_per_page && (start_index + row) < count; row++)
        {
            int idx = start_index + row;
            bool is_highlight = (idx == *highlight_index);
            byte attr = score_entry_color(&entries[idx], false);
            char rank[16];
            char name[128];
            char score[32];
            char outcome[256];
            char details[256];
            char honors[96];
            byte honors_attr = score_ui_halls_honors_attr(&entries[idx]);
            char increases[256];
            char decreases[256];

            score_ui_build_halls_card(&entries[idx], idx + 1, rank,
                sizeof(rank), name, sizeof(name), score, sizeof(score),
                outcome, sizeof(outcome), details, sizeof(details), honors,
                sizeof(honors), increases, sizeof(increases), decreases,
                sizeof(decreases));
            sdl_halls_screen_add_entry(idx, rank, name, score, outcome,
                details, honors, honors_attr, increases, decreases, attr,
                is_highlight);
        }

        sdl_halls_screen_add_action(SCORE_CLICK_EXIT,
            steamdeck ? ui_text("<B> Back") : ui_text("Back"), TERM_L_WHITE,
            true);
        sdl_halls_screen_add_action(SCORE_CLICK_HISTORY,
            steamdeck ? ui_text("<View> Run History") : ui_text("Run History"),
            TERM_L_BLUE, true);
        sdl_halls_screen_add_action(SCORE_CLICK_ORDER,
            steamdeck ? (order == SCORE_VIEW_ORDER_SCORE
                ? ui_text("<Y> Order: Score") : ui_text("<Y> Order: Date"))
                : (order == SCORE_VIEW_ORDER_SCORE ? ui_text("Order: Score") : ui_text("Order: Date")),
            TERM_L_WHITE, true);
        sdl_halls_screen_add_action(SCORE_CLICK_LAYOUT,
            steamdeck ? (detailed ? ui_text("<X> View: Full") : ui_text("<X> View: Brief"))
                : (detailed ? ui_text("View: Full") : ui_text("View: Brief")), TERM_L_WHITE, true);
        if (!sdl_touch_only_device_active())
            sdl_halls_screen_add_action(SCORE_CLICK_OPEN,
                steamdeck ? ui_text("<A> Open Hero") : ui_text("Open Hero"),
                TERM_L_BLUE, true);
        sdl_halls_screen_add_action(SCORE_CLICK_PREV,
            steamdeck ? ui_text("<LB> Previous") : ui_text("Previous"), TERM_SLATE,
            has_prev);
        sdl_halls_screen_add_action(SCORE_CLICK_NEXT,
            steamdeck ? ui_text("<RB> Next") : ui_text("Next"), TERM_SLATE,
            has_more);
        Term_fresh();

        bool saved_hide_cursor = hide_cursor;
        hide_cursor = true;
        char ch = inkey();
        hide_cursor = saved_hide_cursor;
        bool click_generated_command = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                ui_menu_click_clear();
                if (clicked_choice >= 0 && clicked_choice < count)
                {
                    bool same_choice = (*highlight_index == clicked_choice);

                    *highlight_index = clicked_choice;
                    if (click_action == UI_MENU_CLICK_HOVER)
                        continue;
                    if (!same_choice)
                        continue;
                    sdl_halls_screen_hide();
                    if (!show_run_history_detail_for_score(&entries[*highlight_index]))
                        bell("No run history is available for that character.");
                    continue;
                }

                if (click_action == UI_MENU_CLICK_HOVER)
                    continue;

                switch (clicked_choice)
                {
                case SCORE_CLICK_ORDER: ch = 's'; click_generated_command = true; break;
                case SCORE_CLICK_LAYOUT: ch = 'l'; click_generated_command = true; break;
                case SCORE_CLICK_EXIT: ch = ESCAPE; click_generated_command = true; break;
                case SCORE_CLICK_OPEN: ch = '\r'; click_generated_command = true; break;
                case SCORE_CLICK_HISTORY: ch = 'r'; click_generated_command = true; break;
                case SCORE_CLICK_PREV: ch = 'p'; click_generated_command = true; break;
                case SCORE_CLICK_NEXT: ch = 'n'; click_generated_command = true; break;
                default: break;
                }
            }
            else
                ui_menu_click_clear();
        }

        if (ch == UI_MENU_CLICK_WAKE_KEY)
            continue;

        if (!click_generated_command)
        {
            if (sdl_halls_screen_handle_key(ch))
                continue;
            ch = (char)steamdeck_menu_key(ch, 'p', 'n');
        }

        if (steamdeck) {
            int back_key = steamdeck_back_key();
            int confirm_key = steamdeck_confirm_key();
            int alt_key = steamdeck_alt_action_key();
            int secondary_key = steamdeck_secondary_key();
            
            if (ch == back_key)
                return score_ui_finish_halls(ESCAPE);  /* B = back */
            if (ch == confirm_key)
                ch = '\r';  /* A = open */
            if (ch == steamdeck_info_key())
                ch = 'r';  /* View/Select = run history */
            if (ch == alt_key)
                ch = 'l';  /* X = layout toggle */
            if (ch == secondary_key)
                ch = 's';  /* Y = order toggle */
        }

        if (ch == ESCAPE)
            return score_ui_finish_halls(ESCAPE);
        if (ch == 'r' || ch == 'R' || ch == 'h' || ch == 'H')
            return score_ui_finish_halls('r');
        if (ch == 's' || ch == 'S' || ch == 'o' || ch == 'O')
            return score_ui_finish_halls(ch);
        if (ch == 'l' || ch == 'L')
            return score_ui_finish_halls(ch);

        switch (ch)
        {
        case '8':
        case 'k':
        case 'K':
#ifdef ARROW_UP
        case ARROW_UP:
#endif
            if (*highlight_index > 0)
                (*highlight_index)--;
            else
                bell("Already at top entry.");
            break;

        case '2':
        case 'j':
        case 'J':
#ifdef ARROW_DOWN
        case ARROW_DOWN:
#endif
            if (*highlight_index + 1 < count)
                (*highlight_index)++;
            else
                bell("Already at last entry.");
            break;

        case '3':
        case 'n':
        case 'N':
            if (has_more)
            {
                start_index += entries_per_page;
                if (start_index > max_start)
                    start_index = max_start;
                *highlight_index = start_index;
            }
            else
                bell("Already at last page.");
            break;

        case '4':
#ifdef ARROW_LEFT
        case ARROW_LEFT:
#endif
        case '7':
        case '-':
        case 'p':
        case 'P':
            if (has_prev)
            {
                start_index -= entries_per_page;
                if (start_index < 0)
                    start_index = 0;
                *highlight_index = start_index;
            }
            else
                bell("Already at first page.");
            break;

        case ' ':
        case '6':
        case '\r':
        case '\n':
#ifdef ARROW_RIGHT
        case ARROW_RIGHT:
#endif
            sdl_halls_screen_hide();
            if (!show_run_history_detail_for_score(&entries[*highlight_index]))
                bell("No run history is available for that character.");
            break;

        default:
            return score_ui_finish_halls(0);
        }
    }

    return score_ui_finish_halls(0);
}
void display_scores(void)
{
    log_info("Displaying high scores with interactive controls");
    show_scores_interactive();
    quit(NULL);
}
static bool ensure_entry_visible(high_score* entries, int* count, int capacity,
                                 const high_score* target, bool sort_by_score, int* highlight_index)
{
    if (!entries || !count || !target || capacity <= 0)
        return false;

    bool score_file_has_links =
        scores_version_has_run_links(score_file_active_ctx());
    int idx = find_score_index(entries, *count, target);
    if (idx >= 0)
    {
        u32b target_record_id;
        if (score_file_has_links
            && score_runs_get_legacy_link(target, &target_record_id))
        {
            u32b existing_record_id;
            if (!score_runs_get_legacy_link(&entries[idx], &existing_record_id)
                || existing_record_id != target_record_id)
            {
                entries[idx] = *target;
            }
        }
        if (highlight_index) *highlight_index = idx;
        return true;
    }

    if (*count < capacity)
    {
        entries[*count] = *target;
        (*count)++;
    }
    else
    {
        entries[capacity - 1] = *target;
        *count = capacity;
    }

    if (sort_by_score)
        qsort(entries, *count, sizeof(high_score), compare_scores_qsort);
    else
        qsort(entries, *count, sizeof(high_score), compare_scores_chronological);

    *count = deduplicate_scores_by_name(entries, *count);
    if (*count > MAX_HISCORES)
        *count = MAX_HISCORES;

    idx = find_score_index(entries, *count, target);

    if (idx < 0)
    {
        for (int i = 0; i < *count; i++)
        {
            if (streq(entries[i].who, target->who))
            {
                entries[i] = *target;
                if (sort_by_score)
                    qsort(entries, *count, sizeof(high_score), compare_scores_qsort);
                else
                    qsort(entries, *count, sizeof(high_score), compare_scores_chronological);
                idx = find_score_index(entries, *count, target);
                break;
            }
        }
    }

    if (highlight_index && idx >= 0)
        *highlight_index = idx;

    return idx >= 0;
}
static void show_scores(void)
{
    bool finalized = score_ui_character_finalized();
    log_info("show_scores: generated=%d dead=%d",
             character_generated ? 1 : 0,
             finalized ? 1 : 0);

    sdl_suspend_main_view_zoom_for_saved_screen();

    high_score ordered_by_score[MAX_HISCORES + 1];
    high_score ordered_by_time[MAX_HISCORES + 1];

    int count_score = collect_high_scores(ordered_by_score, MAX_HISCORES, true);
    int count_time = collect_high_scores(ordered_by_time, MAX_HISCORES, false);

    const int capacity = MAX_HISCORES + 1;
    int page_size = 5;
    bool detailed = !score_last_layout_short;
    score_view_order order = SCORE_VIEW_ORDER_SCORE;

    high_score highlight_buffer;
    const high_score* highlight_entry = NULL;
    if (forced_highlight_active)
    {
        highlight_entry = &forced_highlight_entry;
    }
    else if (character_generated)
    {
        if (finalized)
        {
            if (create_score(&highlight_buffer) == 0)
                highlight_entry = &highlight_buffer;
        }
        else if (build_live_preview_score(&highlight_buffer))
        {
            highlight_entry = &highlight_buffer;
        }
    }

    int highlight_score = -1;
    int highlight_time = -1;
    if (highlight_entry)
    {
        highlight_score = find_score_index(ordered_by_score, count_score, highlight_entry);
        highlight_time = find_score_index(ordered_by_time, count_time, highlight_entry);
        log_debug("show_scores: highlight indices score=%d time=%d for %s",
                  highlight_score, highlight_time, highlight_entry->who);

        if (highlight_score < 0)
            ensure_entry_visible(ordered_by_score, &count_score, capacity, highlight_entry, true, &highlight_score);
        if (highlight_time < 0)
            ensure_entry_visible(ordered_by_time, &count_time, capacity, highlight_entry, false, &highlight_time);
    }

    screen_push_supporting_panes_hidden();
    screen_push_touch_pane_hidden();
    while (true)
    {
        const high_score* list = (order == SCORE_VIEW_ORDER_SCORE) ? ordered_by_score : ordered_by_time;
        int count = (order == SCORE_VIEW_ORDER_SCORE) ? count_score : count_time;
        int* highlight = (order == SCORE_VIEW_ORDER_SCORE) ? &highlight_score : &highlight_time;

        log_debug("show_scores: rendering page (order=%s count=%d highlight=%d)",
                  (order == SCORE_VIEW_ORDER_SCORE) ? "score" : "time",
                  count, highlight ? *highlight : -1);

        char response = display_scores_pages(list, count, highlight, order, detailed, page_size);
        if (response == 'r' || response == 'R')
        {
            log_info("Halls of Mandos: opening Run History");
            do_cmd_run_history();
            continue;
        }
        if (response == 's' || response == 'S' || response == 'o' || response == 'O')
        {
            high_score selected;
            bool have_selected = false;

            if (highlight && *highlight >= 0 && *highlight < count)
            {
                selected = list[*highlight];
                have_selected = true;
            }

            order = (order == SCORE_VIEW_ORDER_SCORE) ? SCORE_VIEW_ORDER_CHRONOLOGY : SCORE_VIEW_ORDER_SCORE;

            if (have_selected)
            {
                if (order == SCORE_VIEW_ORDER_SCORE)
                {
                    int idx = find_score_index(ordered_by_score, count_score,
                        &selected);
                    if (idx >= 0)
                        highlight_score = idx;
                }
                else
                {
                    int idx = find_score_index(ordered_by_time, count_time,
                        &selected);
                    if (idx >= 0)
                        highlight_time = idx;
                }
            }
            continue;
        }
        if (response == 'l' || response == 'L')
        {
            detailed = !detailed;
            score_last_layout_short = !detailed;
            continue;
        }
        break;
    }
    /* If the player is quitting the program from in-game (leaving, no longer
     * playing, not dead, not returning to the title menu), the teardown below
     * restores and repaints the dungeon view, which flashes on screen for a
     * frame just before the window closes.  Suppress presentation so the score
     * screen stays visible until the process exits. */
    if (p_ptr->leaving && !p_ptr->playing && !p_ptr->is_dead
        && !p_ptr->quit_to_menu)
    {
        sdl_set_present_suppressed(true);
    }
    screen_pop_touch_pane_hidden();
    screen_pop_supporting_panes_hidden();
    if (sdl_resume_main_view_zoom_for_saved_screen()
        && character_generated && p_ptr && p_ptr->playing
        && character_dungeon)
    {
        do_cmd_redraw();
    }

    forced_highlight_active = false;
    score_last_layout_short = !detailed;
}
void show_scores_interactive(void)
{
    show_scores();
}
void show_scores_interactive_highlight(const high_score* entry)
{
    high_score saved_entry;
    bool had_forced = forced_highlight_active;
    if (had_forced) saved_entry = forced_highlight_entry;

    if (entry) {
        set_forced_highlight_entry(entry);
    } else {
        forced_highlight_active = false;
    }

    show_scores_interactive();

    if (had_forced) {
        forced_highlight_entry = saved_entry;
        forced_highlight_active = true;
    } else {
        forced_highlight_active = false;
    }
}

void show_scores_interactive_highlight_from_file(const char* filepath,
                                                 const high_score* entry)
{
    if (!filepath || !filepath[0]) {
        show_scores_interactive_highlight(entry);
        return;
    }

    score_file_ctx temp_ctx;
    score_file_reset_ctx(&temp_ctx);
    score_file_ctx* previous_ctx = score_file_set_active_ctx(&temp_ctx);

    safe_setuid_grab();
    temp_ctx.fd = score_file_open(filepath, O_RDONLY);
    safe_setuid_drop();
    if (!temp_ctx.fd) {
        score_file_set_active_ctx(previous_ctx);
        log_warn("show_scores_interactive_highlight_from_file: unable to open %s",
                 filepath);
        show_scores_interactive_highlight(entry);
        return;
    }

    log_debug("show_scores_interactive_highlight_from_file: rendering %s",
              filepath);
    show_scores_interactive_highlight(entry);
    score_file_set_active_ctx(previous_ctx);

    SDL_CloseIO(temp_ctx.fd);
    score_file_reset_ctx(&temp_ctx);
}


static const char* score_run_status_label(score_record_status status)
{
    switch (status) {
    case SCORE_RECORD_ALIVE: return ui_text("Alive");
    case SCORE_RECORD_DEAD: return ui_text("Dead");
    case SCORE_RECORD_ESCAPED: return ui_text("Escaped");
    case SCORE_RECORD_REMOVED: return ui_text("Removed");
    default: return ui_text("Unknown");
    }
}

static bool run_history_skip_details(SDL_IOStream* file, s64b* detail_offset)
{
    if (!file)
        return false;

    Sint64 header_pos = SDL_TellIO(file);
    score_run_detail_header_v1 header;
    if (SDL_ReadIO(file, &header, sizeof(header)) != sizeof(header))
        return false;

    if (detail_offset)
        *detail_offset = (s64b)header_pos;

    return score_runs_skip_detail_payload(file, &header);
}
static const char* run_history_race_name(byte idx)
{
    if (!p_info || !p_name || !z_info || idx >= z_info->p_max)
        return ui_text("<unknown>");
    return ui_story_text(p_name + p_info[idx].name);
}
static const char* run_history_monster_name(u16b r_idx)
{
    if (!r_info || !r_name || !z_info || r_idx == 0 || r_idx >= z_info->r_max)
        return ui_text("<unknown>");
    return monster_display_name(r_idx);
}
static void run_history_format_timestamp(u32b utc, bool include_time,
                                         char* out, size_t out_len)
{
    if (!out || out_len == 0)
        return;

    if (!utc) {
        SDL_strlcpy(out, "----", out_len);
        return;
    }

    time_t ts = (time_t)utc;
    struct tm* tm_info = localtime(&ts);
    if (!tm_info) {
        SDL_strlcpy(out, "----", out_len);
        return;
    }

    const char* fmt = include_time ? "%Y-%m-%d %H:%M" : "%Y-%m-%d";
    if (strftime(out, out_len, fmt, tm_info) == 0) {
        SDL_strlcpy(out, "----", out_len);
    }
}

static cptr run_history_fate(const score_record_v1* rec)
{
    /* The persisted English sentinel is also used to identify live scores. */
    if (rec->status == SCORE_RECORD_ALIVE || streq(rec->cause_of_death, "(alive and well)"))
        return ui_text("Living");
    /* Localize only a recorded monster name. A poison death or an account
     * written while hallucinating can name a different cause altogether. */
    int race = rec->killer_race_index;
    if (rec->killer_kind == SCORE_KILLER_MONSTER && race > 0 && z_info
        && race < z_info->r_max && r_info && r_name && r_info[race].name)
    {
        cptr cause = rec->cause_of_death;
        if (prefix(cause, "a ")) cause += 2;
        else if (prefix(cause, "an ")) cause += 3;
        cptr original = r_name + r_info[race].name;
        if (streq(cause, original))
        {
            cptr name = monster_display_name(race);
            if (name != original) return name;
        }
    }
    /* Translate the recorded wording, including non-monster deaths and
     * offscreen/hallucination qualifiers, without exposing unseen attackers. */
    static char display[512];
    character_death_cause(display, sizeof(display), rec->cause_of_death);
    return display;
}

static void run_history_build_summary(const char* player,
                                      const score_record_v1* rec,
                                      char* out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }

    if (!rec) {
        out[0] = '\0';
        return;
    }

    const char* name = (player && *player) ? player : NULL;
    const char* cause = run_history_fate(rec);

    if (name && *cause) {
        strnfmt(out, out_len, "%s: %s", name, cause);
    } else if (name) {
        SDL_strlcpy(out, name, out_len);
    } else if (*cause) {
        SDL_strlcpy(out, cause, out_len);
    } else {
        SDL_strlcpy(out, ui_text("<unknown>"), out_len);
    }
}

static int run_history_compare_date_desc(const void* a, const void* b)
{
    const run_history_entry* ea = (const run_history_entry*)a;
    const run_history_entry* eb = (const run_history_entry*)b;
    const score_record_v1* ra = &ea->record;
    const score_record_v1* rb = &eb->record;

    if (ra->completed_utc > rb->completed_utc)
        return -1;
    if (ra->completed_utc < rb->completed_utc)
        return 1;

    if (ra->record_id > rb->record_id)
        return -1;
    if (ra->record_id < rb->record_id)
        return 1;

    if (ra->created_utc > rb->created_utc)
        return -1;
    if (ra->created_utc < rb->created_utc)
        return 1;

    return 0;
}

static int run_history_compare_rating_desc(const void* a, const void* b)
{
    const run_history_entry* ea = (const run_history_entry*)a;
    const run_history_entry* eb = (const run_history_entry*)b;
    if (ea->rating > eb->rating)
        return -1;
    if (ea->rating < eb->rating)
        return 1;
    return run_history_compare_date_desc(a, b);
}

static void run_history_sort_entries(run_history_entry* entries,
                                     int count,
                                     run_history_sort_order order)
{
    if (!entries || count <= 1)
        return;
    if (order == RUN_HISTORY_SORT_RATING)
        qsort(entries, count, sizeof(run_history_entry),
              run_history_compare_rating_desc);
    else
        qsort(entries, count, sizeof(run_history_entry),
              run_history_compare_date_desc);
}

static void run_history_terminate_strings(score_record_v1* record)
{
    record->player_name[sizeof(record->player_name) - 1] = '\0';
    record->savefile_hint[sizeof(record->savefile_hint) - 1] = '\0';
    record->cause_of_death[sizeof(record->cause_of_death) - 1] = '\0';
    record->killer_name[sizeof(record->killer_name) - 1] = '\0';
}

static int collect_run_history(run_history_entry* out, int capacity)
{
    if (capacity <= 0 || !out)
        return 0;

    char path[1024];
    if (!build_meta_path(path, sizeof(path), SCORE_RUNS_DB_FILENAME))
        return 0;

    safe_setuid_grab();
    SDL_IOStream* file = SDL_IOFromFile(path, "rb");
    safe_setuid_drop();

    if (!file)
        return 0;

    score_db_header header;
    if (!score_runs_validate_history_db(file, &header)
        || SDL_SeekIO(file, sizeof(header), SDL_IO_SEEK_SET) < 0) {
        SDL_CloseIO(file);
        return 0;
    }

    run_history_entry* ring = mem_alloc_array(capacity, run_history_entry);
    if (!ring) {
        SDL_CloseIO(file);
        return 0;
    }

    int stored = 0;
    score_record_v1 temp;
    while (SDL_ReadIO(file, &temp, sizeof(temp)) == sizeof(temp)) {
        run_history_terminate_strings(&temp);
        s64b detail_offset = (s64b)SDL_TellIO(file);
        if (!run_history_skip_details(file, &detail_offset))
            break;
        if (temp.status == SCORE_RECORD_REMOVED)
            continue;
        run_history_entry* slot = &ring[stored % capacity];
        slot->record = temp;
        slot->detail_offset = detail_offset;
        slot->rating = run_history_compute_rating(&temp);
        stored++;
    }

    SDL_CloseIO(file);

    int count = (stored < capacity) ? stored : capacity;
    if (count <= 0) {
        mem_free(ring);
        return 0;
    }

    int start = (stored > capacity) ? (stored % capacity) : 0;
    for (int i = 0; i < count; i++) {
        int idx = (start + i) % capacity;
        out[i] = ring[idx];
    }

    mem_free(ring);
    return count;
}

static bool run_history_find_by_record_id(u32b record_id,
                                          run_history_entry* out)
{
    if (!out)
        return false;

    char path[1024];
    if (!build_meta_path(path, sizeof(path), SCORE_RUNS_DB_FILENAME))
        return false;

    safe_setuid_grab();
    SDL_IOStream* file = SDL_IOFromFile(path, "rb");
    safe_setuid_drop();

    if (!file)
        return false;

    score_db_header header;
    if (!score_runs_validate_history_db(file, &header)
        || SDL_SeekIO(file, sizeof(header), SDL_IO_SEEK_SET) < 0) {
        SDL_CloseIO(file);
        return false;
    }

    score_record_v1 temp;
    while (SDL_ReadIO(file, &temp, sizeof(temp)) == sizeof(temp)) {
        run_history_terminate_strings(&temp);
        s64b detail_offset = (s64b)SDL_TellIO(file);

        if (temp.record_id == record_id) {
            out->record = temp;
            out->detail_offset = detail_offset;
            out->rating = run_history_compute_rating(&temp);
            SDL_CloseIO(file);
            return true;
        }

        if (!run_history_skip_details(file, &detail_offset))
            break;
    }

    SDL_CloseIO(file);
    return false;
}

static int score_run_history_match_quality(const high_score* score,
                                           const run_history_entry* entry)
{
    if (!score || !entry)
        return -1;

    high_score record_score;
    run_history_build_high_score(&entry->record, &record_score);

    if (score_identity_matches(score, &record_score))
        return 1000;

    if (!streq(score->who, record_score.who))
        return -1;

    int quality = 10;

    if (streq(score->how, record_score.how))
        quality += 200;
    if (streq(score->day, record_score.day))
        quality += 100;
    if (score_points(score) == score_points(&record_score))
        quality += 60;
    if (atoi(score->p_h) == atoi(record_score.p_h))
        quality += 30;
    if (atoi(score->p_r) == atoi(record_score.p_r))
        quality += 10;
    if (atoi(score->turns) == atoi(record_score.turns))
        quality += 20;
    if (atoi(score->cur_dun) == atoi(record_score.cur_dun))
        quality += 10;
    if (atoi(score->max_dun) == atoi(record_score.max_dun))
        quality += 10;
    if (score->escaped[0] == record_score.escaped[0])
        quality += 10;
    if (score->morgoth_slain[0] == record_score.morgoth_slain[0])
        quality += 10;

    return quality;
}

static bool show_run_history_detail_for_score(const high_score* score)
{
    if (!score)
        return false;

    const int minimum_quality = 150;

    run_history_refresh_active_run();

    u32b linked_record_id;
    if (scores_version_has_run_links(score_file_active_ctx())
        && score_runs_get_legacy_link(score, &linked_record_id))
    {
        run_history_entry linked_entry;
        if (run_history_find_by_record_id(linked_record_id, &linked_entry))
        {
            int quality = score_run_history_match_quality(score,
                &linked_entry);
            if (quality >= minimum_quality)
            {
                run_history_show_detail(&linked_entry);
                return true;
            }
        }
    }

    run_history_entry entries[RUN_HISTORY_MAX];
    int count = collect_run_history(entries, RUN_HISTORY_MAX);
    int best = -1;
    int best_quality = -1;

    for (int i = 0; i < count; i++)
    {
        int quality = score_run_history_match_quality(score, &entries[i]);
        if (quality < 0)
            continue;

        if (quality > best_quality
            || (quality == best_quality
                && entries[i].rating > entries[best].rating)
            || (quality == best_quality
                && entries[i].rating == entries[best].rating
                && entries[i].record.completed_utc
                    > entries[best].record.completed_utc))
        {
            best = i;
            best_quality = quality;
        }
    }

    if (best < 0 || best_quality < minimum_quality)
        return false;

    run_history_show_detail(&entries[best]);
    return true;
}

#if SIL_SDL_MOBILE_BUILD
static void run_history_show_native_list(run_history_entry* entries, int count)
{
    enum { BACK = -2, SORT = -1, DETAILS = -3, RELOAD = -6 };
    run_history_sort_order order = RUN_HISTORY_SORT_DATE;
    int highlight = 0, scroll = 0;
    bool done = false, follow_highlight = true;
    screen_save();
    screen_push_supporting_panes_hidden();
    run_history_sort_entries(entries, count, order);
    while (!done) {
        Term_clear();
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        sdl_question_menu_begin(ui_text("Run History"));
        sdl_question_menu_set_font_menu(SDL_MENU_FONT_SCORES);
        ui_menu_click_set_outside_cancel_enabled(true);
        sdl_question_menu_set_desc(format(ui_text("%d recorded runs. Sort: %s. Select a hero to open the complete record."),
            count, run_history_sort_label(order)));
        sdl_question_menu_set_scroll_offset_target(&scroll, follow_highlight);
        for (int i = 0; i < count; i++) {
            const score_record_v1* rec = &entries[i].record;
            char date[32], card[512];
            run_history_format_timestamp(rec->completed_utc, true, date, sizeof(date));
            strnfmt(card, sizeof(card),
                ui_text("%s\n%s | %s\nDepth: %d ft | Rating: %d\nSilmarils: %u\n%s"),
                rec->player_name[0] ? character_display_name(rec->character_id, rec->player_name)
                    : (rec->savefile_hint[0] ? rec->savefile_hint : ui_text("Unknown hero")),
                date, score_run_status_label(rec->status), rec->exit_depth * 50,
                entries[i].rating, (unsigned)rec->silmarils,
                rec->status == SCORE_RECORD_ALIVE ? ""
                    : (rec->cause_of_death[0] ? run_history_fate(rec)
                                              : ui_text("No fate recorded")));
            sdl_question_menu_add_entry(i, "", card, TERM_L_WHITE);
        }
        sdl_question_menu_add_button(BACK, ui_text("Back"), TERM_WHITE);
        sdl_question_menu_add_button(SORT, format(ui_text("Sort: %s"), run_history_sort_label(order)), TERM_WHITE);
        sdl_question_menu_add_button(DETAILS, ui_text("Details"), TERM_WHITE);
        sdl_question_menu_add_button(RELOAD, ui_text("Reload"), TERM_WHITE);
        sdl_question_menu_set_highlight(highlight);
        sdl_question_menu_finish();
        Term_fresh();
        follow_highlight = false;
        int ch = inkey(), choice = INT_MIN, action = UI_MENU_CLICK_PRIMARY;
        int navigation = sdl_question_menu_take_navigation();
        if (navigation) ch = navigation < 0 ? '8' : '2';
        if (ui_menu_click_take_action(&choice, &action)) {
            if (choice >= 0 && choice < count) {
                if (action == UI_MENU_CLICK_HOVER || highlight != choice) {
                    highlight = choice;
                    continue;
                }
                ch = '\r';
            } else if (action == UI_MENU_CLICK_HOVER) continue;
            else if (choice == BACK) ch = ESCAPE;
            else if (choice == SORT) ch = 'r';
            else if (choice == DETAILS) ch = '\r';
            else if (choice == RELOAD) ch = 'u';
        }
        sdl_question_menu_clear();
        ui_menu_click_clear();
        ch = steamdeck_menu_key(ch, 'p', 'n');
        if (steamdeck_controls_active()) {
            if (ch == steamdeck_back_key()) ch = ESCAPE;
            else if (ch == steamdeck_confirm_key()) ch = '\r';
            else if (ch == steamdeck_secondary_key()) ch = 'r';
        }
        if (ch == ESCAPE || ch == 'q' || ch == 'Q') done = true;
        else if (ch == 'r' || ch == 'R') {
            order = order == RUN_HISTORY_SORT_DATE ? RUN_HISTORY_SORT_RATING : RUN_HISTORY_SORT_DATE;
            run_history_sort_entries(entries, count, order);
            highlight = scroll = 0;
        } else if (ch == 'u' || ch == 'U') {
            run_history_refresh_active_run();
            int refreshed = collect_run_history(entries, RUN_HISTORY_MAX);
            if (refreshed <= 0) { done = true; continue; }
            count = refreshed;
            run_history_sort_entries(entries, count, order);
            highlight = MIN(highlight, count - 1);
            scroll = 0;
        } else if (ch == '\r' || ch == '\n' || ch == ' ' || ch == '6' || ch == 'y' || ch == 'Y') {
            run_history_show_detail(&entries[highlight]);
        } else if (ch == '2' || ch == 'j') { highlight = MIN(count - 1, highlight + 1); follow_highlight = true; }
        else if (ch == '8' || ch == 'k') { highlight = MAX(0, highlight - 1); follow_highlight = true; }
        else if (ch == 'n' || ch == 'N' || ch == '3') { highlight = MIN(count - 1, highlight + RUN_HISTORY_ROWS); follow_highlight = true; }
        else if (ch == 'p' || ch == 'P' || ch == '4' || ch == '7') { highlight = MAX(0, highlight - RUN_HISTORY_ROWS); follow_highlight = true; }
    }
    sdl_question_menu_clear();
    ui_menu_click_clear();
    screen_pop_supporting_panes_hidden();
    screen_load();
}
#endif

/* Term stores a byte per cell. Reserve the full encoded label before
 * placing the next column, even when SDL renders it in fewer cells. */
static void run_history_heading(cptr label, int row, int col, int width)
{
    if (width <= 0)
        return;
    if ((int)strlen(label) <= width) {
        Term_putstr(col, row, width, TERM_L_UMBER, label);
        return;
    }

    /* Use an initial or a marked abbreviation in narrow tables. */
    int initial = utf8_sequence_len(label);
    int prefix = utf8_safe_prefix_len(label, width - 1);
    if (prefix > initial) {
        Term_putstr(col, row, width, TERM_L_UMBER, format("%.*s.", prefix, label));
    } else if (initial <= width) {
        Term_putstr(col, row, initial, TERM_L_UMBER, label);
    }
}

typedef struct {
    int date, status, depth, score, sils, player, fate;
    bool compact;
} run_history_columns;

static run_history_columns run_history_layout(int width, int status_width,
    int score_width)
{
    int date = MAX(10, (int)strlen(ui_text("Date")));
    int status = MAX(status_width, (int)strlen(ui_text("Status")));
    int depth = MAX(7, (int)strlen(ui_text("Depth")));
    int score = MAX(MAX(score_width, 7), (int)strlen(ui_text("Score")));
    int sils = MAX(4, (int)strlen(ui_text("Sils")));
    int player = MAX(10, (int)strlen(ui_text("Player")));
    int fate = MAX(8, (int)strlen(ui_text("Fate")));
    run_history_columns c = { .date = 2, .fate = -1 };

    c.compact = score_ui_compact_width(width)
        || 8 + date + status + depth + score + sils + player + fate > width;
    if (c.compact) {
        /* Protect the date and numeric values first. Spend spare space on
         * full headings while leaving enough room to identify the player. */
        int summary = MIN(16, MAX(8, width / 4));
        int full_status = status;
        status = utf8_sequence_len(ui_text("Status"));
        status = MAX(status, utf8_sequence_len(ui_text("Alive")));
        status = MAX(status, utf8_sequence_len(ui_text("Dead")));
        status = MAX(status, utf8_sequence_len(ui_text("Escaped")));
        status = MAX(status, utf8_sequence_len(ui_text("Removed")));
        score_width = MAX(6, score_width);
        int full_sils = sils;
        sils = width >= 48 ? 4 : 0;
        int available = width - 2 - status - 5 - score_width - 3 - summary;
        if (sils)
            available -= sils + 1;
        date = available >= 11 ? MIN(date, available - 1) : 0;
        if (date)
            available -= date + 1;
        depth = MIN(depth, 5 + MAX(0, available));
        available -= depth - 5;
        score = MIN(score, score_width + MAX(0, available));
        available -= score - score_width;
        if (full_status - status <= available) {
            available -= full_status - status;
            status = full_status;
        }
        if (sils && full_sils - sils <= available)
            sils = full_sils;
    }
    c.status = c.date + (date ? date + 1 : 0);
    c.depth = c.status + status + 1;
    c.score = c.depth + depth + 1;
    c.sils = c.score + score + 1;
    c.player = c.sils + (sils ? sils + 1 : 0);
    if (!c.compact)
        c.fate = c.player + 1 + MIN(width - c.player - fate - 1,
            MAX(player, MIN(24, (width - c.player) / 2)));
    return c;
}

void do_cmd_run_history(void)
{
    enum {
        RUN_HISTORY_CLICK_SORT = -1,
        RUN_HISTORY_CLICK_BACK = -2,
        RUN_HISTORY_CLICK_DETAILS = -3,
        RUN_HISTORY_CLICK_PREV = -4,
        RUN_HISTORY_CLICK_NEXT = -5
    };
    run_history_refresh_active_run();

    run_history_entry entries[RUN_HISTORY_MAX];
    int count = collect_run_history(entries, RUN_HISTORY_MAX);
    if (count <= 0) {
        msg_print(log_text("No run history is available."));
        return;
    }
#if SIL_SDL_MOBILE_BUILD
    if (sdl_touch_only_device_active()
        || get_sdl_menu_bigger_font_for(SDL_MENU_FONT_SCORES)) {
        run_history_show_native_list(entries, count);
        return;
    }
#endif
    run_history_sort_order sort_order = RUN_HISTORY_SORT_DATE;
    run_history_sort_entries(entries, count, sort_order);

    int page_offset = 0;
    int highlight = 0;
    bool done = false;

    screen_save();
    screen_push_supporting_panes_hidden();
    sdl_push_terminal_menu_scale_for(SDL_MENU_FONT_SCORES);

    while (!done) {
        int term_wid = 80;
        int term_hgt = 24;
        int footer_row;
        int rows;
        int total_pages;
        int last_page_offset;
        bool compact;
        bool steamdeck = steamdeck_controls_active();
        char confirm_label[16] = "";
        char back_label[16] = "";
        char sort_label[16] = "";
        int page_label_row = 1;
        int list_header_row = 3;
        int first_entry_row = 4;

        Term_clear();
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_outside_cancel_enabled(true);
        ui_scroll_area_clear();

        if (steamdeck) {
            score_prompt_label(steamdeck_confirm_key(), "A",
                confirm_label, sizeof(confirm_label));
            score_prompt_label(steamdeck_back_key(), "B",
                back_label, sizeof(back_label));
            score_prompt_label(steamdeck_secondary_key(), "Y",
                sort_label, sizeof(sort_label));
        }

        score_ui_get_term_size(&term_wid, &term_hgt);
        footer_row = term_hgt - 1;
        if (footer_row < 5)
            footer_row = 5;
        rows = footer_row - first_entry_row;
        if (rows < 4)
            rows = 4;
        total_pages = (count + rows - 1) / rows;
        last_page_offset = ((count - 1) / rows) * rows;
        if (last_page_offset < 0)
            last_page_offset = 0;
        int status_width = 7, score_width = 6;
        for (int i = 0; i < count; ++i) {
            cptr status = score_run_status_label(entries[i].record.status);
            status_width = MAX(status_width, (int)strlen(status));
            char rating[24];
            strnfmt(rating, sizeof(rating), "%d", entries[i].rating);
            score_width = MAX(score_width, (int)strlen(rating));
        }
        run_history_columns c = run_history_layout(term_wid, status_width, score_width);
        compact = c.compact;

        if (page_offset < 0)
            page_offset = 0;
        if (page_offset > last_page_offset)
            page_offset = last_page_offset;

        int page = (rows > 0) ? (page_offset / rows) : 0;

        char title[256], sort[256];
        strnfmt(title, sizeof(title),
            ui_text("=== Run History (%d entries) === Page %d of %d ==="),
            count, page + 1, total_pages);
        if (compact || (int)strlen(title) > term_wid)
            strnfmt(title, sizeof(title), ui_text("Run History %d/%d"), page + 1, total_pages);
        if ((int)strlen(title) > term_wid)
            strnfmt(title, sizeof(title), "%d/%d", page + 1, total_pages);
        score_ui_put_fit(TERM_L_BLUE, title, 0, 0, term_wid);

        cptr sort_name = run_history_sort_label(sort_order);
        cptr sort_key = steamdeck ? sort_label : "R";
        strnfmt(sort, sizeof(sort), ui_text("Sort: %s (press [%s] to toggle)"), sort_name, sort_key);
        if (compact || (int)strlen(sort) > term_wid - 2)
            strnfmt(sort, sizeof(sort), ui_text("Sort: %s [%s]"), sort_name, sort_key);
        if ((int)strlen(sort) > term_wid - 2)
            strnfmt(sort, sizeof(sort), "%s [%s]", sort_name, sort_key);
        score_ui_put_fit(TERM_SLATE, sort, page_label_row, 2, term_wid);
        ui_menu_click_add_full_row(RUN_HISTORY_CLICK_SORT, page_label_row);
        run_history_heading(ui_text("Date"), list_header_row, c.date, c.status - c.date - 1);
        run_history_heading(ui_text("Status"), list_header_row, c.status, c.depth - c.status - 1);
        run_history_heading(ui_text("Depth"), list_header_row, c.depth, c.score - c.depth - 1);
        run_history_heading(ui_text("Score"), list_header_row, c.score, c.sils - c.score - 1);
        run_history_heading(ui_text("Sils"), list_header_row, c.sils, c.player - c.sils - 1);
        if (compact) {
            cptr label = ui_text("Player / Fate");
            if ((int)strlen(label) > term_wid - c.player)
                label = ui_text("Player");
            run_history_heading(label, list_header_row, c.player, term_wid - c.player);
        } else {
            run_history_heading(ui_text("Player"), list_header_row, c.player, c.fate - c.player - 1);
            run_history_heading(ui_text("Fate"), list_header_row, c.fate, term_wid - c.fate);
        }

        for (int i = 0; i < rows; i++) {
            int idx = page_offset + i;
            if (idx >= count)
                break;

            const score_record_v1* rec = &entries[idx].record;
            int row_y = first_entry_row + i;

            char date[16];
            run_history_format_timestamp(rec->completed_utc, false, date, sizeof(date));

            char player[96];
            if (rec->player_name[0]) {
                SDL_strlcpy(player, character_display_name(rec->character_id, rec->player_name), sizeof(player));
            } else if (rec->savefile_hint[0]) {
                SDL_strlcpy(player, rec->savefile_hint, sizeof(player));
            } else {
                SDL_strlcpy(player, ui_text("<unknown>"), sizeof(player));
            }

            /* Convert depth to feet */
            int depth_ft = rec->exit_depth * 50;

            bool selected = (idx == highlight);
            byte row_color = selected ? TERM_YELLOW : 
                           (rec->status == SCORE_RECORD_ALIVE) ? TERM_L_GREEN :
                           (rec->silmarils > 0) ? TERM_VIOLET : TERM_WHITE;

            c_prt(row_color, selected ? ">" : " ", row_y, 0);
            ui_menu_click_add_full_row(idx, row_y);
            if (c.status > c.date)
                c_prt(row_color, date, row_y, c.date);
            cptr status = score_run_status_label(rec->status);
            int status_bytes = (int)strlen(status);
            if (status_bytes >= c.depth - c.status)
                status_bytes = utf8_sequence_len(status);
            Term_putstr(c.status, row_y, status_bytes, row_color, status);
            c_prt(row_color, format(compact ? "%4d'" : "%6d'", depth_ft), row_y, c.depth);
            c_prt(row_color, format(compact ? "%6d" : "%7d", entries[idx].rating),
                row_y, c.score);
            if (c.sils < c.player)
                c_prt(row_color, format(compact ? "%1u" : "%3u", (unsigned)rec->silmarils),
                    row_y, c.sils);
            if (compact) {
                char summary[160], summary_fit[160];
                run_history_build_summary(player, rec, summary, sizeof(summary));
                if ((int)strlen(summary) > term_wid - c.player
                    && rec->status == SCORE_RECORD_ALIVE)
                    SDL_strlcpy(summary, player, sizeof(summary));
                truncate_with_ellipsis(summary, summary_fit, sizeof(summary_fit),
                    term_wid - c.player);
                score_ui_put_fit(row_color, summary_fit, row_y, c.player, term_wid);
            } else {
                char cause[160], player_fit[96];
                truncate_preserving_words(player, player_fit,
                    sizeof(player_fit), c.fate - c.player - 1);
                Term_putstr(c.player, row_y, -1, row_color, player_fit);
                truncate_with_ellipsis(run_history_fate(rec), cause,
                    sizeof(cause), term_wid - c.fate);
                Term_putstr(c.fate, row_y, -1, row_color, cause);
            }
        }

        if (steamdeck) {
            char footer[160];
            char footer_full[160];
            char footer_short[120];
            const char* variants[2];

            strnfmt(footer_full, sizeof(footer_full),
                ui_text("D-pad move/page  [%s] details  [%s] sort  [%s] back"),
                confirm_label, sort_label, back_label);
            strnfmt(footer_short, sizeof(footer_short),
                ui_text("[%s] details  [%s] sort  [%s] back"),
                confirm_label, sort_label, back_label);
            variants[0] = footer_full;
            variants[1] = footer_short;
            terminal_prompt_pick_variant(footer, sizeof(footer), term_wid,
                false, variants, N_ELEMENTS(variants));
            score_ui_put_fit(TERM_L_DARK, footer, footer_row, 0, term_wid);
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_DETAILS, 0,
                footer_row, footer, ui_text("details"));
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_SORT, 0,
                footer_row, footer, ui_text("sort"));
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_BACK, 0,
                footer_row, footer, ui_text("back"));
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_PREV, 0,
                footer_row, footer, ui_text("Left"));
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_NEXT, 0,
                footer_row, footer, ui_text("Right"));
        } else if (sdl_touch_only_device_active()) {
            char footer[160];
            const char* variants[] = {
                ui_text("Tap a row to view, tap away to exit"),
                ui_text("Tap to view, tap away to exit"),
                ui_text("Tap to view")
            };

            terminal_prompt_pick_variant(footer, sizeof(footer), term_wid,
                false, variants, N_ELEMENTS(variants));
            score_ui_put_fit(TERM_L_DARK, footer, footer_row, 0, term_wid);
        } else {
            char footer[160];
            const char* variants[] = {
                ui_text("Dir move/page  Enter details  R sort  Esc back"),
                ui_text("Enter details  R sort  Esc back"),
                ui_text("Enter details  Esc back")
            };

            terminal_prompt_pick_variant(footer, sizeof(footer), term_wid,
                false, variants, N_ELEMENTS(variants));
            score_ui_put_fit(TERM_L_DARK, footer, footer_row, 0, term_wid);
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_DETAILS, 0,
                footer_row, footer, ui_text("details"));
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_SORT, 0,
                footer_row, footer, ui_text("sort"));
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_BACK, 0,
                footer_row, footer, ui_text("back"));
            ui_menu_click_add_text_token(RUN_HISTORY_CLICK_NEXT, 0,
                footer_row, footer, "N/P");
        }

        ui_scroll_area_begin(first_entry_row, footer_row - 1,
            SDL_TOUCH_MENU_CATEGORY_OTHER);
        ui_scroll_area_set_indicator(page_offset, last_page_offset);
        ui_scroll_area_set_keys('8', '2', 'n', 'p');

        (void)Term_set_cursor(false);
        Term_fresh();
        bool saved_hide_cursor = hide_cursor;
        hide_cursor = true;
        int ch = inkey();
        hide_cursor = saved_hide_cursor;
        bool click_generated_command = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                ui_menu_click_clear();
                ui_scroll_area_clear();
                if (clicked_choice >= 0 && clicked_choice < count)
                {
                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        highlight = clicked_choice;
                        continue;
                    }
                    if (highlight != clicked_choice)
                    {
                        highlight = clicked_choice;
                        continue;
                    }
                    ch = '\r';
                }
                else if (click_action == UI_MENU_CLICK_HOVER)
                    continue;
                else
                {
                    switch (clicked_choice)
                    {
                    case RUN_HISTORY_CLICK_SORT: ch = 'r'; break;
                    case RUN_HISTORY_CLICK_BACK: ch = ESCAPE; break;
                    case RUN_HISTORY_CLICK_DETAILS: ch = '\r'; break;
                    case RUN_HISTORY_CLICK_PREV: ch = 'p'; break;
                    case RUN_HISTORY_CLICK_NEXT: ch = 'n'; break;
                    default: break;
                    }
                    click_generated_command = true;
                }
            }
            else {
                ui_menu_click_clear();
                ui_scroll_area_clear();
            }
        }

        if (!click_generated_command)
            ch = steamdeck_menu_key(ch, 'p', 'n');

        if (steamdeck) {
            if (ch == steamdeck_back_key())
                ch = ESCAPE;
            else if (ch == steamdeck_confirm_key())
                ch = '\r';
            else if (ch == steamdeck_secondary_key())
                ch = 'r';
        }

        switch (ch) {
        case ESCAPE:
        case 'q':
            done = true;
            break;

        case 'r':
        case 'R':
            sort_order = (sort_order == RUN_HISTORY_SORT_DATE)
                ? RUN_HISTORY_SORT_RATING : RUN_HISTORY_SORT_DATE;
            run_history_sort_entries(entries, count, sort_order);
            page_offset = 0;
            highlight = 0;
            break;

        case 'y':
        case 'Y':
        case ' ':
        case '6':
        case '\r':
        case '\n':
#ifdef ARROW_RIGHT
        case ARROW_RIGHT:
#endif
            run_history_show_detail(&entries[highlight]);
            break;

        case '3':
        case 'n':
        case 'N':
            if (page_offset + rows < count) {
                page_offset += rows;
                if (page_offset > last_page_offset)
                    page_offset = last_page_offset;
                highlight += rows;
                if (highlight >= count)
                    highlight = count - 1;
            } else {
                bell("Already at last page.");
            }
            break;

        case '4':
#ifdef ARROW_LEFT
        case ARROW_LEFT:
#endif
        case '7':
        case '-':
        case 'p':
        case 'P':
            if (page_offset > 0) {
                page_offset -= rows;
                if (page_offset < 0)
                    page_offset = 0;
                if (highlight < page_offset)
                    highlight = page_offset;
            } else {
                bell("Already at first page.");
            }
            break;

        case '8':
        case 'k':
        case 'K':
            if (highlight > 0) {
                highlight--;
                if (highlight < page_offset)
                    page_offset = (highlight / rows) * rows;
            } else {
                bell("Already at top entry.");
            }
            break;

        case '2':
        case 'j':
        case 'J':
            if (highlight + 1 < count) {
                highlight++;
                if (highlight >= page_offset + rows)
                    page_offset = (highlight / rows) * rows;
            } else {
                bell("Already at last entry.");
            }
            break;

        default:
            break;
        }
    }

    sdl_pop_terminal_menu_scale();
    screen_pop_supporting_panes_hidden();
    ui_menu_click_clear();
    ui_scroll_area_clear();
    screen_load();
}
static bool run_history_prepare_artefact_object(
    const score_run_artefact_v1* entry, object_type* out)
{
    if (!entry || !out || !z_info)
        return false;
    if (entry->a_idx <= 0 || entry->a_idx >= z_info->art_max)
        return false;

    object_wipe(out);

#ifdef ALLOW_SPOILERS
    if (make_fake_artefact(out, (byte)entry->a_idx))
        goto prepared;
#endif

    artefact_type* art = &a_info[entry->a_idx];
    if (!art || (art->tval == 0 && art->sval == 0))
        return false;

    s16b k_idx = lookup_kind(art->tval, art->sval);
    if (k_idx <= 0)
        return false;

    object_prep(out, k_idx);
    out->name1 = (byte)entry->a_idx;
    out->pval = art->pval;
    out->att = art->att;
    out->dd = art->dd;
    out->ds = art->ds;
    out->evn = art->evn;
    out->pd = art->pd;
    out->ps = art->ps;
    out->weight = art->weight;

    for (int i = 0; i < art->abilities; i++)
    {
        out->skilltype[i + out->abilities] = art->skilltype[i];
        out->abilitynum[i + out->abilities] = art->abilitynum[i];
    }
    out->abilities += art->abilities;

    if (art->flags3 & (TR3_LIGHT_CURSE))
        out->ident |= IDENT_CURSED;

prepared:
    out->ident |= IDENT_KNOWN | IDENT_SENSE;
    object_known(out);
    return true;
}


static const char* run_detail_panel_names[RUN_PANEL_COUNT] = {
    "General", "Stats", "Abilities", "Milestones", "Artefacts", "Monsters"
};

static const char* run_detail_panel_names_compact[RUN_PANEL_COUNT] = {
    "Gen", "Stat", "Abil", "Mile", "Art", "Mon"
};

enum {
    RUN_DETAIL_CLICK_BACK = -1,
    RUN_DETAIL_CLICK_PREV_PANEL = -2,
    RUN_DETAIL_CLICK_NEXT_PANEL = -3,
    RUN_DETAIL_CLICK_INSPECT = -4,
    RUN_DETAIL_CLICK_SORT = -5,
    RUN_DETAIL_CLICK_GROUP = -6,
    RUN_DETAIL_CLICK_TAB_BASE = -100
};

/* The Stats panel contains both attributes and skills. Let a catalogue
 * distinguish its title from the first subsection without changing the
 * established tab names in other languages. */
static cptr run_history_panel_title(int panel)
{
    if (panel == RUN_PANEL_STATS)
    {
        cptr key = "Stats and Skills";
        cptr combined = ui_text(key);
        if (combined != key) return combined;
    }
    return ui_text(run_detail_panel_names[panel]);
}

static int run_history_detail_tab_choice(run_detail_panel panel)
{
    return RUN_DETAIL_CLICK_TAB_BASE - (int)panel;
}

static bool run_history_detail_choice_to_tab(int choice,
                                             run_detail_panel* panel)
{
    int idx;

    if (choice > RUN_DETAIL_CLICK_TAB_BASE)
        return false;

    idx = RUN_DETAIL_CLICK_TAB_BASE - choice;
    if (idx < 0 || idx >= RUN_PANEL_COUNT)
        return false;

    if (panel)
        *panel = (run_detail_panel)idx;
    return true;
}

static void run_history_draw_panel_tabs(run_detail_panel active,
                                        const bool available[RUN_PANEL_COUNT])
{
    int col = 0;
    int active_idx = (int)active;
    int term_wid = 80;
    int term_hgt = 24;
    score_ui_get_term_size(&term_wid, &term_hgt);
    int hint_width = term_wid;
#ifdef USE_SDL
    /* The floating font controls can cover both header rows. Choose the
     * tab set and its click targets using the unobstructed space. */
    hint_width = sdl_menu_font_button_available_columns(1, term_wid);
    term_wid = sdl_menu_font_button_available_columns(0, term_wid);
#endif
    int full = 0;
    for (int i = 0; i < RUN_PANEL_COUNT; i++)
        full += (int)strlen(run_history_panel_title(i)) + 3;
    bool compact = full - 1 > term_wid;
    cptr names[RUN_PANEL_COUNT];
    int total = 0;
    for (int i = 0; i < RUN_PANEL_COUNT; i++) {
        names[i] = compact ? ui_text(run_detail_panel_names_compact[i])
                           : run_history_panel_title(i);
        total += (int)strlen(names[i]) + 3;
    }
    /* Leave brackets only around the selected tab when the row is tight.
     * If even the short names overflow, scroll the window with selection. */
    bool tight = total - 1 > term_wid;
    int first = 0;
    if (tight) {
        int end = 2;
        for (int i = 0; i <= active_idx; i++)
            end += (int)strlen(names[i]) + (i > 0);
        while (end > term_wid && first < active_idx)
            end -= (int)strlen(names[first++]) + 1;
    }
    for (int i = first; i < RUN_PANEL_COUNT; i++) {
        char buffer[128];
        strnfmt(buffer, sizeof(buffer), i == active_idx ? "[%s]" : tight ? "%s" : " %s ",
            names[i]);
        int bytes = (int)strlen(buffer);
        if (col + bytes > term_wid)
            break;
        byte color = available[i] ? TERM_L_WHITE : TERM_SLATE;
        if (i == active_idx)
            color = available[i] ? TERM_WHITE : TERM_SLATE;
        score_ui_put_fit(color, buffer, 0, col, term_wid);
        ui_menu_click_add(run_history_detail_tab_choice((run_detail_panel)i),
            col, 0, utf8_display_width_n(buffer, bytes));
        col += bytes + 1;
    }
    score_ui_put_fit(TERM_L_DARK, ui_text("Left/Right change views"), 1, 0, hint_width);
    ui_menu_click_add_text_token(RUN_DETAIL_CLICK_PREV_PANEL, 0, 1,
        ui_text("Left/Right change views"), ui_text("Left"));
    ui_menu_click_add_text_token(RUN_DETAIL_CLICK_NEXT_PANEL, 0, 1,
        ui_text("Left/Right change views"), ui_text("Right"));
}

static const char* run_history_monster_sort_labels[RUN_MON_SORT_COUNT] = {
    "First met",
    "Depth (uniques first)"
};

static const char* run_history_monster_group_labels[RUN_MON_GROUP_COUNT] = {
    "Encountered",
    "Uniques"
};

static const run_history_monster_row* g_monster_sort_rows = NULL;
static run_monster_sort_mode g_monster_sort_mode = RUN_MON_SORT_APPEARANCE;

static bool run_history_monster_race_is_unique(u16b r_idx)
{
    if (!r_info || !z_info || r_idx == 0 || r_idx >= z_info->r_max)
        return false;
    if (r_info[r_idx].name == 0)
        return false;
    return (r_info[r_idx].flags1 & RF1_UNIQUE) != 0;
}

static int run_history_monster_group_total(const score_run_detail_block* details,
                                           run_monster_group group)
{
    if (group == RUN_MON_GROUP_UNIQUES) {
        int total = 0;

        if (!r_info || !z_info)
            return 0;
        for (int i = 1; i < z_info->r_max; i++) {
            if (run_history_monster_race_is_unique((u16b)i))
                total++;
        }
        return total;
    }

    if (!details || !details->monsters)
        return 0;
    return MIN(details->header.monster_count,
        details->header.monster_capacity);
}

static const score_run_monster_v1* run_history_find_monster_entry(
    const score_run_detail_block* details, u16b r_idx)
{
    int total;

    if (!details || !details->monsters)
        return NULL;
    total = MIN(details->header.monster_count,
        details->header.monster_capacity);
    for (int i = 0; i < total; i++) {
        if (details->monsters[i].r_idx == r_idx)
            return &details->monsters[i];
    }
    return NULL;
}

static bool run_history_monster_is_unique(const run_history_monster_row* entry)
{
    return entry && run_history_monster_race_is_unique(entry->r_idx);
}

static int run_history_monster_level(const run_history_monster_row* entry)
{
    if (!entry || !r_info || !z_info || entry->r_idx == 0
        || entry->r_idx >= z_info->r_max)
        return -1;
    return r_info[entry->r_idx].level;
}

static int run_history_compare_monsters(const void* va, const void* vb)
{
    int ia = *(const int*)va;
    int ib = *(const int*)vb;
    const run_history_monster_row* ma = &g_monster_sort_rows[ia];
    const run_history_monster_row* mb = &g_monster_sort_rows[ib];

    if (g_monster_sort_mode == RUN_MON_SORT_DEPTH) {
        int a_unique = run_history_monster_is_unique(ma) ? 1 : 0;
        int b_unique = run_history_monster_is_unique(mb) ? 1 : 0;
        if (a_unique != b_unique)
            return (b_unique - a_unique);

        int a_level = run_history_monster_level(ma);
        int b_level = run_history_monster_level(mb);
        if (a_level != b_level)
            return (b_level - a_level);
    }

    if (ma->r_idx != mb->r_idx)
        return (ma->r_idx < mb->r_idx) ? -1 : 1;
    return 0;
}

static run_history_monster_row* run_history_build_monster_rows(
    const score_run_detail_block* details, run_monster_group group,
    run_monster_sort_mode mode, int* out_total)
{
    int total = run_history_monster_group_total(details, group);

    if (out_total)
        *out_total = total;
    if (total <= 0)
        return NULL;

    run_history_monster_row* rows = mem_alloc_array(total,
        run_history_monster_row);
    if (!rows)
        return NULL;

    if (group == RUN_MON_GROUP_UNIQUES) {
        int row = 0;
        for (int i = 1; i < z_info->r_max && row < total; i++) {
            if (!run_history_monster_race_is_unique((u16b)i))
                continue;

            rows[row].r_idx = (u16b)i;
            rows[row].seen = 0;
            rows[row].killed = 0;
            rows[row].deaths = 0;

            const score_run_monster_v1* recorded =
                run_history_find_monster_entry(details, (u16b)i);
            if (recorded) {
                rows[row].seen = recorded->seen;
                rows[row].killed = recorded->killed;
                rows[row].deaths = recorded->deaths;
            }
            row++;
        }
    } else {
        for (int i = 0; i < total; i++) {
            const score_run_monster_v1* recorded = &details->monsters[i];
            rows[i].r_idx = recorded->r_idx;
            rows[i].seen = recorded->seen;
            rows[i].killed = recorded->killed;
            rows[i].deaths = recorded->deaths;
        }
    }

    if (mode == RUN_MON_SORT_APPEARANCE)
        return rows;

    g_monster_sort_rows = rows;
    g_monster_sort_mode = mode;
    int* order = mem_alloc_array(total, int);
    if (!order) {
        g_monster_sort_rows = NULL;
        mem_free(rows);
        if (out_total)
            *out_total = 0;
        return NULL;
    }
    for (int i = 0; i < total; i++)
        order[i] = i;
    qsort(order, total, sizeof(int), run_history_compare_monsters);

    run_history_monster_row* sorted = mem_alloc_array(total,
        run_history_monster_row);
    if (!sorted) {
        mem_free(order);
        g_monster_sort_rows = NULL;
        mem_free(rows);
        if (out_total)
            *out_total = 0;
        return NULL;
    }
    for (int i = 0; i < total; i++)
        sorted[i] = rows[order[i]];

    mem_free(order);
    mem_free(rows);
    g_monster_sort_rows = NULL;
    return sorted;
}

static const char* run_history_monster_sort_label(run_monster_group group,
                                                  run_monster_sort_mode mode)
{
    if (group == RUN_MON_GROUP_UNIQUES) {
        return (mode == RUN_MON_SORT_DEPTH) ? ui_text("Depth") : ui_text("List order");
    }
    return ui_text(run_history_monster_sort_labels[mode]);
}

static int run_history_draw_general_panel(const score_record_v1* rec,
                                          const run_history_entry* entry,
                                          const char* player,
                                          const char* race_name,
                                          const char* status_label,
                                          const char* created,
                                          const char* completed,
                                          bool current_run,
                                          int scroll_top,
                                          int term_hgt,
                                          int term_wid)
{
    char line[160];
    run_detail_text_view view;

    byte status_color = (rec->status == SCORE_RECORD_ALIVE) ? TERM_L_GREEN :
                        (rec->status == SCORE_RECORD_DEAD) ? TERM_L_RED : TERM_ORANGE;

    run_detail_text_view_init(&view, 3, run_history_detail_body_rows(term_hgt, 3),
        scroll_top, term_wid);

    strnfmt(line, sizeof(line), ui_text("Player:      %s"), player);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    strnfmt(line, sizeof(line), ui_text("Race:        %s"), race_name);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    strnfmt(line, sizeof(line), ui_text("Status:      %s"), status_label);
    run_detail_text_view_put(&view, status_color, line);

    strnfmt(line, sizeof(line), ui_text("Rating:      %d points"), entry->rating);
    run_detail_text_view_put(&view, TERM_SLATE, line);
    if (rec->run_flags & SCORE_RUN_FLAG_BLESSED)
        run_detail_text_view_put(&view, TERM_L_GREEN, ui_text("Difficulty:  " RUN_BLESSING_MODE_NAME " (Easy)"));
    run_detail_text_view_blank(&view);

    if (!current_run) {
        strnfmt(line, sizeof(line), ui_text("Started:     %s"), created);
        run_detail_text_view_put(&view, TERM_L_DARK, line);
        strnfmt(line, sizeof(line), "%s%s",
            rec->status == SCORE_RECORD_ALIVE ? ui_text("Last saved:  ") : ui_text("Completed:   "),
            completed);
        run_detail_text_view_put(&view, TERM_L_DARK, line);
    } else {
        strnfmt(line, sizeof(line), ui_text("Started:     %s  (Run in progress)"), created);
        run_detail_text_view_put(&view, TERM_L_GREEN, line);
    }
    run_detail_text_view_blank(&view);

    strnfmt(line, sizeof(line), ui_text("Max depth:      %d ft"), rec->max_depth * 50);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    strnfmt(line, sizeof(line), ui_text("Current depth:  %d ft"), rec->exit_depth * 50);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    byte sil_color = (rec->silmarils > 0) ? TERM_VIOLET : TERM_L_DARK;
    strnfmt(line, sizeof(line), ui_text("Silmarils:      %u"), (unsigned)rec->silmarils);
    run_detail_text_view_put(&view, sil_color, line);
    run_detail_text_view_blank(&view);

    strnfmt(line, sizeof(line), ui_text("Quests completed:     %u"), (unsigned)rec->quests_completed);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    byte unique_color = (rec->uniques_killed > 0) ? TERM_YELLOW : TERM_L_DARK;
    strnfmt(line, sizeof(line), ui_text("Uniques defeated:     %u"), (unsigned)rec->uniques_killed);
    run_detail_text_view_put(&view, unique_color, line);

    byte art_color = (rec->artefacts_found > 0) ? TERM_YELLOW : TERM_L_DARK;
    strnfmt(line, sizeof(line), ui_text("Artefacts found:      %u"), (unsigned)rec->artefacts_found);
    run_detail_text_view_put(&view, art_color, line);

    strnfmt(line, sizeof(line), ui_text("Skills learned:       %u"), (unsigned)rec->skills_learned);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    strnfmt(line, sizeof(line), ui_text("Abilities learned:    %u"), (unsigned)rec->abilities_learned);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);
    run_detail_text_view_blank(&view);

    strnfmt(line, sizeof(line), ui_text("Monsters seen:        %lu"), (unsigned long)rec->kills_seen);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    strnfmt(line, sizeof(line), ui_text("Monsters killed:      %lu"), (unsigned long)rec->kills_total);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    strnfmt(line, sizeof(line), ui_text("Experience gained:    %lu"), (unsigned long)rec->xp_earned);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    strnfmt(line, sizeof(line), ui_text("Turns spent:          %lu"), (unsigned long)rec->turns_spent);
    run_detail_text_view_put(&view, TERM_L_WHITE, line);

    if (rec->status == SCORE_RECORD_DEAD) {
        run_detail_text_view_blank(&view);
        strnfmt(line, sizeof(line), ui_text("Cause of death:  %s"), run_history_fate(rec));
        run_detail_text_view_put(&view, TERM_L_RED, line);
    }

    return view.logical_row;
}

static cptr run_history_stat_label(const score_run_detail_block* details, bool skill, int i)
{
    if (skill) {
        int id = details->skills[i].skill_index;
        return id < S_MAX ? ui_text(skill_names_full[id]) : ui_text("Unknown skill");
    }
    int id = details->stats[i].stat_index;
    return id < A_MAX ? ui_text(stat_names_full[id]) : ui_text("Unknown stat");
}

static cptr run_history_stat_summary(const score_run_detail_block* details, bool skill, int i)
{
    cptr label = run_history_stat_label(details, skill, i);
    if (skill) {
        const score_run_skill_v1* entry = &details->skills[i];
        return format(ui_text("%s\nBase: %d | Current: %d\nStat bonus: %d | Item/other bonus: %d"),
            label, entry->base, entry->current, entry->stat_bonus, entry->item_bonus);
    }
    const score_run_stat_v1* entry = &details->stats[i];
    return format(ui_text("%s\nBase: %d | Drain: %d | Current: %d"),
        label, entry->base, entry->drain, entry->current);
}

static int run_history_draw_stats_panel(const score_run_detail_block* details,
                                        int scroll_top,
                                        int term_hgt,
                                        int term_wid)
{
    run_detail_text_view view;
    run_detail_text_view_init(&view, 3, run_history_detail_body_rows(term_hgt, 3),
        scroll_top, term_wid);

    for (int skill = 0; skill <= 1; ++skill) {
        int count = skill ? (details->skills ? details->skills_count : 0)
                          : (details->stats ? details->stats_count : 0);
        if (skill) run_detail_text_view_blank(&view);
        if (!count) {
            run_detail_text_view_put(&view, TERM_L_DARK, skill
                ? ui_text("No skill data recorded for this run.")
                : ui_text("No stat data recorded for this run."));
            continue;
        }
        run_detail_text_view_put(&view, TERM_L_BLUE,
            skill ? ui_text("=== Skills ===") : ui_text("=== Stats ==="));
        cptr headings[] = { skill ? ui_text("Skill") : ui_text("Stat"),
            ui_text("Base"), skill ? ui_text("Current") : ui_text("Drain"),
            skill ? ui_text("Stat") : ui_text("Current"), ui_text("Other") };
        int columns = skill ? 5 : 4;
        int widths[5] = {0};
        /* A signed 16-bit score fits in six characters, including its sign. */
        for (int j = 0; j < columns; ++j)
            widths[j] = MAX(j ? 6 : 0, (int)strlen(headings[j]));
        for (int i = 0; i < count; ++i) {
            cptr label = run_history_stat_label(details, skill, i);
            widths[0] = MAX(widths[0], (int)strlen(label));
        }
        int needed = columns - 1;
        for (int j = 0; j < columns; ++j) needed += widths[j];
        if (needed > term_wid) {
            for (int i = 0; i < count; ++i)
                run_detail_text_view_put(&view, TERM_L_WHITE,
                    run_history_stat_summary(details, skill, i));
            continue;
        }
        for (int i = -1; i < count; ++i) {
            int y = run_detail_text_view_row_y(&view);
            run_detail_text_view_advance(&view);
            if (y < 0) continue;
            int values[4] = {0};
            if (i >= 0 && skill) {
                const score_run_skill_v1* e = &details->skills[i];
                values[0] = e->base;
                values[1] = e->current;
                values[2] = e->stat_bonus;
                values[3] = e->item_bonus;
            } else if (i >= 0) {
                const score_run_stat_v1* e = &details->stats[i];
                values[0] = e->base;
                values[1] = e->drain;
                values[2] = e->current;
            }
            int x = 0;
            for (int j = 0; j < columns; ++j) {
                cptr cell = i < 0 ? headings[j] : !j
                    ? run_history_stat_label(details, skill, i)
                    : format("%d", values[j-1]);
                /* The terminal stores multibyte headings in byte cells,
                 * but SDL draws their glyphs closer together. Align numbers
                 * with the visible end of each heading. */
                int pad = 0;
                if (j) {
                    int bytes = (int)strlen(headings[j]);
                    int visible = utf8_display_width_n(headings[j], bytes);
                    pad = widths[j] - bytes;
                    if (i >= 0) pad = MAX(0, pad + visible - (int)strlen(cell));
                }
                Term_putstr(x + pad, y, -1, i < 0 ? TERM_L_UMBER : TERM_L_WHITE, cell);
                x += widths[j] + 1;
            }
        }
    }

    return view.logical_row;
}

static void run_history_clamp_list_state(run_detail_list_state* state,
                                         int rows, int total)
{
    if (total <= 0) {
        state->top = 0;
        state->highlight = 0;
        return;
    }
    if (rows < 1)
        rows = 1;
    if (state->highlight < 0)
        state->highlight = 0;
    if (state->highlight >= total)
        state->highlight = total - 1;
    if (state->top < 0)
        state->top = 0;
    if (state->top > total - rows)
        state->top = MAX(total - rows, 0);
    if (state->highlight < state->top)
        state->top = state->highlight;
    if (state->highlight >= state->top + rows)
        state->top = state->highlight - rows + 1;
}

static bool run_history_handle_list_key(run_detail_list_state* state,
                                        int ch, int rows, int total)
{
    if (total <= 0)
        return false;

    switch (ch) {
    case '2':
    case 'j':
    case 'J':
#ifdef ARROW_DOWN
    case ARROW_DOWN:
#endif
        state->highlight++;
        break;
    case '8':
    case 'k':
    case 'K':
#ifdef ARROW_UP
    case ARROW_UP:
#endif
        state->highlight--;
        break;
    case '3':
    case 'n':
    case 'N':
        state->highlight += rows;
        break;
    case '-':
    case '7':
    case 'p':
    case 'P':
        state->highlight -= rows;
        break;
    default:
        return false;
    }

    run_history_clamp_list_state(state, rows, total);
    return true;
}

static int run_history_detail_panel_total(const score_run_detail_block* details,
                                          run_detail_panel panel,
                                          run_monster_group monster_group)
{
    if (!details)
        return 0;

    switch (panel) {
    case RUN_PANEL_ABILITIES:
        return details->ability_count;
    case RUN_PANEL_MILESTONES:
        return details->milestone_count;
    case RUN_PANEL_ARTEFACTS:
        return MIN(details->header.artefact_count,
            details->header.artefact_capacity);
    case RUN_PANEL_MONSTERS:
        return run_history_monster_group_total(details, monster_group);
    default:
        return 0;
    }
}

static run_detail_list_state* run_history_detail_panel_state(
    run_detail_view_state* view, run_detail_panel panel)
{
    if (!view)
        return NULL;

    switch (panel) {
    case RUN_PANEL_ABILITIES:
        return &view->abilities;
    case RUN_PANEL_MILESTONES:
        return &view->milestones;
    case RUN_PANEL_ARTEFACTS:
        return &view->artefacts;
    case RUN_PANEL_MONSTERS:
        return &view->monsters;
    default:
        return NULL;
    }
}

static const char* run_history_format_depth_label(const score_run_milestone_v1* entry,
                                                  char* buffer, size_t len)
{
    if (entry->depth_label[0]) {
        if (suffix(entry->depth_label, " ft"))
            strnfmt(buffer, len, ui_text("%s ft"), format("%.*s",
                (int)strlen(entry->depth_label) - 3, entry->depth_label));
        else
            SDL_utf8strlcpy(buffer, ui_text(entry->depth_label), len);
        return buffer;
    }
    int feet = entry->depth * 50;
    if (feet <= 0) {
        SDL_strlcpy(buffer, "-", len);
        return buffer;
    }
    strnfmt(buffer, len, ui_text("%5d ft"), feet);
    return buffer;
}

static void run_history_timeline_text(const score_record_v1* record,
    const score_run_detail_block* details,
    run_detail_panel panel, int i, char* card, size_t size)
{
    if (panel == RUN_PANEL_ABILITIES) {
        const score_run_ability_v1* item = &details->abilities[i];
        cptr ability = ui_text("Unknown ability");
        cptr skill = item->skill_index < S_MAX ? ui_text(skill_names_full[item->skill_index]) : ui_text("Unknown skill");
        if (b_info && b_name && item->skill_index < S_MAX && item->ability_index < ABILITIES_MAX) {
            ability_type* definition = &b_info[ability_index(item->skill_index, item->ability_index)];
            if (definition->name) ability = ability_display_name(definition);
        }
        strnfmt(card, size, ui_text("%s - %s\nSequence: %u | Turn: %lu\nDepth: %d ft"),
            skill, ability, item->order, (unsigned long)item->player_turn, item->depth * 50);
    } else {
        score_run_milestone_v1 item = details->milestones[i];
        char depth[64], note[1024];
        item.note[sizeof(item.note) - 1] = '\0';
        item.depth_label[sizeof(item.depth_label) - 1] = '\0';
        cptr event = item.note;
        /* Older milestone parsers mistook three leading spaces in the
         * padded depth column for the separator before the event. */
        if (!item.depth_label[0] && !item.depth)
        {
            cptr split = strstr(event, "   ");
            if (split && split - event < (int)sizeof(item.depth_label))
            {
                char label[sizeof(item.depth_label)];
                strnfmt(label, sizeof(label), "%.*s", (int)(split - event), event);
                if (suffix(label, " ft") || streq(label, "Gates")
                    || streq(label, "Chest") || streq(label, "Skeleton"))
                {
                    SDL_strlcpy(item.depth_label, label, sizeof(item.depth_label));
                    event = split + 3;
                }
            }
        }
        /* A score can be opened from the title screen or another run.
         * Use only the recorded hero when identifying a default forge name. */
        character_note_format_for_hero(note, sizeof(note), event,
            record->character_id, record->player_name);
        strnfmt(card, size, ui_text("%s\nTurn: %lu | Depth: %s"),
            note[0] ? note : ui_text("No note"), (unsigned long)item.player_turn,
            run_history_format_depth_label(&item, depth, sizeof(depth)));
        card[utf8_safe_prefix_len(card, (int)strlen(card))] = '\0';
    }
}

static void run_history_empty_panel(cptr message, int term_hgt)
{
    run_detail_text_view view;
    run_detail_text_view_init(&view, 3, run_history_detail_body_rows(term_hgt, 3), 0, Term->wid);
    run_detail_text_view_put(&view, TERM_L_DARK, message);
}

/* Timeline entries use the same translated fields as the phone view.
 * Count records for navigation, but register every physical line for clicks. */
static int run_history_draw_timeline(const score_record_v1* record,
    const score_run_detail_block* details,
    run_detail_panel panel, run_detail_list_state* state, int term_hgt)
{
    bool abilities = panel == RUN_PANEL_ABILITIES;
    int total = abilities ? details->ability_count : details->milestone_count;
    int height = run_history_detail_body_rows(term_hgt, 4);
    if (!total || (abilities ? !details->abilities : !details->milestones)) {
        run_history_empty_panel(abilities
            ? ui_text("No ability timeline recorded for this run.")
            : ui_text("No milestone log recorded for this run."), term_hgt);
        return height;
    }

    char card[512], line[256];
    int width = Term->wid - 1;
    int stride = 1;
    for (int i = 0; i < total; ++i) {
        run_history_timeline_text(record, details, panel, i, card, sizeof(card));
        cptr cursor = card;
        int lines = 0;
        while (run_detail_next_line(&cursor, width, line, sizeof(line))) ++lines;
        stride = MAX(stride, lines);
    }
    int rows = MAX(1, height / stride);
    run_history_clamp_list_state(state, rows, total);
    cptr title = abilities ? format(ui_text("=== Abilities Acquired (%d total) ==="), total)
                           : ui_text("=== Milestones ===");
    c_prt(TERM_L_BLUE, (int)strlen(title) <= width ? title
        : ui_text(run_detail_panel_names[panel]), 2, 0);
    for (int row = 0; row < rows && state->top + row < total; ++row) {
        int i = state->top + row;
        run_history_timeline_text(record, details, panel, i, card, sizeof(card));
        cptr cursor = card;
        for (int j = 0; j < stride && row * stride + j < height; ++j) {
            int y = 4 + row * stride + j;
            ui_menu_click_add_full_row(i, y);
            if (run_detail_next_line(&cursor, width, line, sizeof(line)))
                Term_putstr(0, y, -1, i == state->highlight ? TERM_L_GREEN
                    : j ? TERM_SLATE : TERM_L_WHITE, line);
        }
    }
    return rows;
}

static void run_history_examine_artefact(const score_run_detail_block* details,
                                         const run_detail_list_state* state)
{
    int total = details->header.artefact_count;
    if (total > details->header.artefact_capacity)
        total = details->header.artefact_capacity;
    int idx = state->highlight;
    if (idx < 0 || idx >= total)
        return;
    const score_run_artefact_v1* entry = &details->artefacts[idx];
    object_type fake_obj;
    if (run_history_prepare_artefact_object(entry, &fake_obj)) {
        object_info_screen(&fake_obj);
    } else {
        bell("Artefact information not available.");
    }
}

static void run_history_examine_monster(const score_run_detail_block* details,
                                        const run_detail_list_state* state,
                                        run_monster_group group,
                                        run_monster_sort_mode mode)
{
    int total = 0;
    int idx = state->highlight;
    run_history_monster_row* rows = run_history_build_monster_rows(details,
        group, mode, &total);
    if (!rows || idx < 0 || idx >= total) {
        mem_free(rows);
        return;
    }

    u16b r_idx = rows[idx].r_idx;
    mem_free(rows);

    if (z_info && r_idx > 0 && r_idx < z_info->r_max) {
        screen_save();
        (void)screen_roff(r_idx, NULL);
        screen_load();
    } else {
        bell("Monster information not available.");
    }
}

static int run_history_draw_artefact_panel(const score_run_detail_block* details,
                                           run_detail_list_state* state,
                                           int term_hgt)
{
    int total = details->header.artefact_count;
    if (total > details->header.artefact_capacity)
        total = details->header.artefact_capacity;
    int rows = run_history_detail_body_rows(term_hgt, 5);

    if (total <= 0 || !details->artefacts) {
        run_history_empty_panel(ui_text("No artefact data recorded for this run."), term_hgt);
        return rows;
    }

    run_history_clamp_list_state(state, rows, total);
    c_prt(TERM_L_BLUE, format(ui_text("=== Artefacts Recovered (%d total) ==="), total), 2, 0);
    c_prt(TERM_L_UMBER, ui_text("Artefact"), 4, 4);

    for (int row = 0; row < rows; row++) {
        int idx = state->top + row;
        if (idx >= total)
            break;
        const score_run_artefact_v1* entry = &details->artefacts[idx];
        char full_desc[OBJECT_DESC_LOG_SIZE];
        SDL_strlcpy(full_desc, ui_text("<unknown artefact>"), sizeof(full_desc));
        byte color = TERM_WHITE;
        byte pict_attr = TERM_WHITE;
        char pict_char = '?';
        object_type temp_obj;
        if (run_history_prepare_artefact_object(entry, &temp_obj)) {
            color = TERM_YELLOW;
            object_desc(full_desc, sizeof(full_desc), &temp_obj, true, 0);
            pict_attr = object_attr(&temp_obj);
            pict_char = object_char(&temp_obj);
        } else if (z_info && entry->a_idx > 0 && entry->a_idx < z_info->art_max) {
            artefact_type* art = &a_info[entry->a_idx];
            if (art && art->name[0])
                SDL_strlcpy(full_desc, art->name, sizeof(full_desc));
        }

        bool selected = (idx == state->highlight);
        int y = 5 + row;
        c_prt(selected ? TERM_L_GREEN : color, selected ? ">" : " ", y, 0);
        ui_menu_click_add_full_row(idx, y);
        Term_putch(2, y, pict_attr, pict_char);
        if (use_bigtile)
            Term_putch(3, y, 255, -1);
        score_ui_put_fit(selected ? TERM_L_GREEN : color, full_desc, y, 4,
            Term->wid);
    }

    return rows;
}

static int run_history_draw_monster_panel(const score_run_detail_block* details,
                                          run_detail_list_state* state,
                                          run_monster_group group,
                                          run_monster_sort_mode sort_mode,
                                          int term_hgt)
{
    int term_wid = 80;
    int total = 0;
    int rows = run_history_detail_body_rows(term_hgt, 5);
    run_history_monster_row* entries = run_history_build_monster_rows(details,
        group, sort_mode, &total);

    if (total <= 0 || !entries) {
        mem_free(entries);
        if (group == RUN_MON_GROUP_UNIQUES)
            run_history_empty_panel(ui_text("No unique monsters are defined."), term_hgt);
        else
            run_history_empty_panel(ui_text("No monster encounters were tracked for this run."), term_hgt);
        return rows;
    }

    run_history_clamp_list_state(state, rows, total);

    score_ui_get_term_size(&term_wid, NULL);

    cptr title = group == RUN_MON_GROUP_UNIQUES
        ? ui_text("Unique Monsters") : ui_text("Monster Encounters");
    cptr sort = run_history_monster_sort_label(group, sort_mode);
    char heading[256];
    strnfmt(heading, sizeof(heading), ui_text("=== %s (%d total, %s) ==="),
        title, total, sort);
    bool compact_heading = (int)strlen(heading) > term_wid;
    if (compact_heading)
        strnfmt(heading, sizeof(heading), "%s (%d)", title, total);
    c_prt(TERM_L_BLUE, (int)strlen(heading) <= term_wid ? heading
        : ui_text("Monsters"), 2, 0);
    strnfmt(heading, sizeof(heading), ui_text("Group: %s  (G to change)"),
        ui_text(run_history_monster_group_labels[group]));
    if (compact_heading || (int)strlen(heading) > term_wid)
        strnfmt(heading, sizeof(heading), "%s: %s", ui_text("Sort"), sort);
    c_prt(TERM_L_DARK, (int)strlen(heading) <= term_wid ? heading : sort, 3, 0);
    int seen_width = MAX(5, (int)strlen(ui_text("Seen")));
    int slain_width = MAX(5, (int)strlen(ui_text("Slain")));
    int count_budget = MAX(10, term_wid - 16);
    if (seen_width + slain_width > count_budget) {
        seen_width = MIN(seen_width, MAX(count_budget / 2, count_budget - slain_width));
        slain_width = count_budget - seen_width;
    }
    int slain_col = term_wid - slain_width;
    int seen_col = slain_col - 1 - seen_width;
    run_history_heading(ui_text("Monster"), 4, 2, seen_col - 3);
    run_history_heading(ui_text("Seen"), 4, seen_col, seen_width);
    run_history_heading(ui_text("Slain"), 4, slain_col, slain_width);

    for (int row = 0; row < rows; row++) {
        int idx = state->top + row;
        if (idx >= total)
            break;
        const run_history_monster_row* entry = &entries[idx];
        const char* name = run_history_monster_name(entry->r_idx);
        byte pic_color = TERM_WHITE;
        char pic_char = '?';
        if (z_info && entry->r_idx > 0 && entry->r_idx < z_info->r_max) {
            monster_race* r_ptr = &r_info[entry->r_idx];
            pic_char = monster_char(r_ptr);
            pic_color = monster_attr(r_ptr);
        }

        byte color = (entry->killed > 0) ? TERM_L_GREEN
            : ((group == RUN_MON_GROUP_UNIQUES && entry->seen == 0)
                ? TERM_SLATE : TERM_L_WHITE);
        byte display_color = (idx == state->highlight) ? TERM_YELLOW : color;
        int y = 5 + row;
        bool compact = score_ui_compact_width(term_wid);
        c_prt(display_color, (idx == state->highlight) ? ">" : " ", y, 0);
        ui_menu_click_add_full_row(idx, y);
        Term_putch(2, y, pic_color, pic_char);
        if (use_bigtile) {
            Term_putch(3, y, 255, -1);
        }
        char fitted[256];
        truncate_with_ellipsis(name, fitted, sizeof(fitted), seen_col - 5);
        Term_putstr(4, y, -1, display_color, fitted);
        c_prt(display_color, format(compact ? "%4u" : "%5u", (unsigned)entry->seen),
            y, seen_col);
        c_prt(display_color, format(compact ? "%4u" : "%5u", (unsigned)entry->killed),
            y, slain_col);
    }

    mem_free(entries);
    return rows;
}

#if SIL_SDL_MOBILE_BUILD
enum { RUN_NATIVE_VIEW = -7, RUN_NATIVE_PREV_RECORDS = -8,
    RUN_NATIVE_NEXT_RECORDS = -9, RUN_NATIVE_PAGE_SIZE = 240 };

static int run_history_native_view_picker(run_detail_panel active,
    bool previous_records, bool next_records)
{
    ui_menu_click_begin();
    sdl_question_menu_begin(ui_text("Run record sections"));
    ui_menu_click_set_outside_cancel_enabled(true);
    for (int i = 0; i < RUN_PANEL_COUNT; i++)
        sdl_question_menu_add_entry(1000 + i, "", run_history_panel_title(i),
            i == (int)active ? TERM_L_BLUE : TERM_WHITE);
    if (active == RUN_PANEL_MONSTERS) {
        sdl_question_menu_add_entry(1010, "", ui_text("Change monster group"), TERM_WHITE);
        sdl_question_menu_add_entry(1011, "", ui_text("Change monster sort order"), TERM_WHITE);
    }
    if (previous_records) sdl_question_menu_add_entry(1012, "", ui_text("Previous records"), TERM_WHITE);
    if (next_records) sdl_question_menu_add_entry(1013, "", ui_text("Next records"), TERM_WHITE);
    sdl_question_menu_add_button(RUN_DETAIL_CLICK_BACK, ui_text("Back"), TERM_WHITE);
    sdl_question_menu_finish();
    int result = INT_MIN;
    int options[10], option_count = 0, focus = active;
    for (int i = 0; i < RUN_PANEL_COUNT; i++) options[option_count++] = 1000 + i;
    if (active == RUN_PANEL_MONSTERS) { options[option_count++] = 1010; options[option_count++] = 1011; }
    if (previous_records) options[option_count++] = 1012;
    if (next_records) options[option_count++] = 1013;
    while (result == INT_MIN) {
        sdl_question_menu_set_highlight(options[focus]);
        Term_fresh();
        int ch = inkey(), choice = INT_MIN, action;
        int navigation = sdl_question_menu_take_navigation();
        if (navigation) ch = navigation < 0 ? '8' : '2';
        ch = steamdeck_menu_key(ch, '4', '6');
        if (steamdeck_controls_active()) {
            if (ch == steamdeck_back_key()) ch = ESCAPE;
            else if (ch == steamdeck_confirm_key()) ch = '\r';
        }
        if (ch == '2' || ch == 'j') { focus = MIN(option_count - 1, focus + 1); continue; }
        if (ch == '8' || ch == 'k') { focus = MAX(0, focus - 1); continue; }
        bool picked = ui_menu_click_take_action(&choice, &action);
        if (!picked && (ch == '\r' || ch == '\n' || ch == ' ')) {
            choice = options[focus]; action = UI_MENU_CLICK_PRIMARY; picked = true;
        }
        if (picked) {
            if (action == UI_MENU_CLICK_HOVER) continue;
            if (choice >= 1000 && choice < 1000 + RUN_PANEL_COUNT)
                result = run_history_detail_tab_choice(choice - 1000);
            else if (choice == 1010) result = RUN_DETAIL_CLICK_GROUP;
            else if (choice == 1011) result = RUN_DETAIL_CLICK_SORT;
            else if (choice == 1012) result = RUN_NATIVE_PREV_RECORDS;
            else if (choice == 1013) result = RUN_NATIVE_NEXT_RECORDS;
            else if (choice == RUN_DETAIL_CLICK_BACK) result = 0;
        } else if (ch == ESCAPE || ch == 'q') result = 0;
        else if (ch >= '1' && ch < '1' + RUN_PANEL_COUNT)
            result = run_history_detail_tab_choice(ch - '1');
    }
    sdl_question_menu_clear();
    ui_menu_click_clear();
    return result;
}

static void run_history_native_stats(const score_run_detail_block* details)
{
    score_ui_native_text(TERM_L_BLUE, ui_text("Stats"));
    if (!details->stats_count) score_ui_native_text(TERM_SLATE, ui_text("No stat data recorded."));
    for (int i = 0; details->stats && i < details->stats_count; i++) {
        score_ui_native_text(TERM_WHITE, run_history_stat_summary(details, false, i));
    }
    score_ui_native_text(TERM_L_BLUE, ui_text("Skills"));
    if (!details->skills_count) score_ui_native_text(TERM_SLATE, ui_text("No skill data recorded."));
    for (int i = 0; details->skills && i < details->skills_count; i++) {
        score_ui_native_text(TERM_WHITE, run_history_stat_summary(details, true, i));
    }
}

static void run_history_native_records(const score_record_v1* record,
    const score_run_detail_block* details,
    run_detail_panel panel, run_monster_group group, run_monster_sort_mode sort,
    int first, int total)
{
    int end = MIN(total, first + RUN_NATIVE_PAGE_SIZE);
    run_history_monster_row* monsters = NULL;
    if (panel == RUN_PANEL_MONSTERS)
        monsters = run_history_build_monster_rows(details, group, sort, &total);
    if (!total) score_ui_native_text(TERM_SLATE, ui_text("No records available in this section."));
    for (int i = first; i < end; i++) {
        char card[512];
        if (panel == RUN_PANEL_ABILITIES || panel == RUN_PANEL_MILESTONES) {
            run_history_timeline_text(record, details, panel, i, card, sizeof(card));
        } else if (panel == RUN_PANEL_ARTEFACTS) {
            const score_run_artefact_v1* item = &details->artefacts[i];
            object_type object;
            SDL_strlcpy(card, ui_text("Unknown artefact"), sizeof(card));
            if (run_history_prepare_artefact_object(item, &object))
                object_desc(card, sizeof(card), &object, true, 0);
            else if (a_info && z_info && item->a_idx > 0 && item->a_idx < z_info->art_max)
                SDL_strlcpy(card, a_info[item->a_idx].name, sizeof(card));
        } else if (panel == RUN_PANEL_MONSTERS && monsters) {
            const run_history_monster_row* item = &monsters[i];
            strnfmt(card, sizeof(card), ui_text("%s\nSeen: %u | Slain: %u | Deaths: %u\nMonster depth: %d"),
                run_history_monster_name(item->r_idx), item->seen, item->killed,
                item->deaths, run_history_monster_level(item));
        } else continue;
        sdl_question_menu_add_entry(i, "", card, TERM_L_WHITE);
    }
    mem_free(monsters);
}

static void run_history_show_native_detail(const run_history_entry* entry,
    const score_run_detail_block* details, bool current_run, const char* player,
    const char* race_name, const char* status, const char* created,
    const char* completed)
{
    run_detail_panel panel = RUN_PANEL_GENERAL;
    run_detail_view_state view = {0};
    int first = 0, scroll = 0;
    bool done = false, follow_highlight = false;
    screen_save();
    while (!done) {
        run_detail_list_state* selected = run_history_detail_panel_state(&view, panel);
        int total = run_history_detail_panel_total(details, panel, view.monster_group);
        first = MAX(0, MIN(first, total > 0 ? ((total - 1) / RUN_NATIVE_PAGE_SIZE) * RUN_NATIVE_PAGE_SIZE : 0));
        Term_clear();
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        sdl_question_menu_begin(format(ui_text("Run #%u: %s"), entry->record.record_id, player));
        sdl_question_menu_set_font_menu(SDL_MENU_FONT_SCORES);
        ui_menu_click_set_outside_cancel_enabled(true);
        sdl_question_menu_set_desc(panel == RUN_PANEL_MONSTERS
            ? format("%s | %s | %s", ui_text(run_detail_panel_names[panel]),
                ui_text(run_history_monster_group_labels[view.monster_group]),
                run_history_monster_sort_label(view.monster_group, view.monster_sort_mode))
            : run_history_panel_title(panel));
        sdl_question_menu_set_scroll_offset_target(&scroll, follow_highlight);
        if (panel == RUN_PANEL_GENERAL) {
            score_ui_native_detail_text = true;
            run_history_draw_general_panel(&entry->record, entry, player, race_name,
                status, created, completed, current_run, 0, 24, 80);
            score_ui_native_detail_text = false;
        } else if (panel == RUN_PANEL_STATS) run_history_native_stats(details);
        else run_history_native_records(&entry->record, details, panel, view.monster_group,
            view.monster_sort_mode, first, total);
        sdl_question_menu_add_button(RUN_DETAIL_CLICK_BACK, ui_text("Back"), TERM_WHITE);
        sdl_question_menu_add_button(RUN_NATIVE_VIEW, ui_text("View section"), TERM_WHITE);
        if (panel == RUN_PANEL_ARTEFACTS || panel == RUN_PANEL_MONSTERS)
            sdl_question_menu_add_button(RUN_DETAIL_CLICK_INSPECT, ui_text("Inspect"), TERM_WHITE);
        if (panel == RUN_PANEL_MONSTERS)
            sdl_question_menu_add_button(RUN_DETAIL_CLICK_SORT, ui_text("Sort"), TERM_WHITE);
        else if (first + RUN_NATIVE_PAGE_SIZE < total)
            sdl_question_menu_add_button(RUN_NATIVE_NEXT_RECORDS, ui_text("Next records"), TERM_WHITE);
        if (selected) sdl_question_menu_set_highlight(selected->highlight);
        sdl_question_menu_finish();
        Term_fresh();
        follow_highlight = false;
        int ch = inkey(), choice = INT_MIN, action = UI_MENU_CLICK_PRIMARY;
        int navigation = sdl_question_menu_take_navigation();
        if (navigation) ch = navigation < 0 ? '8' : '2';
        if (ui_menu_click_take_action(&choice, &action)) {
            if (choice >= 0 && selected && choice < total) {
                if (action == UI_MENU_CLICK_HOVER || choice != selected->highlight) {
                    selected->highlight = choice;
                    continue;
                }
                choice = RUN_DETAIL_CLICK_INSPECT;
            } else if (action == UI_MENU_CLICK_HOVER) continue;
        }
        sdl_question_menu_clear();
        ui_menu_click_clear();
        ch = steamdeck_menu_key(ch, '4', '6');
        if (steamdeck_controls_active()) {
            if (ch == steamdeck_back_key()) ch = ESCAPE;
            else if (ch == steamdeck_confirm_key()) ch = '\r';
            else if (ch == steamdeck_secondary_key()) ch = 's';
            else if (ch == steamdeck_alt_action_key()) ch = 'g';
        }
        if (choice == RUN_NATIVE_VIEW) choice = run_history_native_view_picker(panel,
            first > 0, first + RUN_NATIVE_PAGE_SIZE < total);
        run_detail_panel next_panel;
        if (run_history_detail_choice_to_tab(choice, &next_panel)) {
            panel = next_panel; first = scroll = 0;
        } else if (choice == RUN_DETAIL_CLICK_BACK || ch == ESCAPE || ch == 'q' || ch == 'Q') done = true;
        else if (choice == RUN_DETAIL_CLICK_SORT || ch == 's' || ch == 'S') {
            view.monster_sort_mode = (view.monster_sort_mode + 1) % RUN_MON_SORT_COUNT;
            scroll = 0;
        } else if (choice == RUN_DETAIL_CLICK_GROUP || ch == 'g' || ch == 'G') {
            view.monster_group = (view.monster_group + 1) % RUN_MON_GROUP_COUNT;
            first = scroll = 0;
        } else if (!selected && (ch == '2' || ch == '8' || ch == 'n' || ch == 'p')) {
            float density = MAX(1.0f, SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()));
            int step = (int)(48.0f * density) * ((ch == 'n' || ch == 'p') ? 5 : 1);
            scroll = MAX(0, scroll + ((ch == '2' || ch == 'n') ? step : -step));
        } else if (choice == RUN_NATIVE_NEXT_RECORDS || ch == 'n') {
            if (first + RUN_NATIVE_PAGE_SIZE < total) first += RUN_NATIVE_PAGE_SIZE;
            scroll = 0;
        } else if (choice == RUN_NATIVE_PREV_RECORDS || ch == 'p') {
            first = MAX(0, first - RUN_NATIVE_PAGE_SIZE); scroll = 0;
        } else if (ch == '4' || ch == 'h') {
            panel = (panel + RUN_PANEL_COUNT - 1) % RUN_PANEL_COUNT; first = scroll = 0;
        } else if (ch == '6' || ch == 'l') {
            panel = (panel + 1) % RUN_PANEL_COUNT; first = scroll = 0;
        } else if (choice == RUN_DETAIL_CLICK_INSPECT || ch == '\r' || ch == '\n' || ch == ' ' || ch == 'x') {
            if (panel == RUN_PANEL_ARTEFACTS) run_history_examine_artefact(details, &view.artefacts);
            else if (panel == RUN_PANEL_MONSTERS)
                run_history_examine_monster(details, &view.monsters, view.monster_group, view.monster_sort_mode);
        } else if (selected && total) {
            if (ch == '2' || ch == 'j') selected->highlight = MIN(total - 1, selected->highlight + 1);
            else if (ch == '8' || ch == 'k') selected->highlight = MAX(0, selected->highlight - 1);
            first = (selected->highlight / RUN_NATIVE_PAGE_SIZE) * RUN_NATIVE_PAGE_SIZE;
            follow_highlight = true;
        }
    }
    sdl_question_menu_clear();
    ui_menu_click_clear();
    screen_load();
}
#endif

static void run_history_show_detail(const run_history_entry* entry)
{
    if (!entry)
        return;

    const score_record_v1* rec = &entry->record;
    score_run_detail_block details;
    memset(&details, 0, sizeof(details));
    bool have_details = (entry->detail_offset >= 0)
        && score_runs_load_details(entry->detail_offset, &details);

    bool current_run = run_history_is_current(entry);
    if ((!have_details || details.header.monster_count == 0
            || details.header.artefact_count == 0)
        && current_run) {
        score_runs_free_details(&details);
        memset(&details, 0, sizeof(details));
        have_details = score_runs_snapshot_details(&details);
        if (!have_details)
            log_warn("run_history: unable to hydrate live detail payload");
    }

    char player[96];
    if (rec->player_name[0]) {
        SDL_strlcpy(player, character_display_name(rec->character_id, rec->player_name), sizeof(player));
    } else if (rec->savefile_hint[0]) {
        SDL_strlcpy(player, rec->savefile_hint, sizeof(player));
    } else {
        SDL_strlcpy(player, ui_text("<unknown>"), sizeof(player));
    }

    char created[32], completed[32];
    run_history_format_timestamp(rec->created_utc, true, created, sizeof(created));
    run_history_format_timestamp(rec->completed_utc, true, completed, sizeof(completed));

    const char* status = score_run_status_label(rec->status);
    const char* race_name = run_history_race_name(rec->race_id);

#if SIL_SDL_MOBILE_BUILD
    if (sdl_touch_only_device_active()
        || get_sdl_menu_bigger_font_for(SDL_MENU_FONT_SCORES)) {
        run_history_show_native_detail(entry, &details, current_run, player, race_name,
            status, created, completed);
        if (have_details) score_runs_free_details(&details);
        return;
    }
#endif

    bool panel_has_data[RUN_PANEL_COUNT];
    panel_has_data[RUN_PANEL_GENERAL] = true;
    panel_has_data[RUN_PANEL_STATS] = true;
    panel_has_data[RUN_PANEL_ABILITIES] = have_details && details.ability_count > 0;
    panel_has_data[RUN_PANEL_MILESTONES] = have_details && details.milestone_count > 0;
    panel_has_data[RUN_PANEL_ARTEFACTS] = have_details && details.header.artefact_count > 0;
    panel_has_data[RUN_PANEL_MONSTERS] =
        run_history_monster_group_total(&details, RUN_MON_GROUP_UNIQUES) > 0;

    run_detail_panel panel = RUN_PANEL_GENERAL;
    run_detail_view_state view = {0};
    bool done = false;
    int term_hgt = 24;
    int term_wid = 80;
    int general_total_lines = 0;
    int stats_total_lines = 0;

    screen_save();
    sdl_push_terminal_menu_scale_for(SDL_MENU_FONT_SCORES);

    while (!done) {
        bool steamdeck = steamdeck_controls_active();
        char confirm_label[16] = "";
        char back_label[16] = "";
        char sort_label[16] = "";
        char group_label[16] = "";
        char footer_buf[512] = "";
        int active_list_rows = 0;
        int active_list_total = 0;
        int scroll_first_row = 3;
        int scroll_rows = 0;
        bool enable_scroll_area = false;

        Term_clear();
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_outside_cancel_enabled(true);
        ui_scroll_area_clear();

        if (steamdeck) {
            score_prompt_label(steamdeck_confirm_key(), "A",
                confirm_label, sizeof(confirm_label));
            score_prompt_label(steamdeck_back_key(), "B",
                back_label, sizeof(back_label));
            score_prompt_label(steamdeck_secondary_key(), "Y",
                sort_label, sizeof(sort_label));
            score_prompt_label(steamdeck_alt_action_key(), "X",
                group_label, sizeof(group_label));
        }

        score_ui_get_term_size(&term_wid, &term_hgt);
        run_history_draw_panel_tabs(panel, panel_has_data);

        const char* footer = NULL;
        int text_rows = run_history_detail_body_rows(term_hgt, 3);
        int artefact_rows = 0;
        int monster_rows = 0;
        int ability_rows = 0;
        int milestone_rows = 0;

        switch (panel) {
        case RUN_PANEL_GENERAL:
            c_prt(TERM_L_BLUE, format(ui_text("=== Run #%u Details ==="), rec->record_id), 2, 0);
            run_history_clamp_scroll(&view.general_top, text_rows,
                general_total_lines);
            general_total_lines = run_history_draw_general_panel(rec, entry,
                player, race_name, status, created, completed, current_run,
                view.general_top, term_hgt, term_wid);
            footer = steamdeck
                ? ((general_total_lines > text_rows)
                    ? ui_text("D-pad scroll/view  [%s] back")
                    : ui_text("D-pad view  [%s] back"))
                : ((general_total_lines > text_rows)
                    ? ui_text("Dir scroll/view  Esc back")
                    : ui_text("Left/Right view  Esc back"));
            scroll_first_row = 3;
            scroll_rows = text_rows;
            enable_scroll_area = true;
            break;
        case RUN_PANEL_STATS:
            c_prt(TERM_L_BLUE, format(ui_text("=== Run #%u Details ==="), rec->record_id), 2, 0);
            run_history_clamp_scroll(&view.stats_top, text_rows,
                stats_total_lines);
            stats_total_lines = run_history_draw_stats_panel(&details,
                view.stats_top, term_hgt, term_wid);
            footer = steamdeck
                ? ((stats_total_lines > text_rows)
                    ? ui_text("D-pad scroll/view  [%s] back")
                    : ui_text("D-pad view  [%s] back"))
                : ((stats_total_lines > text_rows)
                    ? ui_text("Dir scroll/view  Esc back")
                    : ui_text("Left/Right view  Esc back"));
            scroll_first_row = 3;
            scroll_rows = text_rows;
            enable_scroll_area = true;
            break;
        case RUN_PANEL_ABILITIES:
            ability_rows = run_history_draw_timeline(rec, &details, panel, &view.abilities, term_hgt);
            footer = steamdeck
                ? ui_text("D-pad navigate/view  [%s] back")
                : ui_text("Dir navigate/view  Esc back");
            active_list_rows = ability_rows;
            active_list_total = run_history_detail_panel_total(&details, panel,
                view.monster_group);
            scroll_first_row = 4;
            scroll_rows = run_history_detail_body_rows(term_hgt, 4);
            enable_scroll_area = active_list_total > 0;
            break;
        case RUN_PANEL_MILESTONES:
            milestone_rows = run_history_draw_timeline(rec, &details, panel, &view.milestones, term_hgt);
            footer = steamdeck
                ? ui_text("D-pad navigate/view  [%s] back")
                : ui_text("Dir navigate/view  Esc back");
            active_list_rows = milestone_rows;
            active_list_total = run_history_detail_panel_total(&details, panel,
                view.monster_group);
            scroll_first_row = 4;
            scroll_rows = run_history_detail_body_rows(term_hgt, 4);
            enable_scroll_area = active_list_total > 0;
            break;
        case RUN_PANEL_ARTEFACTS:
            artefact_rows = run_history_draw_artefact_panel(&details, &view.artefacts, term_hgt);
            footer = steamdeck
                ? ui_text("D-pad navigate/view  [%s] inspect  [%s] back")
                : ui_text("Dir navigate/view  Enter inspect  Esc back");
            active_list_rows = artefact_rows;
            active_list_total = run_history_detail_panel_total(&details, panel,
                view.monster_group);
            scroll_first_row = 5;
            scroll_rows = artefact_rows;
            enable_scroll_area = active_list_total > 0;
            break;
        case RUN_PANEL_MONSTERS:
            monster_rows = run_history_draw_monster_panel(&details, &view.monsters,
                view.monster_group, view.monster_sort_mode, term_hgt);
            footer = steamdeck
                ? ui_text("D-pad navigate/view  [%s] inspect  [%s] sort  [%s] group  [%s] back")
                : ui_text("Dir navigate/view  Enter inspect  S sort  G group  Esc back");
            active_list_rows = monster_rows;
            active_list_total = run_history_detail_panel_total(&details, panel,
                view.monster_group);
            scroll_first_row = 5;
            scroll_rows = monster_rows;
            enable_scroll_area = active_list_total > 0;
            break;
        default:
            break;
        }

        if (footer) {
            if (sdl_touch_only_device_active()) {
                SDL_utf8strlcpy(footer_buf,
                    ui_text("Swipe up/down to scroll, left/right to switch tabs, tap away to close"),
                    sizeof(footer_buf));
            } else if (steamdeck) {
                if (panel == RUN_PANEL_GENERAL || panel == RUN_PANEL_STATS ||
                    panel == RUN_PANEL_ABILITIES || panel == RUN_PANEL_MILESTONES) {
                    strnfmt(footer_buf, sizeof(footer_buf), footer, back_label);
                } else if (panel == RUN_PANEL_ARTEFACTS) {
                    strnfmt(footer_buf, sizeof(footer_buf), footer,
                        confirm_label, back_label);
                } else if (panel == RUN_PANEL_MONSTERS) {
                    strnfmt(footer_buf, sizeof(footer_buf), footer,
                        confirm_label, sort_label, group_label, back_label);
                }
            } else {
                SDL_utf8strlcpy(footer_buf, footer, sizeof(footer_buf));
            }

            /* Prefer the gap between shortcuts over a space between a
             * key and its verb when the entire prompt fits on two rows. */
            if ((int)strlen(footer_buf) > term_wid) {
                char* split = NULL;
                for (char* gap = strstr(footer_buf, "  "); gap && gap - footer_buf <= term_wid;
                     gap = strstr(gap + 2, "  ")) {
                    if ((int)strlen(gap + 2) <= term_wid) split = gap;
                }
                if (split) {
                    *split = '\n';
                    memmove(split + 1, split + 2, strlen(split + 2) + 1);
                }
            }
            cptr cursor = footer_buf;
            char line[sizeof(footer_buf)];
            for (int y = term_hgt - 2; y < term_hgt
                && run_detail_next_line(&cursor, term_wid, line, sizeof(line)); ++y) {
                score_ui_put_fit(TERM_L_DARK, line, y, 0, term_wid);
                ui_menu_click_add_text_token(RUN_DETAIL_CLICK_PREV_PANEL, 0,
                    y, line, ui_text("Left"));
                ui_menu_click_add_text_token(RUN_DETAIL_CLICK_NEXT_PANEL, 0,
                    y, line, ui_text("Right"));
                ui_menu_click_add_text_token(RUN_DETAIL_CLICK_BACK, 0,
                    y, line, ui_text("back"));
                if (panel == RUN_PANEL_ARTEFACTS || panel == RUN_PANEL_MONSTERS) {
                    ui_menu_click_add_text_token(RUN_DETAIL_CLICK_INSPECT, 0,
                        y, line, ui_text("inspect"));
                }
                if (panel == RUN_PANEL_MONSTERS) {
                    ui_menu_click_add_text_token(RUN_DETAIL_CLICK_SORT, 0,
                        y, line, ui_text("sort"));
                    ui_menu_click_add_text_token(RUN_DETAIL_CLICK_GROUP, 0,
                        y, line, ui_text("group"));
                }
            }
        }

        if (enable_scroll_area) {
            ui_scroll_area_begin(scroll_first_row,
                scroll_first_row + scroll_rows - 1,
                SDL_TOUCH_MENU_CATEGORY_OTHER);
            ui_scroll_area_set_keys('8', '2', '6', '4');
            if (panel == RUN_PANEL_GENERAL)
                ui_scroll_area_set_indicator(view.general_top,
                    MAX(0, general_total_lines - text_rows));
            else if (panel == RUN_PANEL_STATS)
                ui_scroll_area_set_indicator(view.stats_top,
                    MAX(0, stats_total_lines - text_rows));
            else
                ui_scroll_area_set_indicator(
                    run_history_detail_panel_state(&view, panel)->top,
                    MAX(0, active_list_total - active_list_rows));
        }
        if (ui_scroll_area_add_cols(0, term_wid - 1, 0, 0,
                SDL_TOUCH_MENU_CATEGORY_OTHER))
        {
            ui_scroll_area_set_keys(0, 0, '4', '6');
            ui_scroll_area_set_horizontal_page_mode(true);
            ui_scroll_area_enable_horizontal_page_swipe('4', '6');
        }
        (void)Term_set_cursor(false);
        Term_fresh();

        bool saved_hide_cursor = hide_cursor;
        hide_cursor = true;
        int ch = inkey();
        hide_cursor = saved_hide_cursor;
        bool skip_command = false;
        bool click_generated_command = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action)) {
                run_detail_panel clicked_panel;
                run_detail_list_state* clicked_state =
                    run_history_detail_panel_state(&view, panel);

                if (click_action == UI_MENU_CLICK_HOVER) {
                    if (clicked_choice >= 0 && clicked_state
                        && clicked_choice < active_list_total)
                    {
                        clicked_state->highlight = clicked_choice;
                        run_history_clamp_list_state(clicked_state,
                            active_list_rows, active_list_total);
                    }
                    skip_command = true;
                } else if (run_history_detail_choice_to_tab(clicked_choice,
                           &clicked_panel)) {
                    panel = clicked_panel;
                    skip_command = true;
                } else if (clicked_choice >= 0 && clicked_state
                           && clicked_choice < active_list_total) {
                    if (click_action == UI_MENU_CLICK_SECONDARY
                        && (panel == RUN_PANEL_ARTEFACTS ||
                            panel == RUN_PANEL_MONSTERS))
                    {
                        clicked_state->highlight = clicked_choice;
                        run_history_clamp_list_state(clicked_state,
                            active_list_rows, active_list_total);
                        ch = '\r';
                    } else if (clicked_state->highlight != clicked_choice) {
                        clicked_state->highlight = clicked_choice;
                        run_history_clamp_list_state(clicked_state,
                            active_list_rows, active_list_total);
                        skip_command = true;
                    } else if (panel == RUN_PANEL_ARTEFACTS ||
                               panel == RUN_PANEL_MONSTERS) {
                        ch = '\r';
                    } else {
                        skip_command = true;
                    }
                } else {
                    switch (clicked_choice) {
                    case RUN_DETAIL_CLICK_BACK:
                        ch = ESCAPE;
                        click_generated_command = true;
                        break;
                    case RUN_DETAIL_CLICK_PREV_PANEL:
                        ch = '4';
                        click_generated_command = true;
                        break;
                    case RUN_DETAIL_CLICK_NEXT_PANEL:
                        ch = '6';
                        click_generated_command = true;
                        break;
                    case RUN_DETAIL_CLICK_INSPECT:
                        ch = '\r';
                        click_generated_command = true;
                        break;
                    case RUN_DETAIL_CLICK_SORT:
                        ch = 's';
                        click_generated_command = true;
                        break;
                    case RUN_DETAIL_CLICK_GROUP:
                        ch = 'g';
                        click_generated_command = true;
                        break;
                    default:
                        skip_command = true;
                        break;
                    }
                }
            } else if (ch == UI_MENU_CLICK_WAKE_KEY) {
                skip_command = true;
            }

            ui_menu_click_clear();
            ui_scroll_area_clear();
        }

        if (skip_command)
            continue;

        if (!click_generated_command)
            ch = steamdeck_menu_key(ch, '4', '6');

        if (steamdeck) {
            if (ch == steamdeck_back_key())
                ch = ESCAPE;
            else if (ch == steamdeck_confirm_key())
                ch = '\r';
            else if (ch == steamdeck_secondary_key())
                ch = 's';
            else if (ch == steamdeck_alt_action_key())
                ch = 'g';
        }

        switch (ch) {
        case ESCAPE:
        case 'q':
        case 'Q':
            done = true;
            break;
        case '4':
#ifdef ARROW_LEFT
        case ARROW_LEFT:
#endif
        case 'h':
        case 'H':
            panel = (run_detail_panel)((panel + RUN_PANEL_COUNT - 1) % RUN_PANEL_COUNT);
            break;
        case '6':
#ifdef ARROW_RIGHT
        case ARROW_RIGHT:
#endif
        case 'l':
        case 'L':
            panel = (run_detail_panel)((panel + 1) % RUN_PANEL_COUNT);
            break;
        default: {
            bool handled = false;
            switch (panel) {
            case RUN_PANEL_GENERAL:
                handled = run_history_handle_scroll_key(&view.general_top, ch,
                    text_rows, general_total_lines);
                break;
            case RUN_PANEL_STATS:
                handled = run_history_handle_scroll_key(&view.stats_top, ch,
                    text_rows, stats_total_lines);
                break;
            case RUN_PANEL_ABILITIES:
                handled = run_history_handle_list_key(&view.abilities, ch,
                    ability_rows, details.ability_count);
                break;
            case RUN_PANEL_MILESTONES:
                handled = run_history_handle_list_key(&view.milestones, ch,
                    milestone_rows, details.milestone_count);
                break;
            case RUN_PANEL_ARTEFACTS:
                if (ch == ' ' || ch == '\r' || ch == '\n' ||
                    ch == 'x' || ch == 'X' || ch == 'r' || ch == 'R') {
                    run_history_examine_artefact(&details, &view.artefacts);
                    handled = true;
                } else {
                    int total = details.header.artefact_count;
                    if (total > details.header.artefact_capacity)
                        total = details.header.artefact_capacity;
                    handled = run_history_handle_list_key(&view.artefacts, ch,
                        artefact_rows, total);
                }
                break;
            case RUN_PANEL_MONSTERS:
                if (ch == ' ' || ch == '\r' || ch == '\n' ||
                    ch == 'x' || ch == 'X' || ch == 'r' || ch == 'R') {
                    run_history_examine_monster(&details, &view.monsters,
                        view.monster_group, view.monster_sort_mode);
                    handled = true;
                } else if (ch == 's' || ch == 'S') {
                    view.monster_sort_mode =
                        (run_monster_sort_mode)((view.monster_sort_mode + 1) % RUN_MON_SORT_COUNT);
                    run_history_clamp_list_state(&view.monsters, monster_rows,
                        run_history_monster_group_total(&details,
                            view.monster_group));
                    handled = true;
                } else if (ch == 'g' || ch == 'G') {
                    view.monster_group =
                        (run_monster_group)((view.monster_group + 1)
                            % RUN_MON_GROUP_COUNT);
                    run_history_clamp_list_state(&view.monsters, monster_rows,
                        run_history_monster_group_total(&details,
                            view.monster_group));
                    handled = true;
                } else {
                    int total = run_history_monster_group_total(&details,
                        view.monster_group);
                    handled = run_history_handle_list_key(&view.monsters, ch,
                        monster_rows, total);
                }
                break;
            default:
                handled = false;
                break;
            }
            if (!handled)
                bell("Unknown command.");
            break;
        }
        }
    }

    ui_menu_click_clear();
    ui_scroll_area_clear();

    if (have_details)
        score_runs_free_details(&details);

    sdl_pop_terminal_menu_scale();
    screen_load();
}
