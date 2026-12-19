/* File: dungeon/dungeon-narrative.c */

#include "angband.h"
#include "dungeon-internal.h"
#include "ui/ui-language.h"

int g_banner_force_redraw_remaining = 0;
char g_active_partition_banner_text[1024] = "";
bool g_active_partition_banner_consumes_input = false;
/* Banners shown while resolving a command should survive until the next
 * command prompt rather than being consumed by the arrival action itself. */
bool g_active_partition_banner_skip_next_decay = false;

static struct {
    bool active;
    int y, x, depth;
    s32b turn;
} discovery_banner_entry;

static struct {
    char text[sizeof(g_active_partition_banner_text)];
    bool line_delay, fast_fade;
} narrative_followup;

static int last_partition_pi = -1;
static level_partition_kind last_partition_kind = LEVEL_PART_NONE;

/* Track which partitions have been narrated and the last narrated style. */
static u32b partition_narrated_mask = 0;
static int last_narrated_style_idx = -1;

/* Forward declarations for partition kind helpers (defined later in file). */
static bool is_big_partition_kind(level_partition_kind kind);
static bool is_small_cave_partition_kind(level_partition_kind kind);

char greater_vault_xp_name[80] = "";
bool greater_vault_xp_awarded = false;

void reset_level_entry_tracking(void)
{
#ifdef USE_SDL
    sdl_side_map_pane_forget_level();
#endif
    g_labyrinth_view_active = false;
    clear_active_narrative_banner();
    greater_vault_xp_name[0] = '\0';
    greater_vault_xp_awarded = false;
    last_partition_pi = -1;
    last_partition_kind = LEVEL_PART_NONE;
    partition_narrated_mask = 0;
    last_narrated_style_idx = -1;
}

static byte narrative_banner_turn_setting(void)
{
    if (!op_ptr)
        return DEFAULT_NARRATIVE_BANNER_TURNS;

    if (op_ptr->narrative_banner_turns > NARRATIVE_BANNER_TURNS_MAX)
        return DEFAULT_NARRATIVE_BANNER_TURNS;

    return op_ptr->narrative_banner_turns;
}

bool active_narrative_banner_visible(void)
{
    return g_active_partition_banner_text[0]
        && (g_banner_force_redraw_remaining > 0);
}

cptr active_narrative_banner_text(void)
{
    return active_narrative_banner_visible()
        ? g_active_partition_banner_text
        : "";
}

bool active_narrative_banner_consumes_input(void)
{
    return g_active_partition_banner_consumes_input
        && g_active_partition_banner_text[0]
        && (g_banner_force_redraw_remaining > 0);
}

void clear_active_narrative_banner(void)
{
    if (g_active_partition_banner_text[0])
        sdl_narrative_banner_hidden();
    g_banner_force_redraw_remaining = 0;
    g_active_partition_banner_text[0] = '\0';
    g_active_partition_banner_consumes_input = false;
    g_active_partition_banner_skip_next_decay = false;
    discovery_banner_entry.active = false;
    narrative_followup.text[0] = '\0';
}

bool dismiss_active_narrative_banner(void)
{
    bool was_visible = active_narrative_banner_visible();

    clear_active_narrative_banner();
    return was_visible;
}

bool active_narrative_banner_has_followup(void)
{
    return narrative_followup.text[0] != '\0';
}

static void set_active_narrative_banner(cptr text, bool skip_next_decay)
{
    byte turns = narrative_banner_turn_setting();

    SDL_utf8strlcpy(g_active_partition_banner_text, text,
        sizeof(g_active_partition_banner_text));
    g_active_partition_banner_consumes_input = (turns == 0);
    g_active_partition_banner_skip_next_decay = skip_next_decay;
    g_banner_force_redraw_remaining = turns ? turns : 1;
}

void show_active_narrative_banner_followup(void)
{
    if (!active_narrative_banner_has_followup())
        return;

    discovery_banner_entry.active = false;
    set_active_narrative_banner(narrative_followup.text, false);
    narrative_followup.text[0] = '\0';
    sdl_narrative_banner_show_followup(narrative_followup.line_delay,
        narrative_followup.fast_fade);
}

void advance_narrative_banner_turn(void)
{
    if (g_banner_force_redraw_remaining <= 0)
        return;
    if (g_active_partition_banner_skip_next_decay)
    {
        g_active_partition_banner_skip_next_decay = false;
        return;
    }
    if (--g_banner_force_redraw_remaining != 0)
        return;

    if (active_narrative_banner_has_followup())
        show_active_narrative_banner_followup();
    else
        clear_active_narrative_banner();
}

/*
 * Transition templates for partition narrative.
 * Each template takes (old_S, new_S) as %s arguments.
 */
static const char* transition_templates[] = {
    "The %s gives way to %s.",
    "You leave the %s behind; ahead lies %s.",
    "The %s fades. Now %s surrounds you.",
    "Gone is the %s. In its place, %s.",
    "The %s recedes as %s closes around you.",
};
#define NUM_TRANSITION_TEMPLATES 5

static const char* partition_structural_text(level_partition_kind kind)
{
    switch (kind)
    {
    case LEVEL_PART_LABYRINTH:
        return "The passage splits and twists into a dark labyrinth.";
    case LEVEL_PART_CHASM:
        return "A vast darkness yawns below; only narrow bridges span the gulf.";
    case LEVEL_PART_BIG_CAVE:
        return "A great cavern opens before you, its roof lost in shadow.";
    default:
        return NULL;
    }
}

static const char* big_cave_elemental_text(void)
{
    big_cave_type_t cave_type =
        level_partition_big_cave_type_for_point(p_ptr->py, p_ptr->px);
    switch (cave_type)
    {
    case BIG_CAVE_FIRE:
        return "Searing heat closes around you, and you feel your strength waning.";
    case BIG_CAVE_ICE:
        return "Bitter cold gnaws at your bones, and you shiver with a deathly chill.";
    case BIG_CAVE_POIS:
        return "A noxious miasma fills the air, and poison seeps into your lungs.";
    default:
        return "You feel exposed and vulnerable in this vast empty space.";
    }
}

/* Translate each authored fragment before joining it. Banners follow the
 * interface, while recall and log messages follow the log preference. */
static cptr narrative_fragment(cptr text, bool for_log)
{
    cptr translated = for_log ? ui_message_text(text) : ui_text(text);
    return translated != text ? translated : lore_text(text);
}

static void append_narrative_piece(char* buf, size_t size, const char* text,
    bool for_log)
{
    text = narrative_fragment(text, for_log);
    if (!text || !text[0])
        return;

    if (buf[0])
        SDL_strlcat(buf, " ", size);
    size_t used = strlen(buf);
    SDL_utf8strlcpy(buf + used, text, size - used);
}

static void build_partition_narrative_text(int old_sidx, int new_sidx,
    level_partition_kind kind, char* buf, size_t size, bool for_log)
{
    const char* structural = partition_structural_text(kind);
    bool is_transition;

    if (!buf || size == 0)
        return;
    buf[0] = '\0';

    if (structural)
    {
        append_narrative_piece(buf, size, structural, for_log);
        if (kind == LEVEL_PART_BIG_CAVE)
        {
            const char* elem = big_cave_elemental_text();
            if (elem)
                append_narrative_piece(buf, size, elem, for_log);
        }
    }

    if (is_small_cave_partition_kind(kind))
    {
        append_narrative_piece(buf, size,
            "The air grows close and frowsty in a cramped cave.", for_log);
    }

    is_transition = (old_sidx >= 0 && old_sidx != new_sidx);
    if (is_transition)
    {
        const char* old_s = styles_get_style_short_desc(old_sidx);
        const char* new_s = styles_get_style_short_desc(new_sidx);
        if (old_s && new_s)
        {
            char transition_buf[512];
            int tmpl = rand_int(NUM_TRANSITION_TEMPLATES);
            cptr fmt = narrative_fragment(transition_templates[tmpl], for_log);
            old_s = narrative_fragment(old_s, for_log);
            new_s = narrative_fragment(new_s, for_log);
            strnfmt(transition_buf, sizeof(transition_buf), fmt, old_s, new_s);
            append_narrative_piece(buf, size, transition_buf, false);
        }
        else
        {
            const char* m1 = styles_get_style_m1(new_sidx);
            append_narrative_piece(buf, size, m1, for_log);
        }
    }
    else
    {
        const char* m1 = styles_get_style_m1(new_sidx);
        append_narrative_piece(buf, size, m1, for_log);
    }

    append_narrative_piece(buf, size, styles_get_style_m2(new_sidx), for_log);
}

static void display_narrative_text(cptr text, int narrative_mode,
    bool line_delay)
{
    bool banner_with_delay =
        (narrative_mode == PARTITION_NARRATIVE_BANNER_DELAY);
    bool command_transition = p_ptr && (p_ptr->command_cmd != 0);

    if (!text || !text[0])
        return;

    /* Build the prose even in compact mode: style descriptions and
     * transition templates draw from the gameplay RNG. The area label
     * already appeared on entry, so only retain the movement interruption. */
    if (minimum_text_mode)
    {
        if (command_transition && (narrative_mode == PARTITION_NARRATIVE_BANNER
                || banner_with_delay))
            disturb(0, 0);
        return;
    }

    if (narrative_mode == PARTITION_NARRATIVE_MESSAGE)
    {
        msg_print(text);
        return;
    }

    if ((narrative_mode != PARTITION_NARRATIVE_BANNER)
        && !banner_with_delay)
        return;

    /* Crossing into a narrated partition is a meaningful interruption, not
     * camera maintenance.  Stop normal running and SDL auto-walk before the
     * banner is presented so the player cannot continue through it. */
    if (command_transition)
        disturb(0, 0);

    clear_active_narrative_banner();

    /*
     * Partition entry is detected while cleaning up the movement command,
     * before the dungeon loop's next normal refresh.  Present the completed
     * move first so the player changes grids before the banner begins fading
     * in.  Initial level-entry banners have no active command and retain their
     * normal fade speed.
     */
    if (command_transition)
    {
        /* Do not let either the previous banner or the new banner flash at
         * full opacity on the movement frame before the fade begins. */
        handle_stuff();
        Term_fresh();
    }

    set_active_narrative_banner(ui_text(text), command_transition);
    sdl_narrative_banner_show(line_delay || banner_with_delay, command_transition);
}

static void display_partition_narrative(int old_sidx, int new_sidx,
    level_partition_kind kind)
{
    char buf[1024];

    build_partition_narrative_text(old_sidx, new_sidx, kind, buf, sizeof(buf), true);
    display_narrative_text(buf, PARTITION_NARRATIVE_MESSAGE, false);
}

void display_partition_narrative_banner(int old_sidx, int new_sidx,
    level_partition_kind kind, bool line_delay)
{
    char buf[1024];

    build_partition_narrative_text(old_sidx, new_sidx, kind, buf, sizeof(buf), false);
    /* Discovery and description can be issued by separate callbacks during
     * the same entry. Keep the discovery up while staging the description. */
    if (buf[0] && discovery_banner_entry.active && active_narrative_banner_visible()
        && p_ptr && p_ptr->py == discovery_banner_entry.y
        && p_ptr->px == discovery_banner_entry.x && p_ptr->depth == discovery_banner_entry.depth
        && turn == discovery_banner_entry.turn)
    {
        SDL_strlcpy(narrative_followup.text, buf, sizeof(narrative_followup.text));
        narrative_followup.line_delay = line_delay;
        narrative_followup.fast_fade = (p_ptr->command_cmd != 0);
        return;
    }
    display_narrative_text(buf, PARTITION_NARRATIVE_BANNER, line_delay);
}

void update_labyrinth_view_state(bool handle_now)
{
    if (!p_ptr || p_ptr->is_dead || death_spectator_active())
        return;

    level_partition_kind kind = level_partition_kind_for_point(p_ptr->py, p_ptr->px);
    bool want = (kind == LEVEL_PART_LABYRINTH);

    if (want == g_labyrinth_view_active)
        return;

    g_labyrinth_view_active = want;

    p_ptr->redraw |= (PR_MAP);
    p_ptr->update |= (PU_FORGET_VIEW | PU_UPDATE_VIEW | PU_MONSTERS | PU_DISTANCE);

    if (handle_now)
        handle_stuff();
}

static bool is_big_partition_kind(level_partition_kind kind)
{
    return (kind == LEVEL_PART_LABYRINTH || kind == LEVEL_PART_BIG_CAVE
        || kind == LEVEL_PART_CHASM);
}

static bool is_small_cave_partition_kind(level_partition_kind kind)
{
    return (kind == LEVEL_PART_CAVEY);
}

static cptr partition_entry_message(level_partition_kind kind)
{
    switch (kind)
    {
    case LEVEL_PART_ROOMY:
        return "You have entered a Roomy partition.";
    case LEVEL_PART_CAVEY:
        return "You have entered a Cavey partition.";
    case LEVEL_PART_RUINED:
        return "You have entered a Ruined partition.";
    case LEVEL_PART_LABYRINTH:
        return "You have entered a Labyrinth partition.";
    case LEVEL_PART_CHASM:
        return "You have entered a Chasm partition.";
    case LEVEL_PART_BIG_CAVE:
        return "You have entered a Big Cave partition.";
    default:
        return NULL;
    }
}

static cptr partition_label(level_partition_kind kind, bool for_log)
{
    cptr name;
    switch (kind)
    {
    case LEVEL_PART_ROOMY:
        name = "Rooms";
        break;
    case LEVEL_PART_CAVEY:
        name = "Caves";
        break;
    case LEVEL_PART_RUINED:
        name = "Ruins";
        break;
    case LEVEL_PART_LABYRINTH:
        name = "Labyrinth";
        break;
    case LEVEL_PART_CHASM:
        name = "Chasm";
        break;
    case LEVEL_PART_BIG_CAVE:
        name = "Big Cave";
        /* In compact mode the penalty warning names the element. */
        if (p_ptr && !for_log)
        {
            switch (level_partition_big_cave_type_for_point(
                p_ptr->py, p_ptr->px))
            {
            case BIG_CAVE_FIRE:
                /* The plain UI label "Fire" is the ranged attack command. */
                return ui_story_text("Fire");
            case BIG_CAVE_ICE:
                name = "Cold";
                break;
            case BIG_CAVE_POIS:
                name = "Poison";
                break;
            default:
                break;
            }
        }
        break;
    default:
        return NULL;
    }
    return for_log ? log_text(name) : ui_text(name);
}

static byte partition_discovery_lore_flag(level_partition_kind kind)
{
    if (!p_ptr)
        return 0;

    switch (kind)
    {
    case LEVEL_PART_LABYRINTH:
        return DISC_LORE_LABYRINTH;
    case LEVEL_PART_CHASM:
        return DISC_LORE_CHASM;
    case LEVEL_PART_BIG_CAVE:
    {
        switch (level_partition_big_cave_type_for_point(p_ptr->py, p_ptr->px))
        {
        case BIG_CAVE_ICE:
            return DISC_LORE_BIG_CAVE_ICE;
        case BIG_CAVE_FIRE:
            return DISC_LORE_BIG_CAVE_FIRE;
        case BIG_CAVE_POIS:
            return DISC_LORE_BIG_CAVE_POIS;
        default:
            return 0;
        }
    }
    default:
        return 0;
    }
}

static int discovery_narrative_mode(bool force_message, int narrative_mode)
{
    if (!force_message)
        return narrative_mode;

    if (!op_ptr)
        return PARTITION_NARRATIVE_OFF;

    switch (op_ptr->level_entry_narrative_mode)
    {
    case LEVEL_ENTRY_NARRATIVE_BANNER_DELAY:
        return PARTITION_NARRATIVE_BANNER_DELAY;
    case LEVEL_ENTRY_NARRATIVE_BANNER:
        return PARTITION_NARRATIVE_BANNER;
    case LEVEL_ENTRY_NARRATIVE_MESSAGE:
        return PARTITION_NARRATIVE_MESSAGE;
    default:
        return PARTITION_NARRATIVE_OFF;
    }
}

static bool discovery_narrative_line_delay(bool force_message)
{
    return force_message && op_ptr
        && (op_ptr->level_entry_narrative_mode
            == LEVEL_ENTRY_NARRATIVE_BANNER_DELAY);
}

static cptr partition_discovery_lore_text(level_partition_kind kind)
{
    big_cave_type_t cave_type = BIG_CAVE_NONE;

    if (kind == LEVEL_PART_BIG_CAVE && p_ptr)
        cave_type = level_partition_big_cave_type_for_point(p_ptr->py, p_ptr->px);

    return partition_config_get_discovery_text(kind, cave_type);
}

void gain_discovery_exp(int amount)
{
    s32b before = p_ptr->exp;
    gain_exp(amount);
    /* Fixed experience and the experience cap can reduce the award. */
    if (minimum_text_mode && p_ptr->exp > before)
        msg_format("You gain %d experience.", (int)(p_ptr->exp - before));
}

static void maybe_award_partition_discovery_xp(level_partition_kind kind,
    int narrative_mode, bool line_delay)
{
    byte bit = partition_discovery_lore_flag(kind);
    cptr text = partition_discovery_lore_text(kind);

    if (!bit || !text)
        return;

    if (p_ptr->discovery_lore_flags & bit)
        return;

    p_ptr->discovery_lore_flags |= bit;
    gain_discovery_exp(300);
    if (minimum_text_mode)
        return;
    display_narrative_text(text, narrative_mode, line_delay);
    if ((narrative_mode == PARTITION_NARRATIVE_BANNER
            || narrative_mode == PARTITION_NARRATIVE_BANNER_DELAY) && text[0])
    {
        discovery_banner_entry.active = true;
        discovery_banner_entry.y = p_ptr->py;
        discovery_banner_entry.x = p_ptr->px;
        discovery_banner_entry.depth = p_ptr->depth;
        discovery_banner_entry.turn = turn;
    }
}

static cptr vault_entry_message_for_name(cptr vault_name)
{
    int i;

    if (!vault_name || !vault_name[0])
        return NULL;

    for (i = 0; i < z_info->v_max; i++)
    {
        vault_type* v_ptr = &v_info[i];
        cptr name;

        if (!v_ptr->name)
            continue;

        name = v_name + v_ptr->name;
        if (strcmp(name, vault_name) != 0)
            continue;

        if (!v_ptr->message)
            return NULL;

        return v_text + v_ptr->message;
    }

    return NULL;
}

static void queue_message_recall_only(cptr text)
{
    if (!text || !text[0])
        return;

    if (character_generated && p_ptr && !p_ptr->is_dead)
        message_add(ui_message_text(text), MSG_GENERIC);

    if (!p_ptr)
        return;

    p_ptr->window |= PW_MESSAGE;
    window_stuff();
}

void describe_greater_vault_entry(cptr vault_name)
{
    int narrative_mode = op_ptr ? op_ptr->partition_narrative_mode
                                : PARTITION_NARRATIVE_MESSAGE;
    if (op_ptr && minimum_text_mode && vault_name && vault_name[0])
    {
        /* Vault names used in the journal are labels. Older catalogues
         * also have names in their narrative section. */
        cptr label = log_text(vault_name);
        if (streq(label, vault_name))
            label = log_story_text(vault_name);
        if (narrative_mode == PARTITION_NARRATIVE_OFF)
            queue_message_recall_only(label);
        else
        {
            if (narrative_mode != PARTITION_NARRATIVE_MESSAGE && p_ptr->command_cmd)
                disturb(0, 0);
            msg_print(label);
        }
        return;
    }
    cptr text = vault_entry_message_for_name(vault_name);

    /* A player who found the unique forge before enabling the detour
     * reaches its old site, with an ordinary enchanted anvil instead. */
    if (p_ptr && p_ptr->depth == UTUMNO_FORGE_DEPTH)
    {
        for (int y = 1; y < p_ptr->cur_map_hgt - 1; ++y)
            for (int x = 1; x < p_ptr->cur_map_wid - 1; ++x)
                if (cave_feat[y][x] >= FEAT_FORGE_GOOD_HEAD
                    && cave_feat[y][x] <= FEAT_FORGE_GOOD_TAIL)
                    text = "The great anvil lies cold. An enchanted forge still burns beside it.";
    }

    if (!text)
        return;

    if ((narrative_mode == PARTITION_NARRATIVE_BANNER)
        || (narrative_mode == PARTITION_NARRATIVE_BANNER_DELAY))
    {
        /* Banner mode already shows the text on the main term, so push it
         * directly into recall and refresh message windows immediately. */
        queue_message_recall_only(text);
        display_narrative_text(text, narrative_mode, false);
        return;
    }

    /* Great vault entries should always land in the message log too. */
    msg_print(text);
}

/* Utumno already applies the elemental loss across the whole floor. */
static void warn_big_cave_penalty(big_cave_type_t type)
{
    if (type == BIG_CAVE_FIRE && p_ptr->depth != UTUMNO_DEPTH)
        msg_print("This cave reduces fire, fear and stun resistance by 1.");
    else if (type == BIG_CAVE_ICE && p_ptr->depth != UTUMNO_DEPTH)
        msg_print("This cave reduces cold, fear and stun resistance by 1.");
    else if (type == BIG_CAVE_POIS)
        msg_print("This cave reduces poison, fear and stun resistance by 1.");
    else if (type != BIG_CAVE_NONE)
        msg_print("This cave reduces fear and stun resistance by 1.");
}

/* A sound in the adjoining ice gives a bearing to the optional guardian.
 * Use the partition's first visit, without waking him or revealing his tile. */
static void hint_hoarfrost_court(int pi)
{
    int helcamo = monster_lookup_guid_text("7222d6d7c82f6571");
    if (helcamo <= 0) return;
    for (int i = 1; i < mon_max; ++i)
    {
        const monster_type *m = &mon_list[i];
        if (m->r_idx != helcamo || m->ml
            || level_partition_index_for_point(m->fy, m->fx) != pi) continue;

        int dy = m->fy - p_ptr->py, dx = m->fx - p_ptr->px;
        cptr direction = ABS(dy) > ABS(dx)
            ? (dy < 0 ? "to the north" : "to the south")
            : (dx < 0 ? "to the west" : "to the east");
        msg_format("You hear %s %s.", log_text("ice cracking under heavy footsteps"),
            log_text(direction));
        sound_at(MSG_ICE, m->fy, m->fx);
        return;
    }
}

void handle_partition_entry(bool force_message, int narrative_mode)
{
    if (!p_ptr || p_ptr->is_dead)
        return;

    int pi = level_partition_index_for_point(p_ptr->py, p_ptr->px);
    level_partition_kind kind = level_partition_kind_for_point(p_ptr->py, p_ptr->px);
    int sidx = styles_decode_color_style(cave_color[p_ptr->py][p_ptr->px]);
    big_cave_type_t hazard = minimum_text_mode && kind == LEVEL_PART_BIG_CAVE
        ? level_partition_big_cave_type_for_point(p_ptr->py, p_ptr->px)
        : BIG_CAVE_NONE;

    bool arrival = force_message && !p_ptr->restoring
        && p_ptr->depth == UTUMNO_DEPTH;
    bool vault = cave_info[p_ptr->py][p_ptr->px] & CAVE_G_VAULT;
    if ((pi >= 0) && (pi != last_partition_pi) && !p_ptr->restoring
        && !arrival && !vault && p_ptr->depth != UTUMNO_FORGE_DEPTH)
    {
        if (minimum_text_mode)
        {
            cptr label = partition_label(kind, true);
            if (label && hazard == BIG_CAVE_NONE
                && !(cave_info[p_ptr->py][p_ptr->px] & CAVE_MORGOTH_TUNNEL)
                && discovery_narrative_mode(force_message, narrative_mode)
                    != PARTITION_NARRATIVE_OFF)
                msg_print(label);
        }
        else
        {
            cptr popup_name = partition_label(kind, false);
            queue_message_recall_only(partition_entry_message(kind));
            if (popup_name)
                sdl_popup_notification_show(popup_name);
        }
    }

    /*
     * Greater vaults have their own first-entry narrative.  Their cells carry
     * vault-specific styles, so the generic partition-style banner would be
     * misleading on both first entry and later re-entry after the vault name
     * has been cleared.
     */
    if (vault)
    {
        if (pi >= 0 && pi < 32)
            partition_narrated_mask |= (u32b)(1U << pi);

        last_partition_pi = pi;
        last_partition_kind = kind;
        return;
    }

    bool is_big = is_big_partition_kind(kind);
    bool was_big = is_big_partition_kind(last_partition_kind);
    bool entered_big = false;
    if (force_message)
    {
        entered_big = is_big;
    }
    else if (is_big)
    {
        if (!was_big)
            entered_big = true;
        else if (pi != last_partition_pi || kind != last_partition_kind)
            entered_big = true;
    }

    if (arrival)
        msg_print(log_text("Fire and cold resistance are reduced by 1 throughout this level."));

    if (entered_big && !p_ptr->restoring && hazard != BIG_CAVE_NONE)
        warn_big_cave_penalty(hazard);

    int mode = discovery_narrative_mode(force_message, narrative_mode);
    if (entered_big)
        maybe_award_partition_discovery_xp(
            kind, arrival && mode != PARTITION_NARRATIVE_OFF
                ? PARTITION_NARRATIVE_MESSAGE : mode,
            discovery_narrative_line_delay(force_message));

    if (arrival)
    {
        cptr intro = "The hoist chains are frozen fast. Beneath the ice the furnaces still burn. "
                     "Follow the iron braziers to the ladder.";
        if (!minimum_text_mode && mode != PARTITION_NARRATIVE_MESSAGE)
            queue_message_recall_only(intro);
        display_narrative_text(intro, mode, discovery_narrative_line_delay(true));
        /* The hoist introduction replaces the generic arrival text. */
        narrative_mode = PARTITION_NARRATIVE_OFF;
    }

    if ((pi >= 0) && (pi < 25) && (sidx >= 0))
    {
        u32b bit = (u32b)(1U << pi);
        if (!(partition_narrated_mask & bit))
        {
            if ((narrative_mode == PARTITION_NARRATIVE_BANNER)
                || (narrative_mode == PARTITION_NARRATIVE_BANNER_DELAY))
                display_partition_narrative_banner(
                    last_narrated_style_idx, sidx, kind,
                    narrative_mode == PARTITION_NARRATIVE_BANNER_DELAY);
            else if (narrative_mode == PARTITION_NARRATIVE_MESSAGE)
                display_partition_narrative(last_narrated_style_idx, sidx, kind);

            if (is_small_cave_partition_kind(kind) && !(minimum_text_mode && p_ptr->restoring))
                msg_print("In the natural caves here, torch and lamp drink their fuel twice as fast.");

            if (p_ptr->depth == UTUMNO_DEPTH && !p_ptr->restoring)
                hint_hoarfrost_court(pi);

            partition_narrated_mask |= bit;
            last_narrated_style_idx = sidx;
        }
    }

    last_partition_pi = pi;
    last_partition_kind = kind;
}
