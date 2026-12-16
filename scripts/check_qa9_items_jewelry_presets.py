#!/usr/bin/env python3
"""Check jewelry identity, curse-blocked swaps and expandable-inventory presets."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

from check_monster_scent_save import ENGINE_FIXTURE, fixture_function

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build-standard'
OUT = ROOT / 'scripts/output/qa9-items-jewelry-presets'

CHECKS = r'''
#include "ui/question.h"
#include "ui/ui-language.h"
int sdl_combat_overlay_jewelry_preset_label(char *label, size_t size);
#include "init/init2-internal.h"
#undef assert
#define assert(expr) do { if (!(expr)) { fprintf(stderr,"Assertion failed: %s line %d\n",#expr,__LINE__); exit(1); } } while (0)
static int warnings;
bool __wrap_tutorial_game_action_allowed(const char *action, const object_type *item)
{ (void)action; (void)item; return true; }
int __wrap_ui_question_ask(cptr title, cptr desc,
    const ui_question_option* options, int count, int escape_choice,
    int outside_choice, int default_choice)
{
    (void)desc; (void)options; (void)escape_choice; (void)outside_choice;
    assert(streq(title,"Known cursed item") && count==2 && default_choice==1);
    warnings++; return 1;
}
static void prep(object_type* object, int tval, int sval)
{
    int kind=lookup_kind(tval,sval); assert(kind);
    object_prep(object,kind); object->number=1;
    k_info[kind].aware=true; object_known(object);
}
static void check_presets(void)
{
    object_type base, other;
    object_type before[INVEN_TOTAL];
    memset(inventory,0,INVEN_TOTAL*sizeof(*inventory));
    player_carried_extra_reset_store(); player_quiver_reset_store();
    supplies_reset_store(); jewelry_presets_reset();
    prep(&base,TV_RING,SV_RING_COWARDICE);
    base.ident&=~IDENT_CURSED;
    object_copy(&other,&base); other.ident|=IDENT_CURSED;
    assert(!jewelry_preset_objects_match(&base,&other));
    other.ident=base.ident|IDENT_SENSE;
    other.obj_note=quark_add("different plain note");
    assert(jewelry_preset_objects_match(&base,&other));
    other.pval++; assert(!jewelry_preset_objects_match(&base,&other));
    object_copy(&other,&base); other.evn++;
    assert(!jewelry_preset_objects_match(&base,&other));
    object_copy(&other,&base); other.skill_bonus[S_PER]++;
    assert(!jewelry_preset_objects_match(&base,&other));
    object_copy(&inventory[INVEN_LEFT],&base);
    prep(&inventory[INVEN_RIGHT],TV_RING,SV_RING_SECRETS);
    prep(&inventory[INVEN_NECK],TV_AMULET,SV_AMULET_REGENERATION);
    assert(jewelry_preset_store_current(0));
    const char *languages[] = { "ru", "uk", "bg", "en" };
    const char *labels[] = { "Набор 1", "Набір 1", "Комплект 1", "Set 1" };
    for (size_t i = 0; i < N_ELEMENTS(languages); ++i) {
        char label[JEWELRY_PRESET_NAME_MAX + 16];
        ui_set_language(languages[i]);
        assert(sdl_combat_overlay_jewelry_preset_label(label, sizeof(label)) == 0);
        assert(streq(label, labels[i]));
        assert(jewelry_preset_set_name(0, "Сяйво"));
        assert(sdl_combat_overlay_jewelry_preset_label(label, sizeof(label)) == 0);
        assert(streq(label, "1:Сяйво"));
        assert(jewelry_preset_set_name(0, ""));
    }
    puts("Localized jewelry overlay and custom set names PASS.");
    object_copy(&inventory[0],&inventory[INVEN_LEFT]);
    object_copy(&inventory[1],&inventory[INVEN_RIGHT]);
    object_copy(&inventory[2],&inventory[INVEN_NECK]);
    inventory[INVEN_LEFT].ident|=IDENT_CURSED;
    prep(&inventory[INVEN_RIGHT],TV_RING,SV_RING_FROST);
    prep(&inventory[INVEN_NECK],TV_AMULET,SV_AMULET_CON);
    assert(!jewelry_preset_is_equipped(0));
    memcpy(before,inventory,sizeof(before));
    p_ptr->energy_use=0; warnings=0;
    assert(!do_cmd_jewelry_preset_apply(0));
    assert(!p_ptr->energy_use && !warnings);
    assert(!memcmp(before,inventory,sizeof(before)));
    /* The reverse transition must reach the existing known-curse warning
     * instead of silently considering the uncursed copy settled. */
    object_copy(&inventory[INVEN_LEFT],&base);
    inventory[INVEN_LEFT].ident|=IDENT_CURSED;
    prep(&inventory[INVEN_RIGHT],TV_RING,SV_RING_SECRETS);
    prep(&inventory[INVEN_NECK],TV_AMULET,SV_AMULET_REGENERATION);
    assert(jewelry_preset_store_current(1));
    object_copy(&inventory[0],&inventory[INVEN_LEFT]);
    inventory[INVEN_LEFT].ident&=~IDENT_CURSED;
    memcpy(before,inventory,sizeof(before));
    p_ptr->energy_use=0; warnings=0;
    assert(!do_cmd_jewelry_preset_apply(1));
    assert(warnings==1 && !p_ptr->energy_use);
    assert(!memcmp(before,inventory,sizeof(before)));
    puts("Jewelry presets: curse/modifier identity, plain notes interchangeable, worn curse preflight blocks all three changes, reverse curse-warning cancel free and atomic PASS.");
}

static void check_expandable_preset(void)
{
    object_type ring;

    memset(inventory,0,INVEN_TOTAL*sizeof(*inventory));
    player_carried_extra_reset_store();
    player_pack_action_reset();
    jewelry_presets_reset();
    p_ptr->inven_cnt = 0;
    p_ptr->equip_cnt = 3;

    prep(&inventory[INVEN_LEFT],TV_RING,SV_RING_SECRETS);
    prep(&inventory[INVEN_RIGHT],TV_RING,SV_RING_FROST);
    prep(&inventory[INVEN_NECK],TV_AMULET,SV_AMULET_REGENERATION);
    assert(jewelry_preset_store_current(0));
    object_copy(&ring,&inventory[INVEN_LEFT]);
    object_wipe(&inventory[INVEN_LEFT]);
    p_ptr->equip_cnt--;

    /* Ordinary carry creates expandable entries once physical slots fill. */
    for (int i = 0; i < INVEN_PACK; i++)
    {
        object_type arrow;
        char note[24];

        prep(&arrow,TV_ARROW,SV_NORMAL_ARROW);
        strnfmt(note,sizeof(note),"Test arrow %d",i);
        arrow.obj_note = quark_add(note);
        assert(inven_carry(&arrow,false) >= 0);
    }
    assert(player_pack_entry_count() == INVEN_PACK);
    int handle = inven_carry(&ring,false);
    assert(handle >= CARRIED_EXTRA_INDEX);
    assert(player_inventory_object(handle)->sval == SV_RING_SECRETS);

    p_ptr->energy_use = 0;
    assert(do_cmd_jewelry_preset_apply(0));
    assert(jewelry_preset_is_equipped(0));
    assert(!player_pack_action_pending() && p_ptr->energy_use == 100);
    assert(player_pack_entry_count() == INVEN_PACK);
    assert(!player_carried_extra_entry_count() && p_ptr->equip_cnt == 3);
    puts("Jewelry preset equips its expandable-inventory ring exactly once PASS.");
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    prefix = ENGINE_FIXTURE[:ENGINE_FIXTURE.index('static const char* guids[]')]
    prefix += fixture_function('terminal_extra') + '\n'
    init = ENGINE_FIXTURE[ENGINE_FIXTURE.index('int main(int argc,char** argv)'):]
    init = init[:init.index('    check_templates();')].replace('assert(argc==3);', 'assert(argc==4);')
    source = OUT / 'check.c'
    source.write_text(prefix + CHECKS + init +
                      '    ANGBAND_DIR_HELP=argv[3];\n'
                      '    assert(init_flavor_info()==0); flavor_init();\n'
                      '    check_presets(); check_expandable_preset(); ui_language_cleanup(); SDL_Quit(); return 0;\n}\n',
                      encoding='utf-8')
    sources = ('src/cmd/item/cmd-item-core.c', 'src/object/object-place.c')
    excluded = ('/src/main.c.obj', *(f'/{path}.obj' for path in sources))
    objects = shlex.split((BUILD / 'CMakeFiles/sil-more.dir/objects1.rsp').read_text())
    response = OUT / 'objects.rsp'
    response.write_text('\n'.join('"' + p + '"' for p in objects
                                 if not p.endswith(excluded)),
                        encoding='utf-8')
    env = os.environ.copy()
    env['PATH'] = os.pathsep.join([
        *(str(BUILD / '_deps' / p) for p in ('SDL', 'SDL_ttf', 'SDL_image', 'SDL_mixer')),
        'C:/msys64/mingw64/bin', 'C:/msys64/usr/bin', env['PATH']])
    exe = OUT / 'check.exe'
    subprocess.run(['C:/msys64/mingw64/bin/cc.exe', '-DUSE_SDL', '-std=c17', '-O0',
                    '@CMakeFiles/sil-more.dir/includes_C.rsp', str(source),
                    *(str(ROOT / path) for path in sources),
                    '@' + str(response),
                    '@CMakeFiles/sil-more.dir/linkLibs.rsp',
                    '-Wl,--wrap=tutorial_game_action_allowed', '-Wl,--wrap=ui_question_ask',
                    '-o', str(exe)], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix='fixture-', dir=OUT) as state:
        subprocess.run([str(exe), str(ROOT / 'lib/edit'), state, str(ROOT / 'lib/help')], cwd=state,
                       env=env, check=True, timeout=15)


if __name__ == '__main__':
    main()
