#!/usr/bin/env python3
"""Exercise floor sizing and the optional route with production generation and data.

Requires a completed build-incremental.ps1. All runtime files stay in a
temporary directory; exported maps are written to scripts/output/utumno.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/utumno"

HARNESS = r'''
#include "angband.h"
#include "init/init2-internal.h"
#include "level-generation/level-generation.h"
#include "level-generation/level-generation-internal.h"
#include "level-generation/level-generation-themes.h"
#include "level-generation/level-generation-terrain.h"
#include "level-generation/level-generation-terrain-access.h"
#include "level-generation/level-generation-terrain-vaults.h"
#include "cave/cave-environment.h"
#include "cave/cave-fixtures.h"
#include <assert.h>
#include <stdio.h>
static term test_term;
extern void dungeon(void);
static char private_config[1024];
cptr __wrap_get_sdl_config_path(void) { return private_config; }
static errr dummy_xtra(int n,int v) { (void)v;if(n==TERM_XTRA_EVENT)Term_keypress(' ');return 0; }
static int attempts;
static bool small_maps, extra_stairs;
static int vault_frequency = VDF_NORMAL;
static int partition_passes, tunnel_passes, terrain_passes, population_passes;
static int first_size, seen_densities, seen_partition_counts;
static unsigned long long partition_signatures[8];
static int signature_count;

/* Observe the production pipeline: a bespoke Utumno layout must not pass. */
void __real_apply_quadrant_generation_modes(void);
void __wrap_apply_quadrant_generation_modes(void) {
    if (!partition_passes) first_size=p_ptr->cur_map_hgt;
    partition_passes++;
    __real_apply_quadrant_generation_modes();
}
bool __real_connect_rooms_stairs(void);
bool __wrap_connect_rooms_stairs(void) {
    tunnel_passes++; return __real_connect_rooms_stairs();
}
void __real_place_dungeon_terrain(void);
void __wrap_place_dungeon_terrain(void) {
    terrain_passes++; __real_place_dungeon_terrain();
}
int __real_run_partition_monster_pass(const partition_population_plan*,int);
int __wrap_run_partition_monster_pass(const partition_population_plan* plans,int n) {
    population_passes++; return __real_run_partition_monster_pass(plans,n);
}
static bool startup_probe;
void __real_process_player(void);
void __wrap_process_player(void) {
    if(!startup_probe) {__real_process_player();return;}
    if(p_ptr->depth==20)
        assert(p_ptr->morgoth_hall_entered&&!g_vault_name[0]&&min_depth()==MORGOTH_DEPTH);
    p_ptr->leaving=true;p_ptr->energy=0;
}
void __real_level_gen_screen_start_attempt(void);
void __wrap_level_gen_screen_start_attempt(void) {
    assert(++attempts <= 30);
    __real_level_gen_screen_start_attempt();
}
static void initialize(const char *root,const char *tmp) {
    char path[1024];
    #define ASSET(field,name) do { snprintf(path,sizeof(path),"%s/lib/%s",root,name);field=SDL_strdup(path); }while(0)
    ASSET(ANGBAND_DIR,"");ASSET(ANGBAND_DIR_EDIT,"edit");
    ASSET(ANGBAND_DIR_FILE,"file");ASSET(ANGBAND_DIR_HELP,"help");
    ASSET(ANGBAND_DIR_INFO,"info");ASSET(ANGBAND_DIR_PREF,"pref");
    ASSET(ANGBAND_DIR_XTRA,"xtra");ASSET(ANGBAND_DIR_SCRIPT,"script");
    #define PRIVATE(field,name) do { snprintf(path,sizeof(path),"%s/%s",tmp,name);assert(SDL_CreateDirectory(path));field=SDL_strdup(path); }while(0)
    PRIVATE(ANGBAND_DIR_DATA,"data");PRIVATE(ANGBAND_DIR_APEX,"meta");
    PRIVATE(ANGBAND_DIR_METARUN,"meta/metaruns");PRIVATE(ANGBAND_DIR_SAVE,"save");
    PRIVATE(ANGBAND_DIR_USER,"user");PRIVATE(ANGBAND_DIR_BONE,"bone");
    snprintf(private_config,sizeof(private_config),"%s/user/sil_sdl.json",tmp);
    #define INIT(fn) assert(fn()==0)
    INIT(init_z_info);INIT(init_rt_info);INIT(init_f_info);INIT(init_k_info);
    INIT(init_b_info);INIT(init_a_info);ensure_artifact_guids();ensure_artifact_spawn_numbers();
    INIT(init_e_info);INIT(init_r_info);INIT(init_v_info);INIT(init_h_info);
    INIT(init_st_info);INIT(init_style_info);
    style_info=(style_type*)style_head.info_ptr;style_name=style_head.name_ptr;
    INIT(init_partition_info);assert(terrain_themes_load());
    INIT(init_cu_info);INIT(init_mb_info);INIT(init_p_info);INIT(init_c_info);
    INIT(init_flavor_info);INIT(init_effect_info);INIT(init_skeleton_note_info);
    INIT(init_quest_info);INIT(init_oath_info);INIT(init_other);INIT(init_alloc);
    INIT(init_n_info);build_randart_tables();
    flavor_init();drop_system_init();
}
static bool safe_tile(int y,int x) {
    if(!in_bounds_fully(y,x))return false;
    int f=cave_feat[y][x];
    if(f==FEAT_CHASM||f==FEAT_LAVA||f==FEAT_POISON||f==FEAT_RUBBLE)return false;
    if(f==FEAT_SECRET||(f>=FEAT_DOOR_HEAD&&f<=FEAT_DOOR_TAIL))return true;
    return f<FEAT_WALL_HEAD||f>FEAT_WALL_TAIL;
}
static byte accessible[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
static int steps[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
static bool ordinary_step(int y,int x) {
    if(!terrain_generation_walkable(y,x,NULL)) return false;
    int f=cave_feat[y][x], mi=cave_m_idx[y][x];
    if(f==FEAT_SECRET||f==FEAT_ILLUSORY_WALL||FEAT_IS_TRAP(f)||f==FEAT_DEEP_WATER
        ||(f>FEAT_DOOR_HEAD&&f<=FEAT_DOOR_TAIL)||(f>=FEAT_WARDED&&f<=FEAT_WARDED3))
        return false;
    if(p_ptr->depth==20&&(cave_info[y][x]&CAVE_G_VAULT)) return false;
    return mi<=0||!(r_info[mon_list[mi].r_idx].flags1&RF1_NEVER_MOVE);
}
static void walking_flood(bool ordinary) {
    static int queue[MAX_DUNGEON_HGT*MAX_DUNGEON_WID];
    int head=0,tail=0;
    memset(accessible,0,sizeof(accessible));
    assert(safe_tile(p_ptr->py,p_ptr->px));
    accessible[p_ptr->py][p_ptr->px]=1;
    steps[p_ptr->py][p_ptr->px]=0;
    queue[tail++]=p_ptr->py*MAX_DUNGEON_WID+p_ptr->px;
    while(head<tail) {
        int idx=queue[head++],y=idx/MAX_DUNGEON_WID,x=idx%MAX_DUNGEON_WID;
        for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++) {
            int ny=y+dy,nx=x+dx;
            if(!safe_tile(ny,nx)||accessible[ny][nx]||(ordinary&&!ordinary_step(ny,nx)))continue;
            steps[ny][nx]=steps[y][x]+1;
            accessible[ny][nx]=1;queue[tail++]=ny*MAX_DUNGEON_WID+nx;
        }
    }
}
static bool dry_vault_tile(int y,int x,int vault) {
    if(!safe_tile(y,x)||terrain_vault_id_at(y,x)!=vault)return false;
    int f=cave_feat[y][x];
    return f!=FEAT_WATER&&f!=FEAT_DEEP_WATER&&!FEAT_IS_ICE(f)&&f!=FEAT_SECRET;
}
static void check_workshop_access(int depth) {
    if(depth!=22&&depth!=23)return;
    int vault=depth==22?523:524,sy=-1,sx=-1;
    if(depth==23){sy=p_ptr->py;sx=p_ptr->px;}
    else for(int y=1;y<p_ptr->cur_map_hgt-1&&sy<0;y++)
        for(int x=1;x<p_ptr->cur_map_wid-1;x++)
            if(dry_vault_tile(y,x,vault)&&terrain_vault_symbol_at(y,x)=='.')
                {sy=y;sx=x;break;}
    assert(sy>=0&&dry_vault_tile(sy,sx,vault));
    static byte reached[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
    static int queue[MAX_DUNGEON_HGT*MAX_DUNGEON_WID];
    const int dy[4]={-1,1,0,0},dx[4]={0,0,-1,1};
    int head=0,tail=0,rewards=0,stairs=0,lights=0;
    memset(reached,0,sizeof(reached));reached[sy][sx]=1;
    queue[tail++]=sy*MAX_DUNGEON_WID+sx;
    while(head<tail) {
        int at=queue[head++],y=at/MAX_DUNGEON_WID,x=at%MAX_DUNGEON_WID;
        for(int dir=0;dir<4;dir++) {
            int ny=y+dy[dir],nx=x+dx[dir];
            if(!dry_vault_tile(ny,nx,vault)||reached[ny][nx])continue;
            reached[ny][nx]=1;queue[tail++]=ny*MAX_DUNGEON_WID+nx;
        }
    }
    for(int y=1;y<p_ptr->cur_map_hgt-1;y++)for(int x=1;x<p_ptr->cur_map_wid-1;x++) {
        if(terrain_vault_id_at(y,x)!=vault)continue;
        char token=terrain_vault_symbol_at(y,x);
        assert(!FEAT_IS_TRAP(cave_feat[y][x]));
        if(cave_fixture_at(y,x)==CAVE_FIXTURE_BRAZIER) {
            assert(cave_info[y][x]&CAVE_GLOW);
            lights++;
        }
        /* Ordinary level generation may scatter rubble onto empty floors.
         * All fixed destinations must retain a dry route without digging,
         * secret-door discovery or even a diagonal squeeze. */
        bool needs_access=strchr("~0xQ<>",token)!=NULL;
        if(needs_access&&!reached[y][x]) {
            printf("Unreachable vault%d token%c at%d,%d feature%d from%d,%d\n",
                vault,token,y,x,cave_feat[y][x],sy,sx);
            assert(reached[y][x]);
        }
        if(token=='~'){
            assert(cave_o_idx[y][x]&&o_list[cave_o_idx[y][x]].tval==TV_CHEST);
            rewards++;
        }
        if(token=='0'){
            int mi=cave_o_idx[y][x-2];
            assert(cave_info[y][x]&CAVE_GLOW);
            assert(mi>0&&o_list[mi].tval==TV_POTION&&o_list[mi].sval==SV_POTION_HEALING);
            assert(o_list[mi].number==1&&reached[y][x-2]);
            assert(terrain_vault_symbol_at(y,x+2)=='~');
        }
        if(token=='<'||token=='>')stairs++;
        int mi=cave_m_idx[y][x];
        if(depth==23&&mi>0&&mon_list[mi].r_idx==411)
            assert(!los(p_ptr->py,p_ptr->px,y,x));
    }
    assert(rewards==(depth==22?2:3)&&stairs==1);
    assert(depth==22?lights>=12:lights==15);
    if(depth==23)assert(cave_feat[p_ptr->py][p_ptr->px]==FEAT_FLOOR);
    printf("PASS depth%d dry cardinal routes to guardian, rewards and stair%s\n",
        depth,depth==23?"; sheltered forge arrival":"");
}
static void export_map(const char *out,int depth) {
    char path[1024];snprintf(path,sizeof(path),"%s/level-%d.txt",out,depth);
    FILE *f=fopen(path,"w");assert(f);
    for(int y=0;y<p_ptr->cur_map_hgt;y++) {
        for(int x=0;x<p_ptr->cur_map_wid;x++) {
            int feat=cave_feat[y][x],mi=cave_m_idx[y][x];
            char c=safe_tile(y,x)?'.':'#';
            if(feat==FEAT_WATER||feat==FEAT_DEEP_WATER)c='~';
            if(FEAT_IS_ICE(feat))c='i';if(feat==FEAT_LAVA)c='L';
            if(feat==FEAT_MORE)c='>';if(feat==FEAT_MORE_SHAFT)c='v';
            if(feat==FEAT_LESS)c='<';if(cave_forge_bold(y,x))c='0';
            if(feat>=FEAT_DOOR_HEAD&&feat<=FEAT_DOOR_TAIL)c='+';
            if(cave_o_idx[y][x])c='*';
            if(mi>0)c=mon_list[mi].r_idx==410?'O':mon_list[mi].r_idx==411?'N':mon_list[mi].r_idx==404?'H':'m';
            if(y==p_ptr->py&&x==p_ptr->px)c='@';fputc(c,f);
        }
        fputc('\n',f);
    }
    fclose(f);
}
static void check_living_landscape(void) {
    int depth=p_ptr->depth;
    if(depth!=UTUMNO_DEPTH&&depth!=UTUMNO_FORGE_DEPTH)return;
    int contacts=0,active_channels=0;
    static byte original[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
    static byte initially_accessible[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
    memcpy(original,cave_feat,sizeof(original));
    walking_flood(false);memcpy(initially_accessible,accessible,sizeof(accessible));
    for(int y=1;y<p_ptr->cur_map_hgt-1;y++)for(int x=1;x<p_ptr->cur_map_wid-1;x++) {
        const environment_cell* cell=cave_environment_cell_at(y,x);
        int id=terrain_vault_id_at(y,x),f=cave_feat[y][x];
        if(id==523||id==524) {
            if(f==FEAT_LAVA||f==FEAT_WATER||f==FEAT_DEEP_WATER||FEAT_IS_ICE(f)) {
                assert(!(cell->flags&ENV_PROTECTED));active_channels++;
            } else assert(cell->flags&ENV_PROTECTED);
        }
        if(f!=FEAT_LAVA || id>=0)continue;
        contacts+=FEAT_IS_ICE(cave_feat[y-1][x])+FEAT_IS_ICE(cave_feat[y+1][x])
            +FEAT_IS_ICE(cave_feat[y][x-1])+FEAT_IS_ICE(cave_feat[y][x+1]);
    }
    assert(active_channels>30);
    if(depth==UTUMNO_DEPTH)assert(contacts>=20);
    p_ptr->leaving=false;
    for(int n=0;n<100;n++){turn+=10;cave_environment_process();}
    int changed=0;
    for(int y=1;y<p_ptr->cur_map_hgt-1;y++)for(int x=1;x<p_ptr->cur_map_wid-1;x++) {
        const environment_cell* cell=cave_environment_cell_at(y,x);
        if(cell->flags&ENV_PROTECTED)assert(cave_feat[y][x]==original[y][x]);
        changed+=cave_feat[y][x]!=original[y][x];
    }
    assert(changed>0);
    walking_flood(false);
    for(int y=1;y<p_ptr->cur_map_hgt-1;y++)for(int x=1;x<p_ptr->cur_map_wid-1;x++)
        if(initially_accessible[y][x]&&(cave_stair_bold(y,x)||cave_forge_bold(y,x)))
            assert(accessible[y][x]);
    check_workshop_access(depth);
    printf("PASS depth%d live landscape: %d exterior ice/lava contacts, %d active workshop tiles, %d changes; protected structure and routes intact\n",
        depth,contacts,active_channels,changed);
}
static int check(int depth,int seed,bool visited,bool enabled,const char *out) {
    wipe_o_list();wipe_mon_list();player_wipe();
    rp_ptr=&p_info[0];current_character_profile=&c_info[0];
    p_ptr->playing=true;p_ptr->chp=p_ptr->mhp=100;
    p_ptr->depth=depth;p_ptr->max_depth=depth;p_ptr->fixed_forge_count=3;
    p_ptr->utumno_forge_visited=visited;p_ptr->utumno_return_to_throne=visited&&depth==20;
    op_ptr->opt[OPT_utumno_corridors]=enabled;
    op_ptr->opt[OPT_smaller_level_size]=small_maps;
    op_ptr->opt[OPT_more_stairs]=extra_stairs;
    op_ptr->vault_drop_frequency=seed==2?VDF_MEAGER:vault_frequency;
    playerturn=1;character_generated=true;Rand_state_init(seed);attempts=0;
    partition_passes=tunnel_passes=terrain_passes=population_passes=first_size=0;
    printf("Generate depth%d seed%d visited%d enabled%d small%d extra-stairs%d\n",depth,seed,visited,enabled,small_maps,extra_stairs);
    generate_cave();walking_flood(depth==22||(depth==20&&!visited));check_workshop_access(depth);
    int open_shafts=0,beacons=0,hoist_lights=0;
    int down=0,up=0,shafts=0,forges=0,mighty=0,water=0,ice=0,lava=0,ondotur=0,nambatur=0,helcamo=0,chests=0;
    bool partitions[PARTITION_META_MAX]={0};
    for(int y=0;y<p_ptr->cur_map_hgt;y++)for(int x=0;x<p_ptr->cur_map_wid;x++) {
        int f=cave_feat[y][x];
        if(f==FEAT_MORE){
            down++;
            if(!accessible[y][x]) {
                export_map(out,depth);
                printf("Unreachable stair%d,%d from arrival%d,%d\n",y,x,p_ptr->py,p_ptr->px);
            }
            assert(accessible[y][x]);
            if(depth==22)assert(steps[y][x]>=40&&steps[y][x]<=165);
        }
        if(f==FEAT_LESS||f==FEAT_LESS_SHAFT)up++;
        if(f==FEAT_MORE_SHAFT) {
            open_shafts+=accessible[y][x];
            shafts++;int pi=level_partition_index_for_point(y,x);
            assert(pi>=0&&!partitions[pi]);partitions[pi]=true;
            assert(!(cave_info[y][x]&CAVE_G_VAULT));
        }
        if(depth==22&&(cave_info[y][x]&CAVE_MARK)
            &&cave_fixture_at(y,x)==CAVE_FIXTURE_BRAZIER) {
            assert(cave_info[y][x]&CAVE_GLOW);
            if(terrain_vault_id_at(y,x)==523)hoist_lights++;
            else beacons++;
        }
        if(cave_forge_bold(y,x)) {forges++;if(depth==23){assert(f==FEAT_FORGE_UNIQUE_TAIL);assert(accessible[y][x]);}}
        mighty+=(f>=FEAT_FORGE_UNIQUE_HEAD&&f<=FEAT_FORGE_UNIQUE_TAIL);
        water+=(f==FEAT_WATER||f==FEAT_DEEP_WATER);ice+=FEAT_IS_ICE(f);lava+=(f==FEAT_LAVA);
        if(depth==22)assert(f!=FEAT_CHASM&&f!=FEAT_POISON);
        if(depth==23&&f==FEAT_LESS)assert(!(cave_info[y][x]&CAVE_G_VAULT));
    }
    for(int i=1;i<mon_max;i++) {
        int r=mon_list[i].r_idx;ondotur+=r==410;nambatur+=r==411;helcamo+=r==404;
        if(depth==22&&r) {
            int y=mon_list[i].fy,x=mon_list[i].fx;
            int range=distance(p_ptr->py,p_ptr->px,y,x);
            assert(range>=6);
            assert(range>MAX_SIGHT||(!los(p_ptr->py,p_ptr->px,y,x)&&!los(y,x,p_ptr->py,p_ptr->px)));
            if(r==404)assert(accessible[y][x]);
        }
    }
    for(int i=1;i<o_max;i++)if(o_list[i].tval==TV_CHEST) {chests++;if(depth==23)assert(accessible[o_list[i].iy][o_list[i].ix]);}
    if(depth==22) {
        assert(down==1&&up==0&&shafts==0&&mighty==0&&water>0&&ice>0&&lava>0);
        assert(ondotur==1&&helcamo==1&&nambatur==0);
        assert(beacons>0&&hoist_lights>=2);
        assert(partition_passes>=1&&tunnel_passes>=1&&terrain_passes>=1&&population_passes>=1);
        assert(p_ptr->cur_map_hgt==p_ptr->cur_map_wid);
        assert(p_ptr->cur_map_hgt>=(small_maps?13:16)*PANEL_HGT);
        assert(p_ptr->cur_map_hgt<=(small_maps?18:21)*PANEL_HGT);
        seen_partition_counts|=1<<current_partition_count;
        unsigned long long signature=1469598103934665603ULL;
        for(int i=0;i<current_partition_count;i++) {
            assert(current_partition_modes[i]!=QUAD_MODE_CHASM&&current_partition_modes[i]!=QUAD_MODE_LABYRINTH);
            assert(current_partition_big_cave_types[i]!=BIG_CAVE_POIS);
            seen_densities|=1<<current_partition_densities[i];
            signature=(signature^(unsigned)current_partition_modes[i])*1099511628211ULL;
        }
        if(signature_count<8)partition_signatures[signature_count++]=signature;
    }
    if(depth==23)assert(down==0&&up==1&&shafts==0&&forges==1&&nambatur==1&&chests==3&&p_ptr->utumno_forge_visited);
    if(depth==20) {
        assert(shafts==(enabled?6:0));assert(down==(visited?1:0));
        if(enabled&&!visited)assert(open_shafts>0);
        if(visited)assert(cave_feat[p_ptr->py][p_ptr->px]==FEAT_MORE&&!p_ptr->utumno_return_to_throne);
    }
    printf("PASS depth%d %dx%d partitions%d attempts%d stairs%d/%d/%d water%d ice%d lava%d forge%d chest%d monsters%d\n",depth,p_ptr->cur_map_hgt,p_ptr->cur_map_wid,current_partition_count,attempts,down,up,shafts,water,ice,lava,forges,chests,mon_cnt);
    if(seed==1&&!small_maps) {
        export_map(out,depth);
        check_living_landscape();
    }
    return first_size;
}
static void go_to_feature(int feature) {
    for(int y=1;y<p_ptr->cur_map_hgt-1;y++)for(int x=1;x<p_ptr->cur_map_wid-1;x++)
        if(cave_feat[y][x]==feature && cave_m_idx[y][x]<=0) {
            cave_m_idx[p_ptr->py][p_ptr->px]=0;player_place(y,x);return;
        }
    assert(!"required travel feature missing");
}
static void finish_transition(void) {
    assert(p_ptr->leaving&&!p_ptr->create_stair);
    wipe_o_list();wipe_mon_list();attempts=0;generate_cave();
    p_ptr->leaving=false;
}
static int vault_rewards, poems, travel_prompts;
void __real_gain_discovery_exp(int amount);
void __wrap_gain_discovery_exp(int amount) {
    if (amount == 500) ++vault_rewards;
    __real_gain_discovery_exp(amount);
}
void __wrap_pause_with_text(const char desc[][100], int row, int col,
    const char *const extra[], byte attr) {
    assert(desc == throne_poetry && p_ptr->truce && !g_vault_name[0]);
    ++poems;
}
bool __wrap_get_check_stairs_near(int y, int x, cptr prompt) {
    assert(y==p_ptr->py && x==p_ptr->px && strstr(prompt,"behind Morgoth"));
    ++travel_prompts;
    return true;
}
static void probe_entry(bool restore) {
    for (int i=1;i<mon_max;i++) mon_list[i].energy=0;
    p_ptr->energy=100;
    p_ptr->restoring=restore;
    startup_probe=true;
    dungeon();
    startup_probe=false;
    p_ptr->restoring=false;
    p_ptr->leaving=false;
}
static void check_route_chain(const char *out) {
    check(20,6,false,true,out);
    min_depth_counter=0;assert(min_depth()<20);
    notes_buffer[0]=0;
    vault_rewards=poems=travel_prompts=0;
    int start_descent=p_ptr->descent_exp;
    go_to_feature(FEAT_MORE_SHAFT);do_cmd_go_down();
    assert(p_ptr->depth==22&&!p_ptr->utumno_forge_visited);
    finish_transition();probe_entry(false);
    assert(p_ptr->descent_exp-start_descent==1100);
    assert(r_info[410].cur_num==1&&r_info[404].cur_num==1);
    go_to_feature(FEAT_MORE);do_cmd_go_down();
    assert(p_ptr->depth==23&&!p_ptr->utumno_forge_visited);
    finish_transition();assert(p_ptr->utumno_forge_visited);
    assert(r_info[410].cur_num==0&&r_info[404].cur_num==0&&r_info[411].cur_num==1);
    int before_forge=vault_rewards;
    probe_entry(false);
    assert(p_ptr->descent_exp-start_descent==2250);
    assert(vault_rewards==before_forge+1 && !g_vault_name[0] && !p_ptr->truce);
    go_to_feature(FEAT_LESS);do_cmd_go_up();
    assert(p_ptr->depth==20&&p_ptr->utumno_return_to_throne);
    finish_transition();
    assert(p_ptr->utumno_forge_visited&&!p_ptr->utumno_return_to_throne);
    assert(r_info[411].cur_num==0&&r_info[R_IDX_MORGOTH].cur_num==1);
    assert(cave_feat[p_ptr->py][p_ptr->px]==FEAT_MORE);
    assert(cave_info[p_ptr->py][p_ptr->px]&CAVE_G_VAULT);
    assert(p_ptr->stairs_taken==3 && travel_prompts==2);
    assert(g_vault_name[0] && !p_ptr->morgoth_hall_entered);
    char name[sizeof(g_vault_name)];
    SDL_strlcpy(name,g_vault_name,sizeof(name));
    vault_rewards=0;
    probe_entry(false);
    assert(p_ptr->morgoth_hall_entered && min_depth()==20 && p_ptr->truce);
    assert(vault_rewards==1 && poems==1 && !g_vault_name[0]);
    assert(strstr(notes_buffer,"Entered Morgoth's throne room"));
    assert(!strstr(notes_buffer,"Left without entering Morgoth"));
    do_cmd_go_down();
    assert(p_ptr->depth==20&&!p_ptr->leaving&&p_ptr->stairs_taken==3&&travel_prompts==2);
    int xp=p_ptr->exp;
    size_t len=strlen(notes_buffer);
    probe_entry(true);
    assert(p_ptr->truce && p_ptr->exp==xp && strlen(notes_buffer)==len);
    break_truce(true);assert(!p_ptr->truce);
    probe_entry(true);
    assert(!p_ptr->truce && p_ptr->exp==xp && strlen(notes_buffer)==len);
    assert(vault_rewards==1 && poems==1);

    /* Old private arrival never consumed the name. Repair it once without
     * a second poem or a new truce after the player has fought. */
    SDL_strlcpy(g_vault_name,name,sizeof(g_vault_name));notes_buffer[0]=0;
    probe_entry(true);
    assert(!p_ptr->truce && !g_vault_name[0] && p_ptr->exp==xp+500);
    assert(strstr(notes_buffer,"Entered Morgoth's throne room"));
    probe_entry(true);
    assert(!p_ptr->truce && vault_rewards==2 && poems==1 && p_ptr->exp==xp+500);
    object_prep(&inventory[0],lookup_kind(TV_LIGHT,SV_LIGHT_SILMARIL));
    inventory[0].number=1;
    go_to_feature(FEAT_LESS);do_cmd_go_up();
    assert(p_ptr->on_the_run && p_ptr->depth<20 && !strstr(notes_buffer,"Left without entering"));
    puts("PASS 20->22->23->20, descent XP, discovery, truce, reload, legacy repair, sealed reentry and Silmaril departure");
}

static void check_forge_reservation(void) {
    p_ptr->depth=20;p_ptr->cur_map_hgt=p_ptr->cur_map_wid=66;
    cave_info[5][5]=0;Rand_state_init(98765);utumno_corridors=true;
    for(int i=0;i<1000;i++) {
        p_ptr->unique_forge_made=false;place_forge(5,5);
        assert(cave_feat[5][5]<FEAT_FORGE_UNIQUE_HEAD||cave_feat[5][5]>FEAT_FORGE_UNIQUE_TAIL);
    }
    utumno_corridors=false;bool found=false;Rand_state_init(98765);
    for(int i=0;i<1000&&!found;i++) {
        p_ptr->unique_forge_made=false;place_forge(5,5);
        found=cave_feat[5][5]>=FEAT_FORGE_UNIQUE_HEAD&&cave_feat[5][5]<=FEAT_FORGE_UNIQUE_TAIL;
    }
    assert(found);
    /* A player who enabled the route mid-run must not get a second unique. */
    assert(p_ptr->unique_forge_made);
    utumno_corridors=true;p_ptr->depth=p_ptr->max_depth=23;
    generate_cave();
    int enchanted=0;
    for(int y=1;y<p_ptr->cur_map_hgt-1;y++)for(int x=1;x<p_ptr->cur_map_wid-1;x++) {
        int f=cave_feat[y][x];
        assert(f<FEAT_FORGE_UNIQUE_HEAD||f>FEAT_FORGE_UNIQUE_TAIL);
        enchanted+=f==FEAT_FORGE_GOOD_HEAD+3;
    }
    assert(enchanted==1&&p_ptr->unique_forge_made);
    puts("PASS unique reservation, disabled natural forge and mid-run enchanted fallback");
}

/* A rejected chest used to be replaced with a large steel one. Exercise
 * the whole fill and release path, including the fixed draught at the anvil. */
static void check_workshop_drops(void) {
    int stacks[VDF_PLENTIFUL+1]={0};
    for(int freq=VDF_NORMAL;freq<=VDF_PLENTIFUL;freq++) {
        for(int seed=1;seed<=32;seed++) {
            wipe_o_list();wipe_mon_list();player_wipe();
            rp_ptr=&p_info[0];current_character_profile=&c_info[0];
            p_ptr->playing=true;p_ptr->chp=p_ptr->mhp=100;
            p_ptr->depth=p_ptr->max_depth=UTUMNO_FORGE_DEPTH;
            utumno_corridors=true;op_ptr->vault_drop_frequency=freq;
            playerturn=1;character_generated=true;Rand_state_init(seed);attempts=0;
            generate_cave();
            int before=o_max,chests=0,healing=0;
            for(int i=1;i<before;i++) {
                object_type *o=&o_list[i];
                if(o->tval==TV_POTION&&o->sval==SV_POTION_HEALING)healing+=o->number;
                if(o->tval!=TV_CHEST)continue;
                assert(o->pval);
                if(freq==VDF_PLENTIFUL)assert(o->sval>=SV_CHEST_MIN_LARGE);
                chests++;
                chest_release_contents(o,o->iy,o->ix,-1);
            }
            assert(chests==3&&healing==1);
            for(int i=before;i<o_max;i++)
                if(o_list[i].k_idx&&!o_list[i].held_m_idx)stacks[freq]++;
        }
    }
    assert(stacks[VDF_MEAGER]<stacks[VDF_NORMAL]);
    assert(stacks[VDF_SCARCE]<stacks[VDF_PLENTIFUL]);
    assert(stacks[VDF_MODEST]==stacks[VDF_NORMAL]);
    op_ptr->vault_drop_frequency=VDF_NORMAL;
    printf("PASS 3 chests and one draught, stacks across 32 seeds (normal/modest/scarce/meager/plentiful): %d/%d/%d/%d/%d\n",
        stacks[0],stacks[1],stacks[2],stacks[3],stacks[4]);
}

static void check_depth22_population(void) {
    bool grew=false;
    const quadrant_mode_t modes[]={QUAD_MODE_ROOMY,QUAD_MODE_CAVEY,QUAD_MODE_RUINED,QUAD_MODE_BIG_CAVE};
    for(unsigned m=0;m<N_ELEMENTS(modes);m++) {
        const partition_rule_config *cfg=partition_config_get(partition_kind_from_mode(modes[m]));
        assert(cfg);
        for(int floors=100;floors<=3000;floors+=29) {
            int at20=partition_depth_bonus_monsters(modes[m],floors,20);
            int at22=partition_depth_bonus_monsters(modes[m],floors,22);
            assert(at22>=at20);
            assert(at22<=MAX(1,floors/MAX(1,cfg->depth_monsters.hard_cap_divisor)));
            if(at22>at20)grew=true;
        }
    }
    assert(grew);
    puts("PASS depth22 monster scaling continues beyond20 and retains configured floor-density caps");
}

static bool force_greater_vault;
bool __real_gv_level_roll_allows(int depth, int *out_candidates);
bool __wrap_gv_level_roll_allows(int depth, int *out_candidates) {
    bool passed = __real_gv_level_roll_allows(depth, out_candidates);
    if (force_greater_vault) assert(*out_candidates > 0);
    return passed || force_greater_vault;
}

static void check_smaller_ordinary_floors(void) {
    for (int depth = 1; depth < UTUMNO_DEPTH; ++depth) {
        if (depth == MORGOTH_DEPTH) continue;
        for (int roll1 = 1; roll1 <= LEVEL_SIZE_ROLL_1; ++roll1) {
            for (int roll2 = 1; roll2 <= LEVEL_SIZE_ROLL_2; ++roll2) {
                smaller_level_size = false;
                int normal = procedural_level_side(depth, roll1, roll2);
                smaller_level_size = true;
                assert(procedural_level_side(depth, roll1, roll2) == normal / 2);
            }
        }
    }

    /* A shallow half-size floor has no interior partition for this vault. */
    wipe_o_list(); wipe_mon_list(); player_wipe();
    rp_ptr = &p_info[0]; current_character_profile = &c_info[0];
    p_ptr->playing = true;
    p_ptr->chp = p_ptr->mhp = 100;
    p_ptr->depth = p_ptr->max_depth = 1;
    smaller_level_size = true;
    force_greater_vault = true;
    playerturn = 1; character_generated = true;
    Rand_state_init(6);
    attempts = 0;
    generate_cave();
    force_greater_vault = false;
    assert(character_dungeon && g_vault_name[0]);
    assert(p_ptr->cur_map_hgt == p_ptr->cur_map_wid);
    assert(p_ptr->cur_map_hgt < 6 * PANEL_HGT);
    puts("PASS ordinary floor dimensions halve, including a shallow floor with a reserved greater vault");
}

int main(int argc,char **argv) {
    assert(argc==4);setbuf(stdout,NULL);log_set_level(LOG_ERROR);
    assert(SDL_Init(SDL_INIT_EVENTS));assert(term_init(&test_term,80,24,256)==0);
    test_term.xtra_hook=dummy_xtra;angband_term[0]=&test_term;Term_activate(&test_term);
    initialize(argv[1],argv[2]);
    int sizes22[4], normal_first[4];
    for(int small=0;small<2;small++) {
        small_maps=small;
        for(int seed=1;seed<=4;seed++) {
            extra_stairs=(seed%2==0);
            int size=check(22,seed,false,true,argv[3]);
            if(!small)normal_first[seed-1]=sizes22[seed-1]=size;
            else assert(size==normal_first[seed-1]-3*PANEL_HGT);
        }
    }
    assert((seen_densities&(1<<DENSITY_SPARSE))&&(seen_densities&(1<<DENSITY_NORMAL))&&(seen_densities&(1<<DENSITY_DENSE)));
    assert(seen_partition_counts&&(seen_partition_counts&(seen_partition_counts-1)));
    bool varied=false;
    for(int i=1;i<signature_count;i++)if(partition_signatures[i]!=partition_signatures[0])varied=true;
    assert(varied);
    small_maps=true;extra_stairs=false;
    check(22,17,false,true,argv[3]); /* formerly exposed to an awake pack */
    small_maps=false;extra_stairs=true;vault_frequency=VDF_MODEST;
    check(22,251,false,true,argv[3]); /* open ice with no exterior braziers */
    vault_frequency=VDF_NORMAL;
    small_maps=extra_stairs=false;
    check(23,1,false,true,argv[3]);check(23,2,false,false,argv[3]);
    check(23,576,false,true,argv[3]); /* flood trap on the arrival tile */
    check(20,1,false,true,argv[3]);check(20,2,true,true,argv[3]);
    check(20,3,true,false,argv[3]);check(20,4,false,false,argv[3]);
    bool deeper_size=false;
    for(int seed=1;seed<=4;seed++) {
        int size20=check(20,seed,false,true,argv[3]);
        assert(sizes22[seed-1]>=size20);
        if(sizes22[seed-1]>size20)deeper_size=true;
    }
    assert(deeper_size);
    puts("PASS shared procedural passes, varying partitions/densities, smaller-level setting, depth22 size scaling beyond20");
    check_route_chain(argv[3]);check_forge_reservation();check_depth22_population();
    check_smaller_ordinary_floors();
    check_workshop_drops();
    puts("Utumno production generation checks PASS");SDL_Quit();return 0;
}
'''

def check_workshop_templates():
    """The authored plans must connect before procedural rubble is scattered."""
    from collections import deque

    records = {}
    for line in (ROOT / "lib/edit/vault.txt").read_text(encoding="utf-8").splitlines():
        if line.startswith("N:"):
            serial = int(line.split(":")[1])
            records[serial] = []
        elif line.startswith("D:"):
            records[serial].append(line[2:])
    for serial in (523, 524):
        rows = records[serial]
        assert rows and all(len(row) == len(rows[0]) for row in rows)
        dry = {(y, x) for y, row in enumerate(rows) for x, token in enumerate(row)
               if token in ".+~0xQ<>"}
        start = (2, len(rows[0]) // 2) if serial == 524 else min(dry)
        assert start in dry
        reached = {start}
        queue = deque([start])
        while queue:
            y, x = queue.popleft()
            for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                cell = (y + dy, x + dx)
                if cell in dry and cell not in reached:
                    reached.add(cell)
                    queue.append(cell)
        assert reached == dry, (serial, sorted(dry - reached))
        print(f"PASS vault{serial} all authored work areas connect by dry cardinal paths", flush=True)


def main():
    check_workshop_templates()
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    source.write_text(HARNESS, encoding="utf-8")
    cmake = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake / "objects1.rsp").read_text())
    objects = [p for p in objects if not p.endswith("/src/main.c.obj")]
    response = OUT / "objects.rsp"
    response.write_text("\n".join('"' + p + '"' for p in objects), encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / name) for name in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0", "-g",
        "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source), "@" + str(response),
        "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl,--wrap=get_sdl_config_path",
        "-Wl,--wrap=level_gen_screen_start_attempt", "-Wl,--wrap=process_player",
        "-Wl,--wrap=apply_quadrant_generation_modes", "-Wl,--wrap=connect_rooms_stairs",
        "-Wl,--wrap=place_dungeon_terrain", "-Wl,--wrap=run_partition_monster_pass",
        "-Wl,--wrap=gv_level_roll_allows", "-Wl,--wrap=get_check_stairs_near",
        "-Wl,--wrap=gain_discovery_exp", "-Wl,--wrap=pause_with_text",
        "-o", str(exe)], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="data-", dir=OUT) as temp:
        subprocess.run([str(exe), str(ROOT), temp, str(OUT)], cwd=temp, env=env, check=True, timeout=180)
    colors = {"#": "#20242c", ".": "#747b86", "~": "#237fca", "i": "#b6e9f0", "L": "#ef6a2d",
              "@": "#36ff81", "0": "#ffff4d", "O": "#dca9ff", "N": "#ff42d1", "H": "#ffffff",
              "<": "#ffec54", ">": "#ffec54", "v": "#ffec54", "m": "#cb7694", "*": "#efce91", "+": "#ac9d65"}
    for depth in (20,22,23):
        rows=(OUT/f"level-{depth}.txt").read_text().splitlines()
        pixels=b"".join((b"\0"+b"".join(bytes.fromhex(colors.get(token,"#ffffff")[1:])*5 for token in row))*5 for row in rows)
        def chunk(kind,payload):
            return struct.pack(">I",len(payload))+kind+payload+struct.pack(">I",zlib.crc32(kind+payload))
        png=b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",len(rows[0])*5,len(rows)*5,8,2,0,0,0))
        png+=chunk(b"IDAT",zlib.compress(pixels))+chunk(b"IEND",b"")
        (OUT/f"level-{depth}.png").write_bytes(png)

if __name__ == "__main__":
    main()
