#!/usr/bin/env python3
"""Exercise production pickup previews and question focus using built SDL objects."""
from pathlib import Path
import os
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/pickup-destination-preview"

HARNESS = r'''
#include "angband.h"
#include <assert.h>
#include "sdl/ui/sdl-question-menu.c"
static object_type test_dropped;

static bool test_drop_objects_near(const object_type* objects, int count,
    int excluded_floor_item)
{
    assert(count == 1 && excluded_floor_item == 1);
    object_copy(&test_dropped, &objects[0]);
    return true;
}

#define drop_objects_near test_drop_objects_near
#include "cmd/item/cmd-item-core.c"
#undef drop_objects_near
#include "ui/question.c"

static object_type held[INVEN_TOTAL];
static object_kind kinds[6];
static maxima limits;
static term test_term;
static u16b test_cave_info[8][256];
static byte test_cave_feat[8][MAX_DUNGEON_WID];
static s16b test_cave_objects[8][MAX_DUNGEON_WID];
static s16b test_cave_monsters[8][MAX_DUNGEON_WID];
static int skeleton_searches, chest_opens;
void __wrap_do_cmd_search_skeleton(int y, int x, s16b o_idx)
{
    assert(y==p_ptr->py && x==p_ptr->px && o_idx==1);
    skeleton_searches++; o_list[o_idx].pval=0;
}
bool __wrap_do_cmd_open_chest(int y, int x, s16b o_idx)
{
    assert(y==p_ptr->py && x==p_ptr->px && o_idx==1);
    chest_opens++; o_list[o_idx].pval=0; return true;
}
static floor_context_action pack_action = {
    .kind = FLOOR_CONTEXT_ACTION_PACK, .key = 'g', .label = "Pack", .attr = TERM_L_BLUE
};
static floor_context_action harness_action = {
    .kind = FLOOR_CONTEXT_ACTION_HARNESS, .key = 'h', .label = "Harness", .attr = TERM_L_BLUE
};
static floor_context_action quiver_action = {
    .kind = FLOOR_CONTEXT_ACTION_QUIVER, .key = 'v', .label = "Quiver", .attr = TERM_L_BLUE
};

static object_type item(int kind, int number, int storage, int volume)
{
    object_type obj = {0};
    obj.k_idx = kind;
    obj.tval = kinds[kind].tval;
    obj.sval = kinds[kind].sval;
    obj.number = number;
    obj.storage = storage;
    obj.volume = volume;
    obj.pickup_slot = -1;
    obj.ident = IDENT_KNOWN;
    return obj;
}

static void clear_items(void)
{
    memset(held, 0, sizeof(held));
    player_carried_extra_reset_store();
    player_quiver_reset_store();
    memset(p_ptr->active_ability, 0, sizeof(p_ptr->active_ability));
}

static void check_localized_pickup(const object_type* incoming,
    const char* destination, const char* pack, const char* empty)
{
    floor_context_action actions[FLOOR_CONTEXT_MAX_ACTIONS];
    pickup_destination_preview preview = {0};
    bool arrows = incoming->tval == TV_ARROW;
    o_list[1] = *incoming;
    o_list[1].iy = p_ptr->py;
    o_list[1].ix = p_ptr->px;
    int count = floor_context_collect_item_actions(-1, false, false,
        actions, N_ELEMENTS(actions));
    for (int i = 0; i < count; ++i) {
        floor_context_action* action = &actions[i];
        if (!floor_context_is_pickup_destination(action->kind)) continue;
        bool is_pack = action->kind == FLOOR_CONTEXT_ACTION_PACK;
        const char* name = is_pack ? pack : destination;
        assert(streq(action->label, is_pack ? "Pack" : arrows ? "Quiver" : "Harness"));
        assert(action->key == (is_pack ? 'g' : arrows ? 'v' : 'h'));
        assert(action->token[0] == action->key && action->token[1] == ' ');
        assert(streq(action->token + 2, name));
        int row = floor_context_pickup_preview_destination(&preview, action, incoming);
        assert(prefix(preview.labels[row], name));
        if (arrows && is_pack) {
            const char* summary = strchr(preview.labels[row], '\n');
            assert(summary && strstr(summary, "0") && !strstr(summary, "Pack"));
            assert(strstr(summary, streq(ui_language(), "uk") ? "стріл" : "стрел"));
        }
        assert(streq(preview.labels[row + 1], empty));
        assert(preview.options[row + 1].disabled);
    }
    assert(preview.count == 4);
    assert(preview.actions[0] != preview.actions[2]);
}

static void check_localized_exchange(const char* harness, const char* pack)
{
    const char* key = "You move %s to your %s and %s to your %s.";
    const char* translated = ui_message_text(key);
    assert(!streq(key, translated) && !streq(ui_text(key), translated));
    for (int mode = 0; mode < 3; ++mode) {
        /* Partial stack, whole stack, and whole equipped item. */
        int slot = mode == 2 ? INVEN_WIELD : 1;
        clear_items();
        held[0] = item(2, mode == 0 ? 2 : 1, OBJECT_STORAGE_PACK, 4);
        /* Vary the count so the log does not collapse repeated exchanges. */
        held[slot] = item(2, mode + 1, OBJECT_STORAGE_HARNESS, 3);
        held[slot].att = 1;
        p_ptr->inven_cnt = mode == 2 ? 1 : 2;
        p_ptr->equip_cnt = mode == 2 ? 1 : 0;
        object_type moved = item(2, 1, OBJECT_STORAGE_HARNESS, 4);
        char incoming[120], outgoing[120], expected[512];
        object_desc(incoming, sizeof(incoming), &moved, true, 3);
        object_desc(outgoing, sizeof(outgoing), &held[slot], true, 3);
        strnfmt(expected, sizeof(expected), translated, incoming, harness, outgoing, pack);
        character_generated = true;
        assert(do_cmd_move_item_to_storage_exchange(0, OBJECT_STORAGE_HARNESS, slot, 1));
        character_generated = false;
        assert(streq(message_str(0), expected));
    }
}

static void render_preview(pickup_destination_preview* preview, int width,
    int height, const char* path)
{
    int scroll = 0;
    sdl_question_menu_layout_info layout;
    assert(SDL_SetWindowSize(g_state.window, width, height));
    g_pane_rects[PANE_DESCRIPTION] = (SDL_Rect){0, 0, width, height};
    sdl_sync_palette();
    g_state.system_scale = 1.0f;
    config.aux_view_font_size = 20;
    ui_question_show("Pick up where?", "Choose where to put 12 arrows.",
        preview->options, preview->icons, preview->count, -1, -1, 3,
        &scroll, true, NULL, 0, false, UI_QUESTION_INTERFACE, 0);
    assert(sdl_question_menu_layout(&layout));
    assert(layout.panel.x >= 0 && layout.panel.y >= 0);
    assert(layout.panel.x + layout.panel.w <= width + 1);
    assert(layout.panel.y + layout.panel.h <= height + 1);
    int hit = 99;
    bool in_panel = false;
    assert(!sdl_question_menu_choice_at(layout.rows[1].x + layout.rows[1].w / 2,
        layout.rows[1].y + layout.rows[1].h / 2, &hit, &in_panel));
    assert(in_panel && hit == -1);
    SDL_SetRenderDrawColor(g_state.renderer, 15, 17, 20, 255);
    assert(SDL_RenderClear(g_state.renderer));
    sdl_question_menu_render();
    SDL_Surface* surface = SDL_RenderReadPixels(g_state.renderer, NULL);
    assert(surface);
    assert(SDL_SaveBMP(surface, path));
    SDL_DestroySurface(surface);
}

@EXCHANGE_FILTER@

int main(void)
{
    pickup_destination_preview preview = {0};
    object_type arrows;
    object_type dagger;
    int heading;
    int scroll = 0;
    setbuf(stdout, NULL);
    log_set_level(LOG_WARN);
    assert(messages_init() == 0);
    assert(quarks_init() == 0);
    inventory = held;
    k_info = kinds;
    z_info = &limits;
    limits.k_max = N_ELEMENTS(kinds);
    k_name = "\0& Arrow~\0& Dagger~\0& Cloak~\0& Skeleton~\0& Chest~\0";
    kinds[1].name = 1; kinds[1].tval = TV_ARROW;
    kinds[2].name = 10; kinds[2].tval = TV_SWORD; kinds[2].sval = SV_DAGGER;
    kinds[3].name = 20; kinds[3].tval = TV_CLOAK;
    kinds[4].name = 29; kinds[4].tval = TV_SKELETON; kinds[4].sval = SV_SKELETON_ORC;
    kinds[5].name = 41; kinds[5].tval = TV_CHEST;
    for (int i = 1; i < 6; i++) kinds[i].aware = true;
    arrows = item(1, 12, OBJECT_STORAGE_PACK, 12);
    dagger = item(2, 1, OBJECT_STORAGE_HARNESS, 10);

    clear_items();
    held[0] = arrows;
    held[1] = item(3, 1, OBJECT_STORAGE_PACK, 50);
    held[INVEN_OUTER] = item(3, 1, OBJECT_STORAGE_PACK, 70);
    heading = floor_context_pickup_preview_destination(&preview, &pack_action, &arrows);
    assert(heading == 0 && preview.count == 2);
    assert(strstr(preview.labels[0], "6.2/26.0 qt") != NULL);
    assert(strstr(preview.labels[0], "19.8 free") != NULL);
    assert(strstr(preview.labels[0], "12 arrows in Pack") != NULL);
    assert(preview.icons[1] == &held[0]);
    p_ptr->active_ability[S_WIL][WIL_CON] = true;
    memset(&preview, 0, sizeof(preview));
    floor_context_pickup_preview_destination(&preview, &pack_action, &arrows);
    assert(strstr(preview.labels[0], "6.2/32.0 qt") != NULL);
    puts("PASS: Pack capacity includes other items, excludes worn apparel, and honors Constitution.");

    clear_items();
    object_type stored_arrows = item(1, 7, OBJECT_STORAGE_PACK, 12);
    assert(player_quiver_absorb_arrow(&stored_arrows) == 7);
    held[INVEN_QUIVER1] = item(1, 3, OBJECT_STORAGE_PACK, 12);
    held[INVEN_QUIVER1].pickup_slot = INVEN_QUIVER1;
    memset(&preview, 0, sizeof(preview));
    floor_context_pickup_preview_destination(&preview, &quiver_action, &arrows);
    assert(preview.count == 3);
    assert(strstr(preview.labels[0], "10/48 arrows (38 free)") != NULL);
    assert(preview.icons[1] == &held[INVEN_QUIVER1]);
    puts("PASS: Quiver lists mixed store and transient legacy slot.");

    clear_items();
    held[INVEN_WIELD] = dagger;
    object_type extra = item(2, 2, OBJECT_STORAGE_HARNESS, 10);
    assert(player_carried_extra_load(&extra));
    p_ptr->active_ability[S_PER][PER_GRA] = true;
    memset(&preview, 0, sizeof(preview));
    floor_context_pickup_preview_destination(&preview, &harness_action, &dagger);
    assert(preview.count == 3);
    assert(strstr(preview.labels[0], "3.0/27.0 qt") != NULL);
    assert(preview.icons[1] == &held[INVEN_WIELD]);
    assert(preview.icons[2] == player_carried_extra_entry_at(0));
    heading = floor_context_pickup_preview_destination(&preview, &pack_action, &dagger);
    assert(heading == 3 && preview.count == 5);
    assert(strcmp(preview.labels[4], "Empty") == 0);
    assert(ui_question_next_enabled(preview.options, preview.count, 0, 1) == 3);
    assert(ui_question_next_enabled(preview.options, preview.count, 3, 1) == 0);
    assert(ui_question_next_enabled(preview.options, preview.count, 0, -1) == 3);

    assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS));
    assert(TTF_Init());
    sdl_config_set_defaults(&config);
    g_state.window = SDL_CreateWindow("Pickup preview check", 800, 600, SDL_WINDOW_HIDDEN);
    assert(g_state.window);
    g_state.renderer = SDL_CreateRenderer(g_state.window, NULL);
    assert(g_state.renderer);
    g_pane_rects[PANE_DESCRIPTION] = (SDL_Rect){0, 0, 800, 600};
    assert(term_init(&test_term, 80, 24, 256) == 0);
    Term_activate(&test_term);
    angband_term[0] = &test_term;
    ui_question_show("Pick up where?", "Choose where to put a dagger.",
        preview.options, preview.icons, preview.count, -1, -1, heading,
        &scroll, true, NULL, 0, false, UI_QUESTION_INTERFACE, 0);
    assert(g_question_menu.count == preview.count);
    for (int i = 0; i < preview.count; i++)
    {
        assert(g_question_menu.entries[i].choice == (preview.options[i].disabled ? -1 : i));
        assert(g_question_menu.entries[i].text_attr == preview.options[i].attr);
    }
    puts("PASS: Equipped/extra Harness contents, Grace, empty Pack, and heading-only focus.");

    const char* keys[] = {"g", "h", "2\r", "8\r", "\033"};
    const int expected[] = {3, 0, 3, 3, -1};
    for (int i = 0; i < 5; i++)
    {
        Term_flush();
        inkey_next_set(keys[i]);
        assert(ui_question_ask_aux("Pick up where?", "Choose destination.",
            preview.options, preview.icons, preview.count, -1, -1, 0,
            false, NULL, 0, false, NULL, UI_QUESTION_INTERFACE, NULL) == expected[i]);
        inkey_next_set(NULL);
    }
    puts("PASS: Direct keys, up/down plus Enter, and Escape return correct heading/cancel values.");

    clear_items();
    held[0] = arrows;
    held[1] = item(3, 1, OBJECT_STORAGE_PACK, 50);
    object_type first = item(1, 7, OBJECT_STORAGE_PACK, 12);
    assert(player_quiver_absorb_arrow(&first) == 7);
    held[INVEN_QUIVER1] = item(1, 3, OBJECT_STORAGE_PACK, 12);
    held[INVEN_QUIVER1].pickup_slot = INVEN_QUIVER1;
    memset(&preview, 0, sizeof(preview));
    floor_context_pickup_preview_destination(&preview, &quiver_action, &arrows);
    floor_context_pickup_preview_destination(&preview, &pack_action, &arrows);
    render_preview(&preview, 1100, 650, "scripts/output/pickup-destination-preview/landscape.bmp");
    render_preview(&preview, 480, 800, "scripts/output/pickup-destination-preview/portrait.bmp");
    puts("PASS: Portrait and landscape production overlays rendered within window bounds.");

    clear_items();
    memset(&preview, 0, sizeof(preview));
    floor_context_pickup_preview_destination(&preview, &quiver_action, &arrows);
    assert(strcmp(preview.labels[1], "No arrows") == 0);
    floor_context_pickup_preview_destination(&preview, &pack_action, &arrows);
    assert(strcmp(preview.labels[3], "No arrows") == 0);
    assert(strstr(preview.labels[2], "0 arrows in Pack") != NULL);
    for (int i = 0; i < PICKUP_PREVIEW_STACKS + 3; i++)
        assert(player_carried_extra_load(&dagger));
    memset(&preview, 0, sizeof(preview));
    floor_context_pickup_preview_destination(&preview, &harness_action, &dagger);
    assert(preview.count == PICKUP_PREVIEW_STACKS + 2);
    assert(strcmp(preview.labels[preview.count - 1], "3 more stacks") == 0);
    floor_context_pickup_preview_destination(&preview, &pack_action, &dagger);
    assert(preview.count <= PICKUP_PREVIEW_ROWS);
    puts("PASS: Empty arrow destinations and explicit bounded overflow rows.");

    clear_items();
    memset(&test_dropped, 0, sizeof(test_dropped));
    held[INVEN_ARM] = item(3, 1, OBJECT_STORAGE_HARNESS, 70);
    held[0] = item(3, 1, OBJECT_STORAGE_HARNESS, 70);
    p_ptr->equip_cnt = 1;
    p_ptr->inven_cnt = 1;
    int replaced_slot = INVEN_ARM;
    object_type replaced_item = held[replaced_slot];
    wield_replacements plan = { &replaced_slot, &replaced_item, 1 };
    assert(commit_floor_wield_replacements(&plan, -1));
    assert(!held[INVEN_ARM].k_idx);
    assert(held[0].k_idx && held[0].number == 1);
    assert(test_dropped.k_idx && test_dropped.number == 1);
    assert(test_dropped.storage == OBJECT_STORAGE_HARNESS);
    puts("PASS: Equipped Harness replacement drops one copy without merging it back into Harness.");

    /* Both pools are full: moving one 0.4 qt dagger out of the Pack
     * must free space for the outgoing 0.3 qt dagger. */
    clear_items();
    kinds[2].flags4 |= TR4_HARNESS_STOWABLE;
    held[0] = item(2, 4, OBJECT_STORAGE_PACK, 4);
    held[1] = item(3, 1, OBJECT_STORAGE_PACK, 244);
    held[2] = item(2, 1, OBJECT_STORAGE_HARNESS, 3);
    held[3] = item(3, 1, OBJECT_STORAGE_HARNESS, 206);
    p_ptr->inven_cnt = 4;
    p_ptr->equip_cnt = 0;
    assert(inventory_limit_storage_exchange_possible(&held[0], &held[2]) == false);
    assert(storage_exchange_max_incoming_quantity(&held[0], &held[2]) == 1);
    assert(do_cmd_move_item_to_storage_exchange(0, OBJECT_STORAGE_HARNESS, 2, 1));
    int pack_daggers = 0, harness_daggers = 0;
    for (int i = 0; i < player_pack_entry_count(); ++i) {
        object_type* obj = player_pack_entry_at(i);
        if (obj->tval != TV_SWORD) continue;
        if (obj->storage == OBJECT_STORAGE_PACK) pack_daggers += obj->number;
        if (obj->storage == OBJECT_STORAGE_HARNESS) harness_daggers += obj->number;
    }
    assert(pack_daggers == 4 && harness_daggers == 1);
    puts("PASS: Partial exchange between full pools preserves all five daggers.");

    clear_items();
    held[0] = item(2, 1, OBJECT_STORAGE_PACK, 4);
    held[1] = item(3, 1, OBJECT_STORAGE_PACK, 256);
    held[2] = item(3, 1, OBJECT_STORAGE_HARNESS, 206);
    held[INVEN_WIELD] = item(2, 1, OBJECT_STORAGE_HARNESS, 3);
    p_ptr->inven_cnt = 3;
    p_ptr->equip_cnt = 1;
    assert(do_cmd_move_item_to_storage_exchange(0, OBJECT_STORAGE_HARNESS,
        INVEN_WIELD, 1));
    assert(!held[INVEN_WIELD].k_idx);
    pack_daggers = harness_daggers = 0;
    for (int i = 0; i < player_pack_entry_count(); ++i) {
        object_type* obj = player_pack_entry_at(i);
        if (obj->tval != TV_SWORD) continue;
        if (obj->storage == OBJECT_STORAGE_PACK) pack_daggers += obj->number;
        if (obj->storage == OBJECT_STORAGE_HARNESS) harness_daggers += obj->number;
    }
    assert(pack_daggers == 1 && harness_daggers == 1);
    puts("PASS: Whole exchange stows the equipped outgoing weapon in the Pack.");

    /* A one-item preview is insufficient when the return item needs the
     * room freed by two incoming items. */
    clear_items();
    held[0] = item(2, 4, OBJECT_STORAGE_PACK, 4);
    held[1] = item(3, 1, OBJECT_STORAGE_PACK, 244);
    held[2] = item(2, 1, OBJECT_STORAGE_HARNESS, 7);
    held[3] = item(3, 1, OBJECT_STORAGE_HARNESS, 202);
    p_ptr->inven_cnt = 4;
    p_ptr->equip_cnt = 0;
    assert(!inventory_limit_storage_exchange_quantity_possible(&held[0], &held[2], 1));
    assert(inventory_limit_storage_exchange_quantity_possible(&held[0], &held[2], 2));
    assert(storage_exchange_max_incoming_quantity(&held[0], &held[2]) == 2);
    supply_menu_request exchange_request = {0};
    exchange_request.storage_exchange_incoming = &held[0];
    exchange_request.storage_exchange_partial = true;
    assert(inventory_storage_exchange_possible(&exchange_request, &held[2]));
    exchange_request.storage_exchange_partial = false;
    assert(!inventory_storage_exchange_possible(&exchange_request, &held[2]));
    assert(do_cmd_move_item_to_storage_exchange(0, OBJECT_STORAGE_HARNESS, 2, 2));
    puts("PASS: Exchange can require moving two items to free enough source space.");

    clear_items();
    held[0] = item(2, 4, OBJECT_STORAGE_PACK, 4);
    held[1] = item(3, 1, OBJECT_STORAGE_PACK, 244);
    held[2] = item(3, 1, OBJECT_STORAGE_HARNESS, 206);
    held[INVEN_WIELD] = item(2, 1, OBJECT_STORAGE_HARNESS, 3);
    held[INVEN_WIELD].att = 1; /* Keep the returned weapon distinguishable. */
    p_ptr->inven_cnt = 3;
    p_ptr->equip_cnt = 1;
    assert(do_cmd_move_item_to_storage_exchange(0, OBJECT_STORAGE_HARNESS,
        INVEN_WIELD, 1));
    assert(!held[INVEN_WIELD].k_idx);
    pack_daggers = harness_daggers = 0;
    for (int i = 0; i < player_pack_entry_count(); ++i) {
        object_type* obj = player_pack_entry_at(i);
        if (obj->tval != TV_SWORD) continue;
        if (obj->storage == OBJECT_STORAGE_PACK) pack_daggers += obj->number;
        if (obj->storage == OBJECT_STORAGE_HARNESS) harness_daggers += obj->number;
    }
    assert(pack_daggers == 4 && harness_daggers == 1);
    puts("PASS: Partial equipped exchange between full pools preserves every weapon.");

    /* An inactive reserved weapon and an active one must both be storable
     * without first taking it off (or briefly granting free Pack access). */
    for (int mode = 0; mode < 2; mode++) {
        clear_items();
        player_pack_action_reset();
        p_ptr->active_weapon_mode = mode == 0
            ? PLAYER_ACTIVE_WEAPON_MELEE : PLAYER_ACTIVE_WEAPON_RANGED_1;
        held[INVEN_WIELD] = item(2, 2, OBJECT_STORAGE_HARNESS, 4);
        p_ptr->inven_cnt = 0;
        p_ptr->equip_cnt = 1;
        assert(do_cmd_move_item_to_storage(INVEN_WIELD, OBJECT_STORAGE_PACK));
        assert(player_pack_action_pending() && p_ptr->energy_use == 100);
        assert(held[INVEN_WIELD].number == 2);
        character_generated = true;
        int previous_messages = message_num();
        bool stored_message = false, wielded_message = false;
        player_pack_action_process();
        assert(player_pack_action_pending() && held[INVEN_WIELD].number == 2);
        player_pack_action_process();
        assert(!player_pack_action_pending() && !held[INVEN_WIELD].k_idx);
        character_generated = false;
        for (int age = 0; age < message_num() - previous_messages; ++age) {
            const char* text = message_str(age);
            if (strstr(text, "You stored ")) stored_message = true;
            if (strstr(text, "You were wielding ")) wielded_message = true;
        }
        assert(mode == 0 ? wielded_message : stored_message);
        assert(mode == 0 ? !stored_message : !wielded_message);
        assert(p_ptr->equip_cnt == 0);
        int stored = 0;
        for (int i = 0; i < player_pack_entry_count(); i++) {
            object_type* obj = player_pack_entry_at(i);
            assert(obj->storage == OBJECT_STORAGE_PACK);
            assert(obj->pickup_slot == -1);
            stored += obj->number;
        }
        assert(stored == 2);
    }
    puts("PASS: Active and inactive reserved weapons store exactly once after three Pack turns.");

    clear_items();
    player_pack_action_reset();
    held[INVEN_BELT] = item(2, 1, OBJECT_STORAGE_HARNESS, 4);
    p_ptr->equip_cnt = 1;
    p_ptr->inven_cnt = 0;
    assert(do_cmd_move_item_to_storage(INVEN_BELT, OBJECT_STORAGE_PACK));
    player_pack_action_cancel();
    assert(held[INVEN_BELT].number == 1 && !player_pack_action_pending());
    held[INVEN_BELT].ident |= IDENT_CURSED;
    assert(!do_cmd_move_item_to_storage(INVEN_BELT, OBJECT_STORAGE_PACK));
    assert(held[INVEN_BELT].number == 1 && !player_pack_action_pending());
    held[INVEN_BELT].ident &= ~IDENT_CURSED;
    held[0] = item(3, 1, OBJECT_STORAGE_PACK, 260);
    p_ptr->inven_cnt = 1;
    assert(!do_cmd_move_item_to_storage(INVEN_BELT, OBJECT_STORAGE_PACK));
    assert(held[INVEN_BELT].number == 1 && !player_pack_action_pending());
    puts("PASS: Cancel, cursed Belt, and full Pack leave the equipped item in place.");

    /* Cursed worn Pack apparel must be rejected before paying for Pack
     * access. A permitted removal still defers and cannot uncurse on cancel. */
    clear_items(); player_pack_action_reset();
    held[INVEN_OUTER]=item(3,1,OBJECT_STORAGE_PACK,50);
    held[INVEN_OUTER].ident |= IDENT_CURSED;
    p_ptr->equip_cnt=1; p_ptr->inven_cnt=0; p_ptr->energy_use=0;
    do_cmd_takeoff(&held[INVEN_OUTER],INVEN_OUTER);
    assert(p_ptr->energy_use==0 && !player_pack_action_pending());
    assert(held[INVEN_OUTER].k_idx && cursed_p(&held[INVEN_OUTER]));
    do_cmd_use_item_by_index(INVEN_OUTER);
    assert(p_ptr->energy_use==0 && !player_pack_action_pending());
    assert(held[INVEN_OUTER].k_idx && cursed_p(&held[INVEN_OUTER]));

    p_ptr->active_ability[S_WIL][WIL_CURSE_BREAKING]=true;
    do_cmd_use_item_by_index(INVEN_OUTER);
    assert(p_ptr->energy_use==100 && player_pack_action_turns_left()==2);
    player_pack_action_cancel();
    assert(cursed_p(&held[INVEN_OUTER]));
    held[INVEN_OUTER].ident &= ~IDENT_CURSED;
    p_ptr->active_ability[S_WIL][WIL_CURSE_BREAKING]=false;
    p_ptr->energy_use=0;
    do_cmd_use_item_by_index(INVEN_OUTER);
    assert(p_ptr->energy_use==100 && player_pack_action_turns_left()==2);
    player_pack_action_cancel();
    assert(held[INVEN_OUTER].k_idx);
    puts("PASS: Cursed apparel removal rejects for free; permitted Pack removals retain their delay and cancellation preserves the curse.");

    /* Floor-use actions reach their command immediately, even for kinds whose
     * default carried storage is the Pack. Actual Pack pickups still defer. */
    object_type floor_items[2] = {0};
    o_list=floor_items; o_max=2;
    clear_items(); player_pack_action_reset();
    p_ptr->py=p_ptr->px=3;
    for (int kind=4; kind<=5; kind++) {
        floor_items[1]=item(kind,1,OBJECT_STORAGE_PACK,130);
        floor_items[1].iy=p_ptr->py; floor_items[1].ix=p_ptr->px;
        floor_items[1].pval=kind==4?1:-1;
        p_ptr->energy_use=0;
        do_cmd_use_item_by_index(-1);
        assert(!player_pack_action_pending() && p_ptr->energy_use==100);
        assert(floor_items[1].pval==0);
    }
    assert(skeleton_searches==1 && chest_opens==1);
    floor_items[1]=item(1,12,OBJECT_STORAGE_PACK,12);
    assert(player_pack_action_start(PLAYER_PACK_ACTION_PICKUP,-1,0,false,&floor_items[1]));
    assert(player_pack_action_pending() && player_pack_action_turns_left()==2);
    player_pack_action_cancel();
    floor_items[1]=dagger;
    assert(player_pack_action_start_forced(PLAYER_PACK_ACTION_PICKUP,-1,
        OBJECT_STORAGE_PACK,false,&floor_items[1]));
    assert(player_pack_action_pending() && player_pack_action_turns_left()==2);
    player_pack_action_cancel();
    held[0]=item(3,1,OBJECT_STORAGE_PACK,50);
    assert(player_pack_action_start(PLAYER_PACK_ACTION_USE_ITEM,0,0,false,&held[0]));
    player_pack_action_cancel();
    puts("PASS: Floor skeleton/chest use takes one turn; Pack use and both default/explicit Pack pickups keep three turns.");

    /* Space goes through alter/interact-here before the destination chooser.
     * Cancelling that chooser must not inherit alter's default turn cost. */
    clear_items(); player_pack_action_reset();
    kinds[2].flags4 |= TR4_HARNESS_STOWABLE;
    floor_items[1]=dagger;
    floor_items[1].iy=p_ptr->py; floor_items[1].ix=p_ptr->px;
    cave_info=test_cave_info; cave_feat=test_cave_feat;
    cave_o_idx=test_cave_objects; cave_m_idx=test_cave_monsters;
    p_ptr->cur_map_hgt=p_ptr->cur_map_wid=8;
    cave_o_idx[p_ptr->py][p_ptr->px]=1;
    cave_feat[p_ptr->py][p_ptr->px]=FEAT_FLOOR;
    cave_info[p_ptr->py][p_ptr->px]=CAVE_MARK | CAVE_SEEN;
    p_ptr->command_dir=5;
    p_ptr->energy_use=0;
    p_ptr->update=p_ptr->notice=p_ptr->redraw=p_ptr->window=0;
    assert(floor_context_first_item_and_count(NULL)==1);
    Term_flush(); inkey_next_set("\033");
    do_cmd_alter();
    inkey_next_set(NULL);
    assert(p_ptr->energy_use==0 && !player_pack_action_pending());
    assert(floor_items[1].number==1 && !held[0].k_idx);
    puts("PASS: Cancelling interact-here pickup spends no turn and keeps the floor item.");

    ANGBAND_DIR_HELP = "lib/help";
    clear_items();
    ui_set_language("uk");
    log_set_language("bg");
    check_localized_pickup(&arrows, "Сагайдак", "Рюкзак", "Немає стріл");
    check_localized_pickup(&dagger, "Перев’язь", "Рюкзак", "Порожньо");
    check_localized_exchange("Боен колан", "Раница");
    clear_items();
    ui_set_language("bg");
    log_set_language("uk");
    check_localized_pickup(&arrows, "Колчан", "Раница", "Няма стрели");
    check_localized_pickup(&dagger, "Боен колан", "Раница", "Празно");
    check_localized_exchange("Перев’язь", "Рюкзак");
    puts("PASS: Ukrainian and Bulgarian pickup previews and independent exchange logs.");

    return 0;
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    # externs.h has no include guard; the SDL private header already loads it.
    harness = HARNESS
    knowledge = (ROOT / "src/cmd/ui/cmd-ui-knowledge.c").read_text(encoding="utf-8")
    start = knowledge.index("static bool inventory_storage_exchange_possible(")
    end = knowledge.index("static bool inventory_storage_exchange_object_allowed(", start)
    harness = harness.replace("@EXCHANGE_FILTER@", knowledge[start:end])
    for path in ("cmd/item/cmd-item-core.c", "ui/question.c"):
        code = (ROOT / "src" / path).read_text(encoding="utf-8")
        code = code.replace('#include "externs.h"', '')
        harness = harness.replace(f'#include "{path}"', code)
    source.write_text(harness, encoding="utf-8")
    cmake_dir = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake_dir / "objects1.rsp").read_text())
    exclude = ("/src/main.c.obj", "/src/cmd/item/cmd-item-core.c.obj",
               "/src/ui/question.c.obj", "/src/sdl/ui/sdl-question-menu.c.obj")
    response = OUT / "objects.rsp"
    response.write_text("\n".join('"' + p + '"' for p in objects
                                  if not p.endswith(exclude)), encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *[str(BUILD / "_deps" / name) for name in
          ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")],
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    env["SDL_VIDEO_DRIVER"] = "dummy"
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    env["SDL_RENDER_DRIVER"] = "software"
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17",
        "-O0", "-g", "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source),
        "@" + str(response), "@CMakeFiles/sil-more.dir/linkLibs.rsp",
        "-Wl,--wrap=do_cmd_search_skeleton", "-Wl,--wrap=do_cmd_open_chest",
        "-o", str(exe)], cwd=BUILD, env=env, check=True)
    subprocess.run([str(exe)], cwd=ROOT, env=env, check=True, timeout=30)


if __name__ == "__main__":
    main()
