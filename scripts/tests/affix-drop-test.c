#include "angband.h"
#include "drop_system.c"
#include "init.h"
#include <assert.h>

static void check_parser(void)
{
    ego_item_type test = { 0 };
    header h = { .info_num = 1, .info_ptr = &test };
    int saved = error_idx;
    error_idx = 0;
    assert(!parse_e_info("C:0:0:0:0:0:0:3", &h) && test.min_pval == 1);
    assert(!parse_e_info("C:0:0:0:0:0:0:3:0", &h) && test.min_pval == 0);
    assert(!parse_e_info("C:0:0:0:0:0:0:3:2", &h) && test.min_pval == 2);
    assert(parse_e_info("C:0:0:0:0:0:0:1:2", &h) == PARSE_ERROR_OUT_OF_BOUNDS);
    assert(parse_e_info("C:0:0:0:0:0:0:3:-1", &h) == PARSE_ERROR_OUT_OF_BOUNDS);
    assert(parse_e_info("C:0:0:0:0:0:0:256", &h) == PARSE_ERROR_OUT_OF_BOUNDS);
    error_idx = saved;
    assert(e_info[15].min_pval == 1 && e_info[15].max_pval == 1);
    assert(lookup_kind(TV_AMULET, SV_AMULET_TINFANG_GELION) == 3);
    assert(lookup_kind(TV_AMULET, SV_AMULET_ORC_CAPTAIN) == 142);
}

static const drop_entry* example(int kind, int prefix, int suffix)
{
    for (size_t i = 0; i < g_drop_count; ++i)
    {
        const object_type* o = &g_drop_entries[i].obj;
        if (!o->name1 && o->k_idx == kind && object_ego_prefix(o) == prefix
            && object_ego_suffix(o) == suffix)
            return &g_drop_entries[i];
    }
    assert(false);
    return NULL;
}

static void check_bonuses(void)
{
    bool three_dice = false, four_dice = false;
    for (size_t i = 0; i < g_drop_count; ++i)
    {
        const drop_entry* entry = &g_drop_entries[i];
        const object_type* o = &entry->obj;
        if (o->name1)
            continue;
        assert(entry->group_kind == (object_has_ego(o) ? DROP_GROUP_EGO : DROP_GROUP_NORMAL));
        if (k_info[o->k_idx].dd)
            assert(o->dd && o->ds);
        if (object_ego_suffix(o) == EGO_UNQUENCHED_FIRE)
        {
            assert(o->ds == 1 && !object_ego_prefix(o));
            three_dice |= o->dd == 3;
            four_dice |= o->dd == 4;
        }
        if (object_ego_suffix(o) == 166)
        {
            int will = o->skill_bonus[S_WIL] - (object_ego_prefix(o) == 15);
            assert(will >= 2 && will <= 3);
        }
        if (object_ego_suffix(o) == 167)
            assert(o->skill_bonus[S_SNG] >= 2 && o->skill_bonus[S_SNG] <= 3);
        if (o->k_idx == 46 && object_ego_suffix(o) == 16)
            assert(o->pval == 1 && o->skill_bonus[S_WIL] >= 1 && o->skill_bonus[S_WIL] <= 2);
    }
    assert(three_dice && four_dice);
    assert(example(101, 0, 166)->obj.skill_bonus[S_WIL] == 2);
    assert(example(22, 0, 167)->obj.skill_bonus[S_SNG] == 2);
    assert(example(46, 0, 16)->obj.pval == 1);
    /* Both directions of the base adjustment, applied exactly once. */
    assert(group_rarity_at_depth(example(22, 83, 184), 10) == 26);
    assert(group_rarity_at_depth(example(71, 49, 41), 10) == 29);
    for (int i = 0; i < 50; ++i)
    {
        object_type o;
        object_prep(&o, 101);
        object_set_ego_suffix(&o, 166);
        object_into_special(&o, 0, false);
        assert(o.skill_bonus[S_WIL] >= 2 && o.skill_bonus[S_WIL] <= 3);
        object_prep(&o, 22);
        object_set_ego_suffix(&o, 167);
        assert(object_apply_ego_affix(&o, 167, false));
        assert(o.skill_bonus[S_SNG] >= 2 && o.skill_bonus[S_SNG] <= 3);
    }
}

static void check_lights(void)
{
    drop_request req = { .cat = DROP_CAT_JEWELRY, .cat_mask = 1U << DROP_CAT_JEWELRY,
        .depth = 8, .legal_depth = 8, .min_depth_penalty_depth = 8,
        .quality = DROP_QUALITY_GOOD, .allow_noble_from_quality = true,
        .droptype = DROP_TYPE_JEWELRY, .lower = -15, .upper = 29 };
    const drop_entry* lights[] = {
        example(21, 0, 0), example(21, 130, 0), example(21, 0, 73), example(21, 130, 73),
        example(129, 135, 0), example(129, 135, 73)
    };
    const drop_entry** pool = NULL;
    size_t count = 0;
    assert(collect_candidate_entries(&req, false, &pool, &count));
    for (size_t i = 0; i < N_ELEMENTS(lights); ++i)
    {
        const drop_entry* e = lights[i];
        bool found = false;
        for (size_t j = 0; j < count; ++j)
            found |= pool[j] == e;
        assert(found && object_uses_smithing_difficulty(&e->obj));
        assert(e->difficulty == object_smithing_difficulty(&e->obj));
        assert(e->obj.storage == k_info[e->obj.k_idx].storage);
        if (e->evil)
        {
            assert(e->max_depth == 11);
            object_type lantern;
            drop_apply_chosen_entry(e, 8, &lantern);
            assert(lantern.timeout > 0 && cursed_p(&lantern));
        }
    }
    mem_free(pool);
    assert(example(129, 130, 0)->category == DROP_CAT_SUPPLY);
    assert(!object_uses_smithing_difficulty(&example(129, 130, 0)->obj));
}

/* Compare only the candidates that previously collided. Check both orders
 * exactly, then optionally draw from the same subset as the original audit. */
static void check_group(int depth, int target, int category, int group_id,
    drop_quality quality, int samples)
{
    drop_request req = { .cat = category, .cat_mask = 1U << category,
        .depth = depth, .legal_depth = depth, .min_depth_penalty_depth = depth,
        .quality = quality, .allow_noble_from_quality = true, .droptype = DROP_TYPE_UNTHEMED,
        .lower = target - 2, .upper = target + 2 };
    const drop_entry** pool = NULL;
    size_t n = 0;
    assert(collect_candidate_entries(&req, false, &pool, &n));
    const drop_entry* entries[4];
    int count = 0;
    for (size_t i = 0; i < n; ++i)
    {
        if (pool[i]->group_id != group_id)
            continue;
        assert(count < (int)N_ELEMENTS(entries));
        entries[count++] = pool[i];
    }
    mem_free(pool);
    assert(count == (group_id == 82 ? 2 : 4));
    for (int pass = 0; pass < 2; ++pass)
    {
        drop_group groups[4];
        s16b indices[4];
        int size = count, total = 0;
        assert(build_groups(entries, count, depth, groups, indices, &size));
        assert(size == count);
        for (int i = 0; i < count; ++i)
        {
            assert(groups[i].entry_count == 1);
            const drop_entry* e = entries[groups[i].entry_indices[0]];
            assert(groups[i].rarity == group_rarity_at_depth(e, depth));
            total += groups[i].rarity;
        }
        assert(total == (group_id == 82 ? 58 : 109));
        if (!pass && samples)
        {
            int tallies[4] = { 0 };
            for (int i = 0; i < samples; ++i)
            {
                drop_group* g = choose_group(groups, size, entries, &req);
                const drop_entry* e = choose_entry_from_group(entries, g, &req);
                assert(e == entries[g->entry_indices[0]]);
                ++tallies[g->entry_indices[0]];
            }
            for (int i = 0; i < count; ++i)
                printf("Depth %d, target %d, kind %d, weight %d/%d, draws %d/%d\n",
                    depth, target, entries[i]->obj.k_idx, group_rarity_at_depth(entries[i], depth),
                    total, tallies[i], samples);
        }
        for (int i = 0; i < count / 2; ++i)
        {
            const drop_entry* tmp = entries[i];
            entries[i] = entries[count - 1 - i];
            entries[count - 1 - i] = tmp;
        }
    }
}

static void sample_cloaks(int samples)
{
    drop_profile floor;
    drop_profile_for_partition_kind_source(LEVEL_PART_ROOMY, PARTITION_DROP_SOURCE_FLOOR, &floor);
    const int depths[] = { 1, 5, 10, 12, 15, 20 };
    puts("depth,requests,items,cloaks,shadow,plain,stealthy,warm,chilling,traveller,paired");
    for (size_t i = 0; i < N_ELEMENTS(depths); ++i)
    {
        int d = depths[i], items = 0, cloaks = 0, shadow = 0, plain = 0;
        int stealthy = 0, warm = 0, chilling = 0, traveller = 0, paired = 0;
        Rand_state_init(48101 + d);
        p_ptr->depth = d;
        for (int j = 0; j < samples; ++j)
        {
            object_type o;
            if (!drop_generate_object_profiled(d, DROP_QUALITY_NORMAL, DROP_TYPE_UNTHEMED,
                    0, false, &floor, &o))
                continue;
            items++;
            if (o.tval != TV_CLOAK)
                continue;
            int p = object_ego_prefix(&o), s = object_ego_suffix(&o);
            cloaks++;
            shadow += o.sval == SV_SHADOW_CLOAK;
            plain += !p && !s;
            stealthy += p == 82;
            warm += p == 83;
            chilling += p == 86;
            traveller += s == 84;
            paired += p && s;
        }
        printf("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", d, samples, items, cloaks,
            shadow, plain, stealthy, warm, chilling, traveller, paired);
    }
}

void check_affixes(int samples)
{
    const char* run = SDL_getenv("AFFIX_CACHE_CHECK");
    Rand_state_init(12873);
    flavor_init();
    drop_system_init();
    if (streq(run, "older"))
    {
        assert(k_info[142].sval == 18 && example(142, 0, 0)->obj.sval == 18);
        assert(e_info[15].min_pval == 0 && example(43, 15, 0)->obj.pval == 0);
        return;
    }
    assert(example(142, 0, 0)->obj.sval == SV_AMULET_ORC_CAPTAIN);
    assert(example(43, 15, 0)->obj.pval == 1);
    player_wipe();
    p_ptr->depth = p_ptr->max_depth = 12;
    object_generation_mode = OB_GEN_MODE_NORMAL;
    check_parser();
    check_bonuses();
    check_lights();
    if (!streq(run, "fresh"))
        samples = 0;
    Rand_state_init(71313);
    check_group(12, 25, DROP_CAT_ARMOR, 82, DROP_QUALITY_NORMAL, samples);
    check_group(15, 18, DROP_CAT_JEWELRY, 142, DROP_QUALITY_GOOD, samples);
    if (samples)
        sample_cloaks(samples);
    puts("PASS affix ranges, dice, lights, group identities and depth weights");
}
