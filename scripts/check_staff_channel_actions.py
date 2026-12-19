#!/usr/bin/env python3
"""Check floor-staff Channel actions with the built Windows game objects."""
import os
import shlex
import subprocess
import tempfile

from check_new_monsters import BUILD, HARNESS, ROOT

OUT = ROOT / "scripts/output/staff-channel-actions"

CHECKS = r'''
#include "ui/ui-language.h"
#include "tutorial/tutorial.h"

static const int raw_charge = CHANNELING_CHARGE_MULTIPLIER;
static bool accept_channel;
static int channel_prompts;
static int description_footers;
static char expected_prompt[2048];

bool __wrap_get_check(cptr prompt)
{
    if (*expected_prompt)
    {
        assert(streq(prompt, expected_prompt));
        if (streq(ui_language(), "ru") && streq(item_language(), "ru"))
            assert(streq(prompt, "Перенести заряды из «Посох величия» в «Посох величия» (всего зарядов: 2)?"));
    }
    else
        assert(strncmp(prompt, "Channel ", 8) == 0);
    channel_prompts++;
    return accept_channel;
}

char __wrap_object_info_screen_multi_with_actions(const object_type** objects,
    const char** headings, int count, cptr footer,
    const object_info_screen_action* actions, int action_count, bool compare)
{
    bool channel = false;
    bool pickup = false;

    assert(count > 0 && objects[0]->tval == TV_STAFF);
    assert(strstr(footer, "x Channel"));
    for (int i = 0; i < action_count; i++)
    {
        if (actions[i].key == 'x')
            channel = streq(actions[i].token, "x Channel");
        if (actions[i].key == ' ')
            pickup = true;
    }
    assert(channel && pickup);
    description_footers++;
    return 'x';
}

static void reset_action(bool accept)
{
    p_ptr->energy_use = 0;
    p_ptr->previous_action[0] = ACTION_NOTHING;
    accept_channel = accept;
    channel_prompts = 0;
    description_footers = 0;
}

static int prepare_staffs(object_storage_type storage, int sval)
{
    object_type donor;
    int kind = lookup_kind(TV_STAFF, sval);
    assert(kind > 0);

    reset_map(5);
    memset(inventory, 0, INVEN_TOTAL * sizeof(*inventory));
    object_prep(&inventory[0], kind);
    inventory[0].storage = storage;
    inventory[0].pval = 0;
    inventory[0].ident |= IDENT_EMPTY;
    object_prep(&donor, kind);
    donor.pval = (s16b)(raw_charge * 2);
    int floor = floor_carry(p_ptr->py, p_ptr->px, &donor);
    assert(floor > 0);

    p_ptr->active_ability[S_WIL][WIL_CHANNELING] = true;
    reset_action(false);
    return floor;
}

static void check_actions(int floor, bool eligible, bool on_square)
{
    floor_context_action actions[FLOOR_CONTEXT_MAX_ACTIONS];
    bool channel = false;
    bool pickup = false;
    bool details = false;
    int count = floor_context_collect_item_actions(-floor, true, true,
        actions, (int)N_ELEMENTS(actions));

    for (int i = 0; i < count; i++)
    {
        const floor_context_action* action = &actions[i];
        if (action->kind == FLOOR_CONTEXT_ACTION_USE)
        {
            assert(action->key == 'u' && streq(action->label, "Channel"));
            channel = true;
        }
        if (action->kind == FLOOR_CONTEXT_ACTION_HARNESS
            || action->kind == FLOOR_CONTEXT_ACTION_PACK
            || action->kind == FLOOR_CONTEXT_ACTION_PICKUP)
            pickup = true;
        if (action->kind == FLOOR_CONTEXT_ACTION_DETAILS)
            details = true;
    }
    assert(channel == eligible && pickup == on_square && details == on_square);
    assert(streq(item_use_action_name(&o_list[floor], -floor),
        eligible ? "Channel" : "Pick up"));
}

static void check_cancel(int floor)
{
    assert(channel_prompts == 1 && o_list[floor].k_idx);
    assert(o_list[floor].pval == 2 * raw_charge && !inventory[0].pval);
    assert(inventory[0].ident & IDENT_EMPTY);
    assert(cave_o_idx[p_ptr->py][p_ptr->px] == floor);
    assert(!p_ptr->energy_use && p_ptr->previous_action[0] == ACTION_NOTHING);
    assert(!player_pack_action_pending());
}

static void check_success(int floor, int expected_raw_charge)
{
    assert(channel_prompts == 1 && !o_list[floor].k_idx);
    assert(inventory[0].pval == expected_raw_charge);
    assert(!(inventory[0].ident & IDENT_EMPTY));
    assert(!cave_o_idx[p_ptr->py][p_ptr->px]);
    assert(p_ptr->energy_use == 100 && p_ptr->previous_action[0] == ACTION_MISC);
    assert(!player_pack_action_pending());
}

static void check_available(void)
{
    int floor = prepare_staffs(OBJECT_STORAGE_PACK, SV_STAFF_IMPRISONMENT);
    check_actions(floor, true, true);
    (void)floor_context_perform_action(-floor, FLOOR_CONTEXT_ACTION_DETAILS);
    assert(description_footers == 1);
    check_cancel(floor);

    reset_action(true);
    do_cmd_context_floor_item_action();
    check_success(floor, 2 * raw_charge);
    puts("Floor description exposes Channel and pickup separately; cancel and context shortcut PASS.");

    floor = prepare_staffs(OBJECT_STORAGE_HARNESS, SV_STAFF_IMPRISONMENT);
    do_cmd_use_item_by_index(-floor);
    check_cancel(floor);
    reset_action(true);
    do_cmd_use_item_by_index(-floor);
    check_success(floor, 2 * raw_charge);
    puts("Direct Use channels into a Harness staff and preserves the floor item on No PASS.");
}

static void check_localized_prompts(void)
{
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    int floor = prepare_staffs(OBJECT_STORAGE_PACK, SV_STAFF_MAJESTY);
    ANGBAND_DIR_HELP = getenv("CHANNEL_TEST_HELP");
    object_aware(&inventory[0]);
    for (size_t i = 0; i < count; ++i) {
        ui_set_language(locales[i].code);
        assert(streq(ui_language(), locales[i].code));
        for (size_t j = 0; j < count; ++j) {
            char name[1024];
            item_set_language(locales[j].code);
            assert(streq(item_language(), locales[j].code));
            bool english = streq(item_language(), "en");
            if (!english)
                assert(object_kind_translated_name(name, sizeof(name), inventory[0].k_idx));
            strnfmt(expected_prompt, sizeof(expected_prompt),
                ui_text("Channel %s into your %s (%d charges)?"),
                english ? "a Staff of Majesty" : name,
                english ? "Staff of Majesty" : name, 2);
            reset_action(false);
            do_cmd_use_item_by_index(-floor);
            check_cancel(floor);
        }
    }
    printf("%zu UI/item language pairs preserve both staff names and total PASS.\n", count * count);
}

static void check_unavailable(void)
{
    int floor = prepare_staffs(OBJECT_STORAGE_PACK, SV_STAFF_IMPRISONMENT);
    object_type* donor = &o_list[floor];
    object_type target = inventory[0];

    p_ptr->active_ability[S_WIL][WIL_CHANNELING] = false;
    check_actions(floor, false, true);
    assert(!floor_context_perform_action(-floor, FLOOR_CONTEXT_ACTION_USE));
    assert(!channel_prompts && !p_ptr->energy_use && donor->k_idx);
    p_ptr->active_ability[S_WIL][WIL_CHANNELING] = true;

    object_prep(&inventory[0], lookup_kind(TV_STAFF, SV_STAFF_SLUMBER));
    check_actions(floor, false, true);
    inventory[0] = target;

    donor->pval = 0;
    check_actions(floor, false, true);
    donor->pval = (s16b)(raw_charge - 1);
    check_actions(floor, false, true);
    donor->pval = (s16b)(raw_charge + 1);
    check_actions(floor, true, true);

    inventory[0].pval = (s16b)((32767 / raw_charge) * raw_charge);
    check_actions(floor, false, true);
    inventory[0] = target;

    p_ptr->px++;
    check_actions(floor, false, false);
    assert(!floor_context_perform_action(-floor, FLOOR_CONTEXT_ACTION_USE));
    assert(!channel_prompts && !p_ptr->energy_use && donor->k_idx);
    p_ptr->px--;

    reset_action(true);
    assert(floor_context_perform_action(-floor, FLOOR_CONTEXT_ACTION_USE));
    check_success(floor, raw_charge);
    puts("Ability, matching staff, whole usable charge, gain, and current floor square gate Channel PASS.");
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    prefix, init = HARNESS.split("int main(int argc,char** argv)", 1)
    source = OUT / "check.c"
    source.write_text(
        prefix + CHECKS + "int main(int argc,char** argv)"
        + init.split("    check_templates();", 1)[0]
        + "    assert(init_flavor_info()==0); flavor_init();\n"
        + "    check_available(); check_unavailable(); check_localized_prompts();\n"
        + "    SDL_Quit(); return 0;\n}\n",
        encoding="utf-8",
    )
    target = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((target / "objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    response.write_text(
        "\n".join(f'"{obj}"' for obj in objects if not obj.endswith("/src/main.c.obj")),
        encoding="utf-8",
    )
    env = os.environ.copy()
    env["CHANNEL_TEST_HELP"] = str(ROOT / "lib/help")
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"],
    ])
    exe = OUT / "check.exe"
    subprocess.run([
        "C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0",
        "@" + str(target / "includes_C.rsp"), str(source), "@" + str(response),
        "@" + str(target / "linkLibs.rsp"), "-Wl,--wrap=get_check",
        "-Wl,--wrap=object_info_screen_multi_with_actions", "-o", str(exe),
    ], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="fixture-", dir=OUT) as state:
        subprocess.run([str(exe), str(ROOT / "lib/edit"), state],
                       cwd=state, env=env, check=True, timeout=30)


if __name__ == "__main__":
    main()
