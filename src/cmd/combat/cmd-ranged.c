#include "angband.h"
#include "object/object-desc.h"
#include "ui/ui-language.h"
#include "achievements.h"
#include "achievements-lore.h"
#include "tutorial/tutorial-game.h"
#include "externs.h"
#include "item_set.h"
#include "log/log.h"
#include "monster/monster-tactics.h"
#include "object/object-list.h"
#include "player/killer.h"
#include "metarun.h"
#include "ui/question.h"

/* Projectile sentences supply a possessive ("tu flecha", "votre flèche").
 * Keep inventory headings and names in other languages as authored. */
static void ranged_log_item(char* name, size_t size, const object_type* item,
    int mode)
{
    object_desc(name, size, item, false, mode);
    if ((streq(log_language(), "es") || streq(log_language(), "fr"))
        && streq(item_language(), log_language()))
        item_lowercase_initial(name, size);
}

static void report_shot_effect(cptr format, const monster_type* m_ptr)
{
    char m_poss[MONSTER_DESC_SIZE];
    char english[1536];
    char localized[1536];
    cptr display_format = ui_message_text(format);

    monster_desc(m_poss, sizeof(m_poss), m_ptr, 0x22);
    strnfmt(english, sizeof(english), format, m_poss);
    if (display_format == format)
        msg_print_localized(english, english);
    else
    {
        strnfmt(localized, sizeof(localized), display_format, log_text(m_poss));
        msg_print_localized(english, localized);
    }
}

static void report_power_throw_attack(cptr format, cptr weapon, bool hit,
    cptr target)
{
    char english[1536];
    char localized[1536];
    cptr verb = hit ? "hits" : "misses";
    cptr display_format = ui_message_text(format);

    strnfmt(english, sizeof(english), format, weapon, verb, target);
    if (display_format == format)
        msg_print_localized(english, english);
    else
    {
        cptr target_name = prefix(target, "the ") ? target + 4 : log_text(target);
        /* The Turkish sentence ends in the verb, after the target. */
        if (streq(log_language(), "tr"))
            log_format(localized, sizeof(localized), display_format, weapon,
                target_name, log_text(verb));
        else
            log_format(localized, sizeof(localized), display_format, weapon,
                log_text(verb), target_name);
        msg_print_localized(english, localized);
    }
}

#define THROW_PENDING_NONE -9999
#define ORCISH_LIQUOR_THROW_RANGE 5
static int throw_pending_slot = THROW_PENDING_NONE;

/* A guided ranged shot needs a legal, already-visible subject. Ordinary
 * shots keep their existing targeting and oath prompts unchanged. */
static bool tutorial_ranged_aim_allowed(int range, int ty, int tx, bool exact)
{
    const char *action=tutorial_current_action();
    if (!tutorial_action_waiting()
        || (!strstr(action,"fire") && !strstr(action,"throw"))) return true;
    if (tutorial_game_ranged_path_allowed(range,ty,tx,exact)) return true;
    msg_print("Choose a visible hostile target for this lesson, or skip it.");
    return false;
}

static int breakage_chance(const object_type* o_ptr, bool hit_wall)
{
    int p = 0;

    /* Examine the item type */
    switch (o_ptr->tval)
    {
    /* Always break */
    case TV_FLASK:
    case TV_POTION:
    {
        p = 100;
        break;
    }

    /* Often break */
    case TV_LIGHT:
    {
        /* Jewels don't break */
        if ((o_ptr->tval == TV_LIGHT)
            && ((o_ptr->sval == SV_LIGHT_SILMARIL)
                || (o_ptr->sval == SV_LIGHT_LESSER_JEWEL)))
        {
            p = 0;
        }
        else
        {
            p = 20;
        }
        break;
    }

    /* Sometimes break */
    case TV_ARROW:
    {
        p = 10;

        break;
    }

    /* Rarely break */
    default:
    {
        p = 5;

        break;
    }
    }

    /* double breakage chance if it hit a wall */
    if (hit_wall)
    {
        p *= 2;
        if (p > 100)
            p = 100;
    }
    // Unless they hit a wall, items designed for throwing won't break
    else if (player_can_treat_as_throwing(o_ptr))
    {
        p = 0;
    }

    return (p);
}

/*
 *  Determines if a bow shoots radiant arrows and lights the current grid if so
 */
bool do_radiance(int y, int x, const object_type* j_ptr)
{
    bool radiance = false;
    u32b f1 = 0, f2 = 0, f3 = 0, f4 = 0;

    if (!j_ptr || !j_ptr->k_idx)
        return false;

    object_flags4(j_ptr, &f1, &f2, &f3, &f4);
    radiance = (f2 & TR2_RADIANCE) != 0;

    // If the bow has 'radiance' and the square is dark, then light it
    if (radiance && !(cave_info[y][x] & (CAVE_GLOW)))
    {
        // Give it light
        cave_info[y][x] |= (CAVE_GLOW);

        // Remember the grid
        cave_info[y][x] |= (CAVE_MARK);

        // Fully update the visuals
        p_ptr->update |= (PU_FORGET_VIEW | PU_UPDATE_VIEW | PU_MONSTERS);

        // Update stuff
        update_stuff();

        return (true);
    }
    else
    {
        return (false);
    }
}

extern int archery_range(const object_type* j_ptr)
{
    int range;

    range = (j_ptr->dd * total_ads(j_ptr) * 3) / 2;
    if (range > MAX_RANGE)
        range = MAX_RANGE;

    return (range);
}

/*
 * Convert a thrown attack's distance into one of four penalty bands
 * across the item's maximum range.
 */
static int throwing_range_band(int dist, int max_range)
{
    int band;

    if (max_range <= 1)
        return 1;

    if (dist < 1)
        dist = 1;
    if (dist > max_range)
        dist = max_range;

    band = (((dist - 1) * 4) / (max_range - 1)) + 1;

    if (band < 1)
        band = 1;
    if (band > 4)
        band = 4;

    return band;
}

static int throwing_range_attack_penalty(int dist, int max_range)
{
    return throwing_range_band(dist, max_range);
}

static int throwing_range_ds_penalty(int dist, int max_range)
{
    static const int ds_penalties[4] = { 0, 1, 1, 2 };

    return ds_penalties[throwing_range_band(dist, max_range) - 1];
}

extern int throwing_range(const object_type* i_ptr)
{
    int div;
    int range;
    u32b f1, f2, f3;

    object_flags(i_ptr, &f1, &f2, &f3);

    /* the divisor is the weight + 2lb */
    div = i_ptr->weight + 20;

    /* Restore the original throw-range scaling. */
    range = (weight_limit() / 5) / div;

    /* Max distance of MAX_RANGE */
    if (range > MAX_RANGE)
        range = MAX_RANGE;

    /* Min distance of 1 */
    if (range < 1)
        range = 1;

    return (range);
}

/*
 * Give all adjacent, alert, non-mindless opponents (except one whose
 * coordinates are supplied) a free attack on the player.
 */
void attacks_of_opportunity(int neutralized_y, int neutralized_x)
{
    int i;
    int y, x;
    int start;
    int opportunity_attacks = 0;

    monster_type* m_ptr;
    monster_race* r_ptr;

    start = rand_int(8);

    /* Look for adjacent monsters */
    for (i = start; i < 8 + start; i++)
    {
        y = p_ptr->py + ddy_ddd[i % 8];
        x = p_ptr->px + ddx_ddd[i % 8];

        /* Check Bounds */
        if (!in_bounds(y, x))
            continue;

        // 'Point blank archery' avoids attacks of opportunity from the monster
        // shot at
        if (p_ptr->active_ability[S_ARC][ARC_POINT_BLANK]
            && (neutralized_y == y) && (neutralized_x == x))
            continue;

        // if it is occupied by a monster
        if (cave_m_idx[y][x] > 0)
        {
            m_ptr = &mon_list[cave_m_idx[y][x]];
            r_ptr = &r_info[m_ptr->r_idx];

            // the monster must be alert, not confused, and not fleeing or
            // peaceful
            if ((m_ptr->alertness >= ALERTNESS_ALERT) && !m_ptr->confused
                && (m_ptr->stance != STANCE_FLEEING)
                && !(r_ptr->flags2 & (RF2_MINDLESS))
                && !(r_ptr->flags1 & (RF1_PEACEFUL))
                && monster_abilities_can_react(m_ptr))
            {
                int evn = p_ptr->skill_use[S_EVN];
                opportunity_attacks++;

                if (opportunity_attacks == 1)
                {
                    msg_print("You provoke attacks of opportunity from "
                              "adjacent enemies!");
                }

                p_ptr->skill_use[S_EVN] = evn / 2;
                make_attack_reaction(m_ptr);
                p_ptr->skill_use[S_EVN] = evn;
            }
        }
    }

    return;
}

/*
 * Fire an object from the pack or floor.
 *
 * See "calc_bonuses()" for more calculations and such.
 *
 * Note that "firing" a missile is MUCH better than "throwing" it.
 *
 * Note: "unseen" monsters are very hard to hit.
 *
 * Objects are more likely to break if they "attempt" to hit a monster.
 *
 * The "extra shot" code works by decreasing the amount of energy
 * required to make each shot, spreading the shots out over time.
 *
 * Note that when firing missiles, the launcher multiplier is applied
 * after all the bonuses are added in, making multipliers very useful.
 */
static bool abort_for_valorous_ranged_path(int range, int ty, int tx)
{
    u16b path_g[256];
    int path_n;
    int ty2 = ty;
    int tx2 = tx;

    if (range <= 0)
        return false;

    if (!chosen_oath(OATH_VALOROUS) || oath_invalid(OATH_VALOROUS))
        return false;

    path_n = project_path(
        path_g, range, p_ptr->py, p_ptr->px, &ty2, &tx2, PROJECT_THRU);

    for (int i = 0; i < path_n; i++)
    {
        int y = GRID_Y(path_g[i]);
        int x = GRID_X(path_g[i]);

        /* Stop before hitting walls */
        if (!cave_floor_bold(y, x))
            break;

        if (cave_m_idx[y][x] > 0)
        {
            monster_type* m_ptr = &mon_list[cave_m_idx[y][x]];
            if (m_ptr->ml && (m_ptr->stance == STANCE_FLEEING))
                return abort_for_valorous(m_ptr);
        }
    }

    return false;
}

/* Clip a directional shot to the map boundary along its original heading. */
static void ranged_direction_endpoint(int dir, int range, int* y, int* x)
{
    int dy = ddy[dir], dx = ddx[dir];
    if (dy < 0) range = MIN(range, p_ptr->py);
    if (dy > 0) range = MIN(range, p_ptr->cur_map_hgt - 1 - p_ptr->py);
    if (dx < 0) range = MIN(range, p_ptr->px);
    if (dx > 0) range = MIN(range, p_ptr->cur_map_wid - 1 - p_ptr->px);
    *y = p_ptr->py + dy * range;
    *x = p_ptr->px + dx * range;
}

static bool abort_for_projectile_mercy(monster_type* m_ptr, bool* confirmed)
{
    if (*confirmed || !m_ptr->ml || !merciless_attack(m_ptr)
        || (r_info[m_ptr->r_idx].flags1 & RF1_PEACEFUL))
        return false;
    if (abort_for_mercy(m_ptr))
        return true;
    *confirmed = true;
    return false;
}

/* The first hostile can be checked before launching. Any foe behind it
 * may never be reached, so check that foe only if the projectile gets there. */
static bool abort_for_first_projectile_target(const u16b* path, int length,
    bool* confirmed)
{
    if (*confirmed || !chosen_oath(OATH_MERCY) || oath_invalid(OATH_MERCY))
        return false;
    for (int i = 0; i < length; ++i)
    {
        int y = GRID_Y(path[i]), x = GRID_X(path[i]);
        if (!cave_floor_bold(y, x))
            break;
        int idx = cave_m_idx[y][x];
        if (idx > 0 && !(r_info[mon_list[idx].r_idx].flags1 & RF1_PEACEFUL))
            return abort_for_projectile_mercy(&mon_list[idx], confirmed);
    }
    return false;
}

static bool warding_girdle_can_place_glyph(int y, int x)
{
    if (!in_bounds_fully(y, x))
        return false;
    if ((y == p_ptr->py) && (x == p_ptr->px))
        return false;
    if (cave_m_idx[y][x] != 0)
        return false;
    if (!cave_clean_bold(y, x))
        return false;

    return true;
}

static void warding_girdle_spawn_glyphs(
    int impact_y, int impact_x, int step_dy, int step_dx)
{
    if (step_dy == 0 && step_dx == 0)
        return;

    int pre_y = impact_y - step_dy;
    int pre_x = impact_x - step_dx;
    if (!warding_girdle_can_place_glyph(pre_y, pre_x))
        return;

    int perp_dy = step_dx;
    int perp_dx = -step_dy;

    cave_set_feat(pre_y, pre_x, FEAT_GLYPH);

    int side1_y = pre_y + perp_dy;
    int side1_x = pre_x + perp_dx;
    if (warding_girdle_can_place_glyph(side1_y, side1_x))
        cave_set_feat(side1_y, side1_x, FEAT_GLYPH);

    int side2_y = pre_y - perp_dy;
    int side2_x = pre_x - perp_dx;
    if (warding_girdle_can_place_glyph(side2_y, side2_x))
        cave_set_feat(side2_y, side2_x, FEAT_GLYPH);

    msg_print("A warding girdle flares into being!");
}

/* During command processing, index 1 is the preceding player action because
 * process_player() has already shifted the history and cleared index 0. */
static bool player_moved_on_previous_turn(void)
{
    int action = p_ptr->previous_action[1];

    return (action >= 1) && (action <= 9) && (action != 5);
}

static void restore_target_after_implicit_fire(
    bool target_set, int target_who, int target_row, int target_col)
{
    if (!target_set)
    {
        target_set_monster(0);
        return;
    }

    if (target_who > 0)
    {
        if ((target_who < mon_max) && target_able(target_who))
            target_set_monster(target_who);
        else
            target_set_monster(0);
        return;
    }

    if (in_bounds_fully(target_row, target_col))
        target_set_location(target_row, target_col);
    else
        target_set_monster(0);
}

void do_cmd_fire(int quiver)
{
    if (player_submerged_in_deep_water())
    {
        msg_print("You cannot attack while submerged in deep water.");
        p_ptr->energy_use = 0;
        return;
    }
    if (!tutorial_game_action_allowed(player_active_weapon_kind() == PLAYER_ACTIVE_WEAPON_KIND_THROWING
        ? "throw" : "fire", NULL)) return;
    int dir, item;
    int i, y, x, ty, tx;
    int ty2,
        tx2; // dummy variables needed to pass to the path projection function
    int first_y = 0, first_x = 0;
    int tdis;

    u32b f1 = 0, f2 = 0, f3 = 0, f4 = 0; /* combined projectile/bow flags */
    u32b bow_f1 = 0, bow_f2 = 0, bow_f3 = 0, bow_f4 = 0;
    u32b ammo_f1 = 0, ammo_f2 = 0, ammo_f3 = 0, ammo_f4 = 0;

    int attack_mod = 0, total_attack_mod = 0;
    int total_evasion_mod = 0;
    int hit_result = 0;
    int crit_bonus_dice = 0, slay_bonus_dice = 0;
    int crippling_blow_multiplier = 0;
    int total_dd = 0, total_ds = 0;
    int dam = 0, prt = 0, prt_percent = 100;
    int net_dam = 0;

    int shot;
    int shots = 1;

    object_type* o_ptr;
    object_type* j_ptr;

    object_type* i_ptr;
    object_type object_type_body;

    monster_type* m_ptr;
    monster_race* r_ptr;

    char o_name[OBJECT_DESC_LOG_SIZE];
    char punctuation[20];

    int path_n;
    u16b path_g[256];

    int msec = op_ptr->delay_factor * op_ptr->delay_factor;

    u32b noticed_arrow_flag
        = 0L; // if a slay is noticed on the arrow/bow it is recorded here
    u32b noticed_bow_flag = 0L; // and the arrow/bow will be identified.

    bool noticed_radiance = false;

    bool pierce = false;
    bool targets_remaining = false;
    bool deadly_hail_bonus = false;
    bool puncture = false;
    bool returning_arrow = false;
    bool warding_girdle_active = false;
    bool clear_location_target = false;
    bool mercy_confirmed = false;
    int arrows_spent = 0;
    int selected_arrows = 0;

    /* Both f and F attack with the active ranged weapon. */
    if (quiver != 1
        || player_active_weapon_mode() != PLAYER_ACTIVE_WEAPON_RANGED_1)
    {
        msg_print("You must ready a ranged weapon before making a ranged attack.");
        return;
    }

    if (player_active_weapon_kind() == PLAYER_ACTIVE_WEAPON_KIND_THROWING)
    {
        item = player_active_throwing_weapon_slot();
        if (item < 0)
        {
            msg_print("You have no active throwing weapon.");
            return;
        }
        do_cmd_throw_from_slot(item);
        return;
    }

    /* Get the active bow before asking which ammunition to spend. */
    j_ptr = &inventory[INVEN_BOW];
    if (!j_ptr->tval || !p_ptr->ammo_tval)
    {
        msg_print("You have nothing to fire with.");
        return;
    }

    item = player_quiver_selected_arrow_slot();
    if (item < 0)
    {
        msg_print("You have no arrows in your quiver.");
        return;
    }
    o_ptr = player_quiver_arrow_object(item);
    if (!o_ptr)
    {
        msg_print("You have no arrows in your quiver.");
        return;
    }
    selected_arrows = o_ptr->number;
    returning_arrow = false;
    object_flags4(o_ptr, &ammo_f1, &ammo_f2, &ammo_f3, &ammo_f4);

    /* Base range */
    tdis = archery_range(j_ptr);

    // bow flags
    object_flags4(j_ptr, &bow_f1, &bow_f2, &bow_f3, &bow_f4);

    /* Handle player fear */
    if (p_ptr->afraid)
    {
        /* Message */
        msg_print("You are too afraid to aim properly!");

        /* Done */
        return;
    }

    /* Get a direction (or cancel) */
    if (!get_aim_dir(&dir, tdis) || dir < 1 || dir > 9)
        return;

    /* Start at the player */
    y = p_ptr->py;
    x = p_ptr->px;

    /* Check for "target request" */
    if (dir == 5)
    {
        if (!target_okay(tdis))
        {
            msg_print("You have no target.");
            return;
        }
        ty = p_ptr->target_row;
        tx = p_ptr->target_col;
        clear_location_target = (p_ptr->target_who == 0);
        int idx = cave_m_idx[ty][tx];
        if (idx > 0 && abort_for_projectile_mercy(&mon_list[idx], &mercy_confirmed))
            return;
    }
    else
        ranged_direction_endpoint(dir, tdis, &ty, &tx);

    if (!tutorial_ranged_aim_allowed(tdis,ty,tx,dir==5)) return;

    /* Warn before ranged attacks that might hit fleeing enemies (Oath of Valor) */
    if (abort_for_valorous_ranged_path(tdis, ty, tx))
        return;

    ty2 = ty;
    tx2 = tx;
    path_n = project_path(path_g, tdis, y, x, &ty2, &tx2, PROJECT_THRU);
    if (path_n <= 0)
    {
        msg_print("You cannot fire there.");
        return;
    }
    if (abort_for_first_projectile_target(path_g, path_n, &mercy_confirmed))
        return;

    /* Get local object */
    i_ptr = &object_type_body;

    /* Obtain a local object */
    object_copy(i_ptr, o_ptr);

    /* Combine the bow and ammunition flags for generic shot effects. */
    f1 = bow_f1 | ammo_f1;
    f2 = bow_f2 | ammo_f2;
    f3 = bow_f3 | ammo_f3;
    f4 = bow_f4 | ammo_f4;

    /* Determine the base attack score */
    attack_mod = (p_ptr->skill_use[S_ARC] + i_ptr->att);

    /* Single object */
    i_ptr->number = 1;

    /* Set pickup on fired arrow */
    i_ptr->pickup = true;
    i_ptr->pickup_slot = INVEN_QUIVER1;
    p_ptr->redraw |= PR_QUIVER;

    /* Set bonus: warding girdle glyphs on impact */
    warding_girdle_active
        = item_sets_warding_girdle_active_for_artefact(i_ptr->name1);

    /* Sound */
    sound(MSG_SHOOT);
    if (use_sound) {
        Term_xtra(TERM_XTRA_DELAY, 350);
    }

    /* Describe the object */
    ranged_log_item(o_name, sizeof(o_name), i_ptr, 3);

    /* Skirmishing makes the shot a half-energy action after movement. */
    if (p_ptr->active_ability[S_ARC][ARC_SKIRMISHING]
        && wearing_only_light_armour() && player_moved_on_previous_turn())
    {
        p_ptr->energy_use = 50;
    }
    else
    {
        p_ptr->energy_use = 100;
    }

    // store the action type
    p_ptr->previous_action[0] = ACTION_ARCHERY;
    tutorial_game_action_done("fire", &inventory[INVEN_BOW]);

    if (p_ptr->active_ability[S_ARC][ARC_DEADLY_HAIL])
    {
        deadly_hail_bonus = p_ptr->killed_enemy_with_arrow;
    }

    p_ptr->killed_enemy_with_arrow = false;

    /* Hack -- Handle stuff */
    handle_stuff();

    /* If the bow has 'radiance', then light the starting square */
    noticed_radiance = do_radiance(y, x, j_ptr) || do_radiance(y, x, i_ptr);

    for (shot = 0; shot < shots; shot++)
    {
        if (shot >= selected_arrows)
            break;
        bool hit_wall = false;
        bool ghost_arrow = false;
        bool warding_girdle_triggered = false;
        int missed_monsters = 0;
        int final_y = GRID_Y(path_g[path_n - 1]);
        int final_x = GRID_X(path_g[path_n - 1]);
        int last_step_dy = 0;
        int last_step_dx = 0;

        // abort the later shot(s) if there is no target on the trajectory
        if ((shot > 0) && !targets_remaining)
            break;
        targets_remaining = false;

        /* Reduce and describe inventory */
        if (!returning_arrow)
            arrows_spent++;

        /* Project along the path */
        for (i = 0; i < path_n; ++i)
        {
            int oy = y;
            int ox = x;

            int ny = GRID_Y(path_g[i]);
            int nx = GRID_X(path_g[i]);
            int step_dy = ny - oy;
            int step_dx = nx - ox;

            last_step_dy = step_dy;
            last_step_dx = step_dx;

            /* Hack -- Stop before hitting walls */
            if (!cave_floor_bold(ny, nx))
            {
                // if the arrow hasn't already stopped, do some things...
                if (!ghost_arrow)
                {
                    hit_wall = true;
                    sound_at(MSG_HITWALL, ny, nx);

                    // record resting place of arrow
                    final_y = y;
                    final_x = x;

                    if (warding_girdle_active && !warding_girdle_triggered)
                    {
                        warding_girdle_spawn_glyphs(ny, nx, step_dy, step_dx);
                        warding_girdle_triggered = true;
                    }

                    // Show collision
                    /* Only do visuals if the player can "see" the missile */
                    if (panel_contains(ny, nx))
                    {
                        /* Obtain the bolt pict */
                        u16b p = bolt_pict(y, x, y, x, GF_ARROW);

                        /* Extract attr/char */
                        byte a = PICT_A(p);
                        char c = PICT_C(p);

                        /* Display the visual effects */
                        print_rel(c, a, ny, nx);

                        move_cursor_relative(ny, nx);
                        Term_fresh();
                        Term_xtra(TERM_XTRA_DELAY, 25 * op_ptr->delay_factor);
                        lite_spot(ny, nx);
                        Term_fresh();
                    }

                    /* Delay anyway for consistency */
                    else
                    {
                        /* Pause anyway, for consistancy */
                        Term_xtra(TERM_XTRA_DELAY, 25 * op_ptr->delay_factor);
                    }
                }

                break;
            }

            /* Advance */
            x = nx;
            y = ny;

            // after an arrow has stopped, keep looking along the path,
            // but don't attempt to hit creatures, or display graphics or
            // anything
            if (ghost_arrow)
            {
                if (cave_m_idx[y][x] > 0)
                {
                    if (!forgo_attacking_unwary
                        || ((&mon_list[cave_m_idx[y][x]])->alertness
                            >= ALERTNESS_ALERT))
                        targets_remaining = true;
                }

                continue;
            }

            /* If the bow has 'radiance', then light the square being passed
             * over */
            noticed_radiance
                = do_radiance(y, x, j_ptr) || do_radiance(y, x, i_ptr)
                || noticed_radiance;

            /* Only do visuals if the player can "see" the missile */
            if (panel_contains(y, x) && player_can_see_bold(y, x))
            {
                /* Obtain the bolt pict */
                u16b p = bolt_pict(oy, ox, y, x, GF_ARROW);

                /* Extract attr/char */
                byte a = PICT_A(p);
                char c = PICT_C(p);

                /* Display the visual effects */
                print_rel(c, a, y, x);

                move_cursor_relative(y, x);
                Term_fresh();
                Term_xtra(TERM_XTRA_DELAY, msec);
                lite_spot(y, x);
                Term_fresh();
            }

            /* Delay anyway for consistency */
            else
            {
                /* Pause anyway, for consistancy */
                Term_xtra(TERM_XTRA_DELAY, msec);
            }

            /* Handle monster */
            if (cave_m_idx[y][x] > 0)
            {
                m_ptr = &mon_list[cave_m_idx[y][x]];
                r_ptr = &r_info[m_ptr->r_idx];

                if (abort_for_projectile_mercy(m_ptr, &mercy_confirmed))
                {
                    /* The shot has already flown. Stop it before this foe,
                     * then finish the normal shot and ammunition accounting. */
                    final_y = y = oy;
                    final_x = x = ox;
                    break;
                }

                // record the co-ordinates of the first monster in line of fire
                if (first_y == 0)
                    first_y = y;
                if (first_x == 0)
                    first_x = x;

                // Determine the player's attack score after all modifiers
                total_attack_mod = total_player_attack(m_ptr, attack_mod);

                /* Monsters might notice */
                player_attacked = true;

                // Modifications for shots that go past the target or strike
                // things before the target...
                if ((dir == 5) && target_okay(tdis))
                {
                    // if there is a specific target and this is not it, then
                    // massively penalise
                    if ((ty != y) || (tx != x))
                    {
                        total_attack_mod = 0;
                    }
                }
                // if it is just a shot in a direction and has already missed
                // something, then massively penalise
                else if (missed_monsters > 0)
                {
                    total_attack_mod = 0;
                }
                // if it is a shot in a direction and this is the first monster
                else
                {
                    /* Hack -- Track this monster race */
                    if (m_ptr->ml)
                        monster_race_track(m_ptr->r_idx);

                    /* Hack -- Track this monster */
                    if (m_ptr->ml)
                        health_track(cave_m_idx[y][x]);

                    /* Hack -- Target this monster */
                    if (m_ptr->ml)
                        target_set_monster(cave_m_idx[y][x]);
                }

                // Aim improved if monster is fleeing. If firing into several
                // fleeing monsters, the chance of hitting one is higher.
                if (p_ptr->active_ability[S_ARC][ARC_ROUT]
                    && m_ptr->stance == STANCE_FLEEING)
                {
                    total_attack_mod += 5;
                }

                // Determine the monster's evasion after all modifiers
                total_evasion_mod = total_monster_evasion(m_ptr, true);

                // No killing peaceful creatures
                if (r_ptr->flags1 & (RF1_PEACEFUL))
                {
                    hit_result = 0;
                }
                else
                {
                    /* Test for hit */
                    hit_result = hit_roll(total_attack_mod, total_evasion_mod,
                        PLAYER, m_ptr, true);
                }

                if (hit_result <= 0 && !(r_ptr->flags1 & (RF1_PEACEFUL))
                    && (f3 & TR3_ACCURATE))
                {
                    hit_result = hit_roll(total_attack_mod, total_evasion_mod,
                        PLAYER, m_ptr, true);
                    if (hit_result > 0)
                        msg_print("Your arrow flies true.");
                }

                song_disguise_note_player_attack(cave_m_idx[y][x]);
                varda_quest_note_duruin_ranged_attack(m_ptr);

                /* If it hit */
                if (hit_result > 0)
                {
                    /* Assume a default death */
                    cptr note_dies = "%^s dies.";

                    char m_name[MONSTER_DESC_SIZE];

                    /* Get the monster name (or "it") */
                    monster_desc(m_name, sizeof(m_name), m_ptr, 0);

                    /*Mark the monster as attacked by the player*/
                    m_ptr->mflag |= (MFLAG_HIT_BY_RANGED);

                    if (monster_nonliving(r_ptr))
                    {
                        /* Special note at death */
                        note_dies = "%^s is destroyed.";
                    }

                    // Handle sharpness (which can change 'hit' message)
                    prt_percent
                        = prt_after_sharpness(i_ptr, &noticed_arrow_flag);
                    if (percent_chance(100 - prt_percent))
                    {
                        pierce = true;
                    }

                    /* Add 'critical hit' dice based on bow weight */
                    crit_bonus_dice = crit_bonus(
                        hit_result, j_ptr->weight, r_ptr, S_ARC, false, NULL, NULL);

                    if (f3 & TR3_CUMBERSOME)
                    {
                        crit_bonus_dice = 0;
                    }

                    if (p_ptr->active_ability[S_ARC][ARC_AMBUSH]
                        && m_ptr->alertness < ALERTNESS_ALERT)
                    {
                        crit_bonus_dice++;
                    }

                    /* Add slay (or brand) dice based on both arrow and bow */
                    slay_bonus_dice
                        = slay_bonus(i_ptr, m_ptr, &noticed_arrow_flag);
                    slay_bonus_dice
                        += slay_bonus(j_ptr, m_ptr, &noticed_bow_flag);
                    cave_apply_elemental_brands(y, x, j_ptr, i_ptr);

                    /* Calculate the damage done */
                    total_dd = j_ptr->dd + crit_bonus_dice + slay_bonus_dice;

                    if (deadly_hail_bonus)
                        total_dd *= 2;

                    // Sil-y: debugging test case
                    if (p_ptr->ads <= 0)
                    {
                        msg_format("BUG: Your damage sides for archery are %d.",
                            p_ptr->ads);
                        msg_format("BUG: Recalculating them would give %d.",
                            total_ads(j_ptr));
                        msg_format("BUG: j_ptr->ds is %d.", j_ptr->ds);
                    }

                    total_ds = total_ads(j_ptr);

                    /* Can't have a negative number of sides */
                    if (total_ds < 0)
                        total_ds = 0;

                    dam = damroll(total_dd, total_ds);
                    
                    /* Apply armor dice/sides curses/blessings */
                    int armor_dice_base = r_ptr->pd - m_ptr->song_armor_dice_penalty
                        + monster_blocking_bonus_dice(m_ptr);
                    if (armor_dice_base < 0)
                        armor_dice_base = 0;
                    int armor_dice = armor_dice_base + curse_flag_delta_cur(CUR_MON_ARM_DICE);
                    int armor_sides = monster_base_armour_sides(m_ptr) + curse_flag_delta_cur(CUR_MON_ARM_SIDE);
                    if (armor_dice < 0) armor_dice = 0;
                    if (armor_sides < 1) armor_sides = 1;
                    prt = damroll(armor_dice, armor_sides);

                    prt = (prt * prt_percent) / 100;

                    if (prt >= dam
                        && p_ptr->active_ability[S_ARC][ARC_PUNCTURE])
                    {
                        puncture = true;
                        dam = 5;
                        prt = 0;
                    }

                    net_dam = dam - prt;

                    // no negative damage
                    if (net_dam < 0)
                        net_dam = 0;

                    sound_at((net_dam > 0) ? MSG_HIT : MSG_ARMOR, y, x);

                    break_mercy_oath(m_ptr, net_dam);
                    break_valorous_oath(m_ptr, net_dam, ATT_MAIN, -1);  // Direct archery shot

                    /* Handle unseen monster */
                    if (!(m_ptr->ml))
                    {
                        /* Unseen monster */
                        msg_format("The %s finds a mark.", o_name);
                    }

                    /* Handle visible monster */
                    else
                    {
                        char m_name[MONSTER_DESC_SIZE];

                        /* Piercing, tearing and hitting use different cases. */
                        int target_case = pierce ? 0
                            : deadly_hail_bonus ? MDESC_PARTITIVE : MDESC_ILLATIVE;
                        monster_desc(m_name, sizeof(m_name), m_ptr, MDESC_OBJE | target_case);

                        // determine the punctuation for the attack ("...", ".",
                        // "!" etc)
                        attack_punctuation(
                            punctuation, net_dam, crit_bonus_dice);

                        /* Message */
                        if (pierce)
                            msg_format("The %s pierces %s%s", o_name, m_name,
                                punctuation);
                        else if (deadly_hail_bonus)
                            msg_format("The %s tears into %s!", o_name, m_name);
                        else if (puncture)
                            msg_format("The %s hits %s in a vulnerable spot%s",
                                o_name, m_name, punctuation);
                        else
                            msg_format("The %s hits %s%s", o_name, m_name,
                                punctuation);
                    }

                    if (net_dam > 0)
                    {
                        if ((f4 & TR4_ARMOR_SHATTER)
                            && (r_ptr->flags3 & RF3_HAS_ARMOUR))
                        {
                            int shatter_skill = p_ptr->skill_use[S_ARC];
                            int resist_skill = monster_skill(m_ptr, S_WIL);

                            if (skill_check(NULL, shatter_skill, resist_skill,
                                    m_ptr)
                                > 0)
                            {
                                if (m_ptr->armor_ps_reduction < r_ptr->ps)
                                {
                                    m_ptr->armor_ps_reduction++;

                                    if (m_ptr->ml)
                                    {
                                        report_shot_effect(
                                            "Your shot shatters %s armor!", m_ptr);
                                    }

                                    if (!noticed_arrow_flag
                                        && (ammo_f4 & TR4_ARMOR_SHATTER)
                                        && !object_known_p(i_ptr))
                                    {
                                        noticed_arrow_flag = TR4_ARMOR_SHATTER;
                                    }
                                    else if (!noticed_bow_flag
                                        && (bow_f4 & TR4_ARMOR_SHATTER)
                                        && !object_known_p(j_ptr))
                                    {
                                        noticed_bow_flag = TR4_ARMOR_SHATTER;
                                    }
                                }
                            }
                        }

                        if ((f3 & TR3_WILL_DRAIN)
                            && !(r_ptr->flags2 & RF2_MINDLESS))
                        {
                            int drain_skill = p_ptr->skill_use[S_ARC];
                            int resist_skill = monster_skill(m_ptr, S_WIL);

                            if (skill_check(NULL, drain_skill, resist_skill,
                                    m_ptr)
                                > 0)
                            {
                                m_ptr->song_will_penalty++;

                                if (m_ptr->ml)
                                {
                                    report_shot_effect(
                                        "Your shot drains %s will!", m_ptr);
                                }

                                if (!noticed_arrow_flag
                                    && (ammo_f3 & TR3_WILL_DRAIN)
                                    && !object_known_p(i_ptr))
                                {
                                    noticed_arrow_flag = TR3_WILL_DRAIN;
                                }
                                else if (!noticed_bow_flag
                                    && (bow_f3 & TR3_WILL_DRAIN)
                                    && !object_known_p(j_ptr))
                                {
                                    noticed_bow_flag = TR3_WILL_DRAIN;
                                }
                            }
                        }
                    }

                    // if a slay or other combat effect was noticed, then
                    // identify the bow/arrow
                    if (noticed_arrow_flag || noticed_bow_flag)
                    {
                        ident_bow_arrow_by_use(j_ptr, i_ptr, o_ptr, m_ptr,
                            noticed_bow_flag, noticed_arrow_flag);
                    }

                    /* No negative damage */
                    if (net_dam < 0)
                        net_dam = 0;

                    update_combat_rolls2(total_dd, total_ds, dam, armor_dice,
                        armor_sides, prt, prt_percent, GF_HURT, false);

                    // hit the monster, check for death
                    sil_achievement_lore_attack_begin(cave_m_idx[y][x],
                        i_ptr, net_dam, false);
                    p_ptr->killed_enemy_with_arrow = mon_take_hit(
                        cave_m_idx[y][x], net_dam, note_dies, -1);
                    sil_achievement_lore_attack_end();
                    if (p_ptr->killed_enemy_with_arrow && i_ptr->tval == TV_ARROW)
                        sil_achievement_lore_on_archery_kill((int)(r_ptr - r_info));
                    if (p_ptr->killed_enemy_with_arrow && deadly_hail_bonus)
                        sil_achievements_on_event(SIL_ACH_A_FEW_LEAVES);
                    if (!p_ptr->killed_enemy_with_arrow)
                        monster_poison_brand(cave_m_idx[y][x], i_ptr,
                            j_ptr, net_dam);

                    if (p_ptr->killed_enemy_with_arrow
                        && (f1 & TR1_VAMPIRIC) && !monster_nonliving(r_ptr))
                    {
                        if (hp_player(7, false, false))
                        {
                            if ((ammo_f1 & TR1_VAMPIRIC)
                                && !object_known_p(i_ptr))
                            {
                                ident_bow_arrow_by_use(j_ptr, i_ptr, o_ptr,
                                    m_ptr, 0, TR1_VAMPIRIC);
                            }
                            else if ((bow_f1 & TR1_VAMPIRIC)
                                && !object_known_p(j_ptr))
                            {
                                ident_bow_arrow_by_use(j_ptr, i_ptr, o_ptr,
                                    m_ptr, TR1_VAMPIRIC, 0);
                            }
                        }
                    }

                    display_hit(
                        y, x, net_dam, GF_HURT, p_ptr->killed_enemy_with_arrow);

                    // if this wasn't the killing shot
                    if (!p_ptr->killed_enemy_with_arrow)
                    {
                        // there is at least one target left on the trajectory
                        targets_remaining = true;

                        // alert the monster, even if no damage was done
                        // (if damage was done, then it was alerted by
                        // mon_take_hit() )
                        if (net_dam == 0)
                        {
                            make_alert(m_ptr);
                        }

                        if ((f2 & (TR2_RADIANCE))
                            && r_ptr->flags3 & RF3_HURT_LITE && net_dam > 5
                            && one_in_(monster_skill(m_ptr, S_WIL)))
                        {
                            bool known_radiance
                                = object_known_p(j_ptr) || object_known_p(i_ptr)
                                || object_known_p(o_ptr) || noticed_radiance;
                            if (m_ptr->ml && known_radiance)
                            {
                                monster_desc(m_name, sizeof(m_name), m_ptr, 0);
                                msg_format("%^s contorts as the shining arrow "
                                           "strikes it!",
                                    m_name);
                            }

                            stun_monster(m_ptr, net_dam);
                        }

                        // Morgoth drops his iron crown if he is hit for 10 or
                        // more net damage twice
                        if (m_ptr->r_idx == R_IDX_MORGOTH)
                        {
                            if (net_dam >= 10
                                && ((&a_info[ART_MORGOTH_3])->cur_num == 0))
                            {
                                if (p_ptr->morgoth_hits == 0)
                                {
                                    msg_print("The force of your shot knocks "
                                              "the Iron Crown off "
                                              "balance.");
                                    p_ptr->morgoth_hits++;
                                }
                                else if (p_ptr->morgoth_hits == 1
                                    && drop_iron_crown(m_ptr,
                                        "You knock his crown from off his "
                                        "brow, and "
                                        "it falls to the ground nearby."))
                                {
                                    p_ptr->morgoth_hits++;
                                }
                            }
                        }

                        /* Message */
                        message_pain(cave_m_idx[y][x], net_dam);

                        // Deal with crippling shot ability
                        if (p_ptr->active_ability[S_ARC][ARC_CRIPPLING]
                            && (crit_bonus_dice >= 1) && (net_dam > 0)
                            && !(r_ptr->flags1 & (RF1_RES_CRIT)))
                        {
                            // Slightly magical. Function that caps out before
                            // 30 but grows quickly early on, and
                            // doesn't need math.h
                            crippling_blow_multiplier
                                = (30 - (60 / (crit_bonus_dice + 2)));
                            if (skill_check(PLAYER, crippling_blow_multiplier,
                                    monster_skill(m_ptr, S_WIL), m_ptr)
                                > 0)
                            {
                                char target[MONSTER_DESC_SIZE];
                                monster_desc(target, sizeof(target), m_ptr, MDESC_OBJE);
                                msg_format("Your shot cripples %s!", target);

                                // slow the monster
                                // The +1 is needed as a turn of this wears off
                                // immediately
                                set_monster_slow(
                                    cave_m_idx[m_ptr->fy][m_ptr->fx],
                                    m_ptr->slowed + crit_bonus_dice + 1, false);
                            }
                        }
                    }

                    /* Stop looking if a monster was hit but not pierced */
                    if (!pierce)
                    {
                        if (warding_girdle_active && !warding_girdle_triggered)
                        {
                            warding_girdle_spawn_glyphs(
                                y, x, step_dy, step_dx);
                            warding_girdle_triggered = true;
                        }

                        // continue checking trajectory, but without affecting
                        // things
                        ghost_arrow = true;

                        // record resting place of arrow
                        final_y = y;
                        final_x = x;
                    }
                    else
                    {
                        pierce = false;
                    }
                }

                // if it misses the monster...
                else
                {
                    // there is at least one target left on the trajectory
                    targets_remaining = true;
                }

                /* we have missed a target, but could still hit something (with
                 * a penalty) */
                missed_monsters++;
            }
        }

        if (warding_girdle_active && !warding_girdle_triggered)
        {
            warding_girdle_spawn_glyphs(y, x, last_step_dy, last_step_dx);
            warding_girdle_triggered = true;
        }

        if (!object_known_p(j_ptr) && noticed_radiance)
        {
            char j_short_name[OBJECT_DESC_LOG_SIZE];
            char j_full_name[OBJECT_DESC_LOG_SIZE];

            object_desc_log_phrase(j_short_name, sizeof(j_short_name), j_ptr, false, 0);
            object_aware(j_ptr);
            object_known(j_ptr);
            object_desc(j_full_name, sizeof(j_full_name), j_ptr, true, 3);

            msg_print("The arrow leaves behind a trail of light!");
            msg_format(
                "You recognize your %s to be %s", j_short_name, j_full_name);
        }

        // Break the truce if creatures see
        break_truce(false);

        /* Drop (or break) near that location */
        if (!returning_arrow)
            drop_near(i_ptr, breakage_chance(i_ptr, hit_wall), final_y, final_x);
    }

    if (arrows_spent > 0)
        player_quiver_remove_arrows(item, arrows_spent);

    /* Have to set this here as well, just in case... */
    /* Monsters might notice */
    player_attacked = true;

    p_ptr->redraw |= (PR_ARC | PR_QUIVER);

    // provoke attacks of opportunity
    if (p_ptr->active_ability[S_ARC][ARC_POINT_BLANK])
        attacks_of_opportunity(first_y, first_x);
    else
        attacks_of_opportunity(0, 0);

    /* A manually aimed empty square is an input for this shot, not a lasting
     * target.  Location targets never invalidate by themselves, so retaining
     * one leaves the target cursor highlighted indefinitely.  Monster targets
     * remain tracked as before. */
    if (clear_location_target)
    {
        target_set_monster(0);
        health_track(0);
        (void)Term_set_cursor(false);
        Term_fresh();
    }
}

bool do_cmd_fire_at_adjacent(int y, int x)
{
    if (player_submerged_in_deep_water())
    {
        msg_print("You cannot attack while submerged in deep water.");
        p_ptr->energy_use = 0;
        return false;
    }
    int dir;
    int quiver;
    bool old_target_set;
    int old_target_who;
    int old_target_row;
    int old_target_col;

    if (!player_active_weapon_is_ranged())
        return false;
    if (distance(p_ptr->py, p_ptr->px, y, x) > 1)
        return false;

    dir = motion_dir(p_ptr->py, p_ptr->px, y, x);
    if (dir == 5)
        return false;

    quiver = player_active_weapon_quiver_number();
    old_target_set = p_ptr->target_set ? true : false;
    old_target_who = p_ptr->target_who;
    old_target_row = p_ptr->target_row;
    old_target_col = p_ptr->target_col;

    p_ptr->command_dir = dir;
    do_cmd_fire(quiver);
    restore_target_after_implicit_fire(
        old_target_set, old_target_who, old_target_row, old_target_col);
    return true;
}

static cptr thrown_potion_effect_log_message(const object_type* o_ptr)
{
    if (!o_ptr || o_ptr->tval != TV_POTION)
        return NULL;

    switch (o_ptr->sval)
    {
    case SV_POTION_SLOWNESS:
        return "A slowing vapour bursts from the bottle.";
    case SV_POTION_CONFUSION:
        return "A bewildering haze bursts from the bottle.";
    case SV_POTION_true_SIGHT:
        return "A clarifying mist bursts from the bottle.";
    case SV_POTION_POISON:
        return "A poisonous cloud bursts from the bottle.";
    case SV_POTION_BLINDNESS:
        return "A blinding spray bursts from the bottle.";
    case SV_POTION_DEC_DEX:
        return "A slick haze bursts from the bottle.";
    case SV_POTION_DEC_GRA:
        return "A spirit-severing mist bursts from the bottle.";
    default:
        return NULL;
    }
}

/* Keep the ordinary explosion geometry, carrying only extra source metadata. */
static bool thrown_potion_burst(
    int who, int y, int x, int dd, int ds, int dif, int typ)
{
    u32b flags = PROJECT_BOOM | PROJECT_GRID | PROJECT_JUMP | PROJECT_ITEM
        | PROJECT_KILL | PROJECT_PLAY;
    if (who < 0)
        flags |= PROJECT_POTION;
    return project_ball(who, 1, y, x, y, x, dd, ds, dif, typ, flags, false);
}

static bool thrown_orcish_liquor_effect(int who, int y, int x)
{
    msg_print("The liquor bursts into flame.");
    return thrown_potion_burst(who, y, x, 3, 4, 0, GF_FIRE);
}

/* Monster-specific effects have no projection to draw their splash. */
static void animate_potion_splash(int center_y, int center_x)
{
    int delay = op_ptr->delay_factor;
    u16b grids[9];
    int count = 0;
    u16b pict;

    if (!delay || p_ptr->blind)
        return;

    pict = bolt_pict(center_y, center_x, center_y, center_x, GF_HURT);
    for (int y = center_y - 1; y <= center_y + 1; y++)
    {
        for (int x = center_x - 1; x <= center_x + 1; x++)
        {
            if (!in_bounds(y, x) || !panel_contains(y, x)
                || !player_can_see_bold(y, x)
                || !los(center_y, center_x, y, x))
            {
                continue;
            }

            print_rel(PICT_C(pict), PICT_A(pict), y, x);
            grids[count++] = GRID(y, x);
        }
    }

    if (!count)
        return;

    move_cursor_relative(center_y, center_x);
    Term_fresh();
    Term_xtra(TERM_XTRA_DELAY, 50 + delay * delay);
    for (int i = 0; i < count; i++)
        lite_spot(GRID_Y(grids[i]), GRID_X(grids[i]));
    Term_fresh();
}

/* Apply a supported potion to the impact tile and every adjacent tile. */
static bool thrown_potion_effects(object_type* o_ptr, int center_y, int center_x)
{
    bool ident = false;
    bool affected = false;
    cptr effect_message;
    int y, x;

    if (!potion_has_thrown_effect(o_ptr))
        return false;

    effect_message = thrown_potion_effect_log_message(o_ptr);
    if (effect_message)
        msg_print(effect_message);

    /* Projection effects already handle every monster and item in the radius,
     * including their normal applied/resisted log messages. */
    switch (o_ptr->sval)
    {
    case SV_POTION_SLOWNESS:
        ident = thrown_potion_burst(-1, center_y, center_x, 0, 0, 10, GF_SLOW);
        break;
    case SV_POTION_CONFUSION:
        ident = thrown_potion_burst(
            -1, center_y, center_x, 0, 0, 10, GF_CONFUSION);
        break;
    case SV_POTION_POISON:
        ident = thrown_potion_burst(-1, center_y, center_x, 5, 4, 0, GF_POIS);
        break;
    case SV_POTION_ORCISH_LIQUOR:
        return thrown_orcish_liquor_effect(-1, center_y, center_x);
    default:
        animate_potion_splash(center_y, center_x);
        break;
    }

    for (y = center_y - 1; y <= center_y + 1; y++)
    {
        for (x = center_x - 1; x <= center_x + 1; x++)
        {
            int m_idx;
            monster_type* m_ptr;
            monster_race* r_ptr;
            monster_lore* l_ptr;
            char m_name[MONSTER_DESC_SIZE];

            if (!in_bounds(y, x) || distance(center_y, center_x, y, x) > 1)
                continue;
            if ((y != center_y || x != center_x)
                && !los(center_y, center_x, y, x))
            {
                continue;
            }

            m_idx = cave_m_idx[y][x];
            if (m_idx <= 0)
                continue;

            m_ptr = &mon_list[m_idx];
            r_ptr = &r_info[m_ptr->r_idx];
            l_ptr = &l_list[m_ptr->r_idx];
            monster_desc(m_name, sizeof(m_name), m_ptr, 0);

            switch (o_ptr->sval)
            {
            case SV_POTION_true_SIGHT:
                if (!m_ptr->ml && (r_ptr->flags2 & RF2_INVISIBLE))
                {
                    m_ptr->ml = true;
                    lite_spot(y, x);
                    monster_desc(m_name, sizeof(m_name), m_ptr, 0);
                    msg_format("%^s appears for an instant!", m_name);
                    l_ptr->flags2 |= RF2_INVISIBLE;
                    ident = true;
                    affected = true;
                }
                break;

            case SV_POTION_BLINDNESS:
                if (m_ptr->alertness >= ALERTNESS_UNWARY)
                {
                    set_alertness(m_ptr,
                        rand_range(ALERTNESS_MIN, ALERTNESS_UNWARY - 1));
                    if (m_ptr->ml)
                    {
                        msg_format("%^s is blinded and loses your trail.",
                            m_name);
                        ident = true;
                    }
                    affected = true;
                }
                break;

            case SV_POTION_DEC_DEX:
                if (!m_ptr->skip_next_turn)
                {
                    m_ptr->skip_next_turn = true;
                    if (m_ptr->ml)
                    {
                        msg_format("%^s staggers, thrown off balance.", m_name);
                        ident = true;
                    }
                    affected = true;
                }
                break;

            case SV_POTION_DEC_GRA:
                if (m_ptr->ml && (r_ptr->flags3 & RF3_NO_STUN))
                    l_ptr->flags3 |= RF3_NO_STUN;

                if (!(r_ptr->flags2 & RF2_MINDLESS)
                    && !monster_race_is_vala(m_ptr->r_idx)
                    && !(r_ptr->flags3 & RF3_NO_STUN))
                {
                    m_ptr->stunned
                        = (byte)MIN(m_ptr->stunned + damroll(4, 4), 255);
                    if (m_ptr->alertness >= ALERTNESS_UNWARY)
                    {
                        set_alertness(m_ptr,
                            rand_range(ALERTNESS_MIN, ALERTNESS_UNWARY - 1));
                    }
                    if (m_ptr->ml)
                    {
                        msg_format("%^s's spirit reels; it stands witless.",
                            m_name);
                        ident = true;
                    }
                    affected = true;
                }
                break;

            default:
                break;
            }
        }
    }

    if (!affected)
    {
        switch (o_ptr->sval)
        {
        case SV_POTION_true_SIGHT:
            msg_print("The clarifying mist reveals nothing.");
            break;
        case SV_POTION_BLINDNESS:
            msg_print("The blinding spray has no apparent effect.");
            break;
        case SV_POTION_DEC_DEX:
            msg_print("The slick haze has no apparent effect.");
            break;
        case SV_POTION_DEC_GRA:
            msg_print("The spirit-severing mist has no apparent effect.");
            break;
        default:
            break;
        }
    }

    /* An observed effect identifies the potion. */
    if (ident && !k_info[o_ptr->k_idx].aware)
    {
        char o_name[OBJECT_DESC_LOG_SIZE];

        object_aware(o_ptr);
        object_known(o_ptr);
        object_desc_log_phrase(o_name, sizeof(o_name), o_ptr, true, 3);
        msg_format("You threw %s.", o_name);
        p_ptr->notice |= PN_COMBINE | PN_REORDER;
        p_ptr->window |= PW_INVEN | PW_EQUIP | PW_PLAYER_0;
    }

    p_ptr->redraw |= PR_HEALTHBAR;
    handle_stuff();
    return true;
}

static bool active_throwing_slot_can_be_thrown(int slot)
{
    object_type* o_ptr;
    u32b f1 = 0, f2 = 0, f3 = 0, f4 = 0;

    if (slot != player_active_throwing_weapon_slot()
        || player_active_weapon_kind() != PLAYER_ACTIVE_WEAPON_KIND_THROWING)
        return false;

    o_ptr = &inventory[slot];
    if (!o_ptr->k_idx)
        return false;

    object_flags4(o_ptr, &f1, &f2, &f3, &f4);
    return player_can_treat_as_throwing_flags(o_ptr, f3);
}

static object_type* throw_item_object(int item)
{
    if (item >= SUPPLIES_INDEX)
        return supplies_entry_at(item - SUPPLIES_INDEX);
    return player_inventory_object(item);
}

/* Whether a resolved slot is a legal source for t's throw command. */
static bool throw_command_slot_is_valid(int item)
{
    object_type* o_ptr;

    if (player_can_quick_throw_from_harness(item)
        || player_can_power_throw_from_harness(item))
    {
        return true;
    }

    o_ptr = throw_item_object(item);
    if (!o_ptr || !o_ptr->k_idx)
        return false;

    if (item >= SUPPLIES_INDEX || player_inventory_handle_is_carried(item))
        return player_can_throw_potions() && potion_has_thrown_effect(o_ptr);

    return false;
}

/*
 * Build the list of inventory slots available to t: Quick Throw daggers and
 * currently eligible Power Throw weapons anywhere on the Harness, plus
 * carried potions with real thrown effects when Alchemy is known.
 * Returns the number of candidates written to "slots".
 */
static int collect_throw_candidates(int* slots, int max)
{
    int n = 0;
    int i;

    if (!slots || max <= 0)
        return 0;

    for (i = 0; i < INVEN_TOTAL && n < max; i++)
    {
        if (player_can_quick_throw_from_harness(i)
            || player_can_power_throw_from_harness(i))
        {
            slots[n++] = i;
        }
    }

    for (i = 0; i < player_carried_extra_entry_count() && n < max; i++)
    {
        int item = CARRIED_EXTRA_INDEX + i;

        if (player_can_quick_throw_from_harness(item)
            || player_can_power_throw_from_harness(item))
        {
            slots[n++] = item;
        }
    }

    if (player_can_throw_potions())
    {
        for (i = 0; (i < supplies_entry_count()) && (n < max); i++)
        {
            object_type* o_ptr = supplies_entry_at(i);

            if (potion_has_thrown_effect(o_ptr))
                slots[n++] = SUPPLIES_INDEX + i;
        }

        /* Keep compatibility with saves that have not ingested pack supplies. */
        for (int ordinal = 0;
             ordinal < player_pack_entry_count() && n < max;
             ordinal++)
        {
            int item = player_pack_entry_handle_at(ordinal);
            object_type* o_ptr = player_inventory_object(item);

            if (potion_has_thrown_effect(o_ptr))
                slots[n++] = item;
        }
    }

    return n;
}

/*
 * Choose a Quick Throw or Power Throw source.  When several Harness or Belt
 * weapons are eligible, the player chooses the physical source.
 */
static bool select_throw_slot(int* item)
{
    int capacity = INVEN_TOTAL + supplies_entry_count()
        + player_pack_entry_count();
    int* slots;
    int count;

    if (!item)
        return false;

    slots = mem_alloc_array(MAX(capacity, 1), int);
    count = collect_throw_candidates(slots, capacity);

    if (count <= 0)
    {
        msg_print("You have nothing ready to throw.");
        slots = mem_free(slots);
        return false;
    }
    if (count == 1)
    {
        *item = slots[0];
        slots = mem_free(slots);
        return true;
    }

    /*
     * More than one possibility (Harness/Belt weapons and/or potions):
     * choose from a small overlay anchored at the player, like the trap and
     * door interaction popups.  This never draws on the message row.
     */
    {
        ui_question_option* options = mem_alloc_array(count,
            ui_question_option);
        const object_type** object_icons = mem_alloc_array(count,
            const object_type*);
        char (*labels)[OBJECT_DESC_LOG_SIZE + 128] = SDL_calloc((size_t)count, sizeof(*labels));
        int i;
        int choice;

        for (i = 0; i < count; i++)
        {
            object_type* o_ptr = throw_item_object(slots[i]);
            char o_name[OBJECT_DESC_LOG_SIZE];

            if (!o_ptr || !o_ptr->k_idx)
            {
                slots = mem_free(slots);
                options = mem_free(options);
                object_icons = mem_free(object_icons);
                labels = mem_free(labels);
                return false;
            }
            object_desc(o_name, sizeof(o_name), o_ptr, true, 3);
            if (slots[i] == INVEN_BELT)
                strnfmt(labels[i], sizeof(labels[i]), ui_text("%s (belt)"), o_name);
            else if (slots[i] >= 0 && slots[i] < INVEN_TOTAL)
                strnfmt(labels[i], sizeof(labels[i]), ui_text("%s (Harness)"), o_name);
            else
                strnfmt(labels[i], sizeof(labels[i]), "%s", o_name);

            options[i].key = (char)('a' + i);
            options[i].label = labels[i];
            options[i].attr = weapon_glows(o_ptr)
                ? object_display_color(o_ptr, TERM_L_BLUE)
                : object_display_color(o_ptr,
                      tval_to_attr[o_ptr->tval % N_ELEMENTS(tval_to_attr)]);
            options[i].disabled = false;
            object_icons[i] = o_ptr;
        }

        choice = ui_question_ask_objects(ui_text("Throw"), ui_text("Choose what to hurl."),
            options, object_icons, count, p_ptr->py, p_ptr->px, 0);

        if (choice < 0 || choice >= count)
        {
            slots = mem_free(slots);
            options = mem_free(options);
            object_icons = mem_free(object_icons);
            labels = mem_free(labels);
            return false;
        }

        *item = slots[choice];
        slots = mem_free(slots);
        options = mem_free(options);
        object_icons = mem_free(object_icons);
        labels = mem_free(labels);
        return true;
    }
}

static u16b thrown_item_pict(const object_type* o_ptr)
{
    byte attr = object_attr(o_ptr);
    char glyph = object_char(o_ptr);

    /* Kind and flavor records keep their tileset coordinates in ASCII mode. */
    if (graphics_are_ascii() && ((byte)glyph & TILE_FLAG))
    {
        object_type image = { .k_idx = o_ptr->image_k_idx };
        const object_type* appearance = p_ptr->image ? &image : o_ptr;

        if (attr & TILE_FLAG)
            attr = object_attr_default(appearance);
        glyph = object_char_default(appearance);
    }

    return PICT(attr, glyph);
}

static void animate_thrown_item(int y, int x, u16b missile, int delay)
{
    if (panel_contains(y, x) && player_can_see_bold(y, x))
    {
        print_rel(PICT_C(missile), PICT_A(missile), y, x);
        move_cursor_relative(y, x);
        Term_fresh();
        Term_xtra(TERM_XTRA_DELAY, delay);
        lite_spot(y, x);
        Term_fresh();
    }
    else
    {
        Term_xtra(TERM_XTRA_DELAY, delay);
    }
}

/* Both the AI and the throw require a clear trajectory to the impact grid. */
static int monster_orcish_liquor_throw_path(
    const monster_type* m_ptr, u16b* path)
{
    int y = p_ptr->py;
    int x = p_ptr->px;
    int range = distance(m_ptr->fy, m_ptr->fx, y, x);
    int count;

    if (range < 2 || range > ORCISH_LIQUOR_THROW_RANGE
        || !(cave_info[m_ptr->fy][m_ptr->fx] & CAVE_FIRE)
        || !cave_floor_bold(y, x))
        return 0;

    count = project_path(path, ORCISH_LIQUOR_THROW_RANGE, m_ptr->fy,
        m_ptr->fx, &y, &x, PROJECT_STOP);
    return (y == p_ptr->py && x == p_ptr->px) ? count : 0;
}

bool monster_orcish_liquor_throw_has_clear_path(const monster_type* m_ptr)
{
    u16b path[ORCISH_LIQUOR_THROW_RANGE];

    return monster_orcish_liquor_throw_path(m_ptr, path) > 0;
}

bool monster_throw_orcish_liquor(int m_idx)
{
    monster_type* m_ptr = &mon_list[m_idx];
    int o_idx = monster_orcish_liquor(m_ptr);
    u16b path[ORCISH_LIQUOR_THROW_RANGE];
    u16b pict;
    int count;
    int delay = op_ptr->delay_factor * op_ptr->delay_factor;

    if (!o_idx)
        return false;
    count = monster_orcish_liquor_throw_path(m_ptr, path);
    if (count <= 0)
        return false;

    pict = thrown_item_pict(&o_list[o_idx]);
    if (o_list[o_idx].number > 1)
        o_list[o_idx].number--;
    else
        delete_object_idx(o_idx);

    m_ptr->previous_action[0] = ACTION_ARCHERY;
    player_pack_action_interrupt();
    monster_set_visual_facing_target_immediate(m_ptr, p_ptr->py, p_ptr->px);

    if (!p_ptr->blind && m_ptr->ml)
    {
        char name[MONSTER_DESC_SIZE];
        int leader_idx = m_ptr->squad.commander;
        monster_desc(name, sizeof(name), m_ptr, 0);

        if (!p_ptr->image && m_ptr->squad.job == MON_JOB_THROW_LIQUOR
            && m_ptr->squad.role == MON_SQUAD_SOLDIER && leader_idx != m_idx
            && monster_squad_order_valid(m_ptr) && mon_list[leader_idx].ml)
        {
            char leader[MONSTER_DESC_SIZE];
            monster_desc(leader, sizeof(leader), &mon_list[leader_idx], 0);
            msg_format("%^s signals for the throw.", leader);
        }

        msg_format("%^s hurls a bottle at you!", name);
    }
    else
    {
        msg_print("Something hurls a bottle at you!");
    }

    for (int i = 0; i < count; i++)
        animate_thrown_item(GRID_Y(path[i]), GRID_X(path[i]), pict, delay);

    msg_print("The bottle breaks.");
    (void)thrown_orcish_liquor_effect(
        m_idx, GRID_Y(path[count - 1]), GRID_X(path[count - 1]));
    return true;
}

/*
 * Throw an active weapon, or use Quick Throw/Power Throw from the Harness.
 *
 * Note: "unseen" monsters are very hard to hit.
 *
 * Should throwing a weapon do full damage?  Should it allow the magic
 * to hit bonus of the weapon to have an effect?  Should it ever cause
 * the item to be destroyed?  Should it do any damage at all?
 */
void do_cmd_throw(bool automatic)
{
    if (player_submerged_in_deep_water())
    {
        throw_pending_slot = THROW_PENDING_NONE;
        msg_print("You cannot attack while submerged in deep water.");
        p_ptr->energy_use = 0;
        return;
    }
    if (!tutorial_game_action_allowed("throw", NULL)) return;
    int dir, item;
    int i, j, y, x, ty, tx;
    int ty2,
        tx2; // dummy variables needed to pass to the path projection function
    int tdis;
    u32b f1 = 0, f2 = 0, f3 = 0, f4 = 0;

    int attack_mod = 0, total_attack_mod = 0;
    int total_evasion_mod = 0;
    int hit_result = 0;
    int crit_bonus_dice = 0, slay_bonus_dice = 0;
    int total_bonus_dice = 0;
    int total_ds = 0;
    int dam = 0, prt = 0, prt_percent = 100;
    int net_dam = 0;

    monster_type* m_ptr;
    monster_race* r_ptr;

    object_type* o_ptr;

    object_type* i_ptr;
    object_type object_type_body;

    bool hit_body = false;
    bool hit_wall = false;
    bool treat_as_throwing = false;
    bool has_throwing_ability = false;
    bool has_impale_ability = false;
    bool power_throw_candidate = false;
    bool power_throw_attack = false;
    bool active_throwing_depleted = false;
    bool from_supplies = false;
    int supply_index = -1;
    int power_throw_y = 0;
    int power_throw_x = 0;
    int remaining_impale_targets = 0;

    int missed_monsters = 0;

    bool spatial_target = false;
    bool mercy_confirmed = false;

    char o_name[OBJECT_DESC_LOG_SIZE];
    char punctuation[20];

    int path_n;
    u16b path_g[256];

    int msec = op_ptr->delay_factor * op_ptr->delay_factor;

    u32b noticed_flag
        = 0; // if a slay is noticed it is recorded here and the item identified
    u32b melee_noticed_flag = 0;

    int preset_item = throw_pending_slot;
    bool preset = (preset_item != THROW_PENDING_NONE);

    if (preset)
    {
        item = preset_item;
        automatic = false;
        if (!active_throwing_slot_can_be_thrown(item))
        {
            throw_pending_slot = THROW_PENDING_NONE;
            msg_print("You can only make a normal throw with your active throwing weapon.");
            return;
        }
    }

    throw_pending_slot = THROW_PENDING_NONE;

    if (!preset && !select_throw_slot(&item))
        return;

    /* Preset callers use the active throwing weapon; t is Quick/Power Throw. */
    if ((preset && !active_throwing_slot_can_be_thrown(item))
        || (!preset && !throw_command_slot_is_valid(item)))
    {
        msg_print("You cannot throw that.");
        return;
    }

    from_supplies = (item >= SUPPLIES_INDEX);
    if (from_supplies)
        supply_index = item - SUPPLIES_INDEX;
    o_ptr = throw_item_object(item);

    if (!o_ptr || !o_ptr->k_idx)
    {
        if (preset)
            msg_print("You have nothing ready to throw.");
        return;
    }

    object_flags4(o_ptr, &f1, &f2, &f3, &f4);
    bool break_curse = player_equipment_slot_counts_as_equipped(item)
        && cursed_p(o_ptr);
    if (break_curse && (!p_ptr->active_ability[S_WIL][WIL_CURSE_BREAKING]
            || (f3 & TR3_PERMA_CURSE)))
    {
        msg_print("You cannot bear to part with it.");
        return;
    }

    // Determine throwing range
    tdis = throwing_range(o_ptr);

    {
        bool throwing_potion = player_can_throw_potions()
            && potion_has_thrown_effect(o_ptr);

        if (!player_can_treat_as_throwing_flags(o_ptr, f3) && !throwing_potion)
        {
            msg_print("You cannot throw that.");
            return;
        }
    }

    power_throw_candidate = player_can_power_throw_from_harness(item);

    /* Aim at the nearest clear enemy if asked.  Do not retain an older,
     * farther target: this mode is the one-tap Quick Touch action. */
    if (automatic)
    {
        int target_m_idx;

        get_sorted_target_list(TARGET_KILL, tdis);
        if (!temp_n)
        {
            msg_print("No clear target for automatic throwing.");
            return;
        }

        target_m_idx = cave_m_idx[temp_y[0]][temp_x[0]];
        target_set_monster(target_m_idx);
        health_track(target_m_idx);
        dir = 5;

        if (p_ptr->confused)
        {
            dir = ddd[rand_int(8)];
        }

        if ((dir == 5) && target_okay(tdis))
            player_set_visual_facing_target_immediate(p_ptr->target_row, p_ptr->target_col);
        else
            player_set_visual_facing_dir_immediate(dir);
    }

    // Otherwise get a direction (or cancel) */
    else if (!get_aim_dir(&dir, tdis))
        return;
    if (dir < 1 || dir > 9)
        return;

    int original_slot = player_inventory_handle_is_equipped(item) ? item : -1;

    /* The belt and active ranged rows may change when a weapon is thrown. */
    bool throwing_from_equipment =
        player_inventory_handle_is_equipped(original_slot);
    if (throwing_from_equipment
        && (original_slot == INVEN_WIELD || original_slot == INVEN_BELT))
    {
        p_ptr->redraw |= (PR_QUIVER);
    }

    /* Start at the player */
    y = p_ptr->py;
    x = p_ptr->px;

    /* Check for "target request" */
    if (dir == 5)
    {
        log_trace("do_cmd_throw: dir=5, checking target_okay(tdis=%d)", tdis);
        log_trace("do_cmd_throw: BEFORE target_okay: target_row=%d target_col=%d target_who=%d",
            p_ptr->target_row, p_ptr->target_col, p_ptr->target_who);
        
        if (!target_okay(tdis))
        {
            msg_print("You have no target.");
            return;
        }

        log_trace("do_cmd_throw: AFTER target_okay: target_row=%d target_col=%d target_who=%d",
            p_ptr->target_row, p_ptr->target_col, p_ptr->target_who);

        ty = p_ptr->target_row;
        tx = p_ptr->target_col;

        /* If we're targeting a location (not a monster), stop the throw there. */
        spatial_target = (p_ptr->target_who == 0);

        /* Oath of Mercy may block throwing at an explicit monster target. */
        if (!spatial_target && (p_ptr->target_who > 0))
        {
            monster_type* target_m_ptr = &mon_list[p_ptr->target_who];
            if (abort_for_projectile_mercy(target_m_ptr, &mercy_confirmed))
            {
                return;
            }
        }
    }
    else
        ranged_direction_endpoint(dir, tdis, &ty, &tx);

    /* Warn before ranged attacks that might hit fleeing enemies (Oath of Valor) */
    if (abort_for_valorous_ranged_path(tdis, ty, tx))
        return;

    /* Handle player fear */
    if (p_ptr->afraid)
    {
        /* Message */
        msg_print("You are too afraid to aim properly!");

        /* Done */
        return;
    }

    if (cave_m_idx[ty][tx] > 0)
    {
        m_ptr = &mon_list[cave_m_idx[ty][tx]];
        r_ptr = &r_info[m_ptr->r_idx];

        if (r_ptr->flags1 & (RF1_PEACEFUL))
        {
            char m_name[MONSTER_DESC_SIZE];
            monster_desc(m_name, sizeof(m_name), m_ptr, MDESC_OBJE | MDESC_PARTITIVE);

            msg_format("You stop before you hit %s.", m_name);

            return;
        }
    }

    /* Eligibility was first checked before targeting.  Revalidate the
     * authoritative ownership/readiness state before arming the combined
     * attack so a stale candidate can never reach combat resolution. */
    if (power_throw_candidate && !player_power_throw_ready())
        power_throw_candidate = false;

    if (power_throw_candidate)
    {
        if (dir == 5 && !spatial_target && p_ptr->target_who > 0
            && distance(p_ptr->py, p_ptr->px, ty, tx) == 1)
        {
            power_throw_attack = true;
            power_throw_y = ty;
            power_throw_x = tx;
        }
        else if (dir >= 1 && dir <= 9 && dir != 5)
        {
            int adjacent_y = p_ptr->py + ddy[dir];
            int adjacent_x = p_ptr->px + ddx[dir];

            if (in_bounds(adjacent_y, adjacent_x)
                && cave_m_idx[adjacent_y][adjacent_x] > 0)
            {
                power_throw_attack = true;
                power_throw_y = adjacent_y;
                power_throw_x = adjacent_x;
            }
        }
    }

    if (!preset && power_throw_candidate && !power_throw_attack)
    {
        msg_print("Power Throw requires an adjacent enemy.");
        return;
    }

    /* Set dummy variables to pass to project_path (so it doesn't clobber the real ones). */
    ty2 = ty;
    tx2 = tx;

    u32b path_flg = PROJECT_THRU;
    if (spatial_target)
        path_flg = 0;

    /* DEBUG: Log throw parameters before path calculation */
    log_trace("do_cmd_throw: dir=%d py=%d px=%d ty=%d tx=%d tdis=%d spatial=%d",
        dir, p_ptr->py, p_ptr->px, ty, tx, tdis, spatial_target ? 1 : 0);

    /* Calculate the path */
    path_n = project_path(
        path_g, tdis, p_ptr->py, p_ptr->px, &ty2, &tx2, path_flg);
    path_n = ABS(path_n);

    /* DEBUG: Log path result */
    log_trace("do_cmd_throw: path_n=%d after project_path", path_n);
    if (path_n > 0)
    {
        log_trace("do_cmd_throw: first grid=(%d,%d) last grid=(%d,%d)",
            GRID_Y(path_g[0]), GRID_X(path_g[0]),
            GRID_Y(path_g[path_n-1]), GRID_X(path_g[path_n-1]));
    }

    if (path_n <= 0)
    {
        msg_print("You cannot throw there.");
        return;
    }
    if (abort_for_first_projectile_target(path_g, path_n, &mercy_confirmed))
        return;

    if (!tutorial_ranged_aim_allowed(tdis,ty,tx,dir==5)) return;

    /* Break the curse only once the throw is committed, before copying the weapon. */
    if (break_curse)
    {
        msg_print("With a great strength of will, you break the curse!");
        uncurse_object(o_ptr);
        object_flags4(o_ptr, &f1, &f2, &f3, &f4);
    }

    /* Get local object */
    i_ptr = &object_type_body;

    /* Obtain a local object */
    object_copy(i_ptr, o_ptr);

    /* Single object */
    i_ptr->number = 1;

    /* Remember the active hand or belt so a surviving weapon can return. */
    i_ptr->pickup = true;
    if (preset)
        i_ptr->pickup_slot = PICKUP_SLOT_ACTIVE_THROWING;
    else if (original_slot == INVEN_BELT)
        i_ptr->pickup_slot = original_slot;
    else
        i_ptr->pickup_slot = -1;

    /* Reduce and describe inventory */
    if (from_supplies)
    {
        (void)supplies_consume_quantity(supply_index, 1);
    }
    else if (item >= 0)
    {
        /* Keep the throwing mode through this attack, but remember that its
         * last weapon leaves the active hand empty. */
        active_throwing_depleted = preset && item == INVEN_WIELD
            && o_ptr->number == 1;
        inven_item_increase(item, -1);
        inven_item_describe(item);
        inven_item_optimize(item);
        if ((item == INVEN_QUIVER1 || item == INVEN_BELT)
            && inventory[item].k_idx && inventory[item].number <= 0)
        {
            if (p_ptr->equip_cnt > 0)
                p_ptr->equip_cnt--;
            object_wipe(&inventory[item]);
            p_ptr->notice |= (PN_COMBINE | PN_REORDER);
            p_ptr->redraw |= PR_QUIVER;
            p_ptr->window |= (PW_EQUIP | PW_PLAYER_0);
            p_ptr->update |= PU_BONUS;
        }
    }

    /* Reduce and describe floor item */
    else
    {
        floor_item_increase(0 - item, -1);
        floor_item_optimize(0 - item);
    }

    /* Description */
    ranged_log_item(o_name, sizeof(o_name), i_ptr, 3);

    /* Find the color and symbol for the object for throwing */
    u16b missile = thrown_item_pict(i_ptr);
    treat_as_throwing = player_can_treat_as_throwing_flags(i_ptr, f3);
    has_throwing_ability = p_ptr->active_ability[S_MEL][MEL_THROWING]
        || object_grants_ability(i_ptr, S_MEL, MEL_THROWING);
    has_impale_ability = (p_ptr->active_ability[S_MEL][MEL_IMPALE]
        || object_grants_ability(i_ptr, S_MEL, MEL_IMPALE))
        && weapon_is_impale_eligible(i_ptr);
    remaining_impale_targets
        = (has_impale_ability && !power_throw_attack) ? 1 : 0;

    attack_mod = p_ptr->skill_use[S_MEL] + i_ptr->att;

    // subtract out the active melee weapon's bonus (as we had already
    // accounted for it)
    if (player_active_weapon_is_melee())
    {
        attack_mod -= (&inventory[INVEN_WIELD])->att;
        attack_mod -= axe_bonus(&inventory[INVEN_WIELD]);
        attack_mod -= polearm_bonus(&inventory[INVEN_WIELD]);
    }

    /* Weapons that are not good for throwing are much less accurate */
    if (!treat_as_throwing)
    {
        attack_mod -= 5;
    }

    // give people their weapon affinity bonuses if the weapon is thrown
    attack_mod += axe_bonus(i_ptr);
    attack_mod += polearm_bonus(i_ptr);

    if (has_throwing_ability)
        attack_mod += 1;

    /* Take a turn */
    p_ptr->energy_use = 100;

    tutorial_game_action_done("throw", i_ptr);

    // store the action type
    p_ptr->previous_action[0] = ACTION_MISC;

    /* Hack -- Handle stuff */
    handle_stuff();

    /* Project along the path */
    for (i = 0; i < path_n; ++i)
    {
        int ny = GRID_Y(path_g[i]);
        int nx = GRID_X(path_g[i]);

        log_trace("do_cmd_throw: loop i=%d ny=%d nx=%d cave_floor=%d cave_m_idx=%d",
            i, ny, nx, cave_floor_bold(ny, nx) ? 1 : 0, cave_m_idx[ny][nx]);

        /* Hack -- Stop before hitting walls */
        if (!cave_floor_bold(ny, nx))
        {
            hit_wall = true;
            sound_at(MSG_HITWALL, ny, nx);
            log_trace("do_cmd_throw: hit wall at i=%d, breaking loop before updating y,x", i);

            // Show collision
            /* Only do visuals if the player can "see" the missile */
            if (panel_contains(ny, nx))
            {
                /* Visual effects */
                print_rel('*', TERM_L_WHITE, ny, nx);
                move_cursor_relative(ny, nx);
                Term_fresh();
                Term_xtra(TERM_XTRA_DELAY, 25 * op_ptr->delay_factor);
                lite_spot(ny, nx);
                Term_fresh();
            }

            /* Delay anyway for consistency */
            else
            {
                /* Pause anyway, for consistancy */
                Term_xtra(TERM_XTRA_DELAY, 25 * op_ptr->delay_factor);
            }
            break;
        }

        int idx = cave_m_idx[ny][nx];
        if (idx > 0 && abort_for_projectile_mercy(&mon_list[idx], &mercy_confirmed))
            break;

        /* Advance */
        x = nx;
        y = ny;

        animate_thrown_item(y, x, missile, msec);

        /* Handle monster */
        if (cave_m_idx[y][x] > 0)
        {
            m_ptr = &mon_list[cave_m_idx[y][x]];
            r_ptr = &r_info[m_ptr->r_idx];

            bool potion_effect = potion_has_thrown_effect(i_ptr);
            bool fatal_blow = false;
            int dist = distance(p_ptr->py, p_ptr->px, m_ptr->fy, m_ptr->fx);
            int throw_attack_penalty = throwing_range_attack_penalty(dist, tdis);
            int throw_ds_penalty = throwing_range_ds_penalty(dist, tdis);
            bool power_throw_hit = power_throw_attack
                && y == power_throw_y && x == power_throw_x;
            int power_throw_concentration_bonus = 0;
            int power_throw_focus_bonus = 0;
            object_type* melee_o_ptr = &inventory[INVEN_WIELD];
            u32b melee_f1 = 0, melee_f2 = 0, melee_f3 = 0, melee_f4 = 0;
            int melee_attack_mod = 0;
            int melee_total_attack_mod = 0;
            int melee_hit_result = 0;
            int throw_attack_die = 0;
            int throw_evasion_die = 0;
            int melee_attack_die = 0;
            int melee_evasion_die = 0;
            char thrown_weapon_name[OBJECT_DESC_LOG_SIZE];
            char melee_weapon_name[OBJECT_DESC_LOG_SIZE];
            char power_throw_target_name[MONSTER_DESC_SIZE];

            // Unaware targets are easier to hit with well-placed throws too.
            int stealth_bonus = stealth_melee_bonus(m_ptr, true);
            if (power_throw_hit)
            {
                power_throw_concentration_bonus = concentration_bonus(y, x);
                power_throw_focus_bonus = focused_attack_bonus();
                total_attack_mod = total_player_attack_ex(m_ptr,
                    attack_mod + stealth_bonus + power_throw_concentration_bonus
                        + power_throw_focus_bonus,
                    false, false);
            }
            else
            {
                total_attack_mod
                    = total_player_attack(m_ptr, attack_mod + stealth_bonus);
            }
            total_attack_mod += (dist / 5) - throw_attack_penalty;

            /* Monsters might notice */
            player_attacked = true;

            // Modifications for shots that go past the target or strike things
            // before the target...
            if ((dir == 5) && target_okay(tdis))
            {
                // if there is a specific target and this is not it, then
                // massively penalise
                if ((ty != y) || (tx != x))
                {
                    total_attack_mod = 0;
                }
            }
            // if it is just a shot in a direction and has already missed
            // something, then massively penalise
            else if (missed_monsters > 0)
            {
                total_attack_mod = 0;
            }
            // if it is a shot in a direction and this is the first monster
            else
            {
                /* Hack -- Track this monster race */
                if (m_ptr->ml)
                    monster_race_track(m_ptr->r_idx);

                /* Hack -- Track this monster */
                if (m_ptr->ml)
                    health_track(cave_m_idx[y][x]);

                /* Hack -- Target this monster */
                if (m_ptr->ml)
                    target_set_monster(cave_m_idx[y][x]);
            }

            // Determine the monster's evasion after all modifiers
            total_evasion_mod = total_monster_evasion(m_ptr, false);

            if (power_throw_hit && !(r_ptr->flags1 & (RF1_PEACEFUL)))
            {
                ranged_log_item(thrown_weapon_name, sizeof(thrown_weapon_name), i_ptr, 0);
                ranged_log_item(melee_weapon_name, sizeof(melee_weapon_name), melee_o_ptr, 0);
                monster_desc(power_throw_target_name,
                    sizeof(power_throw_target_name), m_ptr, MDESC_OBJE | MDESC_ILLATIVE);
                msg_format("Power Throw! You hurl your %s, then strike with "
                           "your %s.",
                    thrown_weapon_name, melee_weapon_name);
            }

            // No killing peaceful creatures
            if (r_ptr->flags1 & (RF1_PEACEFUL))
            {
                hit_result = 0;
            }
            else
            {
                /* Test for hit */
                if (power_throw_hit)
                {
                    hit_result = hit_roll_details(total_attack_mod,
                        total_evasion_mod, PLAYER, m_ptr, false,
                        &throw_attack_die, &throw_evasion_die);
                }
                else
                {
                    hit_result = hit_roll(total_attack_mod,
                        total_evasion_mod, PLAYER, m_ptr, true);
                }
            }

            if (hit_result <= 0 && !(r_ptr->flags1 & (RF1_PEACEFUL))
                && (f3 & TR3_ACCURATE))
            {
                if (power_throw_hit)
                {
                    hit_result = hit_roll_details(total_attack_mod,
                        total_evasion_mod, PLAYER, m_ptr, false,
                        &throw_attack_die, &throw_evasion_die);
                }
                else
                {
                    hit_result = hit_roll(total_attack_mod,
                        total_evasion_mod, PLAYER, m_ptr, true);
                }
                if (hit_result > 0)
                {
                    if (power_throw_hit)
                        msg_format("Your thrown %s flies true.",
                            thrown_weapon_name);
                    else
                        msg_format("The %s flies true.", o_name);
                }
            }

            if (power_throw_hit && !(r_ptr->flags1 & (RF1_PEACEFUL)))
            {
                int melee_stealth_bonus = stealth_melee_bonus(m_ptr, false);

                object_flags4(melee_o_ptr, &melee_f1, &melee_f2,
                    &melee_f3, &melee_f4);
                melee_attack_mod = p_ptr->skill_use[S_MEL];
                melee_total_attack_mod = total_player_attack_ex(m_ptr,
                    melee_attack_mod + melee_stealth_bonus
                        + power_throw_concentration_bonus
                        + power_throw_focus_bonus,
                    false, false);
                melee_hit_result = hit_roll_details(melee_total_attack_mod,
                    total_evasion_mod, PLAYER, m_ptr, false,
                    &melee_attack_die, &melee_evasion_die);

                if (melee_hit_result <= 0 && (melee_f3 & TR3_ACCURATE))
                {
                    melee_hit_result = hit_roll_details(
                        melee_total_attack_mod, total_evasion_mod, PLAYER,
                        m_ptr, false, &melee_attack_die, &melee_evasion_die);
                    if (melee_hit_result > 0)
                    {
                        ranged_log_item(melee_weapon_name,
                            sizeof(melee_weapon_name), melee_o_ptr, 0);
                        msg_format(
                            "Your wielded %s strikes true.",
                            melee_weapon_name);
                    }
                }

                report_power_throw_attack("Your thrown %s %s %s.",
                    thrown_weapon_name, hit_result > 0, power_throw_target_name);
                update_combat_rolls1(PLAYER, m_ptr, m_ptr->ml,
                    total_attack_mod, throw_attack_die, total_evasion_mod,
                    throw_evasion_die);
                update_combat_rolls_no_damage();
                report_power_throw_attack("Your wielded %s %s %s.",
                    melee_weapon_name, melee_hit_result > 0, power_throw_target_name);
                update_combat_rolls1(PLAYER, m_ptr, m_ptr->ml,
                    melee_total_attack_mod, melee_attack_die,
                    total_evasion_mod, melee_evasion_die);
            }

            song_disguise_note_player_attack(cave_m_idx[y][x]);
            varda_quest_note_duruin_ranged_attack(m_ptr);

            /* Resolve every successful component against one protection roll. */
            if (hit_result > 0 || melee_hit_result > 0)
            {
                int melee_crit_bonus_dice = 0;
                int melee_slay_bonus_dice = 0;
                int melee_total_dice = 0;
                int melee_ds = 0;
                int melee_dam = 0;
                int thrown_dam = 0;
                bool thrown_hit = hit_result > 0;
                bool melee_hit = melee_hit_result > 0;

                if (power_throw_hit)
                {
                    msg_print("Power Throw combines all successful weapon "
                              "damage against one armor roll.");
                }

                /* Note the collision */
                hit_body = thrown_hit;

                /* Assume a default death */
                cptr note_dies = "%^s dies.";

                /*Mark the monster as attacked by the player*/
                if (thrown_hit)
                    m_ptr->mflag |= (MFLAG_HIT_BY_RANGED);
                if (melee_hit)
                    m_ptr->mflag |= (MFLAG_HIT_BY_MELEE);

                /* Some monsters get "destroyed" */
                if (monster_nonliving(r_ptr))
                {
                    /* Special note at death */
                    note_dies = "%^s is destroyed.";
                }

                /* Apply special damage XXX XXX XXX */
                if (thrown_hit)
                {
                    crit_bonus_dice = crit_bonus(hit_result, i_ptr->weight,
                        r_ptr, S_MEL, true, NULL, i_ptr);

                    if (f3 & TR3_CUMBERSOME)
                        crit_bonus_dice = 0;

                    slay_bonus_dice
                        = slay_bonus(i_ptr, m_ptr, &noticed_flag);
                    cave_apply_elemental_brands(y, x, i_ptr, NULL);

                    /* Calculate the damage from the thrown object */
                    total_bonus_dice = crit_bonus_dice + slay_bonus_dice;
                    total_ds = strength_modified_ds(i_ptr, 0);

                    /* Penalise items that aren't made to be thrown */
                    if (!treat_as_throwing)
                        total_ds /= 2;

                    if (has_throwing_ability && throw_ds_penalty > 0)
                        throw_ds_penalty--;

                    total_ds -= throw_ds_penalty;

                    /* Can't have a negative number of sides */
                    if (total_ds < 0)
                        total_ds = 0;

                    thrown_dam
                        = damroll(i_ptr->dd + total_bonus_dice, total_ds);
                }

                dam = thrown_dam;

                if (melee_hit)
                {
                    melee_crit_bonus_dice = crit_bonus(melee_hit_result,
                        melee_o_ptr->weight, r_ptr, S_MEL, false, NULL,
                        melee_o_ptr);
                    if (melee_f3 & TR3_CUMBERSOME)
                        melee_crit_bonus_dice = 0;

                    melee_slay_bonus_dice
                        = slay_bonus(melee_o_ptr, m_ptr, &melee_noticed_flag);
                    cave_apply_elemental_brands(y, x, melee_o_ptr, NULL);
                    melee_total_dice = p_ptr->mdd + melee_crit_bonus_dice
                        + melee_slay_bonus_dice;
                    melee_ds = p_ptr->mds;
                    melee_dam = damroll(melee_total_dice, melee_ds);
                    dam += melee_dam;
                }
                
                /* Apply armor dice/sides curses/blessings */
                int armor_dice_base = r_ptr->pd - m_ptr->song_armor_dice_penalty
                    + monster_blocking_bonus_dice(m_ptr);
                if (armor_dice_base < 0)
                    armor_dice_base = 0;
                int armor_dice = armor_dice_base + curse_flag_delta_cur(CUR_MON_ARM_DICE);
                int armor_sides = monster_base_armour_sides(m_ptr) + curse_flag_delta_cur(CUR_MON_ARM_SIDE);
                if (armor_dice < 0) armor_dice = 0;
                if (armor_sides < 1) armor_sides = 1;
                prt = damroll(armor_dice, armor_sides);

                prt_percent = 100;
                if (thrown_hit)
                    prt_percent = prt_after_sharpness(i_ptr, &noticed_flag);
                if (melee_hit)
                {
                    int melee_prt_percent
                        = prt_after_sharpness(melee_o_ptr,
                            &melee_noticed_flag);
                    prt_percent = thrown_hit
                        ? MIN(prt_percent, melee_prt_percent)
                        : melee_prt_percent;
                }
                prt = (prt * prt_percent) / 100;

                net_dam = dam - prt;

                // no negative damage
                if (net_dam < 0)
                    net_dam = 0;

                sound_at((net_dam > 0) ? MSG_HIT : MSG_ARMOR, y, x);

                break_mercy_oath(m_ptr, net_dam);
                break_valorous_oath(m_ptr, net_dam, ATT_MAIN, -1);  // Direct thrown weapon

                /* Handle unseen monster */
                if (!(m_ptr->ml))
                {
                    /* Invisible monster */
                    if (!power_throw_hit)
                        msg_format("The %s finds a mark.", o_name);
                }

                /* Handle visible monster */
                else
                {
                    char m_name[MONSTER_DESC_SIZE];

                    /* Get "the monster" or "it" */
                    monster_desc(m_name, sizeof(m_name), m_ptr, 0);

                    int best_crit = MAX(
                        crit_bonus_dice, melee_crit_bonus_dice);

                    if (p_ptr->active_ability[S_STL][STL_CRUEL_BLOW]
                        && (best_crit > 0) && (net_dam > 0)
                        && !(r_ptr->flags1 & (RF1_RES_CRIT)))
                    {
                        int cruel_blow_multiplier
                            = (30 - (60 / (best_crit + 2)));
                        if (skill_check(PLAYER, cruel_blow_multiplier,
                                monster_skill(m_ptr, S_WIL), m_ptr)
                            > 0)
                        {
                            msg_format("%s reels in pain!", m_name);

                            if (!monster_race_is_vala(m_ptr->r_idx)
                                && !(r_ptr->flags3 & (RF3_NO_CONF)))
                                m_ptr->confused += best_crit + 1;

                            scare_onlooking_friends(m_ptr, -20);
                        }
                    }

                    // determine the punctuation for the attack ("...", ".", "!"
                    // etc)
                    attack_punctuation(punctuation, net_dam,
                        MAX(crit_bonus_dice, melee_crit_bonus_dice));

                    /* Message */
                    if (!power_throw_hit)
                    {
                        monster_desc(m_name, sizeof(m_name), m_ptr, MDESC_OBJE | MDESC_ILLATIVE);
                        if (thrown_hit && melee_hit)
                        {
                            msg_format("You strike %s as the %s hits%s",
                                m_name, o_name, punctuation);
                        }
                        else if (melee_hit)
                        {
                            msg_format("You hit %s as the %s flies past%s",
                                m_name, o_name, punctuation);
                        }
                        else
                        {
                            msg_format("The %s hits %s%s", o_name, m_name,
                                punctuation);
                        }
                    }

                    /* Hack -- Track this monster race */
                    if (m_ptr->ml)
                        monster_race_track(m_ptr->r_idx);

                    /* Hack -- Track this monster */
                    if (m_ptr->ml)
                        health_track(cave_m_idx[y][x]);

                    /* Hack -- Target this monster */
                    if (m_ptr->ml)
                        target_set_monster(cave_m_idx[y][x]);
                }

                // if a slay was noticed, then identify the weapon
                if (noticed_flag)
                {
                    if (power_throw_hit)
                    {
                        ident_weapon_by_use_context(
                            i_ptr, m_ptr, noticed_flag, "thrown");
                    }
                    else
                    {
                        ident_weapon_by_use(i_ptr, m_ptr, noticed_flag);
                    }
                }
                if (melee_noticed_flag)
                {
                    ident_weapon_by_use_context(
                        melee_o_ptr, m_ptr, melee_noticed_flag, "wielded");
                    melee_noticed_flag = 0;
                }

                /* No negative net damage */
                if (net_dam < 0)
                    net_dam = 0;

                if (power_throw_hit)
                {
                    update_combat_rolls2_combo(
                        thrown_hit ? i_ptr->dd + total_bonus_dice : 0,
                        thrown_hit ? total_ds : 0, thrown_dam,
                        melee_hit ? melee_total_dice : 0,
                        melee_hit ? melee_ds : 0, melee_dam, armor_dice,
                        armor_sides, prt, prt_percent, GF_HURT, true);
                }
                else
                {
                    update_combat_rolls2(i_ptr->dd + total_bonus_dice, total_ds,
                        dam, armor_dice, armor_sides, prt, prt_percent,
                        GF_HURT, false);
                }

                /* Hit the monster, unless a potion effect has already been done
                 */
                if (!potion_effect)
                {
                    int lore_melee_damage = power_throw_hit && melee_hit
                        ? MIN(melee_dam, net_dam) : 0;
                    sil_achievement_lore_attack_begin(cave_m_idx[y][x],
                        thrown_hit && net_dam > lore_melee_damage ? i_ptr : NULL,
                        net_dam, false);
                    if (lore_melee_damage > 0)
                        sil_achievement_lore_attack_add_weapon(melee_o_ptr);
                    fatal_blow = (mon_take_hit(
                        cave_m_idx[y][x], net_dam, note_dies, -1));
                    sil_achievement_lore_attack_end();
                    if (fatal_blow && power_throw_hit && thrown_hit && melee_hit)
                        sil_achievements_on_event(SIL_ACH_TWO_WEAPONS);
                    if (!fatal_blow)
                    {
                        /* Power Throw shares one armor roll. Allocate the
                         * resulting damage to its branded weapon portions. */
                        if (power_throw_hit && melee_hit && melee_dam > 0)
                            monster_receive_melee_damage(m_ptr,
                                MIN(melee_dam, net_dam));
                        int poison_damage = 0;
                        if (thrown_hit && (f1 & TR1_BRAND_POIS))
                            poison_damage += thrown_dam;
                        if (melee_hit && (melee_f1 & TR1_BRAND_POIS))
                            poison_damage += melee_dam;
                        if (dam > 0 && poison_damage > 0)
                            monster_poison_brand(cave_m_idx[y][x],
                                thrown_hit ? i_ptr : NULL,
                                melee_hit ? melee_o_ptr : NULL,
                                (net_dam * poison_damage + dam - 1) / dam);
                    }
                }

                display_hit(y, x, net_dam, GF_HURT, fatal_blow);
                if (thrown_hit)
                {
                    apply_weapon_combat_effects(
                        i_ptr, m_ptr, S_MEL, net_dam, fatal_blow, "throw");
                }
                if (melee_hit && !fatal_blow)
                {
                    apply_weapon_combat_effects(melee_o_ptr, m_ptr, S_MEL,
                        net_dam, false, "power throw");
                }

                /* Still alive */
                if (!fatal_blow)
                {
                    // alert the monster, even if no damage was done
                    // (if damage was done, then it was alerted by
                    // mon_take_hit() )
                    if (net_dam == 0)
                    {
                        make_alert(m_ptr);
                    }

                    // Morgoth drops his iron crown if he is hit for 10 or more
                    // net damage twice
                    if ((m_ptr->r_idx == R_IDX_MORGOTH)
                        && ((&a_info[ART_MORGOTH_3])->cur_num == 0))
                    {
                        if (net_dam >= 10)
                        {
                            if (p_ptr->morgoth_hits == 0)
                            {
                                msg_print("The force of your blow knocks the "
                                          "Iron Crown off "
                                          "balance.");
                                p_ptr->morgoth_hits++;
                            }
                            else if (p_ptr->morgoth_hits == 1
                                && drop_iron_crown(m_ptr,
                                    "You knock his crown from off his brow, "
                                    "and it "
                                    "falls to the ground nearby."))
                            {
                                p_ptr->morgoth_hits++;
                            }
                        }
                    }

                    /* Message if applicable*/
                    if (!potion_effect)
                        message_pain(cave_m_idx[y][x], net_dam);
                }

                if (remaining_impale_targets > 0)
                {
                    remaining_impale_targets--;
                    continue;
                }
                /* Stop looking if a monster was hit */
                break;
            }
            else
            {
                if (power_throw_hit)
                {
                    update_combat_rolls_no_damage();
                    make_alert(m_ptr);
                    break;
                }

                /* we have missed a target, but could still hit something (with
                 * a penalty) */
                missed_monsters++;
            }
        }
    }

    /* Potions burst at their final impact grid, even on a near miss, and
     * splash every grid within radius one. */
    if (i_ptr->tval == TV_POTION)
    {
        msg_print("The bottle breaks.");
        (void)thrown_potion_effects(i_ptr, y, x);
    }

    /* Have to set this here as well, just in case... */
    /* Monsters might notice */
    player_attacked = true;

    /* Chance of breakage (during attacks) */
    j = breakage_chance(i_ptr, hit_wall);

    /* throwing weapons have a lesser chance */
    if (treat_as_throwing)
        j /= 4;

    /* DEBUG: Log final drop position */
    log_trace("do_cmd_throw: dropping at y=%d x=%d (player at %d,%d) hit_body=%d",
        y, x, p_ptr->py, p_ptr->px, hit_body ? 1 : 0);

    /* Drop (or break) near that location */
    drop_near(i_ptr, j, y, x);

    if (power_throw_attack || active_throwing_depleted)
    {
        (void)player_set_active_weapon_mode(
            PLAYER_ACTIVE_WEAPON_MELEE, false, false);
        p_ptr->redraw |= (PR_MEL | PR_ARC | PR_QUIVER);
    }

    // Break the truce if creatures see
    break_truce(false);
}

/*
 * Throw the item currently stored in the supplied slot.
 */
void do_cmd_throw_from_slot(int slot)
{
    throw_pending_slot = slot;
    do_cmd_throw(false);
}
