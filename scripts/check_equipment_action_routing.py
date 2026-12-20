#!/usr/bin/env python3
"""Exercise production inventory actions and Quick Throw using built SDL objects."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/equipment-action-routing"

HARNESS = r'''
#include "cmd/ui/cmd-ui-knowledge.c"
#include <assert.h>

static object_type held[INVEN_TOTAL];
static object_kind kinds[6];
static maxima limits;
static int active_calls, wield_slot_seen, storage_seen, storage_item_seen, use_calls;
static int item_seen, menu_result = -1, expected_icon;
static int combat_rows, pack_rows, belt_rows, harness_rows, combo_rows;
static bool select_combo, simulate_wield;
static bool pack_disabled, belt_disabled;
static character_profile characters[1];
static player_race race;
static bool confirmation;
static char last_prompt[1024];
static cptr item_label = "test item";
static int shown_count, described_quantity;
extern bool test_choose_active_item(int item, int* chosen_item, int* action,
    int* shield_item);
extern bool test_apply_active_item(int item);
void __wrap_calc_bonuses_for_preview(void) {}
void __wrap_update_stuff(void) {}
bool __wrap_do_cmd_active_item(int item)
{ active_calls++; item_seen = item; return confirmation; }

void __wrap_do_cmd_toggle_active_weapon(void) { active_calls++; }
bool __wrap_do_cmd_wield_to_slot(object_type* obj, int item, int slot)
{
    assert(obj == &held[item]);
    wield_slot_seen = slot;
    if (simulate_wield) {
        object_copy(&held[slot], obj);
        object_wipe(obj);
        p_ptr->energy_use = 100;
    }
    return true;
}
bool __wrap_do_cmd_move_item_to_storage(int item, byte storage)
{ storage_item_seen = item; storage_seen = storage; return true; }
void __wrap_do_cmd_use_item_by_index(int item)
{ assert(item == 0); use_calls++; }
bool __wrap_get_check(cptr prompt)
{
    SDL_strlcpy(last_prompt, prompt, sizeof(last_prompt));
    return confirmation;
}
bool __wrap_player_pack_item_action_blocked(const object_type* obj)
{ (void)obj; return false; }
void __wrap_object_desc(char* buf, size_t size, const object_type* obj,
    int pref, int mode)
{
    (void)mode;
    described_quantity = obj ? obj->number : 0;
    shown_count = pref ? described_quantity : 0;
    SDL_strlcpy(buf, item_label, size);
}
int __wrap_ui_question_ask_objects_with_help(cptr title, cptr desc,
    const ui_question_option* options, const object_type* const icons[],
    int count, int y, int x, int def)
{
    (void)title; (void)desc; (void)y; (void)x; (void)def;
    bool submenu = streq(options[0].label, "Back to categories");
    combat_rows = combo_rows = 0;
    if (!submenu) {
        pack_rows = belt_rows = harness_rows = 0;
        pack_disabled = belt_disabled = false;
    }
    int combo_index = -1;
    for (int i = 0; i < count; i++) {
        if (submenu && i == 0) continue;
        if (strstr(options[i].label, "Store in Pack")) {
            pack_rows++; pack_disabled = options[i].disabled;
        } else if (strstr(options[i].label, "Equip on Belt")) {
            belt_rows++; belt_disabled = options[i].disabled;
        } else if (strstr(options[i].label, "Harness")) {
            harness_rows++;
        } else {
            combat_rows++;
            assert(icons[i] && icons[i]->k_idx == expected_icon);
            if (strstr(options[i].label, " + ")) {
                combo_rows++;
                if (combo_index < 0) combo_index = i;
            }
        }
    }
    return select_combo ? combo_index
        : (submenu && menu_result >= 0 ? menu_result + 1 : menu_result);
}

static void reset_calls(void)
{
    active_calls = use_calls = 0;
    wield_slot_seen = storage_seen = storage_item_seen = -1;
    confirmation = true;
    item_seen = -1;
}

static void set_item(int slot, int kind)
{
    memset(&held[slot], 0, sizeof(held[slot]));
    held[slot].k_idx = kind;
    held[slot].tval = kinds[kind].tval;
    held[slot].sval = kinds[kind].sval;
    held[slot].number = 1;
    held[slot].storage = OBJECT_STORAGE_HARNESS;
    held[slot].volume = 4;
    held[slot].pickup_slot = -1;
}

static void check_floor_rows(void)
{
    object_type floor[2] = {0};
    object_type fake, *display;
    object_type* previous_floor = o_list;
    s16b previous_max = o_max;
    char label[180];
    byte attr;
    int rows;
    equipment_list_entry entry;

    object_copy(&floor[1], &held[0]);
    o_list = floor;
    o_max = 2;
    equipment_entry_clear(&entry);
    entry.floor_idx = 1;
    for (int show_source = 0; show_source < 2; show_source++) {
        assert(equipment_entry_display_values(&entry, 0, show_source,
            label, sizeof(label), &display, &attr));
        assert(strncmp(label, "-) a) ", 6) == 0 && display == &floor[1]);
    }

    supply_list_entry supply = {0};
    supply.supply_idx = supply.equip_idx = supply.item_idx = -1;
    supply.k_idx = 1;
    supply.floor_idx = 1;
    supply.total = 1;
    knowledge_browser_layout layout = {.entry_rows = 8};
    supply_list_columns cols = {.name_w = 12};
    for (int compact = 0; compact < 2; compact++) {
        layout.entry_rows = compact ? 1 : 8;
        assert(supply_entry_wrapped_values(&layout, &cols, &supply, 0,
            SUPPLY_GROUP_SUPPLY, compact, &fake, label, sizeof(label),
            &display, &attr, &rows));
        assert(strncmp(label, "-) a) ", 6) == 0);
        assert(strstr(label, " [floor]") && display == &floor[1]);
        assert(rows == (compact ? 1 : supply_entry_wrapped_row_count(label, 12)));
    }

    equipment_list_entry entries[4] = {0};
    entries[1].floor_idx = entries[3].floor_idx = 1;
    assert(inventory_browser_carried_entry_count(entries, 4) == 2);
    assert(inventory_browser_carried_entry_count(entries + 1, 1) == 0);
    inventory_browser_section_header(INVENTORY_MENU_GROUP_JEWELRY,
        inventory_browser_carried_entry_count(entries, 4), label, sizeof(label));
    assert(streq(label, "Jewelry Pouch (2)"));
    o_list = previous_floor;
    o_max = previous_max;
    puts("PASS: Floor labels retain both shortcuts in equipment and wrapped supplies; floor finds do not inflate carried counts.");
}

static void check_localized_questions(void)
{
    supply_list_entry preset = {0};
    confirmation = false;
    ANGBAND_DIR_HELP = SDL_getenv("SIL_CONFIRMATION_HELP");
    assert(ANGBAND_DIR_HELP);
    ui_set_language("bg");
    assert(streq(ui_text("Play"), "Надуй"));
    assert(streq(item_confirmation_verb("Play"), "Да надуеш ли"));
    assert(streq(item_confirmation_verb(ui_text("Quiver")), "Да прибереш ли в колчана"));
    assert(streq(item_confirmation_verb("Use"), "Да използваш ли"));
    assert(streq(item_confirmation_verb("Other"), ui_text("Other")));

    jewelry_presets_reset();
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Да сложиш ли комплект бижута № 1? "));
    assert(jewelry_preset_set_name(0, "Злато 50%"));
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Да сложиш ли комплект бижута № 1 („Злато 50%“)? "));

    set_item(0, 4);
    held[0].number = 24;
    assert(!confirm_object_action(ui_text("Pack"), &held[0], false));
    assert(streq(last_prompt, "Да прибереш ли в раницата „test item“? "));
    assert(!confirm_drop_item_amount(&held[0], 21));
    assert(shown_count == 21 && held[0].number == 24);
    assert(!confirm_drop_item_amount(&held[0], 1));
    assert(!shown_count && held[0].number == 24);

    item_set_language("bg");
    held[0].tval = TV_POTION;
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Да изпиеш ли test item? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_FOOD;
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_GEM;
    assert(!confirm_object_action("Use", &held[0], false));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_LIGHT;
    held[0].sval = SV_LIGHT_TORCH;
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Да запалиш ли test item? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_ARROW;
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Да прибереш ли в колчана „test item“? "));
    assert(described_quantity == 24 && held[0].number == 24);
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Да извадиш ли от колчана „test item“? "));
    assert(described_quantity == 24 && held[0].number == 24);
    ui_set_language("it");
    item_set_language("it");
    assert(streq(item_confirmation_verb("Play"), "Vuoi suonare"));
    assert(streq(item_confirmation_verb(ui_text("Pack")), "Vuoi riporre nello zaino"));
    item_label = "Frecce";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vuoi togliere dalla faretra «Frecce»? "));
    assert(described_quantity == 24 && held[0].number == 24);
    held[0].tval = TV_POTION;
    /* The object_desc stub skips the normal catalogue lookup. Supply the
     * actual translated kind so its article table is available, too. */
    char kind_name[128];
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 318));
    item_label = kind_name;
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Vuoi bere una pozione della guarigione? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_FOOD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 381));
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Vuoi mangiare un’erba del sostentamento? "));
    assert(described_quantity == 1 && held[0].number == 24);
    item_set_language("en");
    item_label = "Herb of Sustenance";
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Vuoi mangiare «Herb of Sustenance»? "));
    ui_set_language("pt");
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Quer comer “Herb of Sustenance”? "));
    item_set_language("pt");
    assert(streq(item_confirmation_verb("Play"), "Quer tocar"));
    assert(streq(item_confirmation_verb(ui_text("Pack")), "Quer guardar na mochila"));
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 381));
    item_label = kind_name;
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Quer comer uma erva de sustento? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_POTION;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 318));
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Quer beber uma poção de cura? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_ARROW;
    item_label = "Flechas";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Quer tirar da aljava “Flechas”? "));
    ui_set_language("da");
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vil du tage ‘Flechas’ ud af koggeret? "));
    item_set_language("da");
    item_label = "24 pile";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vil du tage 24 pile ud af koggeret? "));
    assert(!confirm_drop_item_amount(&held[0], 24));
    assert(streq(last_prompt, "Vil du lægge 24 pile fra dig? ") && shown_count == 24);
    held[0].tval = TV_FOOD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 383));
    item_label = kind_name;
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Vil du spise helbredelsens urt? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_STAFF;
    held[0].number = 1;
    item_label = "Stav (eg)";
    assert(!confirm_object_action("Channel", &held[0], false));
    assert(streq(last_prompt, "Vil du overføre ladninger fra staven (eg)? "));
    held[0].tval = TV_SWORD;
    item_label = "Langsværd ‘Orcrist’";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Vil du tage langsværdet ‘Orcrist’ i hånden? "));
    assert(!confirm_object_action(ui_text("Pack"), &held[0], false));
    assert(streq(last_prompt, "Vil du lægge langsværdet ‘Orcrist’ i rygsækken? "));
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Vil du tage smykkesæt 1 (‘Злато 50%’) på? "));
    ui_set_language("nb");
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Vil du ta «Langsværd ‘Orcrist’» i hånden? "));
    item_set_language("nb");
    item_label = "Langsverd «Orcrist»";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Vil du ta langsverdet «Orcrist» i hånden? "));
    assert(!confirm_object_action(ui_text("Pack"), &held[0], false));
    assert(streq(last_prompt, "Vil du legge langsverdet «Orcrist» i ryggsekken? "));
    assert(!confirm_object_action(ui_text("Harness"), &held[0], false));
    assert(streq(last_prompt, "Vil du feste langsverdet «Orcrist» på bærereima? "));
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Vil du ta på smykkesett 1 (Злато 50%)? "));
    held[0].number = 24;
    held[0].tval = TV_FOOD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 383));
    item_label = kind_name;
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Vil du spise helbredelsens urt? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_ARROW;
    item_label = "24 piler";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vil du ta 24 piler ut av pilkoggeret? "));
    assert(!confirm_drop_item_amount(&held[0], 24));
    assert(streq(last_prompt, "Vil du legge fra deg 24 piler? ") && shown_count == 24);
    ui_set_language("sv");
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vill du ta ut ”24 piler” ur pilkogret? "));
    item_set_language("sv");
    item_label = "24 pilar";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vill du ta ut 24 pilar ur pilkogret? "));
    assert(!confirm_drop_item_amount(&held[0], 24));
    assert(streq(last_prompt, "Vill du lägga ner 24 pilar? ") && shown_count == 24);
    held[0].tval = TV_FOOD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 383));
    item_label = kind_name;
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Vill du äta läkeörten? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_SWORD;
    held[0].number = 1;
    item_label = "Långsvärd ”Orcrist”";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Vill du ta långsvärdet ”Orcrist” i handen? "));
    assert(!confirm_object_action(ui_text("Pack"), &held[0], false));
    assert(streq(last_prompt, "Vill du lägga långsvärdet ”Orcrist” i ryggsäcken? "));
    assert(!confirm_object_action(ui_text("Harness"), &held[0], false));
    assert(streq(last_prompt, "Vill du fästa långsvärdet ”Orcrist” på bärremmen? "));
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Vill du ta på dig smyckesuppsättning 1 (”Злато 50%”)? "));
    held[0].tval = TV_ARROW;
    held[0].number = 24;
    item_label = "Flechas";
    item_set_language("pt");
    ui_set_language("nl");
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "‘Flechas’ uit je pijlkoker halen? "));
    item_set_language("nl");
    item_label = "24 pijlen";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "24 pijlen uit je pijlkoker halen? "));
    assert(!confirm_drop_item_amount(&held[0], 24));
    assert(streq(last_prompt, "24 pijlen neerleggen? ") && shown_count == 24);
    held[0].tval = TV_FOOD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 383));
    item_label = kind_name;
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Het geneeskruid eten? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].number = 1;
    held[0].tval = TV_STAFF;
    item_label = "Staf (eikenhout)";
    assert(!confirm_object_action("Channel", &held[0], false));
    assert(streq(last_prompt, "Ladingen overnemen van de staf (eikenhout)? "));
    held[0].tval = TV_SWORD;
    item_label = "Kort zwaard ‘Orcrist’";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Het korte zwaard ‘Orcrist’ ter hand nemen? "));
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Wisselen naar sieradenset 1 (‘Злато 50%’)? "));
    held[0].tval = TV_ARROW;
    held[0].number = 24;
    item_label = "Flechas";
    item_set_language("pt");
    ui_set_language("cs");
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vyjmout z toulce „Flechas“? "));
    item_set_language("cs");
    item_label = "24 šípů";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Vyjmout z toulce 24 šípů? "));
    assert(!confirm_drop_item_amount(&held[0], 24));
    assert(streq(last_prompt, "Odložit 24 šípů? ") && shown_count == 24);
    assert(described_quantity == 24 && held[0].number == 24);
    held[0].tval = TV_FOOD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 383));
    item_label = kind_name;
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Sníst léčivou bylinu? "));
    assert(!confirm_drop_item_amount(&held[0], 1));
    assert(streq(last_prompt, "Odložit léčivou bylinu? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_STAFF;
    held[0].number = 1;
    item_label = "Hůl dřímoty";
    assert(!confirm_object_action("Channel", &held[0], false));
    assert(streq(last_prompt, "Přenést náboje z hole dřímoty? "));
    assert(!confirm_object_action("Use", &held[0], false));
    assert(streq(last_prompt, "Použít hůl dřímoty? "));
    held[0].tval = TV_SWORD;
    item_label = "Dýka souhry";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Vzít do ruky dýku souhry? "));
    held[0].tval = TV_ARROW;
    held[0].number = 24;
    item_label = "Flechas";
    item_set_language("pt");
    ui_set_language("pl");
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Wyjąć z kołczanu „Flechas”? "));
    item_set_language("pl");
    item_label = "24 strzały";
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Wyjąć z kołczanu 24 strzały? "));
    assert(described_quantity == 24 && held[0].number == 24);
    held[0].tval = TV_POTION;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 318));
    item_label = kind_name;
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Wypić miksturę leczniczą? "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_GEM;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 202));
    assert(!confirm_object_action("Use", &held[0], false));
    assert(streq(last_prompt, "Użyć klejnotu samopoznania? "));
    held[0].tval = TV_SWORD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 64));
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Wziąć do ręki długi miecz? "));
    held[0].tval = TV_FOOD;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 381));
    assert(!confirm_object_action("Eat", &held[0], false));
    assert(streq(last_prompt, "Zjeść zioło sytości? "));
    assert(described_quantity == 1 && held[0].number == 24);
    item_label = "24 strzały";
    assert(!confirm_object_action(ui_text("Pack"), &held[0], false));
    assert(streq(last_prompt, "Schować do plecaka 24 strzały? "));
    assert(described_quantity == 24 && held[0].number == 24);
    ui_set_language("tr");
    char chances[128];
    strnfmt(chances, sizeof(chances), ui_text("Lockpick: %d%% (jam: %d%%)"), 75, 4);
    assert(strstr(chances, "%75") && strstr(chances, "%4"));
    assert(!confirm_object_action(ui_text("Pack"), &held[0], false));
    assert(streq(last_prompt, "Sırt çantana koymak istiyor musun? (24 strzały) "));
    assert(described_quantity == 24 && held[0].number == 24);
    item_set_language("tr");
    held[0].tval = TV_POTION;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 318));
    item_label = kind_name;
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "İçmek istiyor musun? (Şifa iksiri) "));
    assert(described_quantity == 1 && held[0].number == 24);
    held[0].tval = TV_ARROW;
    item_label = "24 ok";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Sadağına koymak istiyor musun? (24 ok) "));
    assert(described_quantity == 24 && held[0].number == 24);
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Kuşanmak istiyor musun? (1. takı takımı: Злато 50%) "));

    ui_set_language("fi");
    /* A complete Finnish question can show any item name, even when the
     * player has selected another language for item descriptions. */
    assert(!confirm_object_action(ui_text("Pack"), &held[0], false));
    assert(streq(last_prompt, "Panetko tämän reppuun? (24 ok) "));
    assert(described_quantity == 24 && held[0].number == 24);
    item_set_language("fi");
    item_label = "24 nuolta";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "Panetko 24 nuolta viineen? ") && shown_count == 24);
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Otatko 24 nuolta pois viinestä? "));
    assert(described_quantity == 24 && held[0].number == 24);
    item_label = "5 nuolta";
    assert(!confirm_drop_item_amount(&held[0], 5));
    assert(streq(last_prompt, "Pudotetaanko 5 nuolta? "));
    assert(shown_count == 5 && held[0].number == 24);
    held[0].tval = TV_POTION;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 318));
    item_label = kind_name;
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Juotko parannusjuoman? "));
    assert(described_quantity == 1 && held[0].number == 24);
    item_label = "Juoma (sininen) {50%}";
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Juotko juoman (sininen) {50%}? "));
    item_label = "Xanadu";
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Juotko tämän? (Xanadu) "));
    held[0].tval = TV_HORN;
    held[0].number = 1;
    item_label = "Torvi";
    assert(streq(ui_text("Play"), "Puhalla"));
    assert(!confirm_object_action("Play", &held[0], false));
    assert(streq(last_prompt, "Soitatko torvea? "));
    assert(!confirm_supply_entry_action("Equip", &preset));
    assert(streq(last_prompt, "Otatko tämän käyttöön? (Korusarja 1, Злато 50%) "));
    assert(streq(ui_count_text(1, "oil flask", "oil flasks"), "öljypullo"));
    assert(streq(ui_count_text(2, "oil flask", "oil flasks"), "öljypulloa"));
    assert(streq(ui_count_text(100, "wolves", "wolves"), "sutta"));
    assert(streq(ui_text("wolves"), "sudet"));

    ui_set_language("hu");
    assert(!confirm_object_action("Play", &held[0], false));
    assert(streq(last_prompt, "Megfújod a kürtöt? (Torvi) "));
    held[0].tval = TV_ARROW;
    held[0].number = 24;
    item_set_language("hu");
    item_label = "24 nyílvessző";
    assert(!confirm_object_action("Equip", &held[0], false));
    assert(streq(last_prompt, "A tegezedbe teszed a 24 nyílvesszőt? ") && shown_count == 24);
    assert(!confirm_object_action("Remove", &held[0], false));
    assert(streq(last_prompt, "Kiveszed a tegezedből a 24 nyílvesszőt? "));
    item_label = "5 nyílvessző";
    assert(!confirm_drop_item_amount(&held[0], 5));
    assert(streq(last_prompt, "Leteszed az 5 nyílvesszőt? "));
    assert(shown_count == 5 && held[0].number == 24);
    held[0].tval = TV_POTION;
    assert(object_kind_translated_name(kind_name, sizeof(kind_name), 318));
    item_label = kind_name;
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Megiszod a gyógyító bájitalt? "));
    assert(described_quantity == 1 && held[0].number == 24);
    item_label = "Bájital (sárga) {50%}";
    assert(!confirm_object_action("Quaff", &held[0], false));
    assert(streq(last_prompt, "Megiszod a bájitalt (sárga) {50%}? "));
    held[0].tval = TV_HORN;
    held[0].number = 1;
    item_label = "Kürt";
    assert(!confirm_object_action("Play", &held[0], false));
    assert(streq(last_prompt, "Megfújod a kürtöt? "));
    assert(streq(ui_count_text(100, "wolves", "wolves"), "farkast"));
    assert(streq(ui_text("wolves"), "farkasok"));
    held[0].tval = TV_FOOD;
    held[0].number = 24;
    item_label = "test item";
    ui_set_language("en");
    item_set_language("bg");
    assert(!confirm_drop_item_amount(&held[0], 2));
    assert(shown_count == 2 && held[0].number == 24);
    assert(streq(item_confirmation_verb("Play"), "Play"));
    item_set_language("en");
    ui_language_cleanup();
    puts("PASS: Bokmål, Bulgarian, Czech, Danish, Dutch, Finnish, Hungarian, Italian, Polish, Portuguese, Swedish and Turkish item questions, jewelry names and counted drop previews.");
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    inventory = held;
    k_info = kinds;
    z_info = &limits;
    c_info = characters;
    current_character_profile = characters;
    rp_ptr = &race;
    kinds[1].tval = TV_SWORD;
    kinds[1].sval = SV_DAGGER;
    kinds[1].flags3 = TR3_THROWING;
    kinds[1].flags4 = TR4_HARNESS_STOWABLE;
    kinds[2].tval = TV_DIGGING;
    kinds[2].flags3 = TR3_TWO_HANDED;
    kinds[2].flags4 = TR4_HARNESS_STOWABLE;
    kinds[3].tval = TV_BOW;
    kinds[3].sval = SV_SHORT_BOW;
    kinds[4].tval = TV_ARROW;
    kinds[5].tval = TV_SHIELD;
    kinds[5].sval = SV_ROUND_SHIELD;
    limits.k_max = N_ELEMENTS(kinds);
    p_ptr->inven_cnt = 1;
    equipment_list_entry entry;
    equipment_entry_clear(&entry);
    entry.item_idx = 0;
    char failure[240] = "";

    reset_calls();
    set_item(0, 1);
    check_floor_rows();
    assert(equipment_menu_use_entry(&entry, INVEN_BELT,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(wield_slot_seen == INVEN_BELT && active_calls == 0);
    reset_calls();
    confirmation = false;
    assert(!equipment_menu_use_entry(&entry, INVEN_BELT,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(wield_slot_seen == -1 && active_calls == 0);
    puts("PASS: Belt equip respects the selected slot and confirmation cancellation.");

    reset_calls();
    assert(equipment_menu_use_entry(&entry, INVEN_WIELD,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(active_calls == 1 && wield_slot_seen == -1 && item_seen == 0);
    reset_calls();
    set_item(0, 3);
    assert(equipment_menu_use_entry(&entry, INVEN_BOW,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(active_calls == 1 && wield_slot_seen == -1 && item_seen == 0);
    assert(streq(inventory_page_use_action_text(&entry,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Make active"));
    assert(streq(equipment_menu_use_action_text(&entry, INVEN_BOW,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Make active"));
    assert(inventory_page_use_entry(&entry, SUPPLY_FLOOR_ACTION_DEFAULT,
        failure, sizeof(failure), NULL));
    assert(active_calls == 2);
    puts("PASS: Main-hand and bow Make active open the focused setup menu.");

    /* Same spear/dagger in a reserved slot, normal carried slot, or extra
     * carried storage always opens the same item-specific menu. */
    set_item(INVEN_WIELD, 1);
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_RANGED_1;
    equipment_list_entry reserved;
    equipment_entry_clear(&reserved);
    reserved.equip_idx = INVEN_WIELD;
    assert(streq(inventory_page_use_action_text(&reserved,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Make active"));
    reset_calls();
    assert(inventory_page_use_entry(&reserved, SUPPLY_FLOOR_ACTION_DEFAULT,
        failure, sizeof(failure), NULL));
    assert(active_calls == 1 && item_seen == INVEN_WIELD);
    reset_calls();
    assert(equipment_menu_use_entry(&reserved, INVEN_WIELD,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(active_calls == 1 && item_seen == INVEN_WIELD);
    reset_calls();
    confirmation = false;
    assert(!inventory_page_use_entry(&reserved, SUPPLY_FLOOR_ACTION_DEFAULT,
        failure, sizeof(failure), NULL));
    assert(p_ptr->active_weapon_mode == PLAYER_ACTIVE_WEAPON_RANGED_1);
    char where[80];
    assert(streq(equipment_entry_source_text(&reserved, where, sizeof(where)), "Harness (stored)"));
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_MELEE;
    reserved.equipped = true;
    assert(streq(equipment_entry_source_text(&reserved, where, sizeof(where)), "Active"));
    assert(streq(inventory_page_use_action_text(&reserved,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Change setup"));
    assert(streq(equipment_menu_use_action_text(&reserved, INVEN_WIELD,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Change setup"));
    puts("PASS: Reserved weapons use the same menu as loose Harness weapons; cancellation preserves active mode.");

    /* Off-hand slots can contain a Harness weapon while the bow is active.
     * Opening that entry must offer a real setup, not silently stow it again. */
    set_item(INVEN_WIELD, 1);
    set_item(INVEN_ARM, 1);
    set_item(INVEN_BOW, 3);
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_RANGED_1;
    p_ptr->energy_use = 0;
    equipment_entry_clear(&reserved);
    reserved.equip_idx = INVEN_ARM;
    assert(!player_equipment_slot_counts_as_equipped(INVEN_ARM));
    equipment_list_entry slot_row;
    int slot_count = 0;
    assert(equipment_add_slot_entry(&slot_row, &slot_count, 1, INVEN_ARM));
    assert(slot_count == 1 && !slot_row.equipped && !slot_row.show_empty_slot);
    assert(streq(equipment_entry_source_text(&reserved, where, sizeof(where)),
        "Harness (stored)"));
    object_type *display;
    byte attr;
    char label[180];
    assert(equipment_entry_display_values(&reserved, 0, false, label,
        sizeof(label), &display, &attr));
    assert(display == &held[INVEN_ARM] && strstr(label, "[stored on Harness]"));
    assert(equipment_entry_display_values(&reserved, 0, true, label,
        sizeof(label), &display, &attr));
    assert(!strstr(label, "[stored on Harness]"));
    assert(streq(equipment_menu_use_action_text(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Make active"));
    reset_calls();
    confirmation = false;
    assert(!equipment_menu_use_entry(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(active_calls == 1 && item_seen == INVEN_ARM && use_calls == 0
        && p_ptr->energy_use == 0 && held[INVEN_ARM].k_idx == 1
        && p_ptr->active_weapon_mode == PLAYER_ACTIVE_WEAPON_RANGED_1);
    reset_calls();
    assert(equipment_menu_use_entry(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(active_calls == 1 && item_seen == INVEN_ARM && use_calls == 0);
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_MELEE;
    reserved.equipped = true;
    assert(streq(equipment_entry_source_text(&reserved, where, sizeof(where)), "Active"));
    assert(equipment_entry_display_values(&reserved, 0, false, label,
        sizeof(label), &display, &attr));
    assert(strstr(label, "[active]") && !strstr(label, "[stored on Harness]"));
    assert(streq(equipment_menu_use_action_text(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Change setup"));
    reset_calls();
    assert(equipment_menu_use_entry(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(active_calls == 1 && item_seen == INVEN_ARM && use_calls == 0);

    /* Choosing a loose item from Off-hand still targets that hand directly. */
    set_item(0, 1);
    reset_calls();
    assert(streq(equipment_menu_use_action_text(&entry, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Equip"));
    assert(equipment_menu_use_entry(&entry, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(wield_slot_seen == INVEN_ARM && active_calls == 0);

    /* A round shield with Point Blank Archery is actually active with a
     * shortbow; the same shield is stored when that ability is unavailable. */
    set_item(INVEN_ARM, 5);
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_RANGED_1;
    p_ptr->active_ability[S_ARC][ARC_POINT_BLANK] = true;
    reserved.equipped = true;
    assert(player_equipment_slot_counts_as_equipped(INVEN_ARM));
    assert(streq(equipment_menu_use_action_text(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Change setup"));
    p_ptr->active_ability[S_ARC][ARC_POINT_BLANK] = false;
    reserved.equipped = false;
    assert(!player_equipment_slot_counts_as_equipped(INVEN_ARM));
    assert(streq(equipment_menu_use_action_text(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Make active"));
    object_wipe(&held[INVEN_ARM]);
    puts("PASS: Off-hand distinguishes stored and active gear, routes setup/cancellation, preserves direct equip and respects Point Blank Archery.");

    /* Broken inactive weapons cannot be readied; stowable ones still have a
     * real three-turn Pack route instead of a spurious one-turn removal. */
    set_item(INVEN_ARM, 1);
    object_set_runtime_state(&held[INVEN_ARM], OBJECT_RUNTIME_STATE_FIRE_BROKEN);
    assert(!player_active_item_menu_available(INVEN_ARM));
    assert(streq(equipment_menu_use_action_text(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Store in Pack"));
    assert(streq(inventory_page_use_action_text(&reserved,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Store in Pack"));
    reset_calls(); confirmation = false; p_ptr->energy_use = 0;
    assert(!equipment_menu_use_entry(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(storage_seen == -1 && use_calls == 0 && !p_ptr->energy_use);
    reset_calls();
    assert(equipment_menu_use_entry(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(storage_seen == OBJECT_STORAGE_PACK && storage_item_seen == INVEN_ARM
        && use_calls == 0);
    reset_calls();
    assert(inventory_page_use_entry(&reserved, SUPPLY_FLOOR_ACTION_DEFAULT,
        failure, sizeof(failure), NULL));
    assert(storage_seen == OBJECT_STORAGE_PACK && storage_item_seen == INVEN_ARM);
    kinds[1].flags4 &= ~TR4_HARNESS_STOWABLE;
    assert(streq(equipment_menu_use_action_text(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Repair first"));
    reset_calls(); p_ptr->energy_use = 0;
    assert(!equipment_menu_use_entry(&reserved, INVEN_ARM,
        SUPPLY_FLOOR_ACTION_DEFAULT));
    assert(storage_seen == -1 && use_calls == 0 && !p_ptr->energy_use);
    kinds[1].flags4 |= TR4_HARNESS_STOWABLE;
    object_wipe(&held[INVEN_ARM]);
    puts("PASS: Broken inactive gear routes to Pack or a free repair notice; cancellation keeps it in place.");

    reset_calls();
    set_item(0, 1);
    assert(player_carried_extra_load(&held[0]));
    entry.item_idx = CARRIED_EXTRA_INDEX;
    assert(inventory_page_use_entry(&entry, SUPPLY_FLOOR_ACTION_DEFAULT,
        failure, sizeof(failure), NULL));
    assert(item_seen == CARRIED_EXTRA_INDEX);
    entry.item_idx = 0;
    player_carried_extra_reset_store();
    held[0].storage = OBJECT_STORAGE_PACK;
    assert(streq(inventory_page_use_action_text(&entry,
        SUPPLY_FLOOR_ACTION_DEFAULT), "Move to Harness"));
    assert(inventory_page_use_entry(&entry, SUPPLY_FLOOR_ACTION_DEFAULT,
        failure, sizeof(failure), NULL));
    assert(storage_seen == OBJECT_STORAGE_HARNESS);
    puts("PASS: Extra storage uses the same route; Pack transfer explicitly says Move to Harness.");

    set_item(0, 1);
    set_item(INVEN_WIELD, 1);
    set_item(INVEN_BOW, 3);
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_RANGED_1;
    expected_icon = 1;
    int chosen_item, chosen_action, chosen_shield;
    object_type snapshot[INVEN_TOTAL];
    player_active_weapon_assign_harness_color(&held[0]);
    player_active_weapon_assign_harness_color(&held[INVEN_WIELD]);
    player_active_weapon_assign_harness_color(&held[INVEN_BOW]);
    memcpy(snapshot, held, sizeof(snapshot));
    menu_result = -1;
    assert(!test_choose_active_item(INVEN_WIELD, &chosen_item,
        &chosen_action, &chosen_shield));
    assert(combat_rows >= 1 && pack_rows == 1 && belt_rows == 1 && harness_rows == 1);
    int reserved_rows = combat_rows;
    assert(memcmp(snapshot, held, sizeof(snapshot)) == 0);
    assert(!test_choose_active_item(0, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(combat_rows == reserved_rows && pack_rows == 1 && belt_rows == 1);
    menu_result = 0;
    assert(test_choose_active_item(0, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(chosen_item == 0 && chosen_action == 0);
    assert(test_choose_active_item(INVEN_WIELD, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(chosen_item == INVEN_WIELD && chosen_action == 0);
    /* The focused weapon menu must expose the same atomic setup as the
     * global Active menu: a Harness weapon plus a Harness shield. */
    set_item(1, 5);
    p_ptr->inven_cnt = 2;
    select_combo = true;
    assert(test_choose_active_item(0, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(combo_rows >= 1 && chosen_item == 0 && chosen_action == 0
        && chosen_shield == 1);
    assert(test_choose_active_item(1, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(combo_rows >= 1 && chosen_action == 0 && chosen_shield == 1);
    object_wipe(&held[INVEN_WIELD]);
    simulate_wield = true;
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_RANGED_1;
    p_ptr->energy_use = 0;
    assert(test_apply_active_item(0));
    assert(held[INVEN_WIELD].k_idx == 1 && held[INVEN_ARM].k_idx == 5);
    assert(p_ptr->active_weapon_mode == PLAYER_ACTIVE_WEAPON_MELEE);
    assert(p_ptr->energy_use == 100);
    simulate_wield = false;
    select_combo = false;
    memset(&held[1], 0, sizeof(held[1]));
    p_ptr->inven_cnt = 1;
    set_item(0, 1);
    set_item(INVEN_WIELD, 1);
    object_wipe(&held[INVEN_ARM]);
    set_item(INVEN_BELT, 1);
    held[INVEN_BELT].ident |= IDENT_CURSED;
    assert(test_choose_active_item(0, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(belt_disabled && !pack_disabled);
    held[INVEN_WIELD].ident |= IDENT_CURSED;
    assert(test_choose_active_item(INVEN_WIELD, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(pack_disabled);
    expected_icon = 3;
    assert(test_choose_active_item(INVEN_BOW, &chosen_item, &chosen_action,
        &chosen_shield));
    assert(chosen_item == INVEN_BOW && combat_rows >= 1 && !pack_rows && !belt_rows);
    puts("PASS: Item menu filters unrelated weapons, offers one-turn weapon + shield setups, and preserves storage routes.");

    memset(held, 0, sizeof(held));
    set_item(0, 1);
    p_ptr->active_ability[S_MEL][MEL_THROWING] = true;
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_MELEE;
    assert(player_can_quick_throw_from_harness(0));
    set_item(INVEN_WIELD, 2);
    assert(!player_can_quick_throw_from_harness(0));
    set_item(INVEN_WIELD, 1);
    assert(player_can_quick_throw_from_harness(0));
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_RANGED_1;
    set_item(INVEN_BOW, 3);
    assert(player_can_quick_throw_from_harness(0));
    held[INVEN_BOW].sval = SV_LONG_BOW;
    assert(!player_can_quick_throw_from_harness(0));
    held[INVEN_WIELD].pickup_slot = PICKUP_SLOT_ACTIVE_THROWING;
    assert(player_can_quick_throw_from_harness(0));
    p_ptr->active_ability[S_MEL][MEL_THROWING] = false;
    assert(!player_can_quick_throw_from_harness(0));
    puts("PASS: Quick Throw covers empty hand, melee handedness, Shortbow, Longbow, throwing and ability gating.");

    /* Putting a weapon away leaves a valid unarmed attack.  Both combat
     * panels must receive its calculated values rather than fall back to
     * (+0,0d0).  Previewing must also leave the carried weapon untouched. */
    memset(held, 0, sizeof(held));
    set_item(0, 1);
    p_ptr->active_weapon_mode = PLAYER_ACTIVE_WEAPON_MELEE;
    p_ptr->active_ability[S_MEL][MEL_TWO_WEAPON] = false;
    p_ptr->skill_use[S_MEL] = 12;
    p_ptr->mdd = 1;
    p_ptr->mds = 5;
    player_type player_snapshot = *p_ptr;
    memcpy(snapshot, held, sizeof(snapshot));
    int attack = -1, dd = -1, ds = -1;
    bool throwing = true;
    assert(player_active_weapon_stats_preview(PLAYER_ACTIVE_WEAPON_MELEE,
        &attack, &dd, &ds, &throwing));
    assert(attack == 12 && dd == 1 && ds == 5 && !throwing);
    assert(memcmp(&player_snapshot, p_ptr, sizeof(player_snapshot)) == 0);
    assert(memcmp(snapshot, held, sizeof(snapshot)) == 0);
    assert(!player_active_weapon_offhand_stats_preview(NULL, NULL, NULL));
    assert(!player_active_weapon_stats_preview(PLAYER_ACTIVE_WEAPON_RANGED_1,
        NULL, NULL, NULL, NULL));
    set_item(INVEN_WIELD, 1);
    p_ptr->mds = 10;
    assert(player_active_weapon_stats_preview(PLAYER_ACTIVE_WEAPON_MELEE,
        &attack, &dd, &ds, &throwing));
    assert(attack == 12 && dd == 1 && ds == 10 && !throwing);
    puts("PASS: Unarmed/armed previews report calculated melee stats, preserve state, and do not invent ranged or offhand attacks.");
    check_localized_questions();
    return 0;
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    source.write_text(HARNESS, encoding="utf-8")
    cmake = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake / "objects1.rsp").read_text())
    wrapper = OUT / "active-check.c"
    wrapper.write_text('#include "player/player-active-weapon.c"\n'
        'bool test_choose_active_item(int item, int* chosen_item, int* action, int* shield_item) {\n'
        'active_weapon_choice choice; if (!choose_active_weapon(&choice, item)) return false;\n'
        '*chosen_item = choice.item; *action = choice.action; *shield_item = choice.shield_item; return true; }\n'
        'bool test_apply_active_item(int item) { active_weapon_choice choice;\n'
        'if (!choose_active_weapon(&choice, item)) return false;\n'
        'apply_active_weapon_choice_internal(&choice); return true; }\n', encoding="utf-8")
    excluded = ("/src/main.c.obj", "/src/cmd/ui/cmd-ui-knowledge.c.obj",
                "/src/player/player-active-weapon.c.obj")
    rsp = OUT / "objects.rsp"
    rsp.write_text("\n".join('"' + p + '"' for p in objects
                             if not p.endswith(excluded)), encoding="utf-8")
    env = os.environ.copy()
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    env["PATH"] = os.pathsep.join([
        *[str(BUILD / "_deps" / x) for x in ("SDL", "SDL_image", "SDL_ttf", "SDL_mixer")],
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    wrapped = ("do_cmd_toggle_active_weapon", "do_cmd_wield_to_slot",
               "do_cmd_move_item_to_storage", "do_cmd_use_item_by_index",
               "get_check", "player_pack_item_action_blocked", "object_desc",
               "ui_question_ask_objects_with_help", "do_cmd_active_item",
               "calc_bonuses_for_preview", "update_stuff")
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17",
        "-O0", "-g", "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source), str(wrapper),
        "@" + str(rsp), "@CMakeFiles/sil-more.dir/linkLibs.rsp",
        *["-Wl,--wrap=" + s for s in wrapped], "-o", str(exe)],
        cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="equipment-routing-") as state:
        env["SIL_CONFIRMATION_HELP"] = str(ROOT / "lib/help")
        subprocess.run([str(exe)], cwd=state, env=env, check=True, timeout=30)


if __name__ == "__main__":
    main()
