#!/usr/bin/env python3
"""Exercise Utumno's regional populations and stair arrivals in a standard build."""
import os
import shlex
import subprocess
import tempfile

from check_utumno_generation import BUILD, HARNESS as GENERATION, ROOT

OUT = ROOT / "scripts/output/utumno-population"

# Reuse the production template setup, private profile and terminal.
HARNESS = GENERATION.split("static bool safe_tile(", 1)[0] + r'''
extern void process_world(void);
static int arrivals, wraiths, sils;
static bool probe;

/* Force the normal wandering roll to succeed, and observe allocation
 * requests before terrain, stair occupancy or monster AI can affect them. */
u32b __real_Rand_div(u32b);
u32b __wrap_Rand_div(u32b n) {
    if (probe && n==MAX_M_ALLOC_CHANCE) return 0;
    return __real_Rand_div(n);
}
int __real_silmarils_possessed(void);
int __wrap_silmarils_possessed(void) {
    return probe ? sils : __real_silmarils_possessed();
}
bool __real_alloc_monster(bool,bool);
bool __wrap_alloc_monster(bool stairs,bool undead) {
    if (!probe) return __real_alloc_monster(stairs,undead);
    assert(stairs);
    if (undead) wraiths++; else arrivals++;
    return false;
}

static void generate(int depth, int seed, bool small) {
    wipe_o_list(); wipe_mon_list(); player_wipe();
    rp_ptr=&p_info[0]; current_character_profile=&c_info[0];
    p_ptr->playing=true; p_ptr->chp=p_ptr->mhp=100;
    p_ptr->depth=p_ptr->max_depth=depth;
    utumno_corridors=true; smaller_level_size=small;
    op_ptr->vault_drop_frequency=VDF_NORMAL;
    playerturn=turn=1; character_generated=true;
    attempts=0; Rand_state_init(seed); generate_cave();
    assert(character_dungeon);
}

static void check_wandering(int depth, bool ambient) {
    generate(depth,3,true);
    probe=true;
    for (sils=0;sils<=2;sils+=2) {
        arrivals=wraiths=0;
        p_ptr->haunted=100;
        for (int tick=1;tick<=64;tick++) {
            turn=10*tick;
            process_world();
        }
        assert(wraiths==64);
        assert(ambient ? arrivals>0 : arrivals==0);
    }
    probe=false;
    printf("PASS depth%d wandering %s, Haunted active with zero or two Silmarils\n",
        depth,ambient ? "active" : "suppressed");
}

static void check_population(bool small) {
    int total=0, repeated=0, native=0, peak=0;
    for (int seed=1;seed<=8;seed++) {
        generate(UTUMNO_DEPTH,seed,small);
        int horrors=0;
        for (int i=1;i<mon_max;i++) {
            int race=mon_list[i].r_idx;
            if (!race) continue;
            total++;
            /* The four races responsible for 70.7% in the initial survey. */
            if (race==211 || race==213 || race==231 || race==232) repeated++;
            if (race==232) horrors++;
            if (race==221 || race==222 || race==223) native++;
        }
        peak=MAX(peak,horrors);
        assert(horrors<=1);
        assert(r_info[410].cur_num==1 && r_info[404].cur_num==1);
    }
    assert(total>0 && repeated*2<total && native*10>total);
    printf("PASS %s maps, eight seeds, four common races %d/%d, native level-22 races %d, peak horrors %d\n",
        small?"Smaller":"Default",repeated,total,native,peak);
}

static void check_themes(void) {
    /* Sample the same allocation table without consuming races. */
    wipe_mon_list();
    p_ptr->depth=UTUMNO_DEPTH;
    Rand_state_init(125);
    for (int ice=0;ice<=1;ice++) {
        partition_population_plan plan={.mode=QUAD_MODE_BIG_CAVE,
            .cave_type=ice ? BIG_CAVE_ICE : BIG_CAVE_FIRE};
        int drakes=0, reinforcements=0;
        for (int roll=0;roll<512;roll++) {
            int race=choose_partition_pool_monster(&plan,true,18,23,0,false);
            assert(race && !(r_info[race].flags3 & RF3_SPECIAL_VAULT_ONLY));
            assert(race!=(ice ? 222 : 202));
            if (race==(ice ? 202 : 222)) drakes++;
            if (race==(ice ? 191 : 184)) reinforcements++;
        }
        assert(drakes>0 && reinforcements>0);
    }
    p_ptr->depth=MORGOTH_DEPTH;
    assert(!monster_matches_partition_theme(&r_info[202],QUAD_MODE_BIG_CAVE,BIG_CAVE_ICE));
    assert(!monster_matches_partition_theme(&r_info[223],QUAD_MODE_CAVEY,BIG_CAVE_NONE));
    puts("PASS Utumno ice and fire rosters and unchanged depth-20 theme rules");
}

int main(int argc,char **argv) {
    assert(argc==3); setbuf(stdout,NULL); log_set_level(LOG_ERROR);
    assert(SDL_Init(SDL_INIT_EVENTS)); assert(term_init(&test_term,80,24,256)==0);
    test_term.xtra_hook=dummy_xtra; angband_term[0]=&test_term; Term_activate(&test_term);
    initialize(argv[1],argv[2]);
    check_population(false); check_population(true);
    check_themes();
    check_wandering(MORGOTH_DEPTH,true);
    check_wandering(UTUMNO_DEPTH,false);
    check_wandering(UTUMNO_FORGE_DEPTH,false);
    SDL_Quit();
    return 0;
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    source.write_text(HARNESS, encoding="utf-8")
    cmake = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake / "objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    response.write_text("\n".join(f'"{p}"' for p in objects if not p.endswith("/src/main.c.obj")),
                        encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / name) for name in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    wrappers = ("get_sdl_config_path", "level_gen_screen_start_attempt", "process_player",
                "apply_quadrant_generation_modes", "connect_rooms_stairs", "place_dungeon_terrain",
                "run_partition_monster_pass", "Rand_div", "silmarils_possessed", "alloc_monster")
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17",
                    "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source), "@" + str(response),
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", *("-Wl,--wrap=" + w for w in wrappers),
                    "-o", str(exe)], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="runtime-", dir=OUT) as temp:
        subprocess.run([str(exe), str(ROOT), temp], cwd=temp, env=env, check=True, timeout=180)


if __name__ == "__main__":
    main()
