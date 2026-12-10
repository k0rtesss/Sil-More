/* File: player/player-song-revealing.c */

#include "angband.h"
#include "externs.h"
#include "player/player-song-internal.h"
#include "object/object-knowledge.h"
#include "log/log.h"
#include "player/killer.h"
#include "metarun.h"
#include "sdl-config.h"
#include "supplies.h"
#include <math.h>

static byte song_revealing_hint[MAX_MONSTERS];  // Stores detection result quality
static bool song_revealing_has_data = false;

#define SONG_REVEALING_DECAY 3
#define SONG_REVEALING_FULL_VISIBILITY 10  // Threshold for full visibility

bool song_revealing_monster_visible(int m_idx)
{
    return m_idx > 0 && m_idx < MAX_MONSTERS
        && song_revealing_hint[m_idx] > SONG_REVEALING_FULL_VISIBILITY;
}

static void set_revealing_hint(int m_idx, byte strength)
{
    byte old = song_revealing_hint[m_idx];
    song_revealing_hint[m_idx] = strength;
    if (m_idx >= mon_max || !mon_list[m_idx].r_idx)
        return;

    if ((old > SONG_REVEALING_FULL_VISIBILITY) != song_revealing_monster_visible(m_idx))
        update_mon(m_idx, false);
    else if ((old == 0) != (strength == 0))
        lite_spot(mon_list[m_idx].fy, mon_list[m_idx].fx);
}

void song_revealing_decay(void)
{
    if (!song_revealing_has_data)
        return;
    bool any = false;

    for (int i = 1; i < MAX_MONSTERS; i++)
    {
        if (!song_revealing_hint[i]) continue;
        set_revealing_hint(i, MAX(0, song_revealing_hint[i] - SONG_REVEALING_DECAY));
        if (song_revealing_hint[i]) any = true;
    }

    song_revealing_has_data = any;
}

bool song_revealing_overlay(int m_idx, byte* a, char* c)
{
    if (!song_revealing_has_data)
        return false;

    if (m_idx <= 0 || m_idx >= MAX_MONSTERS)
        return false;

    if (!song_revealing_hint[m_idx] || song_revealing_monster_visible(m_idx))
        return false;

    const monster_type* m_ptr = &mon_list[m_idx];

    if (!m_ptr->r_idx || m_ptr->ml)
        return false;

    // A weak detection shows only an unidentified marker.
    if (graphics_are_ascii())
    {
        int base = 0x30;
        int k = TERM_SLATE;
        byte idx = (byte)(base + k);
        *a = misc_to_attr[idx];
        *c = misc_to_char[idx];
    }
    else
    {
        *a = misc_to_attr[ICON_UNKNOWN_ENEMY];
        *c = misc_to_char[ICON_UNKNOWN_ENEMY];
    }

    return true;
}

static void song_reveal_items(int score, int range)
{
    bool marked_anything = false;

    for (int i = 1; i < o_max; i++)
    {
        object_type* o_ptr = &o_list[i];

        if (!o_ptr->k_idx)
            continue;

        if (o_ptr->held_m_idx)
            continue;

        int y = o_ptr->iy;
        int x = o_ptr->ix;

        int dist = flow_dist(FLOW_PLAYER_NOISE, y, x);
        if (dist >= FLOW_MAX_DIST)
            continue;

        if (dist > range)
            continue;

        if (!o_ptr->marked)
        {
            if (skill_check(PLAYER, score, dist, NULL) <= 0)
                continue;

            object_mark_floor_seen(o_ptr);
            marked_anything = true;

            if (o_ptr->name1)
            {
                a_info[o_ptr->name1].seen |= ART_SEEN_PHYSICAL;
                o_ptr->ident |= IDENT_ARTIFACT_SEEN;
            }

            lite_spot(y, x);
        }

        /* Revelation helps identify revealed smithing items while in range. */
        (void)player_auto_identify_smithing_object(o_ptr, true);
    }

    if (marked_anything)
        p_ptr->redraw |= (PR_MAP);
}

static void song_reveal_carried_items(void)
{
    for (int i = 0; i < INVEN_TOTAL; i++)
    {
        object_type* o_ptr = &inventory[i];

        if (!o_ptr->k_idx)
            continue;

        (void)player_try_identify_smithing_object(o_ptr,
            i >= INVEN_WIELD
                && player_equipment_slot_counts_as_equipped(i),
            0);
    }

    for (int i = 0; i < player_carried_extra_entry_count(); i++)
        (void)player_try_identify_smithing_object(
            player_carried_extra_entry_at(i), false, 0);

    for (int i = 0; i < player_quiver_store_entry_count(); i++)
        (void)player_try_identify_smithing_object(
            player_quiver_store_entry_at(i),
            player_quiver_counts_as_equipped()
                && QUIVER_INDEX + i == player_quiver_selected_arrow_slot(),
            0);
}

void sing_song_of_revealing(int score)
{
    if (score <= 0)
        return;

    int range = (score / 2) + 8;
    if (range < 0)
        range = 0;

    for (int i = 1; i < mon_max; i++)
    {
        monster_type* m_ptr = &mon_list[i];

        if (!m_ptr->r_idx)
            continue;

        // Skip already visible monsters
        if (m_ptr->ml)
            continue;

        monster_race* r_ptr = &r_info[m_ptr->r_idx];

        // Monster must be able to move
        if (r_ptr->flags1 & (RF1_NEVER_MOVE))
            continue;

        int dist = flow_dist(FLOW_PLAYER_NOISE, m_ptr->fy, m_ptr->fx);
        if (dist >= FLOW_MAX_DIST)
            continue;

        if (dist > range)
            continue;

        // Calculate detection difficulty (similar to detect_monster_noise)
        int difficulty = dist - m_ptr->noise;
        
        // Use monster stealth
        difficulty += monster_skill(m_ptr, S_STL);

        // Bonus for awake but unwary monsters
        if ((m_ptr->alertness >= ALERTNESS_UNWARY)
            && (m_ptr->alertness < ALERTNESS_ALERT))
            difficulty -= 3;

        // Penalty for song of silence
        if (singing(SNG_SILENCE))
            difficulty += ability_bonus(S_SNG, SNG_SILENCE);

        // Make the skill check
        int result = skill_check(PLAYER, score, difficulty, m_ptr);

        // If detection succeeds, store the detection quality
        // This will determine visualization (full visibility vs hint marker)
        if (result > 0)
        {
            song_revealing_has_data = true;
            set_revealing_hint(i, (byte)MIN(result, 30));
        }
    }

    song_reveal_items(score, range);
    song_reveal_carried_items();
}

void song_revealing_clear(void)
{
    if (song_revealing_has_data)
    {
        for (int i = 1; i < MAX_MONSTERS; i++)
            if (song_revealing_hint[i]) set_revealing_hint(i, 0);
        song_revealing_has_data = false;
    }
}

void song_revealing_handle_monster_removed(int m_idx)
{
    if (m_idx <= 0 || m_idx >= MAX_MONSTERS || !song_revealing_hint[m_idx])
        return;

    song_revealing_hint[m_idx] = 0;

    if (song_revealing_has_data)
    {
        bool any_hint = false;
        for (int i = 1; i < MAX_MONSTERS; i++)
        {
            if (song_revealing_hint[i])
            {
                any_hint = true;
                break;
            }
        }

        if (!any_hint)
            song_revealing_has_data = false;
    }
}

void song_revealing_handle_monster_moved(int old_idx, int new_idx)
{
    if (old_idx <= 0 || old_idx >= MAX_MONSTERS
        || new_idx <= 0 || new_idx >= MAX_MONSTERS || old_idx == new_idx)
        return;
    song_revealing_hint[new_idx] = song_revealing_hint[old_idx];
    song_revealing_hint[old_idx] = 0;
}
