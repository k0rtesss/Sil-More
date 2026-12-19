/* File: spell/spell-teleport.c */

#include "angband.h"
#include "achievements.h"
#include "externs.h"
#include "log/log.h"
#include "player/killer.h"
#include "ui/ui-language.h"
#include "metarun.h"
#include "sdl-config.h"
#include "supplies.h"
#include <math.h>

void teleport_away(int m_idx, int dis)
{
    int ny = 0, nx = 0, oy, ox, d, i, min, search_round;

    bool look = true;

    monster_type* m_ptr = &mon_list[m_idx];

    /* Paranoia */
    if (!m_ptr->r_idx)
        return;

    /* Save the old location */
    oy = m_ptr->fy;
    ox = m_ptr->fx;

    if (dis < 1)
        dis = 1;
    if (dis > 200)
        dis = 200;

    /* Minimum distance */
    min = dis / 2;

    /* Look until done */
    for (search_round = 0; look && search_round < 16; search_round++)
    {
        /* Verify max distance */
        if (dis > 200)
            dis = 200;

        /* Try several locations */
        for (i = 0; i < 500; i++)
        {
            /* Pick a (possibly illegal) location */
            while (1)
            {
                ny = rand_spread(oy, dis);
                nx = rand_spread(ox, dis);
                d = distance(oy, ox, ny, nx);
                if ((d >= min) && (d <= dis))
                    break;
            }

            /* Ignore illegal locations */
            if (!in_bounds_fully(ny, nx))
                continue;

            /* Require "empty" floor space */
            if (!cave_empty_bold(ny, nx))
                continue;

            /* Hack -- no teleport onto glyph of warding */
            if (cave_glyph(ny, nx))
                continue;

            /* No teleporting into vaults and such */
            /* if (cave_info[ny][nx] & (CAVE_ICKY)) continue; */

            /* This grid looks good */
            look = false;

            /* Stop looking */
            break;
        }

        /* Increase the maximum distance */
        dis = dis * 2;

        /* Decrease the minimum distance */
        min = min / 2;
    }

    /*
     * Random probing should normally find a grid well before this point.
     * Exhaustively scan as a final fallback so a crowded or degenerate level
     * cannot leave this command spinning forever.
     */
    if (look)
    {
        int chosen_y = 0;
        int chosen_x = 0;
        int legal_seen = 0;

        if (dis > 200)
            dis = 200;

        for (ny = 0; ny < p_ptr->cur_map_hgt; ny++)
        {
            for (nx = 0; nx < p_ptr->cur_map_wid; nx++)
            {
                d = distance(oy, ox, ny, nx);
                if ((d < min) || (d > dis))
                    continue;
                if (!cave_empty_bold(ny, nx) || cave_glyph(ny, nx))
                    continue;

                legal_seen++;
                if (one_in_(legal_seen))
                {
                    chosen_y = ny;
                    chosen_x = nx;
                }
            }
        }

        if (legal_seen == 0)
        {
            log_warn("teleport_away: no legal destination for monster %d at (%d,%d)",
                m_idx, oy, ox);
            return;
        }

        ny = chosen_y;
        nx = chosen_x;
        look = false;
    }

    /* Sound at the monster's departure grid. */
    sound_at(MSG_TPOTHER, oy, ox);

    /*the monster should re-evaluate their target*/
    m_ptr->target_y = 0;
    m_ptr->target_x = 0;

    /* Swap the monsters */
    monster_abilities_forced_movement(m_ptr);
    monster_swap(oy, ox, ny, nx);
}

/*
 * Teleport the player to a location up to "dis" grids away.
 *
 * If no such spaces are readily available, the distance may increase.
 * Try very hard to move the player at least a quarter that distance.
 */
void teleport_player(int dis)
{
    int x_location_tables[20];
    int y_location_tables[20];
    int spot_counter = 0;

    int py = p_ptr->py;
    int px = p_ptr->px;

    int d, i, min, y, x;
    int max_dis;

    bool look = true;

    if (dis < 1)
        dis = 1;

    /* Minimum distance */
    min = dis / 2;

    /*guage the dungeon size*/
    max_dis = distance(p_ptr->cur_map_hgt, p_ptr->cur_map_wid, 0, 0);

    /*first start with a realistic range*/
    if (dis > max_dis)
        dis = max_dis;

    /*must have a realistic minimum*/
    if (min > (max_dis * 4 / 10))
    {
        min = (max_dis * 4 / 10);
    }

    /* Look until done */
    while (look)
    {
        /*find the allowable range*/
        int min_y = MAX((py - dis), 0);
        int min_x = MAX((px - dis), 0);
        int max_y = MIN((py + dis), (p_ptr->cur_map_hgt - 1));
        int max_x = MIN((px + dis), (p_ptr->cur_map_wid - 1));

        /* Try several locations */
        for (i = 0; i < 10000; i++)
        {
            /* Pick a (possibly illegal) location */
            y = rand_range(min_y, max_y);
            x = rand_range(min_x, max_x);
            d = distance(py, px, y, x);
            if ((d <= min) || (d >= dis))
                continue;

            /*only open floor space*/
            if (!cave_naked_bold(y, x))
                continue;

            /* No teleporting into vaults and such */
            // if (cave_info[y][x] & (CAVE_ICKY)) continue;

            /*don't go over size of array*/
            if (spot_counter < 20)
            {
                x_location_tables[spot_counter] = x;
                y_location_tables[spot_counter] = y;

                /*increase the counter*/
                spot_counter++;
            }

            /*we have enough spots, keep looking*/
            if (spot_counter == 20)
            {
                /* This grid looks good */
                look = false;

                /* Stop looking */
                break;
            }
        }

        /*we have enough random spots*/
        if (spot_counter > 3)
            break;

        /*
         * Once the whole map is in range and the minimum has reached zero,
         * further random passes cannot expose any new grids.  Finish with a
         * deterministic scan so failure is bounded on fully blocked levels.
         */
        if ((dis >= max_dis) && (min == 0))
        {
            for (y = 0; y < p_ptr->cur_map_hgt && spot_counter < 20; y++)
            {
                for (x = 0; x < p_ptr->cur_map_wid && spot_counter < 20; x++)
                {
                    if (!cave_naked_bold(y, x))
                        continue;

                    x_location_tables[spot_counter] = x;
                    y_location_tables[spot_counter] = y;
                    spot_counter++;
                }
            }
            break;
        }

        /* Increase the maximum distance */
        if (dis > max_dis / 2)
            dis = max_dis;
        else
            dis = dis * 2;

        /* Decrease the minimum distance */
        min = min * 6 / 10;
    }

    if (spot_counter == 0)
    {
        log_warn("teleport_player: no legal destination from (%d,%d)", py, px);
        return;
    }

    i = rand_int(spot_counter);

    /* Mark the location */
    x = x_location_tables[i];
    y = y_location_tables[i];

    /* Sound */
    sound(MSG_TELEPORT);

    /* Move player */
    p_ptr->leaping = false;
    monster_swap(py, px, y, x);

    /* Handle stuff XXX XXX XXX */
    handle_stuff();
}

/*
 * Teleport player to a grid near the given location
 *
 * This function is slightly obsessive about correctness.
 * This function allows teleporting into vaults (!)
 */
void teleport_player_to(int ny, int nx)
{
    int py = p_ptr->py;
    int px = p_ptr->px;
    int y = -1, x = -1;
    int nearest = MAX_DUNGEON_HGT + MAX_DUNGEON_WID;
    int ties = 0;

    if (!in_bounds(ny, nx))
        return;

    /* Search the finite map for the nearest usable square. Random rejection
     * cannot terminate when there is no naked floor, or at radius zero when
     * the requested square is on the map boundary. */
    for (int ty = 1; ty < p_ptr->cur_map_hgt - 1; ty++)
        for (int tx = 1; tx < p_ptr->cur_map_wid - 1; tx++)
        {
            if (!cave_naked_bold(ty, tx))
                continue;
            int radius = MAX(ABS(ty - ny), ABS(tx - nx));
            if (radius > nearest)
                continue;
            if (radius < nearest)
            {
                nearest = radius;
                ties = 0;
            }
            if (one_in_(++ties))
            {
                y = ty;
                x = tx;
            }
        }

    if (y < 0)
    {
        log_warn("teleport_player_to: no legal destination near (%d,%d)", ny, nx);
        return;
    }

    /* Sound */
    sound(MSG_TELEPORT);

    /* Move player */
    p_ptr->leaping = false;
    monster_swap(py, px, y, x);

    /* Handle stuff XXX XXX XXX */
    handle_stuff();
}

/*
 * Teleport monster to a grid near the given location.  This function is
 * used in the monster spell "TELE_SELF_TO", to allow monsters both to
 * suddenly jump near the character, and to make them "dance" around the
 * character.
 *
 * Usually, monster will teleport to a grid that is not more than 4
 * squares away from the given location, and not adjacent to the given
 * location.  These restrictions are relaxed if necessary.
 *
 * This function allows teleporting into vaults.
 */
void teleport_towards(int oy, int ox, int ny, int nx)
{
    int y = -1, x = -1;
    int min = 2, max = 4;

    if (!in_bounds_fully(oy, ox) || cave_m_idx[oy][ox] <= 0
        || !in_bounds(ny, nx))
        return;

    /* Keep the usual 2-4 grid preference, but bound both random searches. */
    for (int round = 0; y < 0 && round < 16; round++)
    {
        for (int probe = 0; probe < 16; probe++)
        {
            int ty = rand_spread(ny, max);
            int tx = rand_spread(nx, max);
            if (!in_bounds_fully(ty, tx)
                || !cave_empty_bold(ty, tx) || cave_glyph(ty, tx))
                continue;
            int dist = distance(ny, nx, ty, tx);
            if (dist >= min && dist <= max)
            {
                y = ty;
                x = tx;
                break;
            }
        }
        max++;
        if (max > 5)
            min = 0;
    }

    if (y < 0)
    {
        int nearest = MAX_DUNGEON_HGT + MAX_DUNGEON_WID;
        int ties = 0;
        for (int ty = 1; ty < p_ptr->cur_map_hgt - 1; ty++)
            for (int tx = 1; tx < p_ptr->cur_map_wid - 1; tx++)
            {
                if (!cave_empty_bold(ty, tx) || cave_glyph(ty, tx))
                    continue;
                int dist = distance(ny, nx, ty, tx);
                if (dist > nearest)
                    continue;
                if (dist < nearest)
                {
                    nearest = dist;
                    ties = 0;
                }
                if (one_in_(++ties))
                {
                    y = ty;
                    x = tx;
                }
            }
    }
    if (y < 0)
    {
        log_warn("teleport_towards: no legal destination near (%d,%d)", ny, nx);
        return;
    }

    /* Sound at the monster's departure grid. */
    sound_at(MSG_TPOTHER, oy, ox);

    /* Move monster */
    monster_type* m_ptr = &mon_list[cave_m_idx[oy][ox]];
    m_ptr->target_y = m_ptr->target_x = 0;
    monster_abilities_forced_movement(m_ptr);
    monster_swap(oy, ox, y, x);

    /* Handle stuff XXX XXX XXX */
    handle_stuff();
}

/*
 * Teleport the player one level up or down (random when legal)
 */
void teleport_player_level()
{
    bool go_up = false;
    bool go_down = false;

    if (p_ptr->depth == UTUMNO_DEPTH || p_ptr->depth == UTUMNO_FORGE_DEPTH)
    {
        msg_print(log_text("The ancient foundations of Utumno bar your passage."));
        return;
    }

    if (birth_ironman)
    {
        msg_print("Nothing happens.");
        return;
    }

    if (!p_ptr->depth)
        go_down = true;

    /*
     * the bottom of the dungeon.
     */
    if (p_ptr->depth >= MORGOTH_DEPTH)
    {
        go_up = true;
    }

    /*
     * the surface.
     */
    if (p_ptr->depth == 0)
    {
        go_down = true;
    }

    /*We don't have a direction yet, pick one at random*/
    if ((!go_up) && (!go_down))
    {
        if (one_in_(2))
            go_up = true;
        else
            go_down = true;
    }

    /*up*/
    if (go_up == true)
    {
        message(MSG_TPLEVEL, 0, "You rise up through the ceiling.");

        quests_on_level_departure();

        // make a note if the player loses a greater vault
        note_lost_greater_vault();

        /* New depth */
        p_ptr->depth--;

        /* Leaving */
        p_ptr->leaving = true;
    }

    else
    {
        message(MSG_TPLEVEL, 0, "You sink through the floor.");

        quests_on_level_departure();

        // make a note if the player loses a greater vault
        note_lost_greater_vault();

        /* New depth */
        sil_achievements_on_level_travel(p_ptr->depth,
            p_ptr->depth + 1, FEAT_NONE);
        p_ptr->depth++;

        /* Leaving */
        p_ptr->leaving = true;
    }
}
