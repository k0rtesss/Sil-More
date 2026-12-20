#include "angband.h"
#include "object/object-desc.h"
#include "tutorial/tutorial-game.h"
#include "externs.h"
#include "log/log.h"
#include "log/perf.h"
#include "player/killer.h"
#include "metarun.h"
#include "cave/cave.h"
#include "cave/cave-environment.h"
#include "melee/melee-util.h"
#include "ui/ui-language.h"
#include "ui/question.h"
#include <math.h>

/*
 * One-shot allowance to step onto a known trap without the usual
 * confirmation: granted when the player already chose "step onto it" in
 * the trap popup (so we never ask the same question twice in a row).
 */
static int allow_trap_step_y = -1;
static int allow_trap_step_x = -1;

void player_allow_trap_step(int y, int x)
{
    allow_trap_step_y = y;
    allow_trap_step_x = x;
}

static bool player_take_trap_step_allowance(int y, int x)
{
    bool allowed = (allow_trap_step_y == y) && (allow_trap_step_x == x);

    allow_trap_step_y = -1;
    allow_trap_step_x = -1;
    return allowed;
}

bool player_grid_is_leapable_obstacle(int y, int x)
{
    if (!in_bounds(y, x))
        return false;
    if (cave_feat[y][x] == FEAT_CHASM || cave_feat[y][x] == FEAT_WATER
        || cave_feat[y][x] == FEAT_LAVA || cave_feat[y][x] == FEAT_POISON)
        return true;

    return cave_trap_bold(y, x) && !cave_floorlike_bold(y, x)
        && !cave_rewired[y][x] && cave_feat[y][x] != FEAT_TRAP_ROOST
        && cave_feat[y][x] != FEAT_TRAP_WEB;
}

static bool player_has_leap_run_up(int dir)
{
    int i;
    int d;
    int y = p_ptr->py + ddy[dir];
    int x = p_ptr->px + ddx[dir];

    for (i = -1; i <= 1; i++)
    {
        d = cycle[chome[dir_from_delta(y - p_ptr->py, x - p_ptr->px)] + i];
        if (p_ptr->previous_action[1] == d)
            return true;
    }

    return false;
}

/* Ask before choosing between entering a hazardous tile and using Leaping. */
static int player_terrain_movement_choice(int y, int x)
{
    ui_question_option options[2] = {
        { 'j', "Jump over", TERM_L_GREEN, false },
        { 'g', "Go in", TERM_L_RED, false }
    };
    char desc[480];
    int choice;

    if (cave_feat[y][x] == FEAT_WATER)
    {
        SDL_strlcpy(desc,
            "You can go into the shallow water, or use Leaping to cross "
            "this one-tile stretch without touching it.", sizeof(desc));
    }
    else if (cave_feat[y][x] == FEAT_POISON)
    {
        SDL_strlcpy(desc,
            "You can go into the poisonous acid, or use Leaping to cross "
            "this one-tile stretch without touching it.", sizeof(desc));
    }
    else
    {
        int damage = player_lava_damage_at(y, x, true);
        strnfmt(desc, sizeof(desc),
            ui_text("You can go into the molten lava, or jump over it. The leap "
            "will still deal %d heat damage."), damage);
    }

    choice = ui_question_ask("Choose how to cross", desc, options, 2,
        y, x, 0);
    return choice;
}

static bool move_target_exits_gates(int y, int x)
{
    if (!p_ptr || (p_ptr->depth != 0))
        return false;

    if (!in_bounds(y, x))
        return true;

    return (y == 0) || (x == 0) || (y == p_ptr->cur_map_hgt - 1)
        || (x == p_ptr->cur_map_wid - 1);
}

/* Return the strongest carried item with tunneling, using the same value as
 * quartz-vein destruction.  Forge sabotage does not require a specific item
 * type: weapons with tunneling work just as digging tools do. */
static object_type* forge_sabotage_item(int* out_score)
{
    object_type* best = NULL;
    int best_score = 0;

    for (int ordinal = -1; ordinal < player_pack_entry_count(); ordinal++)
    {
        object_type* o_ptr
            = (ordinal < 0) ? &inventory[INVEN_WIELD]
                            : player_pack_entry_at(ordinal);
        u32b f1, f2, f3;

        if (!o_ptr->k_idx)
        {
            continue;
        }

        object_flags(o_ptr, &f1, &f2, &f3);
        if ((f1 & (TR1_TUNNEL)) && (o_ptr->pval > best_score))
        {
            best = o_ptr;
            best_score = o_ptr->pval;
        }
    }

    if (out_score)
        *out_score = best_score;
    return best;
}

/*
 * Offer the forge mini-quest whenever the player steps onto a forge.
 * Returns true only when the player chooses to open the smithing screen.
 */
static bool forge_entry_choice(int y, int x)
{
    ui_question_option options[2];
    object_type* tunneling_item;
    int digging_score = 0;
    int feat = cave_feat[y][x];
    int choice;
    bool can_destroy;
    bool unique = (feat >= FEAT_FORGE_UNIQUE_HEAD);
    char desc[1536];
    char destroy_label[128];
    char tool_status[512];

    if (unique)
    {
        SDL_strlcpy(desc,
            "Here Morgoth's greatest weapons were wrought for his armies. "
            "Orodruth is rooted in the Mountain's own fire and cannot be "
            "destroyed.",
            sizeof(desc));
        options[0] = (ui_question_option){
            'u', "Enter and use Orodruth", TERM_L_GREEN, false
        };

        choice = ui_question_ask("Orodruth, the Mountain's Anger", desc,
            options, 1, y, x, 0);
        return choice == 0;
    }

    tunneling_item = forge_sabotage_item(&digging_score);
    if (!tunneling_item)
    {
        SDL_strlcpy(tool_status,
            ui_text("You carry no weapon or tool with tunneling to break it apart."),
            sizeof(tool_status));
    }
    else if (digging_score < TUNNEL_DIFFICULTY_QUARTZ)
    {
        char o_name[OBJECT_DESC_LOG_SIZE];

        object_desc(o_name, sizeof(o_name), tunneling_item, false, -1);
        strnfmt(tool_status, sizeof(tool_status),
            ui_text("Your %s has tunneling %d; destroying the forge requires %d."),
            o_name, digging_score, TUNNEL_DIFFICULTY_QUARTZ);
    }
    else if (p_ptr->stat_use[A_STR] < TUNNEL_DIFFICULTY_QUARTZ)
    {
        strnfmt(tool_status, sizeof(tool_status),
            ui_text("Your tunneling item is suitable, but destroying the forge requires "
            "Strength %d."),
            TUNNEL_DIFFICULTY_QUARTZ);
    }
    else
    {
        SDL_strlcpy(tool_status,
            ui_text("Your tunneling item and Strength are sufficient to destroy it."),
            sizeof(tool_status));
    }
    can_destroy = tunneling_item
        && (digging_score >= TUNNEL_DIFFICULTY_QUARTZ)
        && (p_ptr->stat_use[A_STR] >= TUNNEL_DIFFICULTY_QUARTZ);

    strnfmt(desc, sizeof(desc),
        ui_text("Forges such as this arm the hosts of Morgoth. You may preserve its "
        "fires for your own craft, or smash it so that it can serve the "
        "Enemy no more. Even an exhausted forge may be destroyed for %d "
        "experience. %s"),
        FORGE_DESTROY_EXP, tool_status);

    options[0]
        = (ui_question_option){
            'u', "Enter and use the forge", TERM_L_GREEN, false
        };
    strnfmt(destroy_label, sizeof(destroy_label),
        ui_text("Destroy the forge (+%d experience)"), FORGE_DESTROY_EXP);
    options[1] = (ui_question_option){
        'd', destroy_label, TERM_ORANGE, !can_destroy
    };

    choice = ui_question_ask(
        (feat >= FEAT_FORGE_GOOD_HEAD) ? "An Enchanted Forge of the Enemy"
                                       : "A Forge of the Enemy",
        desc, options, 2, y, x, 0);

    if (choice == 0)
        return true;
    if (choice != 1)
        return false;

    sound_at(MSG_DIG, y, x);
    monster_perception(true, false, -10);
    cave_set_feat(y, x, FEAT_RUBBLE);
    gain_exp(FORGE_DESTROY_EXP);
    msg_format("You smash the forge beyond use, denying it to Morgoth's "
               "army, and gain %d experience.",
        FORGE_DESTROY_EXP);
    do_cmd_note("Destroyed one of Morgoth's forges", p_ptr->depth);
    return false;
}

void move_player(int dir)
{
    if (!tutorial_game_command_allowed(';', dir)) return;
    int py = p_ptr->py;
    int px = p_ptr->px;

    int y, x;
    bool exchange_thrall = false;

    /* Find the result of moving */
    player_set_visual_facing_dir(dir);
    y = py + ddy[dir];
    x = px + ddx[dir];

    if (move_target_exits_gates(y, x))
    {
        do_cmd_escape(silmarils_possessed());
        return;
    }

    /* deal with leaving the map */
    if ((y < 0) || (x < 0) || (y >= p_ptr->cur_map_hgt)
        || (x >= p_ptr->cur_map_wid))
    {
        do_cmd_escape(silmarils_possessed());
        return;
    }

    /* Dejected thralls can make room; alert thralls keep their quest dialog. */
    if (cave_m_idx[y][x] > 0)
    {
        int race = mon_list[cave_m_idx[y][x]].r_idx;
        exchange_thrall = race == R_IDX_HUMAN_THRALL
            || race == R_IDX_ELF_THRALL;
    }

    /* Hack -- attack visible monsters */
    if ((cave_m_idx[y][x] > 0) && mon_list[cave_m_idx[y][x]].ml
        && !exchange_thrall)
    {
        /* Attack */
        py_attack(y, x, ATT_MAIN);
    }

    /* open known doors on movement */
    else if ((cave_info[y][x] & (CAVE_MARK))
        && cave_known_closed_door_bold(y, x))
    {
        /* Open */
        do_cmd_open_aux(y, x);
    }

    /* Player can not walk through "walls", but can go through traps */
    else if (!cave_floor_bold(y, x))
    {
        log_debug("cmd_walk: Hit wall at (%d, %d)", y, x);
        /* Disturb the player */
        disturb(0, 0);

        /* Notice unknown obstacles */
        if (!(cave_info[y][x] & (CAVE_MARK)))
        {
            /* Rubble */
            if (cave_feat[y][x] == FEAT_RUBBLE)
            {
                message(MSG_HITWALL, 0,
                    "You feel a pile of rubble blocking your way.");
                cave_info[y][x] |= (CAVE_MARK);
                lite_spot(y, x);
            }

            /* Closed door */
            else if (cave_known_closed_door_bold(y, x))
            {
                message(MSG_HITWALL, 0, "You feel a door blocking your way.");
                cave_info[y][x] |= (CAVE_MARK);
                lite_spot(y, x);
            }

            /* Wall (or secret door) */
            else
            {
                message(MSG_HITWALL, 0, "You feel a wall blocking your way.");
                cave_info[y][x] |= (CAVE_MARK);
                lite_spot(y, x);
            }
        }

        /* Mention known obstacles */
        else
        {
            /* Rubble */
            if (cave_feat[y][x] == FEAT_RUBBLE)
            {
                message(MSG_HITWALL, 0,
                    "There is a pile of rubble blocking your way.");
            }

            /* Closed door */
            else if (cave_known_closed_door_bold(y, x))
            {
                message(MSG_HITWALL, 0, "There is a door blocking your way.");
            }

            /* Wall (or secret door) */
            else
            {
                message(MSG_HITWALL, 0, "There is a wall blocking your way.");
            }
        }

        // store the action type
        p_ptr->previous_action[0] = ACTION_MISC;
    }

    /* Normal movement */
    else
    {
        // deal with overburdened characters
        if (p_ptr->total_weight > weight_limit() * 3 / 2)
        {
            /* Abort */
            msg_print("You are too burdened to move.");

            /* Disturb the player */
            disturb(0, 0);

            // don't take a turn...
            p_ptr->energy_use = 0;

            return;
        }

        if (exchange_thrall)
        {
            monster_type* m_ptr = &mon_list[cave_m_idx[y][x]];
            char m_name[MONSTER_DESC_SIZE], prompt[1024];

            disturb(0, 0);
            /* An exchange must leave the thrall on safe, walkable ground. */
            if (!cave_exist_mon(&r_info[m_ptr->r_idx], py, px, true, false)
                || cave_trap_bold(py, px)
                || cave_feat[py][px] == FEAT_DEEP_WATER
                || cave_feat[py][px] == FEAT_POISON
                || cave_environment_pending_hazard(py, px))
            {
                msg_print("There is no safe place for the thrall to stand.");
                p_ptr->energy_use = 0;
                return;
            }

            monster_ui_desc(m_name, sizeof(m_name), m_ptr, MDESC_INSTRUMENTAL);
            strnfmt(prompt, sizeof(prompt), ui_text("Change places with %s? "), m_name);
            flush();
            if (!get_check_near(y, x, prompt))
            {
                p_ptr->energy_use = 0;
                return;
            }
        }

        /* Check before walking onto known leapable hazards */
        if (!p_ptr->confused
            && p_ptr->active_ability[S_SMT][SMT_REPAIR]
            && (cave_info[y][x] & (CAVE_MARK | CAVE_SEEN)))
        {
            environment_bridge_job bridge_job;

            if (cave_environment_bridge_job_at(y, x, &bridge_job)
                && bridge_job.repair)
            {
                int command = 0;

                /* A broken crossing is still a walkable liquid tile, so give
                 * Reforge a chance before water/leap handling takes over. */
                disturb(0, 0);
                flush();
                if (!grid_interact_question(y, x, &command, NULL))
                {
                    p_ptr->energy_use = 0;
                    return;
                }

                if (command == '/')
                {
                    /* The selected repair is a different command from the
                     * movement command that opened this prompt. Preserve it
                     * for the automatic remaining-work repetitions. */
                    p_ptr->command_cmd = '/';
                    p_ptr->command_dir = dir;
                    do_cmd_alter();
                    return;
                }

                if (command != ';')
                {
                    p_ptr->energy_use = 0;
                    return;
                }
            }
        }

        if ((!p_ptr->confused) && (cave_info[y][x] & (CAVE_MARK)))
        {
            bool terrain_entry_chosen = false;
            bool terrain_jump_chosen = false;
            bool run_up = player_has_leap_run_up(dir);

            // leapable things: chasms, traps (except roosts and webs).
            // A trap the player has rewired is safe for them -- no leap prompt.
            if (player_grid_is_leapable_obstacle(y, x)
                && (cave_feat[y][x] != FEAT_POISON
                    || (cave_feat[py][px] != FEAT_POISON
                        && in_bounds_fully(y + ddy[dir], x + ddx[dir])
                        && (cave_info[y + ddy[dir]][x + ddx[dir]]
                            & (CAVE_MARK | CAVE_SEEN))
                        && cave_feat[y + ddy[dir]][x + ddx[dir]] != FEAT_POISON))
                && (cave_feat[y][x] != FEAT_LAVA
                    || (cave_feat[py][px] != FEAT_LAVA
                        && in_bounds_fully(y + ddy[dir], x + ddx[dir])
                        && (cave_info[y + ddy[dir]][x + ddx[dir]]
                            & (CAVE_MARK | CAVE_SEEN))
                        && cave_feat[y + ddy[dir]][x + ddx[dir]] != FEAT_LAVA))
                && (cave_feat[y][x] != FEAT_WATER
                    || (cave_feat[py][px] != FEAT_WATER
                        && in_bounds_fully(y + ddy[dir], x + ddx[dir])
                        && (cave_info[y + ddy[dir]][x + ddx[dir]]
                            & (CAVE_MARK | CAVE_SEEN))
                        && cave_feat[y + ddy[dir]][x + ddx[dir]] != FEAT_WATER)))
            {
                char prompt[1024];
                bool confirm = true;

                /* A one-tile water, acid, or lava crossing can be handled in
                 * two ways. Ask only when the same conditions below make a
                 * real leap available; traps and chasms retain their old
                 * automatic leap behavior. */
                if (!exchange_thrall
                    && p_ptr->active_ability[S_EVN][EVN_LEAPING]
                    && run_up
                    && (cave_feat[y][x] == FEAT_WATER
                        || cave_feat[y][x] == FEAT_POISON
                        || cave_feat[y][x] == FEAT_LAVA)
                    && (cave_feat[y][x] != FEAT_WATER
                        || !sdl_mouse_path_is_following()))
                {
                    int y_end = y + ddy[dir];
                    int x_end = x + ddx[dir];
                    bool landing_blocked = !in_bounds_fully(y_end, x_end)
                        || ((cave_info[y_end][x_end]
                                & (CAVE_MARK | CAVE_SEEN))
                            && (cave_wall_bold(y_end, x_end)
                                || cave_any_closed_door_bold(y_end, x_end)));

                    if (!landing_blocked)
                    {
                        int choice;

                        disturb(0, 0);
                        flush();
                        choice = player_terrain_movement_choice(y, x);
                        if (choice < 0)
                        {
                            p_ptr->energy_use = 0;
                            return;
                        }
                        terrain_jump_chosen = (choice == 0);
                        terrain_entry_chosen = (choice == 1);
                    }
                }

                if (!exchange_thrall
                    && p_ptr->active_ability[S_EVN][EVN_LEAPING]
                    && (cave_feat[y][x] != FEAT_WATER
                        || (run_up && !sdl_mouse_path_is_following()))
                    && !terrain_entry_chosen)
                {
                    int y_mid, x_mid; // the midpoint of the leap
                    int y_end, x_end; // the endpoint of the leap

                    /* Get location */
                    y_mid = p_ptr->py + ddy[dir];
                    x_mid = p_ptr->px + ddx[dir];
                    y_end = y_mid + ddy[dir];
                    x_end = x_mid + ddx[dir];

                    /* Disturb the player */
                    disturb(0, 0);

                    /* Flush input */
                    flush();

                    // Can't jump from within pits
                    if (cave_pit_bold(p_ptr->py, p_ptr->px))
                    {
                        msg_print("You cannot leap from within a pit.");
                    }

                    // Can't jump from within webs
                    else if (cave_feat[p_ptr->py][p_ptr->px] == FEAT_TRAP_WEB)
                    {
                        msg_print("You cannot leap from within a web.");
                    }

                    // Can't jump without a run up
                    else if (!run_up)
                    {
                        msg_print("You cannot leap without a run up.");
                    }

                    // need room to land
                    else if ((cave_info[y_end][x_end] & (CAVE_MARK))
                        && (cave_wall_bold(y_end, x_end)
                            || cave_any_closed_door_bold(y_end, x_end)))
                    {
                        msg_print("You cannot leap over as there is no room to "
                                  "land.");
                    }

                    else
                    {
                        // confirm if the destination is unknown
                        if (!(cave_info[y_end][x_end] & (CAVE_SEEN))
                            && !(cave_info[y_end][x_end] & (CAVE_MARK)))
                        {
                            strnfmt(prompt, sizeof(prompt),
                                "Are you sure you wish to leap into the "
                                "unknown? ");
                        }

                        // confirm if the destination is in the chasm
                        else if (cave_feat[y_end][x_end] == FEAT_CHASM)
                        {
                            if (p_ptr->depth >= MORGOTH_DEPTH)
                            {
                                strnfmt(prompt, sizeof(prompt),
                                    "Are you sure you wish to leap into the "
                                    "abyss? You will surely die. ");
                            }
                            else
                            {
                                strnfmt(prompt, sizeof(prompt),
                                    "Are you sure you wish to leap into the "
                                    "abyss? ");
                            }
                        }

                        // confirm if the destination has a visible monster
                        else if ((cave_m_idx[y_end][x_end] > 0)
                            && (&mon_list[cave_m_idx[y_end][x_end]])->ml)
                        {
                            monster_type* m_ptr
                                = &mon_list[cave_m_idx[y_end][x_end]];
                            char m_name[MONSTER_DESC_SIZE];

                            /* Get the monster name */
                            monster_ui_desc(m_name, sizeof(m_name), m_ptr,
                                (language_uses_nordic_articles(ui_language()) || streq(ui_language(), "nl"))
                                    ? MDESC_IND2 | MDESC_OBJE : 0);

                            strnfmt(prompt, sizeof(prompt),
                                ui_text("Are you sure you wish to leap into %s? "),
                                m_name);
                        }

                        else if (cave_feat[y_mid][x_mid] == FEAT_LAVA
                            && !terrain_jump_chosen)
                        {
                            strnfmt(prompt, sizeof(prompt),
                                ui_text("Leap over the lava? The heat will deal %d damage. "),
                                player_lava_damage_at(y_mid, x_mid, true));
                        }

                        // default confirmation
                        else
                        {
                            confirm = false;
                            // strnfmt(prompt, sizeof(prompt), "Leap over the
                            // %s? ", f_name +
                            // f_info[cave_feat[y_mid][x_mid]].name);
                        }

                        // if you say 'yes' to the prompt, then try to leap
                        if (!confirm || get_check_near(y_end, x_end, prompt))
                        {
                            // at this point attack any invisible monster that
                            // may be there
                            if (cave_m_idx[y][x] > 0)
                            {
                                msg_print("An unseen foe blocks your way.");

                                /* Attack */
                                py_attack(y, x, ATT_MAIN);

                                return;
                            }

                            // otherwise do the leap!
                            else
                            {
                                // we generously give you your free flanking
                                // attack...
                                flanking_or_retreat(y_mid, x_mid);

                                /* Take a turn */
                                p_ptr->energy_use = 100;

                                // store the action type
                                p_ptr->previous_action[0] = dir;

                                /* Mark flight before the shared movement hook
                                 * applies terrain contact at the midpoint. */
                                p_ptr->leaping = true;

                                // move player to the new position
                                monster_swap(
                                    p_ptr->py, p_ptr->px, y_mid, x_mid);

                                /* Taking off from water still touches it;
                                 * crossing the airborne midpoint does not. */
                                if (p_ptr->py == y_mid && p_ptr->px == x_mid)
                                    player_water_movement(cave_feat[py][px], FEAT_FLOOR);

                                // remember that the player is in the air now
                                p_ptr->leaping = p_ptr->py == y_mid
                                    && p_ptr->px == x_mid && !p_ptr->is_dead;

                                return;
                            }
                        }
                    }
                }

                // if the player hasn't already leapt
                if (!p_ptr->leaping && (cave_feat[y][x] == FEAT_CHASM))
                {
                    /* Disturb the player */
                    disturb(0, 0);

                    /* Flush input */
                    flush();

                    cptr prompt = "Step into the chasm? ";
                    if (p_ptr->depth >= MORGOTH_DEPTH)
                        prompt = "Step into the chasm? You will surely die. ";

                    if (!get_check_near(y, x, prompt))
                    {
                        // don't take a turn...
                        p_ptr->energy_use = 0;

                        return;
                    }
                }
            }

            if (cave_feat[y][x] == FEAT_LAVA)
            {
                char prompt[1024];
                int damage = player_lava_damage_at(y, x, false);
                disturb(0, 0);
                flush();
                if (damage < 0)
                    SDL_strlcpy(prompt, "Step into molten lava? You will die immediately. ", sizeof(prompt));
                else
                    strnfmt(prompt, sizeof(prompt),
                        ui_text("Step into molten lava? You will take %d damage on entry and each turn here. "), damage);
                if (!get_check_near(y, x, prompt))
                {
                    p_ptr->energy_use = 0;
                    return;
                }
            }

            if (cave_feat[y][x] == FEAT_POISON)
            {
                char prompt[1024];
                disturb(0, 0);
                flush();
                strnfmt(prompt, sizeof(prompt),
                    ui_text("Step into poisonous acid? Each exposure adds up to %d poison stacks after resistance, before poison protection. "),
                    player_poison_terrain_dose_at(y, x));
                if (!get_check_near(y, x, prompt))
                {
                    p_ptr->energy_use = 0;
                    return;
                }
            }

            // traps (a trap the player has rewired is safe for them -- no prompt)
            if ((cave_trap_bold(y, x) && !cave_floorlike_bold(y, x))
                && !cave_rewired[y][x]
                && !player_take_trap_step_allowance(y, x))
            {
                int command = 0;

                /* Disturb the player */
                disturb(0, 0);

                /* Flush input */
                flush();

                if (!grid_interact_question(y, x, &command, NULL))
                {
                    // don't take a turn...
                    p_ptr->energy_use = 0;

                    return;
                }

                if (command == 'D')
                {
                    /* Disarm instead of moving; this takes the turn */
                    p_ptr->previous_action[0] = ACTION_MISC;
                    if (!do_cmd_disarm_aux(y, x))
                        disturb(0, 0);

                    return;
                }

                if (command != ';')
                {
                    // don't take a turn...
                    p_ptr->energy_use = 0;

                    return;
                }

                /* This direct movement continues in the current call, so
                 * consume the popup's queued allowance immediately. */
                (void)player_take_trap_step_allowance(y, x);
            }
        }

        // if there is an invisible monster present and you haven't yet
        // attacked, do so now
        if (cave_m_idx[y][x] > 0 && !exchange_thrall)
        {
            msg_print("An unseen foe blocks your way.");

            /* Attack */
            py_attack(y, x, ATT_MAIN);

            return;
        }

        // It is hard to get out of a pit
        if (cave_pit_bold(py, px))
        {
            int difficulty;

            if (cave_feat[py][px] == FEAT_TRAP_PIT)
                difficulty = 10;
            else
                difficulty = 15;

            /* Disturb the player */
            disturb(0, 0);

            if (check_hit(difficulty, false))
            {
                msg_print("You try to climb out of the pit, but fail.");

                /* Take a turn */
                p_ptr->energy_use = 100;

                // store the action type
                p_ptr->previous_action[0] = ACTION_MISC;

                return;
            }
            else
            {
                msg_print("You climb out of the pit.");
            }
        }

        // It is hard to get out of a web
        if (cave_feat[py][px] == FEAT_TRAP_WEB)
        {
            if (!break_free_of_web())
                return;
        }

        if ((p_ptr->depth == MORGOTH_DEPTH) && p_ptr->morgoth_hall_entered
            && (silmarils_possessed() == 0)
            && (cave_info[py][px] & CAVE_G_VAULT)
            && !(cave_info[y][x] & CAVE_G_VAULT))
        {
            msg_print("The Shadow bars your way: you cannot flee without a Silmaril.");
            disturb(0, 0);
            p_ptr->previous_action[0] = ACTION_MISC;
            return;
        }

        if ((p_ptr->depth == MORGOTH_DEPTH) && !p_ptr->morgoth_hall_entered
            && (cave_info[y][x] & CAVE_G_VAULT))
        {
            if (!preconfirm_enter_morgoth_hall())
            {
                disturb(0, 0);
                p_ptr->energy_use = 0;
                return;
            }
        }

        // do flanking or controlled retreat attack if any
        flanking_or_retreat(y, x);

        /* Move player */
        monster_swap(py, px, y, x);
        sil_popup_trace_stage("move-swap-returned");
        if (p_ptr->is_dead) return;
        if ((py != y || px != x) && p_ptr->py == y && p_ptr->px == x) {
            player_water_movement(cave_feat[py][px], cave_feat[y][x]);
            sound(MSG_WALK);
        }
        tutorial_action_finished("move", "", true);

        /* Check for Mandos quest interaction after movement */
        check_mandos_quest_interaction();
        
        /* Check for Nienna quest completion after movement */
        check_niena_quest_completion();

        if (cave_feat[y][x] == FEAT_SUNLIGHT
            && cave_feat[py][px] != FEAT_SUNLIGHT)
        {
            msg_print("You step into a patch of sunlight.");
        }
        else if (cave_feat[y][x] != FEAT_SUNLIGHT
            && cave_feat[py][px] == FEAT_SUNLIGHT)
        {
            msg_print("You step out of the sunlight.");
        }

        /* New location */
        y = py = p_ptr->py;
        x = px = p_ptr->px;

        /* Chasm sanctum EVIL drops trigger their ambush on entry. */
        trigger_chasm_sanctum_ambush_if_needed(y, x);

        /* Spontaneous Searching */
        perceive();
        sil_popup_trace_stage("movement-perception-complete");

        // remember this direction of movement
        p_ptr->previous_action[0] = dir;

        /* Discover stairs if blind */
        if (cave_stair_bold(y, x))
        {
            cave_info[y][x] |= (CAVE_MARK);
            lite_spot(y, x);
            if (utumno_corridors && p_ptr->depth == MORGOTH_DEPTH
                && !p_ptr->utumno_forge_visited && !p_ptr->morgoth_hall_entered
                && cave_feat[y][x] == FEAT_MORE_SHAFT)
            {
                msg_print(log_text("An ancient cold rises from the shaft. Below lie the "
                                   "remains of Utumno, and tunnels long forgotten."));
            }
        }

        /* Remark on Forge and discover it if blind */
        if (cave_forge_bold(p_ptr->py, p_ptr->px))
        {
            if ((cave_feat[p_ptr->py][p_ptr->px] >= FEAT_FORGE_UNIQUE_HEAD)
                && !p_ptr->unique_forge_seen)
            {
                msg_print("You enter the forge 'Orodruth' - the Mountain's "
                          "Anger - where "
                          "Grond was made in days of old.");
                msg_print("The fires burn still.");
                p_ptr->unique_forge_seen = true;
                do_cmd_note("Entered the forge 'Orodruth'", p_ptr->depth);
            }

            else
            {
                int feature = cave_feat[y][x];
                cptr name = f_name + f_info[feature].name;
                cptr article = "a";

                if (feature >= FEAT_FORGE_UNIQUE_HEAD)
                    article = "the";
                else if (feature >= FEAT_FORGE_GOOD_HEAD)
                    article = "an";

                const cptr fmt = "You enter %s %s.";
                char english[1024];
                strnfmt(english, sizeof(english), fmt, article, name);
                cptr localized = ui_message_text(english);
                if (localized != english)
                    msg_print_localized(english, localized);
                else
                    msg_format(fmt, article, name);
            }

            cave_info[y][x] |= (CAVE_MARK);
            lite_spot(y, x);

            if (forge_entry_choice(y, x))
                do_cmd_smithing_screen();
        }

        /* Set off traps */
        if (cave_trap_bold(y, x) || (cave_feat[y][x] == FEAT_CHASM))
        {
            // If it is hidden
            if (cave_info[y][x] & (CAVE_HIDDEN))
            {
                /* Reveal the trap */
                reveal_trap(y, x);
            }

            /* Hit the trap */
            hit_trap(y, x);
        }

        /* Read notes on foot or when discovering one ends a run. */
        if (!p_ptr->running && cave_o_idx[p_ptr->py][p_ptr->px])
        {
            object_type* o_ptr = &o_list[cave_o_idx[p_ptr->py][p_ptr->px]];
            if (o_ptr->tval == TV_NOTE)
            {
                note_info_screen(o_ptr);
            }
        }
    }
}

static bool run_grid_looks_like_wall(int y, int x)
{
    return cave_wall_bold(y, x) || (cave_feat[y][x] == FEAT_ILLUSORY_WALL
        && cave_illusion_opacity(y, x) == 255);
}

/* Running follows known wall outlines. Unknown squares remain possible routes. */
static bool run_known_wall_at(int y, int x)
{
    if (!in_bounds(y, x))
        return false;

    return (cave_info[y][x] & CAVE_MARK) && run_grid_looks_like_wall(y, x);
}

static bool see_wall(int dir, int y, int x)
{
    return run_known_wall_at(y + ddy[dir], x + ddx[dir]);
}

/*
 * Hack -- Check for an "unknown corner" (see below)
 */
// static int see_nothing(int dir, int y, int x)
//{
//	/* Get the new location */
//	y += ddy[dir];
//	x += ddx[dir];

//	/* Illegal grids are unknown XXX XXX XXX */
//	if (!in_bounds(y, x)) return (true);

//	/* Memorized grids are always known */
//	if (cave_info[y][x] & (CAVE_MARK)) return (false);

//	/* Default */
//	return (true);
//}

/*
 * The running algorithm  -CJS-
 *
 * Basically, once you start running, you keep moving until something
 * interesting happens.  In an enclosed space, you run straight, but
 * you follow corners as needed (i.e. hallways).  In an open space,
 * you run straight, but you stop before entering an enclosed space
 * (i.e. a room with a doorway).  In a semi-open space (with walls on
 * one side only), you run straight, but you stop before entering an
 * enclosed space or an open space (i.e. running along side a wall).
 *
 * All discussions below refer to what the player can see, that is,
 * an unknown wall is just like a normal floor.  This means that we
 * must be careful when dealing with "illegal" grids.
 *
 * No assumptions are made about the layout of the dungeon, so this
 * algorithm works in hallways, rooms, destroyed areas, etc.
 *
 * In the diagrams below, the player has just arrived in the grid
 * marked as '@', and he has just come from a grid marked as 'o',
 * and he is about to enter the grid marked as 'x'.
 *
 * Running while confused is not allowed, and so running into a wall
 * is only possible when the wall is not seen by the player.  This
 * will take a turn and stop the running.
 *
 * Several conditions are tracked by the running variables.
 *
 *   p_ptr->run_open_area (in the open on at least one side)
 *   p_ptr->run_break_left (wall on the left, stop if it opens)
 *   p_ptr->run_break_right (wall on the right, stop if it opens)
 *
 * When running begins, these conditions are initialized by examining
 * the grids adjacent to the requested destination grid (marked 'x'),
 * two on each side (marked 'L' and 'R').  If either one of the two
 * grids on a given side is a wall, then that side is considered to
 * be "closed".  Both sides enclosed yields a hallway.
 *
 *    LL                     @L
 *    @x      (normal)       RxL   (diagonal)
 *    RR      (east)          R    (south-east)
 *
 * In the diagram below, in which the player is running east along a
 * hallway, he will stop as indicated before attempting to enter the
 * intersection (marked 'x').  Starting a new run in any direction
 * will begin a new hallway run.
 *
 *  #.#
 * ##.##
 * o@x..
 * ##.##
 *  #.#
 *
 * Note that a minor hack is inserted to make the angled corridor
 * entry (with one side blocked near and the other side blocked
 * further away from the runner) work correctly. The runner moves
 * diagonally, but then saves the previous direction as being
 * straight into the gap. Otherwise, the tail end of the other
 * entry would be perceived as an alternative on the next move.
 *
 * In the diagram below, the player is running east down a hallway,
 * and will stop in the grid (marked '1') before the intersection.
 * Continuing the run to the south-east would result in a long run
 * stopping at the end of the hallway (marked '2').
 *
 * ##################
 * o@x       1
 * ########### ######
 * #2          #
 * #############
 *
 * After each step, the surroundings are examined to determine if
 * the running should stop, and to determine if the running should
 * change direction.  We examine the new current player location
 * (at which the runner has just arrived) and the direction from
 * which the runner is considered to have come.
 *
 * Moving one grid in some direction places you adjacent to three
 * or five new grids (for straight and diagonal moves respectively)
 * to which you were not previously adjacent (marked as '!').
 *
 *   ...!              ...
 *   .o@!  (normal)    .o.!  (diagonal)
 *   ...!  (east)      ..@!  (south east)
 *                      !!!
 *
 * If any of the newly adjacent grids are "interesting" (monsters or
 * some terrain features) then running stops. Floor items interrupt the run
 * when they are first discovered.
 *
 * If any of the newly adjacent grids seem to be open, and you are
 * looking for a break on that side, then running stops.
 *
 * If any of the newly adjacent grids do not seem to be open, and
 * you are in an open area, and the non-open side was previously
 * entirely open, then running stops.
 *
 * If you are in a hallway, then the algorithm must determine if
 * the running should continue, turn, or stop.  If only one of the
 * newly adjacent grids appears to be open, then running continues
 * in that direction, turning if necessary.  If there are more than
 * two possible choices, then running stops.  If there are exactly
 * two possible choices, separated by a grid which does not seem
 * to be open, then running stops.  Otherwise, as shown below, the
 * player has probably reached a "corner".
 *
 *    ###             o##
 *    o@x  (normal)   #@!   (diagonal)
 *    ##!  (east)     ##x   (south east)
 *
 * In this situation, there will be two newly adjacent open grids,
 * one touching the player on a diagonal, and one directly adjacent.
 * We must consider the two "option" grids further out (marked '?').
 * We assign "option" to the straight-on grid, and "option2" to the
 * diagonal grid.
 *
 *    ###s
 *    o@x?   (may be incorrect diagram!)
 *    ##!?
 *
 * If both "option" grids are closed, then there is no reason to enter
 * the corner, and so we can cut the corner, by moving into the other
 * grid (diagonally).  If we choose not to cut the corner, then we may
 * go straight, but we pretend that we got there by moving diagonally.
 * Below, we avoid the obvious grid (marked 'x') and cut the corner
 * instead (marked 'n').
 *
 *    ###:               o##
 *    o@x#   (normal)    #@n    (maybe?)
 *    ##n#   (east)      ##x#
 *                       ####
 *
 * If one of the "option" grids is open, then we may have a choice, so
 * we check to see whether it is a potential corner or an intersection
 * (or room entrance).  If the grid two spaces straight ahead, and the
 * space marked with 's' are both open, then it is a potential corner
 * and we enter it if requested.  Otherwise, we stop, because it is
 * not a corner, and is instead an intersection or a room entrance.
 *
 *    ###
 *    o@x
 *    ##!#
 *
 * (This documentation may no longer be correct)
 */

/*
 * Hack -- allow quick "cycling" through the legal directions
 */
const byte cycle[] = { 1, 2, 3, 6, 9, 8, 7, 4, 1, 2, 3, 6, 9, 8, 7, 4, 1, 2, 3,
    6, 9, 8, 7, 4 };

/*
 * Hack -- map each direction into the "middle" of the "cycle[]" array
 */
const byte chome[] = { 0, 8, 9, 10, 15, 0, 11, 14, 13, 12 };

/*
 * Initialize the running algorithm for a new direction.
 *
 * Diagonal Corridor -- allow diaginal entry into corridors.
 *
 * Blunt Corridor -- If there is a wall two spaces ahead and
 * we seem to be in a corridor, then force a turn into the side
 * corridor, must be moving straight into a corridor here. (?)
 *
 * Diagonal Corridor    Blunt Corridor (?)
 *       # #                  #
 *       #x#                 @x#
 *       @p.                  p
 */
static void run_init(int dir)
{
    int py = p_ptr->py;
    int px = p_ptr->px;

    int i, row, col;

    bool deepleft, deepright;
    bool shortleft, shortright;

    /* Save the direction */
    p_ptr->run_cur_dir = dir;

    /* Assume running straight */
    p_ptr->run_old_dir = dir;

    /* Assume looking for open area */
    p_ptr->run_open_area = true;

    /* Assume not looking for breaks */
    p_ptr->run_break_right = false;
    p_ptr->run_break_left = false;

    /* Assume no nearby walls */
    deepleft = deepright = false;
    shortright = shortleft = false;

    /* Find the destination grid */
    row = py + ddy[dir];
    col = px + ddx[dir];

    /* Extract cycle index */
    i = chome[dir];

    /* Check for nearby wall */
    if (see_wall(cycle[i + 1], py, px))
    {
        p_ptr->run_break_left = true;
        shortleft = true;
    }

    /* Check for distant wall */
    else if (see_wall(cycle[i + 1], row, col))
    {
        p_ptr->run_break_left = true;
        deepleft = true;
    }

    /* Check for nearby wall */
    if (see_wall(cycle[i - 1], py, px))
    {
        p_ptr->run_break_right = true;
        shortright = true;
    }

    /* Check for distant wall */
    else if (see_wall(cycle[i - 1], row, col))
    {
        p_ptr->run_break_right = true;
        deepright = true;
    }

    /* Looking for a break */
    if (p_ptr->run_break_left && p_ptr->run_break_right)
    {
        /* Not looking for open area */
        p_ptr->run_open_area = false;

        /* Hack -- allow angled corridor entry */
        if (dir & 0x01)
        {
            if (deepleft && !deepright)
            {
                p_ptr->run_old_dir = cycle[i - 1];
            }
            else if (deepright && !deepleft)
            {
                p_ptr->run_old_dir = cycle[i + 1];
            }
        }

        /* Hack -- allow blunt corridor entry */
        else if (see_wall(cycle[i], row, col))
        {
            if (shortleft && !shortright)
            {
                p_ptr->run_old_dir = cycle[i - 2];
            }
            else if (shortright && !shortleft)
            {
                p_ptr->run_old_dir = cycle[i + 2];
            }
        }
    }
}

/*
 * Update the current "run" path
 *
 * Return true if the running should be stopped
 */
static bool run_test(void)
{
    int py = p_ptr->py;
    int px = p_ptr->px;

    int prev_dir;
    int new_dir;

    int row, col;
    int i, max;
    int option, option2;

    /* No options yet */
    option = 0;
    option2 = 0;

    /* Where we came from */
    prev_dir = p_ptr->run_old_dir;

    /* Range of newly adjacent grids */
    max = (prev_dir & 0x01) + 1;

    /* Look at every newly adjacent square. */
    for (i = -max; i <= max; i++)
    {
        /* New direction */
        new_dir = cycle[chome[prev_dir] + i];

        /* New location */
        row = py + ddy[new_dir];
        col = px + ddx[new_dir];
        if (!in_bounds(row, col))
            continue;

        /* Visible monsters abort running */
        if (cave_m_idx[row][col] > 0)
        {
            monster_type* m_ptr = &mon_list[cave_m_idx[row][col]];

            /* Visible monster */
            if (m_ptr->ml)
                return (true);
        }

        /* Unknown squares remain possible routes. */
        bool open = true;

        /* Check memorized grids */
        if (cave_info[row][col] & (CAVE_MARK))
        {
            bool notice = true;
            open = cave_floor_bold(row, col);

            /* Examine the terrain */
            switch (cave_feat[row][col])
            {
            case FEAT_ILLUSORY_WALL:
                open = false;
                notice = !run_grid_looks_like_wall(row, col);
                break;

            /* Floors */
            case FEAT_FLOOR:
            case FEAT_BRIDGE_WATER_H: case FEAT_BRIDGE_WATER_V:
            case FEAT_BRIDGE_CHASM_H: case FEAT_BRIDGE_CHASM_V:
            case FEAT_BRIDGE_LAVA_H: case FEAT_BRIDGE_LAVA_V:
            case FEAT_BRIDGE_POISON_H: case FEAT_BRIDGE_POISON_V:
            case FEAT_BRIDGE_ICE_H: case FEAT_BRIDGE_ICE_V:
            case FEAT_BRIDGE_DEEP_WATER_H: case FEAT_BRIDGE_DEEP_WATER_V:

            /* Secret doors */
            case FEAT_SECRET:

            /* Walls */
            case FEAT_QUARTZ:
            case FEAT_CRACKED_QUARTZ:
            case FEAT_DAMAGED_WALL:
            case FEAT_WALL_EXTRA:
            case FEAT_WALL_INNER:
            case FEAT_WALL_OUTER:
            case FEAT_WALL_SOLID:
            case FEAT_WALL_PERM:
            {
                /* Ignore */
                notice = false;

                /* Done */
                break;
            }

            /* Open doors */
            case FEAT_OPEN:
            case FEAT_BROKEN:
            {
                /* ignore */
                notice = false;

                /* Done */
                break;
            }

            /* Stairs */
            case FEAT_LESS:
            case FEAT_MORE:
            case FEAT_LESS_SHAFT:
            case FEAT_MORE_SHAFT:
            {
                /* Done */
                break;
            }

            /* Deal with traps */
            default:
            {
                // ignore hidden traps
                if (cave_floorlike_bold(row, col))
                {
                    /* ignore */
                    notice = false;

                    /* Done */
                    break;
                }
            }
            }

            /* Interesting feature */
            if (notice)
                return (true);
        }

        /* Analyze unknown grids and floors */
        if (open)
        {
            /* Looking for open area */
            if (p_ptr->run_open_area)
            {
                /* Nothing */
            }

            /* The first new direction. */
            else if (!option)
            {
                option = new_dir;
            }

            /* Three new directions. Stop running. */
            else if (option2)
            {
                return (true);
            }

            /* Two non-adjacent new directions.  Stop running. */
            else if (option != cycle[chome[prev_dir] + i - 1])
            {
                return (true);
            }

            /* Two new (adjacent) directions (case 1) */
            else if (new_dir & 0x01)
            {
                option2 = new_dir;
            }

            /* Two new (adjacent) directions (case 2) */
            else
            {
                option2 = option;
                option = new_dir;
            }
        }

        /* Obstacle, while looking for open area */
        else
        {
            if (p_ptr->run_open_area)
            {
                if (i < 0)
                {
                    /* Break to the right */
                    p_ptr->run_break_right = true;
                }

                else if (i > 0)
                {
                    /* Break to the left */
                    p_ptr->run_break_left = true;
                }
            }
        }
    }

    // Now check to see if running another step would bring us next to an
    // immobile monster (such as a mold).
    /* Look at every soon to be newly adjacent square. */
    for (i = -max; i <= max; i++)
    {
        /* New direction */
        new_dir = cycle[chome[prev_dir] + i];

        /* New location */
        row = py + ddy[prev_dir] + ddy[new_dir];
        col = px + ddx[prev_dir] + ddx[new_dir];
        if (!in_bounds(row, col))
            continue;

        /* Visible immovable monsters abort running */
        if (cave_m_idx[row][col] > 0)
        {
            monster_type* m_ptr = &mon_list[cave_m_idx[row][col]];
            monster_race* r_ptr = &r_info[m_ptr->r_idx];

            /* Visible monster */
            if (m_ptr->ml && (r_ptr->flags1 & (RF1_NEVER_MOVE)))
                return (true);
        }
    }

    /* Looking for open area */
    if (p_ptr->run_open_area)
    {
        /* Hack -- look again */
        for (i = -max; i < 0; i++)
        {
            new_dir = cycle[chome[prev_dir] + i];

            row = py + ddy[new_dir];
            col = px + ddx[new_dir];

            /* Unknown grid or non-wall */
            if (!run_known_wall_at(row, col))
            {
                /* Looking to break right */
                if (p_ptr->run_break_right)
                {
                    return (true);
                }
            }

            /* Obstacle */
            else
            {
                /* Looking to break left */
                if (p_ptr->run_break_left)
                {
                    return (true);
                }
            }
        }

        /* Hack -- look again */
        for (i = max; i > 0; i--)
        {
            new_dir = cycle[chome[prev_dir] + i];

            row = py + ddy[new_dir];
            col = px + ddx[new_dir];

            /* Unknown grid or non-wall */
            if (!run_known_wall_at(row, col))
            {
                /* Looking to break left */
                if (p_ptr->run_break_left)
                {
                    return (true);
                }
            }

            /* Obstacle */
            else
            {
                /* Looking to break right */
                if (p_ptr->run_break_right)
                {
                    return (true);
                }
            }
        }
    }

    /* Not looking for open area */
    else
    {
        /* No options */
        if (!option)
        {
            return (true);
        }

        /* One option */
        else if (!option2)
        {
            /* Primary option */
            p_ptr->run_cur_dir = option;

            /* No other options */
            p_ptr->run_old_dir = option;
        }

        /* Two options, examining corners */
        else
        {
            bool cut_corner = !(prev_dir & 0x01) && !(option & 0x01)
                && (option2 & 0x01)
                && run_known_wall_at(py + 2 * ddy[option],
                    px + 2 * ddx[option])
                && run_known_wall_at(py + 2 * ddy[option2],
                    px + 2 * ddx[option2]);

            /* Stop in the doorway of a room. */
            row = py + 2 * ddy[option];
            col = px + 2 * ddx[option];
            if (in_bounds(row, col) && (cave_info[row][col] & CAVE_MARK)
                && !run_grid_looks_like_wall(row, col))
            {
                return (true);
            }

            if (cut_corner)
            {
                /* Enter the diagonal leg directly, skipping the corner. */
                p_ptr->run_cur_dir = option2;
                p_ptr->run_old_dir = option2;
            }
            else
            {
                /* Continue through the corner and remember the diagonal
                 * approach so the next scan can follow the new leg. */
                p_ptr->run_cur_dir = option;
                p_ptr->run_old_dir = option2;
            }
        }
    }

    /* About to hit a known wall, stop */
    if (see_wall(p_ptr->run_cur_dir, py, px))
    {
        return (true);
    }

    /* Failure */
    return (false);
}

/*
 * Take one step along the current "run" path
 *
 * Called with a real direction to begin a new run, and with zero
 * to continue a run in progress.
 */
void run_step(int dir)
{
    /* Start run */
    if (dir)
    {
        /* Initialize */
        run_init(dir);

        /* Hack -- Set the run counter */
        p_ptr->running = (p_ptr->command_arg ? p_ptr->command_arg : 1000);
    }

    /* Continue run */
    else
    {
        /* Update run */
        if (run_test())
        {
            /* Disturb */
            disturb(0, 0);

            /* Done */
            return;
        }
    }

    /* Decrease counter */
    p_ptr->running--;

    /* Take time */
    p_ptr->energy_use = 100;

    /* Move the player */
    move_player(p_ptr->run_cur_dir);
}
