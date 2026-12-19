#!/usr/bin/env python3
"""Exercise the real stair commands against built engine objects.

Run build-incremental.ps1 first. Uses isolated temporary template caches.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

import check_new_monsters as engine


CHECKS = r'''
static char answer;
static int answer_keys;
static int confirmations;
static bool answering;
bool __wrap_get_rep_dir(int *direction) { *direction = 5; return true; }
char __wrap_inkey(void) {
    if (!answering) return ' ';
    assert(answer_keys < 2);
    return answer_keys++ == 0 ? answer : 'n';
}
bool __real_get_check_stairs_near(int y, int x, cptr prompt);
bool __wrap_get_check_stairs_near(int y, int x, cptr prompt)
{
    assert(!p_ptr->energy_use && !p_ptr->leaving);
    assert(y == p_ptr->py && x == p_ptr->px && ++confirmations == 1);
    if (p_ptr->depth == MORGOTH_DEPTH)
        assert(strstr(prompt, "one-way") && strstr(prompt, "Utumno")
            && strstr(prompt, "fire and cold") && strstr(prompt, "fall by 1")
            && strstr(prompt, "only exit leads behind Morgoth"));
    else if (p_ptr->depth == UTUMNO_DEPTH)
        assert(strstr(prompt, "ladder") && strstr(prompt, "lost forge"));
    else
        assert(p_ptr->depth == UTUMNO_FORGE_DEPTH && strstr(prompt, "private stair")
            && strstr(prompt, "throne room behind Morgoth"));
    answering = true;
    answer_keys = 0;
    bool result = __real_get_check_stairs_near(y, x, prompt);
    assert(answer_keys == ((answer == ' ' || answer == '\r') ? 2 : 1));
    answering = false;
    return result;
}

static void travel_fixture(int depth, int feat)
{
    memset(p_ptr, 0, sizeof(*p_ptr));
    memset(inventory, 0, INVEN_TOTAL * sizeof(*inventory));
    reset_map(depth);
    cave_feat[p_ptr->py][p_ptr->px] = feat;
    cave_info[p_ptr->py][p_ptr->px] = CAVE_MARK;
    confirmations = 0;
    answer = 'y';
    p_ptr->chp = p_ptr->mhp = 100;
    min_depth_counter = 0;
    op_ptr->min_depth_timer_mode = MIN_DEPTH_TIMER_MODE_NORMAL;
    utumno_corridors = true;
    birth_ironman = false;
    birth_discon_stair = false;
    g_vault_name[0] = '\0';
    notes_buffer[0] = '\0';
}

static void check_blocked_descent(int depth, int feat)
{
    int old_stairs = p_ptr->stairs_taken;
    do_cmd_go_down();
    assert(!confirmations);
    assert(p_ptr->depth == depth);
    assert(cave_feat[p_ptr->py][p_ptr->px] == feat);
    assert(!p_ptr->leaving && !p_ptr->energy_use);
    assert(p_ptr->stairs_taken == old_stairs);
    assert(!p_ptr->create_stair);
}

static void check_travel_prompts(void)
{
    const int origins[] = { MORGOTH_DEPTH, UTUMNO_DEPTH, UTUMNO_FORGE_DEPTH };
    const int stairs[] = { FEAT_MORE_SHAFT, FEAT_MORE, FEAT_LESS };
    const int destinations[] = { UTUMNO_DEPTH, UTUMNO_FORGE_DEPTH, MORGOTH_DEPTH };
    const char answers[] = { 'n', ESCAPE, ' ', '\r', 'y' };
    for (int step = 0; step < 3; ++step)
    for (int context = 0; context < 2; ++context)
    for (int a = 0; a < N_ELEMENTS(answers); ++a)
    {
        /* There is no new prompt on the direct ladder command. */
        if (step == 1 && !context && answers[a] != 'y') continue;
        travel_fixture(origins[step], stairs[step]);
        answer = answers[a];
        p_ptr->utumno_forge_visited = step == 2;
        p_ptr->previous_action[0] = ACTION_READY_MELEE;
        if (!step) {
            SDL_strlcpy(g_vault_name, "Morgoth's throne room", sizeof(g_vault_name));
            cave_info[6][6] |= CAVE_MARK | CAVE_G_VAULT;
        }
        if (context) do_cmd_alter();
        else if (step == 2) do_cmd_go_up();
        else do_cmd_go_down();

        assert(confirmations == (context || step != 1));
        assert(!strstr(notes_buffer, "Left without entering"));
        if (answer != 'y') {
            assert(p_ptr->depth == origins[step] && !p_ptr->leaving);
            assert(!p_ptr->energy_use && !p_ptr->stairs_taken && !p_ptr->staircasiness);
            assert(!p_ptr->create_stair && !p_ptr->utumno_return_to_throne);
            assert(p_ptr->previous_action[0] == ACTION_READY_MELEE);
            if (!step) assert(g_vault_name[0]);
        } else {
            assert(p_ptr->depth == destinations[step] && p_ptr->leaving);
            assert(p_ptr->energy_use == 100 && p_ptr->stairs_taken == 1);
            assert(!g_vault_name[0] && p_ptr->utumno_return_to_throne == (step == 2));
        }
    }
    puts("Utumno direct and context commands: one warning, Space/Enter ignored, No/Escape free, Yes charged once, no missed hall note PASS.");
}

static void check_collapsing_stairs(void)
{
    const int stairs[] = { FEAT_LESS, FEAT_LESS_SHAFT, FEAT_MORE, FEAT_MORE_SHAFT };
    for (int i = 0; i < 4; i++) {
        for (int minimum = 1; minimum <= 12; minimum += 11) {
            travel_fixture(10, stairs[i]);
            min_depth_counter = (minimum - 1) * 150000;
            assert(min_depth() == minimum);
            p_ptr->staircasiness = 10000;
            if (i < 2) do_cmd_go_up(); else do_cmd_go_down();
            assert(p_ptr->chp < 100 && !p_ptr->is_dead);
            assert(p_ptr->depth == MAX(i == 3 ? 12 : 11, minimum));
            assert(!p_ptr->create_stair && p_ptr->stairs_taken == 1 && p_ptr->energy_use == 100);
        }
    }
    travel_fixture(MORGOTH_DEPTH, FEAT_LESS_SHAFT);
    p_ptr->staircasiness = 10000;
    do_cmd_go_up();
    assert(p_ptr->depth == MORGOTH_DEPTH && p_ptr->chp < 100 && !p_ptr->create_stair);
    puts("Collapsing stairs descend from their starting floor, respect minimum depth and stop at the throne: PASS");
}

static void check_utumno_travel(void)
{
    /* Shafts never follow ordinary +1/+2 routing at the throne depth. */
    travel_fixture(MORGOTH_DEPTH, FEAT_MORE_SHAFT);
    utumno_corridors = false;
    check_blocked_descent(MORGOTH_DEPTH, FEAT_MORE_SHAFT);

    travel_fixture(MORGOTH_DEPTH, FEAT_MORE_SHAFT);
    min_depth_counter = 19 * 150000;
    assert(min_depth() == MORGOTH_DEPTH);
    check_blocked_descent(MORGOTH_DEPTH, FEAT_MORE_SHAFT);
    /* A timer setting changes the pressure threshold for all stairs.
     * An actual throne entry is irreversible at any timer setting. */
    op_ptr->min_depth_timer_mode = MIN_DEPTH_TIMER_MODE_RELAXED;
    assert(min_depth() < MORGOTH_DEPTH);
    do_cmd_go_down();
    assert(p_ptr->depth == UTUMNO_DEPTH && confirmations == 1);

    travel_fixture(MORGOTH_DEPTH, FEAT_MORE_SHAFT);
    p_ptr->morgoth_hall_entered = true;
    op_ptr->min_depth_timer_mode = MIN_DEPTH_TIMER_MODE_RELAXED;
    assert(min_depth() == MORGOTH_DEPTH);
    check_blocked_descent(MORGOTH_DEPTH, FEAT_MORE_SHAFT);

    travel_fixture(MORGOTH_DEPTH, FEAT_MORE_SHAFT);
    p_ptr->on_the_run = true;
    assert(min_depth() == 0);
    check_blocked_descent(MORGOTH_DEPTH, FEAT_MORE_SHAFT);

    travel_fixture(MORGOTH_DEPTH, FEAT_MORE_SHAFT);
    p_ptr->staircasiness = 10000; /* Ordinary stairs would always crumble. */
    do_cmd_go_down();
    assert(p_ptr->depth == UTUMNO_DEPTH && p_ptr->leaving);
    assert(!p_ptr->create_stair && p_ptr->chp == 100);
    assert(p_ptr->stairs_taken == 1 && p_ptr->energy_use == 100);
    assert(!p_ptr->utumno_forge_visited);

    /* A later option change or expired clock cannot strand the expedition. */
    travel_fixture(UTUMNO_DEPTH, FEAT_MORE);
    utumno_corridors = false;
    min_depth_counter = 19 * 150000;
    p_ptr->staircasiness = 10000;
    do_cmd_go_down();
    assert(p_ptr->depth == UTUMNO_FORGE_DEPTH && p_ptr->leaving);
    assert(!p_ptr->create_stair && p_ptr->chp == 100);

    travel_fixture(UTUMNO_DEPTH, FEAT_LESS_SHAFT);
    do_cmd_go_up();
    assert(p_ptr->depth == UTUMNO_DEPTH && !p_ptr->leaving);

    travel_fixture(UTUMNO_FORGE_DEPTH, FEAT_LESS);
    utumno_corridors = false;
    birth_ironman = true;
    p_ptr->oath_type = OATH_IRON;
    p_ptr->utumno_forge_visited = true;
    p_ptr->staircasiness = 10000;
    min_depth_counter = 19 * 150000;
    do_cmd_go_up();
    assert(p_ptr->depth == MORGOTH_DEPTH && p_ptr->leaving);
    assert(p_ptr->utumno_return_to_throne);
    assert(p_ptr->utumno_forge_visited && !p_ptr->oaths_broken);
    assert(!p_ptr->on_the_run && !p_ptr->create_stair && p_ptr->chp == 100);

    travel_fixture(MORGOTH_DEPTH, FEAT_MORE);
    check_blocked_descent(MORGOTH_DEPTH, FEAT_MORE);
    p_ptr->utumno_forge_visited = true;
    check_blocked_descent(MORGOTH_DEPTH, FEAT_MORE);
    cave_feat[p_ptr->py][p_ptr->px] = FEAT_MORE_SHAFT;
    check_blocked_descent(MORGOTH_DEPTH, FEAT_MORE_SHAFT);

    travel_fixture(UTUMNO_FORGE_DEPTH, FEAT_MORE);
    check_blocked_descent(UTUMNO_FORGE_DEPTH, FEAT_MORE);

    /* Ordinary travel and the throne's normal retreat restriction survive. */
    travel_fixture(18, FEAT_MORE_SHAFT);
    do_cmd_go_down();
    assert(p_ptr->depth == MORGOTH_DEPTH && p_ptr->leaving);
    assert(p_ptr->create_stair == FEAT_LESS_SHAFT);
    travel_fixture(19, FEAT_MORE);
    do_cmd_go_down();
    assert(p_ptr->depth == MORGOTH_DEPTH && p_ptr->create_stair == FEAT_LESS);
    travel_fixture(MORGOTH_DEPTH, FEAT_LESS);
    do_cmd_go_up();
    assert(p_ptr->depth == 19 && p_ptr->leaving);
    travel_fixture(MORGOTH_DEPTH, FEAT_LESS);
    p_ptr->morgoth_hall_entered = true;
    do_cmd_go_up();
    assert(p_ptr->depth == MORGOTH_DEPTH && !p_ptr->leaving);
    puts("Utumno travel: directed routing, locks, option changes, Ironman/oath return, no rerolls, ordinary stairs PASS.");
}

static void check_utumno_earthquakes(void)
{
    bool ordinary_floor_changed = false;
    bool branch_wall_changed = false;
    for (int depth = 19; depth <= UTUMNO_FORGE_DEPTH; ++depth)
    {
        if (depth == MORGOTH_DEPTH || depth == 21) continue;
        for (int option = 0; option <= 1; ++option)
        for (int seed = 1; seed <= 20; ++seed)
        {
            travel_fixture(depth, FEAT_FLOOR);
            utumno_corridors = option;
            Rand_state_init(seed);
            /* An exposed crossing, openable door, and the indispensable
             * stairs/forge. The player is outside the earthquake radius. */
            for (int y = 34; y <= 46; ++y)
                for (int x = 34; x <= 46; ++x)
                    cave_set_feat(y, x, FEAT_LAVA);
            for (int x = 34; x <= 46; ++x)
                cave_set_feat(40, x, FEAT_FLOOR);
            cave_set_feat(40, 42, FEAT_DOOR_HEAD);
            cave_set_feat(41, 40, FEAT_LESS);
            cave_set_feat(41, 41, FEAT_MORE);
            cave_set_feat(41, 42, FEAT_FORGE_UNIQUE_TAIL);
            cave_set_feat(42, 40, FEAT_WALL_PERM);
            cave_set_feat(39, 40, FEAT_WALL_EXTRA);
            earthquake(40, 40, -1, -1, 6, -1);
            assert(cave_feat[41][40] == FEAT_LESS);
            assert(cave_feat[41][41] == FEAT_MORE);
            assert(cave_feat[41][42] == FEAT_FORGE_UNIQUE_TAIL);
            assert(cave_feat[42][40] == FEAT_WALL_PERM);
            for (int x = 34; x <= 46; ++x)
            {
                int expected = x == 42 ? FEAT_DOOR_HEAD : FEAT_FLOOR;
                if (depth >= UTUMNO_DEPTH)
                    assert(cave_feat[40][x] == expected);
                else if (cave_feat[40][x] != expected)
                    ordinary_floor_changed = true;
            }
            if (depth >= UTUMNO_DEPTH && cave_feat[39][40] != FEAT_WALL_EXTRA)
                branch_wall_changed = true;
        }
    }
    assert(ordinary_floor_changed && branch_wall_changed);

    /* Terrain protection must not turn Shatter into harmless scenery. */
    travel_fixture(UTUMNO_DEPTH, FEAT_FLOOR);
    p_ptr->py = 40;
    p_ptr->px = 39;
    p_ptr->chp = p_ptr->mhp = 10000;
    cave_m_idx[40][39] = -1;
    earthquake(40, 40, -1, -1, 6, -1);
    assert(p_ptr->chp < 10000 && !p_ptr->is_dead);
    puts("Utumno earthquakes: 120 seeded crossings retain stairs/forge/routes; walls collapse, ordinary floor mutates, player damage remains PASS.");
}
'''


def main():
    out = engine.ROOT / "scripts/output/utumno-travel"
    out.mkdir(parents=True, exist_ok=True)
    source = out / "check.c"
    harness = engine.HARNESS.replace(
        "int main(int argc,char** argv)", CHECKS + "\nint main(int argc,char** argv)")
    begin = harness.index("    check_templates();", harness.index("int main("))
    end = harness.index("    SDL_Quit();", begin)
    harness = harness[:begin] + "    check_collapsing_stairs();\n    check_travel_prompts();\n    check_utumno_travel();\n    check_utumno_earthquakes();\n" + harness[end:]
    source.write_text(harness, encoding="utf-8")
    cmake = engine.BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake / "objects1.rsp").read_text())
    response = out / "objects.rsp"
    response.write_text("\n".join('"' + p + '"' for p in objects
        if not p.endswith(("/src/main.c.obj", "/src/cmd/movement/cmd-movement.c.obj",
            "/src/cmd/world/cmd-interact.c.obj", "/src/spell/spell-terrain.c.obj"))),
        encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(engine.BUILD / "_deps" / name) for name in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin",
        env["PATH"]])
    exe = out / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0", "-g",
        "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source),
        str(engine.ROOT / "src/cmd/movement/cmd-movement.c"),
        str(engine.ROOT / "src/cmd/world/cmd-interact.c"),
        "-Wl,--wrap=get_rep_dir", "-Wl,--wrap=get_check_stairs_near", "-Wl,--wrap=inkey",
        str(engine.ROOT / "src/spell/spell-terrain.c"), "@" + str(response),
        "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-o", str(exe)],
        cwd=engine.BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="data-", dir=out) as data:
        assert Path(data).resolve().is_relative_to(out.resolve())
        subprocess.run([str(exe), str(engine.ROOT / "lib/edit"), data],
            cwd=data, env=env, check=True, timeout=45)


if __name__ == "__main__":
    main()
