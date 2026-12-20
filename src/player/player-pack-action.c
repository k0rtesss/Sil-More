#include "angband.h"
#include "object/object-desc.h"
#include "ui/ui-language.h"
#include "tutorial/tutorial-game.h"
#include "externs.h"

#define PACK_ACTION_TURN_COST 3

typedef struct player_pack_action_state
{
    player_pack_action_kind kind;
    int item;
    int arg;
    bool flag;
    int turns_left;
    bool completing;
    object_type object;
    int exchange_item;
    object_type exchange_object;
    int exchange_quantity;
} player_pack_action_state;

static player_pack_action_state pack_action;

static object_type* pack_action_object(int item)
{
    if (item >= QUIVER_INDEX && item < QUIVER_INDEX_END)
        return player_quiver_arrow_object(item);
    if (player_inventory_handle_valid(item))
        return player_inventory_object(item);
    if (item < 0 && 0 - item > 0 && 0 - item < o_max)
        return &o_list[0 - item];

    return NULL;
}

static bool pack_action_object_matches(const object_type* o_ptr)
{
    if (!o_ptr || !o_ptr->k_idx)
        return false;

    return o_ptr->k_idx == pack_action.object.k_idx
        && o_ptr->tval == pack_action.object.tval
        && o_ptr->sval == pack_action.object.sval
        && o_ptr->name1 == pack_action.object.name1
        && object_ego_prefix(o_ptr) == object_ego_prefix(&pack_action.object)
        && object_ego_suffix(o_ptr) == object_ego_suffix(&pack_action.object);
}

static bool pack_action_objects_match(const object_type* expected,
    const object_type* actual)
{
    if (!expected || !expected->k_idx || !actual || !actual->k_idx)
        return false;

    return actual->k_idx == expected->k_idx
        && actual->tval == expected->tval
        && actual->sval == expected->sval
        && actual->name1 == expected->name1
        && object_ego_prefix(actual) == object_ego_prefix(expected)
        && object_ego_suffix(actual) == object_ego_suffix(expected)
        && actual->storage == expected->storage;
}

static int pack_action_exchange_item(void)
{
    object_type* o_ptr;

    if (pack_action.exchange_item < 0)
        return -1;

    if (player_inventory_handle_valid(pack_action.exchange_item))
    {
        o_ptr = player_inventory_object(pack_action.exchange_item);
        if (pack_action_objects_match(&pack_action.exchange_object, o_ptr))
            return pack_action.exchange_item;
    }

    for (int ordinal = 0; ordinal < player_pack_entry_count(); ordinal++)
    {
        int item = player_pack_entry_handle_at(ordinal);

        o_ptr = player_inventory_object(item);
        if (pack_action_objects_match(&pack_action.exchange_object, o_ptr))
            return item;
    }

    for (int item = INVEN_WIELD; item < INVEN_TOTAL; item++)
    {
        o_ptr = player_inventory_object(item);
        if (pack_action_objects_match(&pack_action.exchange_object, o_ptr))
            return item;
    }

    return -1;
}

void player_pack_action_reset(void)
{
    object_wipe(&pack_action.object);
    pack_action.kind = PLAYER_PACK_ACTION_NONE;
    pack_action.item = 0;
    pack_action.arg = 0;
    pack_action.flag = false;
    pack_action.turns_left = 0;
    pack_action.completing = false;
    pack_action.exchange_item = -1;
    pack_action.exchange_quantity = 0;
    object_wipe(&pack_action.exchange_object);
}

bool player_pack_action_pending(void)
{
    return pack_action.kind != PLAYER_PACK_ACTION_NONE;
}

int player_pack_action_turns_left(void)
{
    return pack_action.turns_left;
}

bool player_pack_action_completing(player_pack_action_kind kind)
{
    return pack_action.completing && pack_action.kind == kind;
}

int player_pack_action_completion_arg(void)
{
    return pack_action.arg;
}

/* Compatibility for browser paths that used to preflight the combat rule.
 * Pack access is never rejected now; the shared command sinks defer it. */
bool player_pack_item_action_blocked(const object_type* o_ptr)
{
    (void)o_ptr;
    return false;
}

cptr player_pack_item_action_restriction_message(void)
{
    return "Pack actions take three turns and attacks interrupt them.";
}

static bool player_pack_action_start_internal(player_pack_action_kind kind,
    int item, int arg, bool flag, const object_type* o_ptr, bool force_pack,
    const object_type* pack_object)
{
    char o_name[OBJECT_DESC_LOG_SIZE];

    /* A floor object's default storage describes where it would be carried.
     * Using it there does not access the Pack; picking it up into Pack does. */
    if (pack_action.completing || kind == PLAYER_PACK_ACTION_NONE
        || !o_ptr || !o_ptr->k_idx
        || (!force_pack
            && ((item < 0 && kind != PLAYER_PACK_ACTION_PICKUP)
                || inventory_limit_group_for_object(o_ptr) != INV_LIMIT_PACK)))
    {
        return false;
    }

    if (player_pack_action_pending())
        return true;

    pack_action.kind = kind;
    pack_action.item = item;
    pack_action.arg = arg;
    pack_action.flag = flag;
    pack_action.turns_left = PACK_ACTION_TURN_COST - 1;
    object_copy(&pack_action.object, o_ptr);
    pack_action.exchange_item = -1;
    pack_action.exchange_quantity = 0;
    object_wipe(&pack_action.exchange_object);

    tutorial_game_explain("storage.pack_access", "Reaching into the Pack",
        "This action takes three player turns. Attacks or your cancellation can interrupt it; tutorial reading does not spend those turns.");

    if ((streq(log_language(), "fr") || streq(log_language(), "de")
            || streq(log_language(), "fi") || streq(log_language(), "hu")
            || streq(log_language(), "it") || language_is_west_slavic(log_language())
            || language_uses_nordic_articles(log_language()) || streq(log_language(), "nl") || streq(log_language(), "pt"))
        && streq(item_language(), log_language()))
        object_desc_log_phrase(o_name, sizeof(o_name),
            pack_object ? pack_object : o_ptr, true, 0);
    else
        object_desc(o_name, sizeof(o_name), pack_object ? pack_object : o_ptr,
            false, 0);
    if (pack_object || kind == PLAYER_PACK_ACTION_TAKEOFF
        || (kind == PLAYER_PACK_ACTION_PICKUP
            && arg == OBJECT_STORAGE_PACK)
        || (kind == PLAYER_PACK_ACTION_MOVE_STORAGE
            && arg == OBJECT_STORAGE_PACK))
    {
        msg_format("You begin opening your Pack to store %s.", o_name);
    }
    else
    {
        msg_format("You begin searching your Pack for %s.", o_name);
    }

    p_ptr->energy_use = 100;
    p_ptr->previous_action[0] = ACTION_MISC;
    p_ptr->redraw |= PR_STATE;
    return true;
}

bool player_pack_action_start(player_pack_action_kind kind, int item, int arg,
    bool flag, const object_type* o_ptr)
{
    return player_pack_action_start_internal(kind, item, arg, flag, o_ptr,
        false, NULL);
}

bool player_pack_action_start_forced(player_pack_action_kind kind, int item,
    int arg, bool flag, const object_type* o_ptr)
{
    return player_pack_action_start_internal(kind, item, arg, flag, o_ptr,
        true, NULL);
}

bool player_pack_action_start_storage_exchange(int item, int arg,
    const object_type* incoming, int exchange_item,
    const object_type* exchange_object, int incoming_quantity)
{
    if (player_pack_action_pending() || pack_action.completing
        || !player_inventory_handle_valid(exchange_item)
        || !incoming || !incoming->k_idx || incoming_quantity <= 0
        || incoming_quantity > incoming->number
        || !exchange_object || !exchange_object->k_idx)
    {
        return false;
    }

    if (!player_pack_action_start_internal(
            PLAYER_PACK_ACTION_MOVE_STORAGE, item, arg, false, incoming,
            true, exchange_object))
    {
        return false;
    }

    pack_action.exchange_item = exchange_item;
    pack_action.exchange_quantity = incoming_quantity;
    object_copy(&pack_action.exchange_object, exchange_object);
    return true;
}

void player_pack_action_cancel(void)
{
    if (!player_pack_action_pending())
        return;

    player_pack_action_reset();
    p_ptr->redraw |= PR_STATE;
}

void player_pack_action_interrupt(void)
{
    if (!player_pack_action_pending())
        return;

    player_pack_action_cancel();
    tutorial_game_explain("storage.pack_interrupted", "Pack action interrupted",
        "An attack interrupted your Pack action. Check the item and messages before trying again.");
    msg_print("Your Pack action is interrupted!");
}

static void player_pack_action_complete(player_pack_action_kind kind, int item,
    int arg, bool flag, object_type* o_ptr)
{
    switch (kind)
    {
    case PLAYER_PACK_ACTION_USE_ITEM:
        do_cmd_use_item_by_index(item);
        break;
    case PLAYER_PACK_ACTION_WIELD:
    {
        bool wielded = false;

        if (arg >= INVEN_WIELD && arg < INVEN_TOTAL)
        {
            if (flag)
                wielded = do_cmd_wield_stack_to_slot(o_ptr, item, arg);
            else
                wielded = do_cmd_wield_to_slot(o_ptr, item, arg);
        }
        else
        {
            do_cmd_wield(o_ptr, item);
        }

        /* Match explicit Equip's immediate readiness only after the paid
         * transfer succeeds. Full-stack Throwing owns its separate setup. */
        if (wielded && !flag)
        {
            if (arg == INVEN_BOW)
                (void)player_ready_bow_with_arrow(
                    player_quiver_selected_arrow_slot());
            else if (arg == INVEN_WIELD
                || (arg == INVEN_ARM
                    && !player_equipment_slot_is_active(INVEN_ARM)))
                (void)player_set_active_weapon_mode(
                    PLAYER_ACTIVE_WEAPON_MELEE, false, false);
        }
        break;
    }
    case PLAYER_PACK_ACTION_TAKEOFF:
        do_cmd_takeoff(o_ptr, item);
        break;
    case PLAYER_PACK_ACTION_DROP:
        (void)do_cmd_drop_item_by_index_confirm(item, false);
        break;
    case PLAYER_PACK_ACTION_DELETE:
        (void)do_cmd_delete_item_by_index(item);
        break;
    case PLAYER_PACK_ACTION_REFUEL_LAMP:
        do_cmd_refuel_lamp(o_ptr, item);
        break;
    case PLAYER_PACK_ACTION_REFUEL_TORCH:
        do_cmd_refuel_torch(o_ptr, item, flag);
        break;
    case PLAYER_PACK_ACTION_EAT:
        do_cmd_eat_food(o_ptr, item);
        break;
    case PLAYER_PACK_ACTION_QUAFF:
        do_cmd_quaff_potion(o_ptr, item);
        break;
    case PLAYER_PACK_ACTION_PLAY:
        do_cmd_play_instrument(o_ptr, item);
        break;
    case PLAYER_PACK_ACTION_ACTIVATE_STAFF:
        do_cmd_activate_staff(o_ptr, item);
        break;
    case PLAYER_PACK_ACTION_USE_GEM:
        do_cmd_use_gem(o_ptr, item);
        break;
    case PLAYER_PACK_ACTION_ACTIVATE:
        do_cmd_activate_by_index(item);
        break;
    case PLAYER_PACK_ACTION_PICKUP:
        if (arg == OBJECT_STORAGE_PACK)
            py_pickup_aux_to_pack(0 - item);
        else if (arg == OBJECT_STORAGE_HARNESS)
            py_pickup_aux_to_harness(0 - item);
        else
            py_pickup_aux(0 - item);
        break;
    case PLAYER_PACK_ACTION_JEWELRY_PRESET:
        (void)do_cmd_jewelry_preset_apply(arg);
        break;
    case PLAYER_PACK_ACTION_MOVE_STORAGE:
        if (pack_action.exchange_item >= 0)
        {
            int exchange_item = pack_action_exchange_item();

            if (exchange_item >= 0)
            {
                if (item < 0)
                    (void)do_cmd_wield_floor_storage_exchange(item,
                        (byte)arg, exchange_item);
                else
                    (void)do_cmd_move_item_to_storage_exchange(item,
                        (byte)arg, exchange_item,
                        pack_action.exchange_quantity);
            }
            else
                msg_print("You can no longer complete that storage exchange.");
        }
        else
        {
            (void)do_cmd_move_item_to_storage(item, (byte)arg);
        }
        break;
    case PLAYER_PACK_ACTION_NONE:
    default:
        break;
    }
}

void player_pack_action_process(void)
{
    player_pack_action_kind kind;
    object_type* o_ptr;
    int item;
    int arg;
    bool flag;

    if (!player_pack_action_pending())
        return;

    if (pack_action.turns_left > 1)
    {
        pack_action.turns_left--;
        p_ptr->energy_use = 100;
        p_ptr->previous_action[0] = ACTION_MISC;
        p_ptr->redraw |= PR_STATE;
        return;
    }

    o_ptr = pack_action_object(pack_action.item);
    if (!pack_action_object_matches(o_ptr)
        && player_inventory_handle_is_carried(pack_action.item))
    {
        for (int ordinal = 0; ordinal < player_pack_entry_count(); ordinal++)
        {
            int candidate = player_pack_entry_handle_at(ordinal);
            object_type* candidate_ptr = player_inventory_object(candidate);

            if (pack_action_object_matches(candidate_ptr))
            {
                pack_action.item = candidate;
                o_ptr = candidate_ptr;
                break;
            }
        }
    }
    if (!pack_action_object_matches(o_ptr))
    {
        player_pack_action_cancel();
        msg_print("You can no longer find that item.");
        p_ptr->energy_use = 100;
        p_ptr->previous_action[0] = ACTION_MISC;
        return;
    }

    kind = pack_action.kind;
    item = pack_action.item;
    arg = pack_action.arg;
    flag = pack_action.flag;
    pack_action.turns_left = 0;
    pack_action.completing = true;
    p_ptr->redraw |= PR_STATE;

    player_pack_action_complete(kind, item, arg, flag, o_ptr);
    pack_action.completing = false;
    pack_action.kind = PLAYER_PACK_ACTION_NONE;
    object_wipe(&pack_action.object);
    pack_action.exchange_item = -1;
    pack_action.exchange_quantity = 0;
    object_wipe(&pack_action.exchange_object);

    /* The third Pack turn is spent even if final validation now fails. */
    p_ptr->energy_use = 100;
    p_ptr->previous_action[0] = ACTION_MISC;
}
