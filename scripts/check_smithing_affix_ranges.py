#!/usr/bin/env python3
"""Exercise the real Smithing number cards and effect panels with shipped templates."""

import os
import shlex
import subprocess
import tempfile
from pathlib import Path

from check_monster_scent_save import ENGINE_FIXTURE, fixture_function

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/smithing-affix-ranges"

CHECKS = r'''
#include "angband.h"
#include "init/init2-internal.h"
#include "cmd/ui/cmd-ui-smithing.c"
#include <assert.h>

static term test_term;

static void design(int kind, int prefix, int suffix)
{
    smith_prepare_base_object(smith2_o_ptr, kind);
    create_special(prefix, suffix);
    assert(object_ego_prefix(smith_o_ptr) == prefix);
    assert(object_ego_suffix(smith_o_ptr) == suffix);
}

static smith_number_card expect_card(smith_number_kind category, int index,
    int current, int low, int high)
{
    smith_number_card cards[SMITH_BONUS_NUMBER_MAX];
    int n = category == SMITH_NUMBER_ATTACK ? smith_collect_simple_numbers(cards)
        : smith_collect_bonus_numbers(cards);
    for (int i = 0; i < n; i++)
    {
        smith_number_card card = cards[i];
        if (card.kind != category || card.index != index) continue;
        if (card.current != current || card.first != low || card.count != high - low + 1)
            fprintf(stderr, "Kind %d, prefix %d, suffix %d, %s: got %d [%d..%d], expected %d [%d..%d]\n",
                smith_o_ptr->k_idx, object_ego_prefix(smith_o_ptr), object_ego_suffix(smith_o_ptr),
                card.label, card.current, card.first, card.first + card.count - 1, current, low, high);
        assert(card.current == current && card.first == low && card.step == 1);
        assert(card.count == high - low + 1);
        assert(card.editable == (!smith_pending_reforge() && (low != high || low != current)));
        return card;
    }
    assert(false);
    return (smith_number_card){0};
}

static void checks(void)
{
    char effects[2048];
    design(27, 5, 3); /* Stealthy Galvorn Armour of Resilience */
    expect_card(SMITH_NUMBER_STAT, A_CON, 1, 1, 1);
    expect_card(SMITH_NUMBER_SKILL, S_STL, 1, 1, 3);

    const int shield_prefixes[] = { 0, 1, 12, 13, 185 };
    for (size_t i = 0; i < N_ELEMENTS(shield_prefixes); i++)
    {
        design(46, shield_prefixes[i], 0);
        object_type before = *smith_o_ptr;
        create_special(shield_prefixes[i], 16); /* of Hithlum */
        smith_affix_effects(smith_o_ptr, &before, 16, effects, sizeof(effects));
        assert(strstr(effects, "Will by 1") && !strstr(effects, "Damage sides"));
        expect_card(SMITH_NUMBER_PVAL, 0, 1, 1, 1);
        smith_number_card will = expect_card(SMITH_NUMBER_SKILL, S_WIL, 1, 1, 2);
        smith_apply_number(&will, 2);
        assert(smith_o_ptr->skill_bonus[S_WIL] == 2 && smith_o_ptr->pval == 1);
    }

    design(86, 147, 38); /* Resonant Quarterstaff */
    expect_card(SMITH_NUMBER_STAT, A_CON, 1, 1, 1);
    expect_card(SMITH_NUMBER_SKILL, S_SNG, 1, 1, 2);
    design(86, 147, 151);
    expect_card(SMITH_NUMBER_SKILL, S_WIL, 1, 1, 1);
    expect_card(SMITH_NUMBER_SKILL, S_SNG, 1, 1, 2);
    design(126, 0, 123); /* Ironfists */
    expect_card(SMITH_NUMBER_STAT, A_DEX, -1, -1, -1);
    expect_card(SMITH_NUMBER_STAT, A_CON, 1, 1, 1);

    const struct { int kind; smith_number_kind field; int index, low, high; } rings[] = {
        { 150, SMITH_NUMBER_SKILL, S_PER, 1, 3 },
        { 151, SMITH_NUMBER_SKILL, S_WIL, 1, 3 },
        { 154, SMITH_NUMBER_STAT, A_STR, 1, 1 },
        { 155, SMITH_NUMBER_STAT, A_DEX, 1, 1 },
        { 171, SMITH_NUMBER_SKILL, S_ARC, 1, 3 },
        { 171, SMITH_NUMBER_SKILL, S_STL, 1, 3 },
        { 173, SMITH_NUMBER_STAT, A_DEX, 2, 3 },
        { 174, SMITH_NUMBER_STAT, A_STR, 2, 3 },
    };
    for (size_t i = 0; i < N_ELEMENTS(rings); i++)
    {
        design(rings[i].kind, 145, 0); /* Blessed */
        expect_card(rings[i].field, rings[i].index, rings[i].low, rings[i].low, rings[i].high);
        expect_card(SMITH_NUMBER_SKILL, S_SNG, 1, 1, 1);
        smith_affix_effects(smith_o_ptr, smith2_o_ptr, 145, effects, sizeof(effects));
        assert(strstr(effects, "Song by 1") && !strstr(effects, "Perception"));
    }

    design(107, 82, 0); /* Stealthy Shadow Cloak */
    expect_card(SMITH_NUMBER_SKILL, S_STL, 3, 3, 5);
    smith_affix_effects(smith_o_ptr, smith2_o_ptr, 82, effects, sizeof(effects));
    assert(strstr(effects, "Stealth by 1"));
    design(98, 0, 51);
    expect_card(SMITH_NUMBER_PVAL, 0, 3, 3, 3);
    smith_affix_effects(smith_o_ptr, smith2_o_ptr, 51, effects, sizeof(effects));
    assert(strstr(effects, "Tunneling by 1"));
    design(98, 0, 52);
    expect_card(SMITH_NUMBER_STAT, A_STR, 2, 2, 2);
    expect_card(SMITH_NUMBER_PVAL, 0, 2, 2, 2);

    /* Exercise C: minima and M: overrides on a non-craftable suffix
     * directly without changing which items the forge offers. */
    design(101, 0, 166);
    expect_card(SMITH_NUMBER_SKILL, S_WIL, 2, 2, 3);
    expect_card(SMITH_NUMBER_STAT, A_STR, 1, 1, 1);
    expect_card(SMITH_NUMBER_STAT, A_GRA, -2, -2, -2);

    /* Synthetic pairing: a new scalar property on a skill-bearing base
     * must neither inherit nor subtract the base skill's old pval. */
    design(107, 0, 51);
    expect_card(SMITH_NUMBER_SKILL, S_STL, 2, 2, 2);
    expect_card(SMITH_NUMBER_PVAL, 0, 1, 1, 1);
    smith_affix_effects(smith_o_ptr, smith2_o_ptr, 51, effects, sizeof(effects));
    assert(strstr(effects, "Tunneling by 1"));

    const int weighted[] = { 76, 77, 81, 89, 98 };
    for (size_t i = 0; i < N_ELEMENTS(weighted); i++)
    {
        design(weighted[i], 146, 0);
        const object_kind* base = &k_info[weighted[i]];
        expect_card(SMITH_NUMBER_ATTACK, 0, base->att - 1, base->att - 2, base->max_att - 1);
    }

    /* A saved out-of-range value survives inspection and a paid reforge
     * stays read-only even when the item would otherwise have choices. */
    design(150, 0, 0);
    smith2_o_ptr->skill_bonus[S_PER] = 3;
    reforge_preview_type preview;
    assert(reforge_preview_build(smith2_o_ptr, 145, &preview));
    expect_card(SMITH_NUMBER_SKILL, S_PER, 3, 1, 3);
    smith_o_ptr->skill_bonus[S_SNG] = 4;
    expect_card(SMITH_NUMBER_SKILL, S_SNG, 4, 1, 1);
    smith_o_ptr->unused1 = 2;
    p_ptr->smithing_leftover = 7;
    expect_card(SMITH_NUMBER_SKILL, S_SNG, 4, 1, 1);
    expect_card(SMITH_NUMBER_SKILL, S_PER, 3, 1, 3);
    assert(smith_o_ptr->skill_bonus[S_SNG] == 4);
    p_ptr->smithing_leftover = 0;

    design(86, 0, 0);
    add_artefact_flag(TR1_NEG_DEX, 1);
    expect_card(SMITH_NUMBER_STAT, A_DEX, 0, -4, 0);
    puts("Smithing affix ranges, deltas, reforge and Artifice checks passed.");
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    init = ENGINE_FIXTURE[ENGINE_FIXTURE.index("int main(int argc,char** argv)"):]
    source = OUT / "check.c"
    source.write_text(CHECKS + fixture_function("terminal_extra") + "\n"
                      + init.split("    check_templates();", 1)[0]
                      + "    checks(); SDL_Quit(); return 0;\n}\n", encoding="utf-8")
    obj = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((obj / "objects1.rsp").read_text())
    rebuild = ("object/object-make.c", "object/object-pval.c", "init/init-parse-ego.c")
    excluded = tuple("/src/" + name + ".obj"
                     for name in ("main.c", "cmd/ui/cmd-ui-smithing.c", *rebuild))
    response = OUT / "objects.rsp"
    response.write_text("\n".join(f'"{p}"' for p in objects if not p.endswith(excluded)),
                        encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / name) for name in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-DSIL_PERF_DIAGNOSTICS",
                    "-std=c17", "-O0", "@" + str(obj / "includes_C.rsp"), str(source),
                    *(str(ROOT / "src" / name) for name in rebuild),
                    "@" + str(response), "@" + str(obj / "linkLibs.rsp"), "-o", str(exe)],
                   cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="data-", dir=OUT) as data:
        subprocess.run([str(exe), str(ROOT / "lib/edit"), data],
                       cwd=data, env=env, check=True, timeout=30)


if __name__ == "__main__":
    main()
