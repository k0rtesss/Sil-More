#include "angband.h"
#include "level-generation/level-generation-internal.h"
#include "level-generation/level-generation-terrain-access.h"
#include "level-generation/level-generation-terrain-history.h"
#include "level-generation/level-generation-terrain.h"
#include "level-generation/level-generation-terrain-vaults.h"
#include "cave/cave-water-flow.h"
#include "cave/cave-fixtures.h"

/* These templates are selected explicitly, never by the ordinary vault lottery. */
#define UTUMNO_ICE_STYLE 62
#define UTUMNO_FIRE_STYLE 63

static bool utumno_build_setpiece(int index, int cy, int cx)
{
    if (index >= z_info->v_max || !v_info[index].name)
    {
        log_error("Utumno: missing required vault %d", index);
        return false;
    }
    vault_type *vault = &v_info[index];
    if (!build_vault(cy, cx, vault, false)) return false;
    int slot = dun->cent_n++;
    dun->cent[slot].y = cy;
    dun->cent[slot].x = cx;
    dun->corner[slot].y1 = cy - vault->hgt / 2;
    dun->corner[slot].x1 = cx - vault->wid / 2;
    dun->corner[slot].y2 = dun->corner[slot].y1 + vault->hgt - 1;
    dun->corner[slot].x2 = dun->corner[slot].x1 + vault->wid - 1;
    dun->kind[slot] = ROOM_KIND_GREATER_VAULT;
    mark_room_anchor_meta(slot, LAYOUT_ANCHOR_SETPIECE, false);
    mark_g_vault(cy, cx, vault->hgt, vault->wid);
    SDL_strlcpy(g_vault_name, v_name + vault->name, sizeof(g_vault_name));
    good_item_flag = true;
    for (int i = 0; i < MAX_GREATER_VAULTS; ++i)
        if (!p_ptr->greater_vaults[i])
        {
            p_ptr->greater_vaults[i] = index;
            break;
        }

    /* Preserve authored floors, predictable doors and forge identity: generic
     * vault trap rolls must not add trapdoors to this one-way branch. */
    for (int row = 0; row < vault->hgt; ++row)
        for (int col = 0; col < vault->wid; ++col)
        {
            int y = dun->corner[slot].y1 + row;
            int x = dun->corner[slot].x1 + col;
            char token = v_text[vault->text + row * vault->wid + col];
            if (token == ' ') continue;
            if (FEAT_IS_TRAP(cave_feat[y][x]))
                cave_set_feat(y, x, FEAT_FLOOR);
            cave_info[y][x] &= ~CAVE_HIDDEN;
            if (token == '+') cave_set_feat(y, x, FEAT_DOOR_HEAD);
            if (token == '~' && !cave_o_idx[y][x]) return false;
            /* The furnace mouths and frozen troughs catch the firelight.
             * Keep the service passages dark so a thief can still slip by. */
            if (token == '`' || token == '{' || token == '>')
                cave_info[y][x] |= CAVE_GLOW;
            if (p_ptr->depth == UTUMNO_FORGE_DEPTH && token == '<')
                cave_info[y][x] &= ~CAVE_G_VAULT;
            if (token == '0')
            {
                /* The option can change after a natural Orodruth was rolled.
                 * Never replenish that unique, even if it went unnoticed. */
                bool spent = p_ptr->unique_forge_made || p_ptr->unique_forge_seen;
                cave_set_feat(y, x, spent ? FEAT_FORGE_GOOD_HEAD + 3
                                         : FEAT_FORGE_UNIQUE_TAIL);
                p_ptr->unique_forge_made = true;
                apply_fixture_light_area(y, x, 3, true);

                /* One draught at the guarded workbench opposite the chest. */
                int kind = lookup_kind(TV_POTION, SV_POTION_HEALING);
                if (kind && in_bounds_fully(y, x - 2) && cave_clean_bold(y, x - 2))
                {
                    object_type draught;
                    object_prep(&draught, kind);
                    floor_carry(y, x - 2, &draught);
                }
            }
        }
    return true;
}

static bool utumno_forge_gen(void)
{
    p_ptr->cur_map_hgt = p_ptr->cur_map_wid = 66;
    remember_partition_grid(1, 1, 1);
    current_partition_modes[0] = QUAD_MODE_ROOMY;
    current_partition_densities[0] = DENSITY_SPARSE;
    for (int y = 0; y < 66; ++y)
        for (int x = 0; x < 66; ++x)
            cave_set_feat_style(y, x, FEAT_WALL_PERM, UTUMNO_FIRE_STYLE);
    if (!utumno_build_setpiece(UTUMNO_FORGE_VAULT, 33, 33)) return false;
    /* A sheltered northern landing, with the guardian deeper in the workshop. */
    if (!player_place(dun->corner[0].y1 + 2, 33)) return false;
    cave_water_flow_build();
    return true;
}

bool utumno_build_entrance(int cy, int cx)
{
    g_vault_name[0] = '\0';
    if (UTUMNO_DOORS_VAULT >= z_info->v_max) return false;
    vault_type *vault = &v_info[UTUMNO_DOORS_VAULT];
    int y1 = cy - vault->hgt / 2, x1 = cx - vault->wid / 2;
    if (!solid_rock(y1 - 1, x1 - 1, y1 + vault->hgt, x1 + vault->wid))
    {
        log_debug("Utumno: central entrance overlaps an earlier guaranteed room");
        return false;
    }
    return utumno_build_setpiece(UTUMNO_DOORS_VAULT, cy, cx);
}

bool utumno_gen(void)
{
    /* Only the forge is handcrafted. The corridors use cave_gen normally. */
    terrain_history_reset();
    memset(dun, 0, sizeof(*dun));
    layout_anchor_reset();
    reset_morgoth_layout_state(false);
    reset_partition_population_metadata();
    current_labyrinth_partitions = 0;
    qv_placed_this_level = false;
    quest_lottery_winner = 0;
    for (int i = 0; i < PARTITION_META_MAX; ++i)
    {
        current_partition_big_cave_types[i] = BIG_CAVE_NONE;
        current_partition_bridge_styles[i] = -1;
    }
    styles_init_for_level();
    return utumno_forge_gen();
}

/* Grow glacial shelves along the generated lava system. This opens the banks
 * into a landscape rather than leaving thin, isolated elemental corridors.
 * Work from a snapshot: the result cannot depend on the map scan direction.
 * Only floor and unworked granite are replaced, so existing routes stay open. */
void utumno_shape_frontiers(void)
{
    static byte banks[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
    byte widths[(MAX_DUNGEON_HGT + 7) / 8][(MAX_DUNGEON_WID + 7) / 8];
    memset(banks, 0, sizeof(banks));
    for (int y = 0; y < (MAX_DUNGEON_HGT + 7) / 8; y++)
        for (int x = 0; x < (MAX_DUNGEON_WID + 7) / 8; x++)
            widths[y][x] = rand_range(2, 4);
    for (int y = 2; y < p_ptr->cur_map_hgt - 2; y++)
        for (int x = 2; x < p_ptr->cur_map_wid - 2; x++)
        {
            if (cave_feat[y][x] != FEAT_LAVA || (cave_info[y][x] & CAVE_ICKY)) continue;
            int radius = widths[y / 8][x / 8];
            for (int dy = -radius; dy <= radius; dy++)
                for (int dx = -radius; dx <= radius; dx++)
                {
                    int yy = y + dy, xx = x + dx;
                    if (in_bounds_fully(yy, xx) && distance(y, x, yy, xx) <= radius)
                        banks[yy][xx] = 1;
                }
        }
    int shelves = 0;
    for (int y = 2; y < p_ptr->cur_map_hgt - 2; y++)
        for (int x = 2; x < p_ptr->cur_map_wid - 2; x++)
        {
            if (!banks[y][x] || (cave_info[y][x] & (CAVE_ICKY | CAVE_G_VAULT))
                || cave_m_idx[y][x] || cave_o_idx[y][x] || cave_fixture_at(y, x)
                || cave_corridor1[y][x] >= 0 || cave_corridor2[y][x] >= 0
                || terrain_generation_reserved(y, x)
                || terrain_vault_id_at(y, x) >= 0) continue;
            int f = cave_feat[y][x];
            if (f != FEAT_FLOOR && f != FEAT_WALL_EXTRA) continue;
            cave_set_feat_style(y, x, FEAT_ICE, UTUMNO_ICE_STYLE);
            cave_natural[y][x] = 1;
            shelves++;
        }
    log_debug("Utumno: %d glacial bank tiles around the lava networks", shelves);
}

/* The ordinary connectivity flood allows leaps, hidden doors and abstract
 * vault crossings. A one-way expedition needs a path that works for an
 * ordinary walker. Search once from the destination on the finished map. */
static int walk_steps[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
static coord walk_queue[MAX_DUNGEON_HGT * MAX_DUNGEON_WID];

static bool utumno_walkable(int y, int x)
{
    if (!terrain_generation_walkable(y, x, NULL)) return false;
    int f = cave_feat[y][x];
    if (f == FEAT_SECRET || f == FEAT_ILLUSORY_WALL || f == FEAT_DEEP_WATER
        || FEAT_IS_TRAP(f) || (f > FEAT_DOOR_HEAD && f <= FEAT_DOOR_TAIL)
        || (f >= FEAT_WARDED && f <= FEAT_WARDED3))
        return false;
    if (p_ptr->depth == MORGOTH_DEPTH && (cave_info[y][x] & CAVE_G_VAULT))
        return false; /* Entering the hall seals every shaft. */
    int mi = cave_m_idx[y][x];
    return mi <= 0 || !(r_info[mon_list[mi].r_idx].flags1 & RF1_NEVER_MOVE);
}

static int utumno_walk_distances(int y0, int x0)
{
    int head = 0, tail = 0;
    if (!in_bounds_fully(y0, x0)) return 0;
    memset(walk_steps, -1, sizeof(walk_steps));
    walk_steps[y0][x0] = 0;
    walk_queue[tail++] = (coord){y0, x0};
    while (head < tail)
    {
        coord cell = walk_queue[head++];
        for (int d = 0; d < 8; ++d)
        {
            int y = cell.y + ddy_ddd[d], x = cell.x + ddx_ddd[d];
            if (!in_bounds_fully(y, x) || walk_steps[y][x] >= 0
                || !utumno_walkable(y, x)) continue;
            walk_steps[y][x] = walk_steps[cell.y][cell.x] + 1;
            walk_queue[tail++] = (coord){y, x};
        }
    }
    return tail;
}

/* Physical sight, not alertness or current player light. Never start within
 * reach of a pack, or in a firing lane that a better lantern would expose. */
static bool sheltered_landing(int y, int x)
{
    for (int i = 1; i < mon_max; ++i)
    {
        monster_type *m = &mon_list[i];
        if (!m->r_idx) continue;
        int range = distance(y, x, m->fy, m->fx);
        if (range < 6 || (range <= MAX_SIGHT
                && (los(m->fy, m->fx, y, x) || los(y, x, m->fy, m->fx))))
            return false;
    }
    return true;
}

/* Prefer a sheltered overlook where the player can see both sides of the
 * thermal front by lamplight. Keep a dry foothold and more than one way off. */
static int landing_quality(int y, int x)
{
    int exits = 0;
    bool ice = false, lava = false;
    for (int dy = -3; dy <= 3; ++dy)
        for (int dx = -3; dx <= 3; ++dx)
        {
            int yy = y + dy, xx = x + dx;
            if ((!dy && !dx) || !in_bounds_fully(yy, xx)) continue;
            int f = cave_feat[yy][xx];
            if (ABS(dy) <= 1 && ABS(dx) <= 1)
            {
                if (f == FEAT_LAVA || f == FEAT_DEEP_WATER || FEAT_IS_TRAP(f))
                    return -1;
                if (utumno_walkable(yy, xx)) ++exits;
            }
            if ((FEAT_IS_ICE(f) || f == FEAT_LAVA)
                && distance(y, x, yy, xx) <= 3 && los(y, x, yy, xx))
            {
                if (f == FEAT_LAVA) lava = true;
                else ice = true;
            }
        }
    if (exits < 2) return -1;
    return (ice ? 1 : 0) + (lava ? 1 : 0);
}

static bool choose_utumno_landing(int count)
{
    int best = -1, ties = 0, sy = -1, sx = -1;
    int target = rand_range(smaller_level_size ? 55 : 75,
        smaller_level_size ? 100 : 130);
    for (int i = 0; i < count; ++i)
    {
        int y = walk_queue[i].y, x = walk_queue[i].x;
        int steps = walk_steps[y][x];
        if (steps < 40) continue;
        if (steps > 165) break;
        if ((cave_feat[y][x] != FEAT_FLOOR && cave_feat[y][x] != FEAT_ICE)
            || cave_m_idx[y][x] > 0 || cave_o_idx[y][x]
            || (cave_info[y][x] & (CAVE_ICKY | CAVE_G_VAULT))
            || terrain_generation_reserved(y, x) || cave_fixture_at(y, x))
            continue;

        int view = landing_quality(y, x);
        if (view < 0) continue;
        int score = 130 * (1 + view) - ABS(steps - target);
        if (score < best || !sheltered_landing(y, x)) continue;
        if (score > best) { best = score; ties = 0; }
        if (one_in_(++ties)) { sy = y; sx = x; }
    }
    if (sy < 0) return false;
    /* The procedural start was used to generate the surrounding floor. Only
     * relocate once the final monsters, traps and vault doors are known. */
    cave_m_idx[p_ptr->py][p_ptr->px] = 0;
    if (cave_feat[sy][sx] == FEAT_ICE)
        cave_set_feat_style(sy, sx, FEAT_FLOOR, UTUMNO_ICE_STYLE);
    return player_place(sy, sx) != 0;
}

/* Use existing walls only. Across open ice, look a little farther to either
 * side of the road instead of blocking the crossing with a new pillar. */
static bool light_road_brazier(int y, int x, int reach)
{
    for (int r = 1; r <= reach; ++r)
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx)
            {
                if (MAX(ABS(dy), ABS(dx)) != r) continue;
                int wy = y + dy, wx = x + dx;
                if (!in_bounds_fully(wy, wx) || !FEAT_IS_GRANITE(cave_feat[wy][wx])
                    || (cave_info[wy][wx] & (CAVE_ICKY | CAVE_G_VAULT))
                    || cave_fixture_at(wy, wx) || !los(y, x, wy, wx)) continue;
                cave_fixture_set(wy, wx, CAVE_FIXTURE_BRAZIER);
                cave_info[wy][wx] |= CAVE_MARK;
                return true;
            }
    return false;
}

/* Remember lamps along one approach without revealing the intervening
 * rooms or creatures. The paired gate and hoist lights finish the trail
 * inside the court, even if it is approached through a side gallery. */
static bool light_ore_road(void)
{
    int y = p_ptr->py, x = p_ptr->px, gap = 6;
    bool approach_lit = false;
    for (int steps = walk_steps[y][x]; steps > 0; --steps)
    {
        if (terrain_vault_id_at(y, x) == UTUMNO_DOORS_VAULT)
        {
            for (int wy = y - 5; wy <= y + 5; ++wy)
                for (int wx = x - 5; wx <= x + 5; ++wx)
                    if (in_bounds_fully(wy, wx)
                        && terrain_vault_id_at(wy, wx) == UTUMNO_DOORS_VAULT
                        && cave_fixture_at(wy, wx) == CAVE_FIXTURE_BRAZIER)
                        cave_info[wy][wx] |= CAVE_MARK;
        }
        else if (gap >= 6 && light_road_brazier(y, x, gap >= 8 ? 3 : 1))
        {
            approach_lit = true;
            gap = 0;
        }
        ++gap;
        for (int d = 0; d < 8; ++d)
        {
            int yy = y + ddy_ddd[d], xx = x + ddx_ddd[d];
            if (walk_steps[yy][xx] != steps - 1) continue;
            y = yy;
            x = xx;
            break;
        }
    }
    return approach_lit;
}

bool utumno_finalize_corridors(void)
{
    int styles[PARTITION_META_MAX];
    int ladder_y = -1, ladder_x = -1;
    for (int i = 0; i < current_partition_count; ++i)
    {
        big_cave_type_t type = current_partition_big_cave_types[i];
        styles[i] = type == BIG_CAVE_FIRE ? UTUMNO_FIRE_STYLE
            : type == BIG_CAVE_ICE ? UTUMNO_ICE_STYLE
            : styles_pick_random_from_level();
    }
    for (int y = 1; y < p_ptr->cur_map_hgt - 1; ++y)
        for (int x = 1; x < p_ptr->cur_map_wid - 1; ++x)
        {
            int feature = cave_feat[y][x];
            /* The shared scatter pass runs after the authored vault. */
            if (terrain_vault_id_at(y, x) == UTUMNO_DOORS_VAULT)
            {
                if (FEAT_IS_TRAP(feature))
                    cave_set_feat(y, x, FEAT_FLOOR);
                else if (terrain_vault_symbol_at(y, x) == '+')
                    cave_set_feat(y, x, FEAT_DOOR_HEAD);
                cave_info[y][x] &= ~CAVE_HIDDEN;
            }
            if (feature >= FEAT_STAIR_HEAD && feature <= FEAT_STAIR_TAIL)
            {
                if (terrain_vault_id_at(y, x) == UTUMNO_DOORS_VAULT
                    && terrain_vault_symbol_at(y, x) == '>')
                { ladder_y = y; ladder_x = x; }
                else cave_set_feat(y, x, FEAT_FLOOR);
            }
            if (feature == FEAT_POISON || feature == FEAT_CHASM)
            {
                log_debug("Utumno: forbidden terrain %d at (%d,%d), vault %d",
                    feature, y, x, terrain_vault_id_at(y, x));
                return false;
            }
            int style = styles_decode_color_style(cave_color[y][x]);
            if (style != UTUMNO_ICE_STYLE && style != UTUMNO_FIRE_STYLE)
            {
                int pi = level_partition_index_for_point(y, x);
                if (pi >= 0) cave_set_feat_style(y, x, cave_feat[y][x], styles[pi]);
            }
        }
    if (ladder_y < 0)
    {
        log_debug("Utumno: central entrance ladder missing");
        return false;
    }
    int count = utumno_walk_distances(ladder_y, ladder_x);
    if (!choose_utumno_landing(count))
    {
        log_debug("Utumno: no sheltered walking approach to the hoist");
        return false;
    }
    if (!light_ore_road())
    {
        log_debug("Utumno: no wall for a brazier on the approach to the court");
        return false;
    }

    /* Helcamo belongs to a reachable, icy side court, preferably near the
     * copper glow of the route but never on the landing or beside the ladder. */
    int helcamo = monster_lookup_guid_text("7222d6d7c82f6571");
    if (helcamo > 0 && r_info[helcamo].max_num > 0)
    {
        int sy = -1, sx = -1, best = -1, ties = 0;
        for (int i = 0; i < count; ++i)
        {
            int y = walk_queue[i].y, x = walk_queue[i].x;
            if (cave_feat[y][x] != FEAT_FLOOR || cave_m_idx[y][x]
                || cave_o_idx[y][x] || (cave_info[y][x] & CAVE_ICKY)
                || distance(y, x, p_ptr->py, p_ptr->px) < 14
                || distance(y, x, ladder_y, ladder_x) < 20
                || los(p_ptr->py, p_ptr->px, y, x)
                || los(y, x, p_ptr->py, p_ptr->px)) continue;
            bool icy = level_partition_big_cave_type_for_point(y, x) == BIG_CAVE_ICE;
            int open = 0;
            for (int d = 0; d < 8; ++d)
            {
                int yy = y + ddy_ddd[d], xx = x + ddx_ddd[d];
                if (FEAT_IS_ICE(cave_feat[yy][xx])) icy = true;
                if (walk_steps[yy][xx] >= 0) ++open;
            }
            int score = (icy ? 4 : 0) + (open >= 5 ? 2 : 0)
                + (walk_steps[y][x] < walk_steps[p_ptr->py][p_ptr->px] ? 1 : 0);
            if (score < best) continue;
            if (score > best) { best = score; ties = 0; }
            if (one_in_(++ties)) { sy = y; sx = x; }
        }
        if (sy < 0) return false;
        bool old_exact = current_build_vault_exact_token;
        current_build_vault_exact_token = true;
        bool placed = place_monster_one(sy, sx, helcamo, true, true, NULL);
        current_build_vault_exact_token = old_exact;
        if (!placed) return false;
    }
    return true;
}

bool utumno_place_morgoth_route(void)
{
    int candidates[PARTITION_META_MAX], count = 0, shafts = 0;
    int first_partition = -1;
    if (utumno_corridors && !p_ptr->utumno_forge_visited)
    {
        /* Reserve one shaft on the player's side of the sealed hall. Pick
         * from the reachable component before sampling the other regions. */
        int n = utumno_walk_distances(p_ptr->py, p_ptr->px);
        int sy = -1, sx = -1, ties = 0;
        for (int i = 1; i < n; ++i)
        {
            int y = walk_queue[i].y, x = walk_queue[i].x;
            if (walk_steps[y][x] > 80 && sy >= 0) break;
            if (cave_feat[y][x] != FEAT_FLOOR || cave_m_idx[y][x]
                || cave_o_idx[y][x] || (cave_info[y][x] & CAVE_ICKY)
                || coord_in_morgoth_region(y, x, 0)) continue;
            int pi = level_partition_index_for_point(y, x);
            if (pi < 0 || pi == morgoth_partition_index) continue;
            if (one_in_(++ties)) { sy = y; sx = x; first_partition = pi; }
        }
        if (sy < 0) return false;
        cave_set_feat(sy, sx, FEAT_MORE_SHAFT);
        ++shafts;
    }
    for (int pi = 0; utumno_corridors && pi < current_partition_count; ++pi)
        if (pi != morgoth_partition_index && pi != first_partition)
            candidates[count++] = pi;
    for (int i = count - 1; i > 0; --i)
    {
        int j = rand_int(i + 1), swap = candidates[i];
        candidates[i] = candidates[j]; candidates[j] = swap;
    }
    for (int i = 0; i < count && shafts < 6; ++i)
    {
        int y1, y2, x1, x2, sy = -1, sx = -1, eligible = 0;
        compute_partition_bounds(candidates[i], current_partition_rows,
            current_partition_cols, &y1, &y2, &x1, &x2);
        for (int y = y1; y <= y2; ++y)
            for (int x = x1; x <= x2; ++x)
                if (cave_feat[y][x] == FEAT_FLOOR && !cave_m_idx[y][x]
                    && !cave_o_idx[y][x] && !(cave_info[y][x] & CAVE_ICKY)
                    && level_partition_index_for_point(y, x) == candidates[i]
                    && !coord_in_morgoth_region(y, x, 0)
                    && !(y == p_ptr->py && x == p_ptr->px)
                    && one_in_(++eligible)) { sy = y; sx = x; }
        if (sy < 0) continue;
        cave_set_feat(sy, sx, FEAT_MORE_SHAFT);
        ++shafts;
    }
    if (utumno_corridors && shafts != 6)
    {
        log_warn("Utumno: only %d of six outer partition shafts fit", shafts);
        return false;
    }
    if (p_ptr->utumno_forge_visited)
    {
        /* The authored throne symbol identifies the King's position even if
         * his unique has already died. South is the rear of the throne hall. */
        for (int y = 1; y < p_ptr->cur_map_hgt - 3; ++y)
            for (int x = 1; x < p_ptr->cur_map_wid - 1; ++x)
                if (terrain_vault_symbol_at(y, x) == 'V')
                {
                    int py = y + 1;
                    if (cave_m_idx[py][x] || cave_o_idx[py][x]) return false;
                    cave_set_feat(py, x, FEAT_MORE);
                    cave_info[py][x] |= CAVE_ROOM | CAVE_ICKY | CAVE_G_VAULT;
                    if (p_ptr->utumno_return_to_throne)
                    {
                        cave_m_idx[p_ptr->py][p_ptr->px] = 0;
                        player_place(py, x);
                    }
                    return true;
                }
        return false;
    }
    return true;
}
