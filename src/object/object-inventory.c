/* File: object/object-inventory.c */

#include "angband.h"
#include "object/object-desc.h"
#include "ui/ui-language.h"
#include "externs.h"
#include "object/object-inventory.h"
#include "object/object-internal.h"
#include "object/object-use.h"
#include "log/log.h"
#include "supplies.h"

/* The first 23 carried entries remain in inventory[] for save compatibility.
 * Further Pack, Harness, and Jewelry Pouch entries use stable object
 * allocations addressed by synthetic handles.  Growing the pointer table
 * never invalidates object pointers held by an open item browser. */
static object_type** carried_extra_entries = NULL;
static int carried_extra_count = 0;
static int carried_extra_capacity = 0;

static bool player_carried_extra_reserve(int needed)
{
    object_type** resized;
    int new_capacity;

    if (needed <= carried_extra_capacity)
        return true;
    if (needed < 0 || needed >= QUIVER_INDEX - CARRIED_EXTRA_INDEX)
        return false;

    new_capacity = carried_extra_capacity > 0 ? carried_extra_capacity : 16;
    while (new_capacity < needed)
    {
        if (new_capacity > (QUIVER_INDEX - CARRIED_EXTRA_INDEX) / 2)
        {
            new_capacity = needed;
            break;
        }
        new_capacity *= 2;
    }

    resized = SDL_realloc(carried_extra_entries,
        (size_t)new_capacity * sizeof(*carried_extra_entries));
    if (!resized)
    {
        log_error("Unable to grow expandable carried inventory to %d entries",
            needed);
        return false;
    }

    for (int i = carried_extra_capacity; i < new_capacity; i++)
        resized[i] = NULL;
    carried_extra_entries = resized;
    carried_extra_capacity = new_capacity;
    return true;
}

void player_carried_extra_reset_store(void)
{
    for (int i = 0; i < carried_extra_count; i++)
        carried_extra_entries[i] = mem_free(carried_extra_entries[i]);
    carried_extra_entries = mem_free(carried_extra_entries);
    carried_extra_count = 0;
    carried_extra_capacity = 0;
}

int player_carried_extra_entry_count(void)
{
    return carried_extra_count;
}

object_type* player_carried_extra_entry_at(int index)
{
    if (index < 0 || index >= carried_extra_count)
        return NULL;
    return carried_extra_entries[index];
}

bool player_carried_extra_handle_valid(int item)
{
    int index = item - CARRIED_EXTRA_INDEX;

    return index >= 0 && index < carried_extra_count
        && carried_extra_entries[index]
        && carried_extra_entries[index]->k_idx;
}

object_type* player_inventory_object(int item)
{
    if (item >= 0 && item < INVEN_TOTAL)
        return &inventory[item];
    if (player_carried_extra_handle_valid(item))
        return carried_extra_entries[item - CARRIED_EXTRA_INDEX];
    return NULL;
}

int player_inventory_handle_for_object(const object_type* o_ptr)
{
    if (!o_ptr)
        return -1;
    for (int item = 0; item < INVEN_TOTAL; item++)
    {
        if (o_ptr == &inventory[item])
            return item;
    }
    for (int index = 0; index < carried_extra_count; index++)
    {
        if (o_ptr == carried_extra_entries[index])
            return CARRIED_EXTRA_INDEX + index;
    }
    return -1;
}

bool player_inventory_handle_valid(int item)
{
    return (item >= 0 && item < INVEN_TOTAL)
        || player_carried_extra_handle_valid(item);
}

bool player_inventory_handle_is_carried(int item)
{
    return (item >= 0 && item < INVEN_PACK)
        || player_carried_extra_handle_valid(item);
}

bool player_inventory_handle_is_equipped(int item)
{
    /* Physical save-slot membership also includes inactive Harness storage.
     * Use player_equipment_slot_counts_as_equipped() for gameplay rules. */
    return item >= INVEN_WIELD && item < INVEN_TOTAL;
}

int player_pack_entry_count(void)
{
    int count = carried_extra_count;

    for (int item = 0; item < INVEN_PACK; item++)
    {
        if (inventory[item].k_idx)
            count++;
    }
    return count;
}

int player_pack_entry_handle_at(int ordinal)
{
    if (ordinal < 0)
        return -1;

    for (int item = 0; item < INVEN_PACK; item++)
    {
        if (!inventory[item].k_idx)
            continue;
        if (ordinal-- == 0)
            return item;
    }

    return ordinal < carried_extra_count
        ? CARRIED_EXTRA_INDEX + ordinal : -1;
}

object_type* player_pack_entry_at(int ordinal)
{
    return player_inventory_object(player_pack_entry_handle_at(ordinal));
}

char player_inventory_label(int item)
{
    if (item >= INVEN_WIELD && item < INVEN_TOTAL)
        return index_to_label(item);

    for (int ordinal = 0; ordinal < player_pack_entry_count(); ordinal++)
    {
        if (player_pack_entry_handle_at(ordinal) == item)
            return ordinal < 26 ? I2A(ordinal) : '*';
    }
    return '?';
}

static bool player_carried_extra_store_copy(const object_type* o_ptr,
    bool count_entry)
{
    object_type* stored;

    if (!o_ptr || !o_ptr->k_idx || o_ptr->number <= 0
        || !player_carried_extra_reserve(carried_extra_count + 1))
    {
        return false;
    }

    stored = mem_alloc(object_type);
    if (!stored)
    {
        log_error("Unable to allocate an expandable carried entry");
        return false;
    }
    object_copy(stored, o_ptr);
    stored->next_o_idx = 0;
    stored->held_m_idx = 0;
    stored->iy = stored->ix = 0;
    stored->marked = false;
    stored->pickup = false;
    stored->pickup_slot = -1;
    stored->ident |= IDENT_HANDLED;
    carried_extra_entries[carried_extra_count++] = stored;
    if (count_entry && p_ptr)
        p_ptr->inven_cnt++;
    return true;
}

bool player_carried_extra_load(const object_type* o_ptr)
{
    return player_carried_extra_store_copy(o_ptr, true);
}

static int player_carried_extra_add(object_type* o_ptr)
{
    object_type part;
    int placed;

    if (!o_ptr || !o_ptr->k_idx || o_ptr->number <= 0)
        return -1;

    object_copy(&part, o_ptr);
    placed = MIN(part.number, object_stack_limit(&part));
    part.number = placed;
    if (!player_carried_extra_store_copy(&part, true))
        return -1;

    o_ptr->number -= placed;
    return CARRIED_EXTRA_INDEX + carried_extra_count - 1;
}

static void player_carried_extra_remove_index(int index, bool count_entry)
{
    if (index < 0 || index >= carried_extra_count)
        return;

    carried_extra_entries[index] = mem_free(carried_extra_entries[index]);
    for (int i = index; i + 1 < carried_extra_count; i++)
        carried_extra_entries[i] = carried_extra_entries[i + 1];
    carried_extra_count--;
    carried_extra_entries[carried_extra_count] = NULL;
    if (count_entry && p_ptr)
        p_ptr->inven_cnt--;
}

static void player_carried_promote_extra_to_physical(void)
{
    int empty = -1;

    if (carried_extra_count <= 0)
        return;
    for (int item = 0; item < INVEN_PACK; item++)
    {
        if (!inventory[item].k_idx)
        {
            empty = item;
            break;
        }
    }
    if (empty < 0)
        return;

    object_copy(&inventory[empty], carried_extra_entries[0]);
    player_carried_extra_remove_index(0, false);
}


void inven_item_charges(int item)
{
    if (!inven_index_valid(item, "inven_item_charges"))
        return;

    object_type* o_ptr = player_inventory_object(item);

    /* Require staff */
    if (o_ptr->tval != TV_STAFF)
        return;

    /* Require known item */
    if (!object_known_p(o_ptr))
        return;

    int visible_charges = staff_usable_charges(o_ptr->pval);

    /* Print a message */
    msg_format(visible_charges == 1 ? "You have %d charge remaining."
        : "You have %d charges remaining.", visible_charges);
}

/* Some languages describe an empty stack by naming the last item.
 * Rebuild the singular without changing the stack or its visibility. */
static void describe_last_item(char* name, size_t size,
    const object_type* obj, bool floor)
{
    object_type last;
    object_copy(&last, obj);
    last.number = 1;
    if (floor) object_desc_floor(name, size, &last, false, 3);
    else object_desc(name, size, &last, false, 3);
}

/*
 * Describe an item in the inventory.
 */
void inven_item_describe(int item)
{
    if (!inven_index_valid(item, "inven_item_describe"))
        return;

    object_type* o_ptr = player_inventory_object(item);

    char o_name[OBJECT_DESC_LOG_SIZE];

    bool last = !o_ptr->number && (streq(log_language(), "bg") || streq(log_language(), "fi")
        || streq(log_language(), "hu")
        || streq(log_language(), "it") || language_is_west_slavic(log_language())
        || language_uses_nordic_articles(log_language()) || streq(log_language(), "nl") || streq(log_language(), "pt"));
    if (last || (artefact_p(o_ptr) && object_known_p(o_ptr)))
    {
        if (last) describe_last_item(o_name, sizeof(o_name), o_ptr, false);
        else object_desc(o_name, sizeof(o_name), o_ptr, false, 3);
        /* These templates already supply the definite article. */
        if (!streq(log_language(), "de") && !streq(log_language(), "it")
            && !streq(log_language(), "pt"))
            item_sentence_case(o_name, sizeof(o_name), log_language());
        msg_format(
            "You no longer have the %s (%c).", o_name,
            player_inventory_label(item));
    }
    else
    {
        /* Get a description */
        object_desc(o_name, sizeof(o_name), o_ptr, true, 3);
        item_sentence_case(o_name, sizeof(o_name), log_language());

        /* Print a message */
        msg_format("You have %s (%c).", o_name, player_inventory_label(item));
    }
}

/*
 * Increase the "number" of an item in the inventory
 */
void inven_item_increase(int item, int num)
{
    if (!inven_index_valid(item, "inven_item_increase"))
        return;

    object_type* o_ptr = player_inventory_object(item);

    /* Log staff number changes for debugging */
    if (o_ptr->tval == TV_STAFF)
    {
        log_debug("inven_item_increase called on staff at slot %d: num=%d, current number=%d pval=%d k_idx=%d sval=%d",
                  item, num, o_ptr->number, o_ptr->pval, o_ptr->k_idx, o_ptr->sval);
    }

    /* Apply */
    num += o_ptr->number;

    /* Bounds check */
    if (num > 255)
        num = 255;
    else if (num < 0)
        num = 0;

    /* Un-apply */
    num -= o_ptr->number;

    /* Change the number and weight */
    if (num)
    {
        /* Add the number */
        o_ptr->number += num;

        /* Log staff number after change */
        if (o_ptr->tval == TV_STAFF)
        {
            log_debug("inven_item_increase: staff at slot %d now has number=%d (changed by %d)",
                      item, o_ptr->number, num);
        }

        /* Recalculate bonuses */
        p_ptr->update |= (PU_BONUS);

        /* Recalculate mana XXX */
        p_ptr->update |= (PU_MANA);

        /* Combine the pack */
        p_ptr->notice |= (PN_COMBINE);

        /* Window stuff */
        p_ptr->window |= (PW_INVEN | PW_EQUIP);
    }
}

/*
 * Erase an inventory slot if it has no more items
 */
void inven_item_optimize(int item)
{
    if (!inven_index_valid(item, "inven_item_optimize"))
        return;

    object_type* o_ptr = player_inventory_object(item);

    /* Only optimize real items */
    if (!o_ptr->k_idx)
        return;

    /* Log staff optimization attempts for debugging */
    if (o_ptr->tval == TV_STAFF)
    {
        log_debug("inven_item_optimize called on staff at slot %d: k_idx=%d sval=%d pval=%d number=%d",
                  item, o_ptr->k_idx, o_ptr->sval, o_ptr->pval, o_ptr->number);
    }

    /* Only optimize empty items */
    if (o_ptr->number)
        return;

    if (player_carried_extra_handle_valid(item))
    {
        player_carried_extra_remove_index(item - CARRIED_EXTRA_INDEX, true);
        p_ptr->window |= PW_INVEN;
    }

    /* The item is in the legacy physical carried range. */
    else if (item < INVEN_WIELD)
    {
        int i;

        /* One less item */
        p_ptr->inven_cnt--;

        /* Slide everything down */
        for (i = item; i < INVEN_PACK; i++)
        {
            /* Hack -- slide object */
            memcpy(&inventory[i], &inventory[i + 1], sizeof(object_type));
        }

        /* Hack -- wipe hole */
        memset(&inventory[i], 0, sizeof(object_type));

        /* Keep the compatibility range populated while expandable entries
         * remain, without changing the total carried-entry count. */
        player_carried_promote_extra_to_physical();

        /* Window stuff */
        p_ptr->window |= (PW_INVEN);
    }

    /* The item is being wielded */
    else
    {
        bool was_active_weapon = (item == player_active_weapon_quiver_slot());

        /* One less item */
        p_ptr->equip_cnt--;

        /* Erase the empty slot */
        object_wipe(&inventory[item]);

        /* Recalculate bonuses */
        p_ptr->update |= (PU_BONUS);

        /* Recalculate mana XXX */
        p_ptr->update |= (PU_MANA);

        /* Window stuff */
        p_ptr->window |= (PW_EQUIP | PW_PLAYER_0);

        p_ptr->redraw |= (PR_EQUIPPY | PR_RESIST);
        if (was_active_weapon)
            p_ptr->redraw |= PR_MAP;
    }
}

/*
 * Describe the charges on an item on the floor.
 */
void floor_item_charges(int item)
{
    object_type* o_ptr = &o_list[item];

    /* Require staff */
    if (o_ptr->tval != TV_STAFF)
        return;

    /* Require known item */
    if (!object_known_p(o_ptr))
        return;

    int visible_charges = staff_usable_charges(o_ptr->pval);

    /* Print a message */
    msg_format(visible_charges == 1 ? "There is %d charge remaining."
        : "There are %d charges remaining.", visible_charges);
}

/*
 * Describe an item on the floor.
 */
void floor_item_describe(int item)
{
    object_type* o_ptr = &o_list[item];

    char o_name[OBJECT_DESC_LOG_SIZE];

    if (p_ptr->image)
    {
        if (!p_ptr->blind)
        {
            msg_print("Your vision is too distorted to tell what is there.");
            window_stuff();
            Term_fresh();
        }
        return;
    }

    if (p_ptr->blind)
        return;

    bool last = !o_ptr->number && (streq(log_language(), "bg") || streq(log_language(), "fi")
        || streq(log_language(), "hu")
        || streq(log_language(), "it") || language_is_west_slavic(log_language())
        || language_uses_nordic_articles(log_language()) || streq(log_language(), "nl") || streq(log_language(), "pt"));
    if (last) describe_last_item(o_name, sizeof(o_name), o_ptr, true);
    else object_desc_floor(o_name, sizeof(o_name), o_ptr, true, 3);
    if (!last || (!streq(log_language(), "it") && !streq(log_language(), "pt")))
        item_sentence_case(o_name, sizeof(o_name), log_language());
    msg_format(last ? "There is no more %s here." : "You see %s.", o_name);
}

/*
 * Increase the "number" of an item on the floor
 */
void floor_item_increase(int item, int num)
{
    object_type* o_ptr = &o_list[item];

    /* Apply */
    num += o_ptr->number;

    /* Bounds check */
    if (num > 255)
        num = 255;
    else if (num < 0)
        num = 0;

    /* Un-apply */
    num -= o_ptr->number;

    /* Change the number */
    o_ptr->number += num;
}

/*
 * Optimize an item on the floor (destroy "empty" items)
 */
void floor_item_optimize(int item)
{
    object_type* o_ptr = &o_list[item];

    /* Paranoia -- be sure it exists */
    if (!o_ptr->k_idx)
        return;

    /* Only optimize empty items */
    if (o_ptr->number)
        return;

    /* Delete the object */
    delete_object_idx(item);
}

/*
 *  overflow the player's backpack if needed
 */
void check_pack_overflow(void)
{
    object_type moving;

    if (!inventory[INVEN_PACK].k_idx)
        return;

    /* Slot 23 is retained only as a compatibility staging slot.  Move any
     * transient occupant into expandable carried storage instead of dropping
     * it because an obsolete row count was reached. */
    object_copy(&moving, &inventory[INVEN_PACK]);
    object_wipe(&inventory[INVEN_PACK]);
    p_ptr->inven_cnt--;

    while (moving.k_idx && moving.number > 0)
    {
        if (player_carried_extra_add(&moving) < 0)
        {
            char o_name[OBJECT_DESC_LOG_SIZE];

            object_desc(o_name, sizeof(o_name), &moving, true, 3);
            item_sentence_case(o_name, sizeof(o_name), log_language());
            msg_format("Unable to expand carried inventory; you drop %s.",
                o_name);
            drop_near(&moving, 0, p_ptr->py, p_ptr->px);
            break;
        }
    }

    p_ptr->window |= PW_INVEN;
}

static object_type quiver_arrow_store[QUIVER_ARROW_CAPACITY];
static int quiver_arrow_store_count = 0;
static int quiver_selected_arrow_index = -1;

static void player_quiver_normalize_selected_arrow(void)
{
    if (quiver_arrow_store_count <= 0)
    {
        quiver_selected_arrow_index = -1;
        return;
    }

    if (quiver_selected_arrow_index < 0
        || quiver_selected_arrow_index >= quiver_arrow_store_count)
    {
        quiver_selected_arrow_index = 0;
    }
}

static int quiver_store_index_for_pointer(const object_type* o_ptr)
{
    if (!o_ptr)
        return -1;
    for (int i = 0; i < quiver_arrow_store_count; i++)
    {
        if (o_ptr == &quiver_arrow_store[i])
            return i;
    }
    return -1;
}

bool object_is_quivered_arrow(const object_type* o_ptr)
{
    if (!o_ptr || !o_ptr->k_idx || o_ptr->tval != TV_ARROW)
        return false;
    if (quiver_store_index_for_pointer(o_ptr) >= 0)
        return true;

    /* The marker also identifies arrows travelling back to the Quiver and
     * legacy slot-37 arrows while an older save is being migrated. */
    return o_ptr->pickup_slot == INVEN_QUIVER1;
}

bool inventory_slot_is_quivered_arrow(int item)
{
    return item >= 0 && item < INVEN_TOTAL
        && object_is_quivered_arrow(&inventory[item]);
}

void player_quiver_reset_store(void)
{
    for (int i = 0; i < QUIVER_ARROW_CAPACITY; i++)
        object_wipe(&quiver_arrow_store[i]);
    quiver_arrow_store_count = 0;
    quiver_selected_arrow_index = -1;
}

int player_quiver_store_entry_count(void)
{
    return quiver_arrow_store_count;
}

object_type* player_quiver_store_entry_at(int index)
{
    if (index < 0 || index >= quiver_arrow_store_count)
        return NULL;
    return &quiver_arrow_store[index];
}

object_type* player_quiver_arrow_object(int handle)
{
    if (handle >= QUIVER_INDEX && handle < QUIVER_INDEX_END)
        return player_quiver_store_entry_at(handle - QUIVER_INDEX);
    if (handle >= 0 && handle < INVEN_TOTAL
        && inventory_slot_is_quivered_arrow(handle))
    {
        return &inventory[handle];
    }
    return NULL;
}

int player_quiver_arrow_count(void)
{
    int count = 0;

    for (int i = 0; i < quiver_arrow_store_count; i++)
        count += quiver_arrow_store[i].number;

    /* Only possible transiently while loading a legacy save. */
    if (inventory_slot_is_quivered_arrow(INVEN_QUIVER1))
        count += inventory[INVEN_QUIVER1].number;

    return count;
}

int player_quiver_total_weight(void)
{
    int weight = 0;

    for (int i = 0; i < quiver_arrow_store_count; i++)
        weight += quiver_arrow_store[i].number * quiver_arrow_store[i].weight;
    return weight;
}

int player_quiver_arrow_space(void)
{
    return MAX(0, QUIVER_ARROW_CAPACITY - player_quiver_arrow_count());
}

int player_quiver_arrow_slots(int* slots, int max)
{
    int count = 0;

    if (!slots || max <= 0)
        return 0;

    /* Keep a transient legacy physical slot first until load migration runs. */
    if (inventory_slot_is_quivered_arrow(INVEN_QUIVER1))
        slots[count++] = INVEN_QUIVER1;
    for (int i = 0; i < quiver_arrow_store_count && count < max; i++)
        slots[count++] = QUIVER_INDEX + i;

    return count;
}

int player_quiver_first_arrow_slot(void)
{
    int slots[QUIVER_ARROW_CAPACITY + 1];

    return player_quiver_arrow_slots(slots, (int)N_ELEMENTS(slots)) > 0
        ? slots[0] : -1;
}

int player_quiver_selected_arrow_slot(void)
{
    player_quiver_normalize_selected_arrow();
    return quiver_selected_arrow_index >= 0
        ? QUIVER_INDEX + quiver_selected_arrow_index : -1;
}

int player_quiver_selected_arrow_index(void)
{
    player_quiver_normalize_selected_arrow();
    return quiver_selected_arrow_index;
}

void player_quiver_restore_selected_arrow(int index)
{
    quiver_selected_arrow_index = index;
    player_quiver_normalize_selected_arrow();
}

bool player_quiver_select_arrow(int handle)
{
    int index = handle - QUIVER_INDEX;

    if (index < 0 || index >= quiver_arrow_store_count
        || !quiver_arrow_store[index].k_idx
        || quiver_arrow_store[index].tval != TV_ARROW)
    {
        return false;
    }

    quiver_selected_arrow_index = index;
    p_ptr->update |= PU_BONUS;
    p_ptr->redraw |= PR_ARC | PR_QUIVER;
    p_ptr->window |= PW_INVEN | PW_EQUIP | PW_PLAYER_0;
    return true;
}

static bool quiver_arrow_similar(const object_type* carried,
    const object_type* incoming)
{
    object_type marked;

    if (!carried || !incoming || !object_is_quivered_arrow(carried))
        return false;
    object_copy(&marked, incoming);
    marked.pickup_slot = INVEN_QUIVER1;
    return object_similar(carried, &marked);
}

static bool quiver_can_accept_arrow(const object_type* o_ptr)
{
    if (!o_ptr || o_ptr->tval != TV_ARROW || player_quiver_arrow_space() <= 0)
        return false;
    return quiver_arrow_store_count < QUIVER_ARROW_CAPACITY;
}

/* Move as many arrows as possible into the dedicated mixed-arrow store.
 * Returns the number accepted and leaves any excess in o_ptr. */
int player_quiver_absorb_arrow(object_type* o_ptr)
{
    int allowed;
    int original_number;
    object_type incoming;

    if (!o_ptr || !o_ptr->k_idx || o_ptr->tval != TV_ARROW)
        return 0;

    allowed = MIN(o_ptr->number, player_quiver_arrow_space());
    if (allowed <= 0 || !quiver_can_accept_arrow(o_ptr))
        return 0;

    original_number = o_ptr->number;
    object_copy(&incoming, o_ptr);
    incoming.number = allowed;
    incoming.pickup = false;
    incoming.pickup_slot = INVEN_QUIVER1;

    for (int i = 0; i < quiver_arrow_store_count && incoming.number > 0; i++)
    {
        object_type* q_ptr = &quiver_arrow_store[i];

        if (!quiver_arrow_similar(q_ptr, &incoming))
            continue;
        object_absorb(q_ptr, &incoming);
        q_ptr->pickup = false;
        q_ptr->pickup_slot = INVEN_QUIVER1;
        q_ptr->ident |= IDENT_HANDLED;
    }

    while (incoming.number > 0
        && quiver_arrow_store_count < QUIVER_ARROW_CAPACITY)
    {
        object_type* q_ptr = &quiver_arrow_store[quiver_arrow_store_count++];
        int placed = MIN(incoming.number, object_stack_limit(&incoming));

        object_copy(q_ptr, &incoming);
        q_ptr->number = placed;
        q_ptr->pickup = false;
        q_ptr->pickup_slot = INVEN_QUIVER1;
        q_ptr->ident |= IDENT_HANDLED;
        q_ptr->next_o_idx = 0;
        q_ptr->held_m_idx = 0;
        q_ptr->iy = q_ptr->ix = 0;
        q_ptr->marked = false;
        incoming.number -= placed;
    }

    player_quiver_normalize_selected_arrow();

    o_ptr->number = original_number - (allowed - incoming.number);
    if (o_ptr->number > 0)
    {
        o_ptr->pickup = false;
        o_ptr->pickup_slot = -1;
    }
    p_ptr->notice |= PN_COMBINE | PN_REORDER;
    p_ptr->redraw |= PR_QUIVER;
    p_ptr->window |= PW_INVEN | PW_EQUIP | PW_PLAYER_0;
    return original_number - o_ptr->number;
}

static void player_quiver_remove_arrows_impl(int handle, int amount,
    bool report_selection_change)
{
    object_type* o_ptr = player_quiver_arrow_object(handle);

    if (!o_ptr || amount <= 0)
        return;
    if (amount < o_ptr->number)
    {
        o_ptr->number -= amount;
    }
    else if (handle >= QUIVER_INDEX && handle < QUIVER_INDEX_END)
    {
        int index = handle - QUIVER_INDEX;
        int old_selected = quiver_selected_arrow_index;
        bool removed_selected = old_selected == index;

        for (int i = index; i + 1 < quiver_arrow_store_count; i++)
            object_copy(&quiver_arrow_store[i], &quiver_arrow_store[i + 1]);
        quiver_arrow_store_count--;
        object_wipe(&quiver_arrow_store[quiver_arrow_store_count]);

        if (old_selected > index)
            quiver_selected_arrow_index = old_selected - 1;
        else if (old_selected == index)
            quiver_selected_arrow_index = index;
        player_quiver_normalize_selected_arrow();

        if (report_selection_change && removed_selected
            && quiver_selected_arrow_index >= 0)
        {
            object_type* selected
                = &quiver_arrow_store[quiver_selected_arrow_index];
            char selected_name[OBJECT_DESC_LOG_SIZE];

            object_desc(selected_name, sizeof(selected_name), selected, true,
                3);
            msg_format("Your active arrows are now %s.", selected_name);
        }
    }
    else
    {
        inven_item_increase(handle, 0 - o_ptr->number);
        inven_item_optimize(handle);
    }

    p_ptr->redraw |= PR_QUIVER;
    p_ptr->window |= PW_INVEN | PW_EQUIP | PW_PLAYER_0;
}

void player_quiver_remove_arrows(int handle, int amount)
{
    player_quiver_remove_arrows_impl(handle, amount, true);
}

/* Rebuilding a stack is one operation; do not announce the temporary choice. */
void player_quiver_remove_arrows_quiet(int handle, int amount)
{
    player_quiver_remove_arrows_impl(handle, amount, false);
}

/*
 * Check if we have space for an item in the pack without overflow
 */
bool inven_carry_okay(const object_type* o_ptr)
{
    int j;
    object_type pack_fallback;

    clear_inventory_limit_failure();

    if (!player_light_capacity_okay(o_ptr, true))
        return false;

    if (o_ptr->tval == TV_ARROW
        && (o_ptr->pickup_slot == INVEN_QUIVER1 || o_ptr->pickup)
        && quiver_can_accept_arrow(o_ptr))
    {
        return true;
    }

    if (o_ptr->tval == TV_ARROW
        && (o_ptr->pickup_slot == INVEN_QUIVER1 || o_ptr->pickup))
    {
        object_copy(&pack_fallback, o_ptr);
        pack_fallback.pickup = false;
        pack_fallback.pickup_slot = -1;
        o_ptr = &pack_fallback;
    }

    if (o_ptr->pickup_slot == PICKUP_SLOT_ACTIVE_THROWING
        && player_can_treat_as_throwing(o_ptr)
        && (!inventory[INVEN_WIELD].k_idx
            || object_similar(&inventory[INVEN_WIELD], o_ptr)))
    {
        return true;
    }

    if (!inventory_limit_is_stack_counted(o_ptr)
        && !inventory_type_slot_available(o_ptr, true))
    {
        return false;
    }

    if (o_ptr->pickup_slot == INVEN_BELT && object_is_belt_weapon(o_ptr)
        && !inventory[INVEN_BELT].k_idx)
        return true;

    /*
     * Per-item capped gear should check the cap before pack merges can hide
     * extra copies inside an existing stack. Stack-counted gear waits until
     * after similar-stack merges so one pack still counts as one unit.
     */
    /* Similar slot? */
    for (j = 0; j < player_pack_entry_count(); j++)
    {
        object_type* j_ptr = player_pack_entry_at(j);

        if (!j_ptr->k_idx)
            continue;

        if (object_similar(j_ptr, o_ptr))
            return (true);
    }

    if (!inventory_type_slot_available(o_ptr, true))
        return (false);

    if (supplies_is_supply_object(o_ptr))
    {
        /* Check if the item would exceed the supply weight limit */
        if (!supplies_can_absorb_object(o_ptr))
        {
            /* Check if we can do partial pickup */
            int max_qty = supplies_max_absorbable_quantity(o_ptr);
            if (max_qty > 0 && o_ptr->number > 1)
            {
                /* Partial pickup is possible, allow it through */
                return (true);
            }
            
            /* Can't pick up any, show error */
            set_inventory_limit_failure(INV_LIMIT_SUPPLY_WEIGHT,
                supplies_current_weight_cap() / 10, o_ptr);
            return (false);
        }

        return (true);
    }

    return (true);
}

bool inven_carry_okay_after_removing(
    const object_type* o_ptr, int remove_item, int remove_amt)
{
    object_type saved_item;
    bool had_removed_item = false;
    s32b saved_inven_cnt = p_ptr->inven_cnt;
    object_type* removed_ptr = NULL;
    bool result;

    if (!o_ptr)
        return false;

    clear_inventory_limit_failure();

    /* Simulate removing the source pack item so swap prompts reflect the real outcome. */
    removed_ptr = player_inventory_object(remove_item);
    if (player_inventory_handle_is_carried(remove_item) && remove_amt > 0
        && removed_ptr && removed_ptr->k_idx)
    {
        object_copy(&saved_item, removed_ptr);
        had_removed_item = true;

        if (remove_amt >= removed_ptr->number)
            object_wipe(removed_ptr);
        else
            removed_ptr->number -= remove_amt;
    }

    result = inven_carry_okay(o_ptr);

    if (had_removed_item)
    {
        object_copy(removed_ptr, &saved_item);
        p_ptr->inven_cnt = saved_inven_cnt;
    }

    clear_inventory_limit_failure();
    return result;
}

/* Remove floor linkage and position from an object copied into inventory. */
static void forget_carried_object_location(object_type* o_ptr)
{
    if (!o_ptr)
        return;

    o_ptr->next_o_idx = 0;
    o_ptr->held_m_idx = 0;
    o_ptr->iy = o_ptr->ix = 0;
    o_ptr->marked = false;
}

/*
 * Add an item to the players inventory, and return the slot used.
 *
 * If the new item can combine with an existing item in the inventory,
 * it will do so, using "object_similar()" and "object_absorb()", else,
 * the item will be placed into the "proper" location in the inventory.
 *
 * The legacy physical range holds the first 23 entries.  Further entries are
 * placed in expandable carried storage and remain ordinary selectable items.
 *
 * Note that this code must remove any location/stack information
 * from the object once it is placed into the inventory.
 */
int inven_carry(object_type* o_ptr, bool combine_ammo)
{
    int i = 1; // default value to soothe compilation warnings
    int j, k;
    int n = -1;

    object_type* j_ptr;

    clear_inventory_limit_failure();

    /*paranoia, don't pick up "&nothings"*/
    if (!o_ptr->k_idx)
        return (-1);

    if (inventory_limit_group_for_object(o_ptr) == INV_LIMIT_HARNESS)
        player_active_weapon_assign_harness_color(o_ptr);

    if (!player_light_capacity_okay(o_ptr, true))
        return (-1);

    {
        bool wants_quiver = o_ptr->tval == TV_ARROW
            && (o_ptr->pickup_slot == INVEN_QUIVER1 || o_ptr->pickup);

        if (wants_quiver && quiver_can_accept_arrow(o_ptr))
        {
            int placed = player_quiver_absorb_arrow(o_ptr);

            if (placed > 0 && o_ptr->number <= 0)
            {
                o_ptr->pickup = false;
                o_ptr->pickup_slot = -1;
                return QUIVER_INDEX;
            }
        }
        if (wants_quiver && o_ptr->number > 0)
        {
            o_ptr->pickup = false;
            o_ptr->pickup_slot = -1;
        }
    }

    (void)combine_ammo;

    /* Quivered arrows have their own 48-arrow limit.  Everything else still
     * obeys its Pack/Harness volume pool before direct recovery or merging. */
    if (!inventory_limit_is_stack_counted(o_ptr)
        && !inventory_type_slot_available(o_ptr, true))
    {
        return (-1);
    }

    if (supplies_is_supply_object(o_ptr))
    {
        object_type copy;
        object_copy(&copy, o_ptr);
        if (supplies_absorb_object(&copy))
        {
            object_wipe(o_ptr);
            return SUPPLIES_INDEX;
        }
        set_inventory_limit_failure(INV_LIMIT_SUPPLY_WEIGHT,
            supplies_current_weight_cap() / 10, o_ptr);
        return (-1);
    }

    int desired_slot = o_ptr->pickup_slot;
    bool wanted_auto_recover = o_ptr->pickup ? true : false;

    /* A normally thrown active weapon returns to the active hand, not to the
     * quiver.  If another weapon has since occupied that hand, it simply
     * falls through to ordinary Harness carrying. */
    if (desired_slot == PICKUP_SLOT_ACTIVE_THROWING
        && player_can_treat_as_throwing(o_ptr))
    {
        object_type* d_ptr = &inventory[INVEN_WIELD];

        if (!d_ptr->k_idx)
        {
            int placed = MIN(o_ptr->number, object_stack_limit(o_ptr));

            object_copy(d_ptr, o_ptr);
            forget_carried_object_location(d_ptr);
            d_ptr->number = placed;
            d_ptr->pickup = false;
            d_ptr->pickup_slot = PICKUP_SLOT_ACTIVE_THROWING;
            d_ptr->ident |= IDENT_HANDLED;
            o_ptr->number -= placed;
            p_ptr->equip_cnt++;
            p_ptr->notice |= PN_COMBINE | PN_REORDER;
            p_ptr->redraw |= PR_QUIVER;
            p_ptr->window |= PW_INVEN | PW_EQUIP | PW_PLAYER_0;

            if (o_ptr->number <= 0)
            {
                o_ptr->pickup_slot = -1;
                o_ptr->pickup = false;
                return INVEN_WIELD;
            }
        }
        else if (d_ptr->pickup_slot == PICKUP_SLOT_ACTIVE_THROWING
            && object_similar(d_ptr, o_ptr))
        {
            object_absorb(d_ptr, o_ptr);
            d_ptr->pickup = false;
            d_ptr->pickup_slot = PICKUP_SLOT_ACTIVE_THROWING;
            d_ptr->ident |= IDENT_HANDLED;
            p_ptr->window |= PW_INVEN | PW_EQUIP | PW_PLAYER_0;
            if (o_ptr->number <= 0)
            {
                o_ptr->pickup = false;
                o_ptr->pickup_slot = -1;
                return INVEN_WIELD;
            }
        }
        o_ptr->pickup = wanted_auto_recover;
        o_ptr->pickup_slot = -1;
    }

    if (desired_slot == INVEN_BELT && object_is_belt_weapon(o_ptr))
    {
        object_type* d_ptr = &inventory[INVEN_BELT];

        if (!d_ptr->k_idx)
        {
            int placed = MIN(o_ptr->number, 1);
            object_copy(d_ptr, o_ptr);
            forget_carried_object_location(d_ptr);
            d_ptr->number = placed;
            d_ptr->pickup = false;
            d_ptr->pickup_slot = -1;
            d_ptr->ident |= IDENT_HANDLED;
            o_ptr->number -= placed;
            o_ptr->pickup = false;
            o_ptr->pickup_slot = -1;

            p_ptr->equip_cnt++;
            p_ptr->notice |= (PN_COMBINE | PN_REORDER);
            p_ptr->window |= (PW_INVEN | PW_EQUIP | PW_PLAYER_0);

            if (o_ptr->number <= 0)
                return INVEN_BELT;
        }
        o_ptr->pickup = wanted_auto_recover;
        o_ptr->pickup_slot = -1;
    }

    /*
     * Per-item capped gear should respect item-count limits even when an
     * identical pack stack exists. Stack-counted gear gets checked after the
     * combine pass so adding to an existing pack does not consume a new unit.
     */
    /* Check for combining */
    for (j = 0; j < player_pack_entry_count(); j++)
    {
        int handle = player_pack_entry_handle_at(j);
        j_ptr = player_inventory_object(handle);

        /* Skip non-objects */
        if (!j_ptr->k_idx)
            continue;

        /* Check if the two items can be combined */
        if (object_similar(j_ptr, o_ptr))
        {
            /* Combine the items */
            object_absorb(j_ptr, o_ptr);
            j_ptr->ident |= IDENT_HANDLED;

            /* Recalculate bonuses */
            p_ptr->update |= (PU_BONUS);

            /* Window stuff */
            p_ptr->window |= (PW_INVEN);

            if (o_ptr->number == 0)
            {
                /* Success */
                return (handle);
            }
            else
            {
                char j_name[OBJECT_DESC_LOG_SIZE];

                // combination message
                msg_print("You combine them with some items in your pack.");

                /* Describe the object */
                object_desc(j_name, sizeof(j_name), j_ptr, true, 3);
                item_sentence_case(j_name, sizeof(j_name), log_language());

                /* Message */
                msg_format("You have %s (%c).", j_name,
                    player_inventory_label(handle));
            }
        }
    }

    /* Paranoia */
    if (!inventory_type_slot_available(o_ptr, true))
        return (-1);

    /* Find an empty legacy physical slot. */
    for (j = 0; j < INVEN_PACK; j++)
    {
        j_ptr = &inventory[j];

        /* Use it if found */
        if (!j_ptr->k_idx)
            break;
        n = j;
    }

    /* Use that slot */
    i = j;

    /* Apply an autoinscription */
    apply_autoinscription(o_ptr);

    /* Reset the pickup flag */
    o_ptr->pickup = false;
    o_ptr->pickup_slot = -1;

    if (i >= INVEN_PACK)
    {
        i = player_carried_extra_add(o_ptr);
        if (i < 0)
            return -1;

        p_ptr->update |= PU_BONUS;
        p_ptr->notice |= PN_COMBINE | PN_REORDER;
        p_ptr->window |= PW_INVEN;
        return i;
    }

    /* Reorder the pack */
    if (i < INVEN_PACK)
    {
        s32b o_value, j_value;

        /* Get the "value" of the item */
        o_value = object_value(o_ptr);

        /* Scan every occupied slot */
        for (j = 0; j < INVEN_PACK; j++)
        {
            j_ptr = &inventory[j];

            /* Use empty slots */
            if (!j_ptr->k_idx)
                break;

            /* Objects sort by decreasing type */
            if (o_ptr->tval > j_ptr->tval)
                break;
            if (o_ptr->tval < j_ptr->tval)
                continue;

            /* Non-aware (flavored) items always come last */
            if (!object_aware_p(o_ptr))
                continue;
            if (!object_aware_p(j_ptr))
                break;

            /* Objects sort by increasing sval */
            if (o_ptr->sval < j_ptr->sval)
                break;
            if (o_ptr->sval > j_ptr->sval)
                continue;

            /* Lites sort by decreasing fuel */
            if (o_ptr->tval == TV_LIGHT)
            {
                if (o_ptr->timeout > j_ptr->timeout)
                    break;
                if (o_ptr->timeout < j_ptr->timeout)
                    continue;
            }

            // This next bit is complicated: identified art > pseudo art >
            // identified special > pseudo special > other

            /* Identified artefacts beat the rest */
            if (!(object_known_p(o_ptr) && artefact_p(o_ptr))
                && (object_known_p(j_ptr) && artefact_p(j_ptr)))
                continue;
            if ((object_known_p(o_ptr) && artefact_p(o_ptr))
                && !(object_known_p(j_ptr) && artefact_p(j_ptr)))
                break;

            /* Then pseudo-identified {artefact} */
            if (!(!object_known_p(o_ptr) && artefact_pseudo_p(o_ptr))
                && (!object_known_p(j_ptr) && artefact_pseudo_p(j_ptr)))
                continue;
            if ((!object_known_p(o_ptr) && artefact_pseudo_p(o_ptr))
                && !(!object_known_p(j_ptr) && artefact_pseudo_p(j_ptr)))
                break;

            /* Then identified specials */
            if (!(object_known_p(o_ptr) && ego_item_p(o_ptr))
                && (object_known_p(j_ptr) && ego_item_p(j_ptr)))
                continue;
            if ((object_known_p(o_ptr) && ego_item_p(o_ptr))
                && !(object_known_p(j_ptr) && ego_item_p(j_ptr)))
                break;

            /* Then pseudo-identified {special} */
            if (!(!object_known_p(o_ptr) && special_pseudo_p(o_ptr))
                && (!object_known_p(j_ptr) && special_pseudo_p(j_ptr)))
                continue;
            if ((!object_known_p(o_ptr) && special_pseudo_p(o_ptr))
                && !(!object_known_p(j_ptr) && special_pseudo_p(j_ptr)))
                break;

            /* Determine the "value" of the pack item */
            j_value = object_value(j_ptr);

            /* Objects sort by decreasing value */
            if (o_value > j_value)
                break;
            if (o_value < j_value)
                continue;

            /* Objects sort by increasing weight */
            if (o_ptr->weight < j_ptr->weight)
                break;
            if (o_ptr->weight > j_ptr->weight)
                continue;
        }

        /* Use that slot */
        i = j;

        /* Slide objects */
        for (k = n; k >= i; k--)
        {
            /* Hack -- Slide the item */
            object_copy(&inventory[k + 1], &inventory[k]);
        }

        /* Wipe the empty slot */
        object_wipe(&inventory[i]);
    }

    /* Copy the item */
    object_copy(&inventory[i], o_ptr);

    /* Get the new object */
    j_ptr = &inventory[i];
    j_ptr->ident |= IDENT_HANDLED;

    int limit = object_stack_limit(j_ptr);
    if (j_ptr->number > limit)
    {
        int excess = j_ptr->number - limit;
        j_ptr->number = limit;
        if (o_ptr != j_ptr)
            o_ptr->number = excess;
    }
    else if (o_ptr != j_ptr)
    {
        o_ptr->number -= j_ptr->number;
    }

    /* Forget stack */
    forget_carried_object_location(j_ptr);

    /* Count the items */
    p_ptr->inven_cnt++;

    /* Recalculate bonuses */
    p_ptr->update |= (PU_BONUS);

    /* Combine and Reorder pack */
    p_ptr->notice |= (PN_COMBINE | PN_REORDER);

    /* Window stuff */
    p_ptr->window |= (PW_INVEN);

    /* Return the slot */
    return (i);
}

int inven_takeoff(int item, int amt)
{
    int slot;

    object_type* o_ptr;

    object_type* i_ptr;
    object_type object_type_body;

    cptr act;

    char o_name[OBJECT_DESC_LOG_SIZE];
    int oil_to_drop = 0;

    /* Paranoia */
    if (amt <= 0)
        return (-1);

    if (!player_inventory_handle_is_equipped(item))
    {
        log_warn("inven_takeoff: refusing non-equipment item handle %d", item);
        return (-1);
    }

    /* Get the item to take off */
    o_ptr = player_inventory_object(item);
    if (!o_ptr || !o_ptr->k_idx || o_ptr->number <= 0)
    {
        log_warn("inven_takeoff: refusing empty or unavailable slot %d", item);
        return (-1);
    }

    /* Verify */
    if (amt > o_ptr->number)
        amt = o_ptr->number;

    /* Get local object */
    i_ptr = &object_type_body;

    /* Obtain a local object */
    object_copy(i_ptr, o_ptr);

    /* Modify quantity */
    i_ptr->number = amt;
    /*
     * This is an explicit removal from equipment.  Do not let old
     * auto-recovery metadata carry a quiver item straight back into the slot
     * that is being cleared for a replacement.
     */
    i_ptr->pickup = false;
    i_ptr->pickup_slot = -1;

    object_type drop_obj;
    object_copy(&drop_obj, i_ptr);

    object_type drop_template;
    object_copy(&drop_template, &drop_obj);

    /* Describe the object */
    object_desc(o_name, sizeof(o_name), i_ptr, true, 3);
    item_sentence_case(o_name, sizeof(o_name), log_language());

    const bool discard_spent_light = (item == INVEN_LITE)
        && player_light_destroyed_on_drop(i_ptr);

    /* An inactive combat item was stored on the Harness, not wielded. */
    if ((item == INVEN_WIELD || item == INVEN_BOW || item == INVEN_ARM)
        && !player_equipment_slot_counts_as_equipped(item)
        && i_ptr->storage == OBJECT_STORAGE_PACK)
    {
        act = "You stored";
    }
    /* Took off weapon */
    else if ((item == INVEN_WIELD)
        || ((item == INVEN_ARM) && (i_ptr->tval != TV_SHIELD)))
    {
        act = "You were wielding";
    }

    /* Took off bow */
    else if (item == INVEN_BOW)
    {
        act = "You were holding";
    }

    /* Took off light */
    else if (item == INVEN_LITE)
    {
        act = "You were holding";
    }

    else if (item == INVEN_QUIVER1)
    {
        act = "You have removed from your quiver";
    }
    else if (item == INVEN_BELT)
    {
        act = "You have removed from your belt";
    }
    else if (item == INVEN_HORN)
    {
        act = "You were carrying";
    }

    /* Took off something */
    else
    {
        act = "You were wearing";
    }

    act = log_text(act);

    /* Modify, Optimize */
    log_debug("inven_takeoff: Before decrease - item=%d (k_idx=%d, prefix=%d, suffix=%d, number=%d)",
              item, o_ptr->k_idx, (int)object_ego_prefix(o_ptr), (int)object_ego_suffix(o_ptr), o_ptr->number);
    log_debug("inven_takeoff: Taking off copy - k_idx=%d, prefix=%d, suffix=%d, number=%d",
              i_ptr->k_idx, (int)object_ego_prefix(i_ptr), (int)object_ego_suffix(i_ptr), i_ptr->number);
    inven_item_increase(item, -amt);
    inven_item_optimize(item);

    if (discard_spent_light)
    {
        msg_format("%s %s; %s too spent to keep.", act, o_name,
            log_text((i_ptr->number > 1) ? "they are" : "it is"));
        p_ptr->redraw |= (PR_MAP | PR_LIGHT);
        p_ptr->window |= (PW_MESSAGE);
        handle_stuff();
        return (-1);
    }

    /*
     * Light-slot supply items should go back into supplies directly when
     * removed, even if the pack is full. This avoids swap flows depending on
     * pack carry checks for an item class that is normally supply-backed.
     */
    if ((item == INVEN_LITE) && supplies_is_supply_object(i_ptr))
    {
        if (supplies_absorb_object(i_ptr))
        {
            char label = supplies_label_char();
            if (!label)
                label = 'a';
            msg_format("%s %s (%c).", act, o_name, label);
            return SUPPLIES_INDEX;
        }
    }

    /* Carry the object */
    log_debug("inven_takeoff: Calling inven_carry with k_idx=%d, prefix=%d, suffix=%d", 
              i_ptr->k_idx, (int)object_ego_prefix(i_ptr), (int)object_ego_suffix(i_ptr));
    slot = inven_carry(i_ptr, false);
    log_debug("inven_takeoff: inven_carry returned slot=%d", slot);

    if (slot == SUPPLIES_INDEX)
    {
        char label = supplies_label_char();
        if (!label)
            label = 'a';
        msg_format("%s %s (%c).", act, o_name, label);
        return slot;
    }

    if (slot >= 0)
    {
        /* Message */
        msg_format("%s %s (%c).", act, o_name, player_inventory_label(slot));
        return slot;
    }

    /* Could not carry the item; place it on the floor instead. */
    msg_format("%s %s.", act, o_name);

    if (inven_carry_limit_failed())
    {
        cptr label = inven_carry_limit_label();
        int limit = inven_carry_limit_value();
        enum inventory_limit_group group = inven_carry_limit_group();

        if (group == INV_LIMIT_PACK || group == INV_LIMIT_HARNESS)
        {
            int used = inventory_limit_usage_for_group(group);
            cptr fmt = "Your %s has no room (%d.%d/%d.%d qt used).";
            cptr name = inventory_limit_group_name(group);
            cptr localized_fmt = ui_message_text(fmt);
            if (localized_fmt == fmt)
                msg_format(fmt, name, used / 10, used % 10, limit / 10, limit % 10);
            else
            {
                char english[1024];
                char localized[1024];
                strnfmt(english, sizeof(english), fmt, name,
                    used / 10, used % 10, limit / 10, limit % 10);
                strnfmt(localized, sizeof(localized), localized_fmt, log_text(name),
                    used / 10, used % 10, limit / 10, limit % 10);
                msg_print_localized(english, localized);
            }
        }
        else if (label)
            msg_format("Your pack cannot hold more %s (limit %d).", log_text(label), limit);
        else
            msg_print("You have no room in your pack.");
    }
    else
    {
        msg_print("You have no room in your pack.");
    }

    if (player_oil_container_object(&drop_obj))
    {
        if (!player_prepare_oil_container_drop_after_removal(&drop_obj, amt,
                &oil_to_drop, NULL))
        {
            return (-1);
        }

        player_oil_container_set_fuel(&drop_obj, oil_to_drop);
        object_copy(&drop_template, &drop_obj);
    }

    bool can_drop_here = (cave_feat[p_ptr->py][p_ptr->px] == FEAT_FLOOR
        || cave_feat[p_ptr->py][p_ptr->px] == FEAT_SUNLIGHT
        || FEAT_IS_BRIDGE(cave_feat[p_ptr->py][p_ptr->px]));
    s16b o_idx = 0;

    if (can_drop_here)
    {
        o_idx = floor_carry(p_ptr->py, p_ptr->px, &drop_obj);

        if (o_idx > 0)
        {
            msg_print("It lands at your feet.");
            return (0 - o_idx);
        }
    }

    for (int d = 0; d < 8; d++)
    {
        int yy = p_ptr->py + ddy_ddd[d];
        int xx = p_ptr->px + ddx_ddd[d];

        if (!in_bounds_fully(yy, xx))
            continue;

        if (cave_feat[yy][xx] != FEAT_FLOOR
            && cave_feat[yy][xx] != FEAT_SUNLIGHT
            && !FEAT_IS_BRIDGE(cave_feat[yy][xx]))
            continue;

        if (cave_o_idx[yy][xx] != 0)
            continue;

        object_copy(&drop_obj, &drop_template);
        o_idx = floor_carry(yy, xx, &drop_obj);
        if (o_idx > 0)
        {
            msg_print("It lands nearby.");
            return (0 - o_idx);
        }
    }

    object_copy(&drop_obj, &drop_template);
    o_idx = drop_near(&drop_obj, 0, p_ptr->py, p_ptr->px);
    if (o_idx > 0)
    {
        msg_print("It falls nearby.");
        return (0 - o_idx);
    }

    msg_print("It falls nearby, but you lose sight of it.");
    return (-1);
}

/* Dropping an equipped supply-backed light should place it on the floor, not
 * route it through inven_takeoff(), which returns such lights to supplies. */
static void inven_drop_equipped_supply_light(int item, int amt, int py, int px)
{
    object_type* o_ptr = &inventory[item];
    object_type drop;
    char o_name[OBJECT_DESC_LOG_SIZE];
    int oil_to_drop = 0;

    object_copy(&drop, o_ptr);
    drop.number = amt;
    drop.pickup = false;
    drop.pickup_slot = -1;

    if (player_light_destroyed_on_drop(&drop))
    {
        object_desc(o_name, sizeof(o_name), &drop, true, 3);
        item_sentence_case(o_name, sizeof(o_name), log_language());
        msg_format(drop.number > 1
                ? "You discard %s; they are too spent to keep."
                : "You discard %s; it is too spent to keep.",
            o_name);

        inven_item_increase(item, -amt);
        inven_item_optimize(item);
        p_ptr->redraw |= (PR_MAP | PR_LIGHT);
        p_ptr->window |= (PW_MESSAGE);
        handle_stuff();
        return;
    }

    inven_item_increase(item, -amt);
    inven_item_optimize(item);

    if (player_oil_container_object(&drop))
    {
        if (!player_prepare_oil_container_drop_after_removal(&drop, amt,
                &oil_to_drop, NULL))
        {
            return;
        }

        player_oil_container_set_fuel(&drop, oil_to_drop);
    }

    object_desc(o_name, sizeof(o_name), &drop, true, 3);
    item_sentence_case(o_name, sizeof(o_name), log_language());
    msg_format("You drop %s (%c).", o_name, index_to_label(item));

    if (player_oil_container_object(&drop) && oil_to_drop > 0)
    {
        int oil_remaining = oil_to_drop;
        int unit_capacity = player_oil_container_unit_capacity(&drop);
        for (int n = 0; n < amt; n++)
        {
            object_type single_drop;
            object_wipe(&single_drop);
            object_copy(&single_drop, &drop);
            single_drop.number = 1;
            player_oil_container_set_fuel(&single_drop,
                MIN(oil_remaining, unit_capacity));
            oil_remaining -= MIN(oil_remaining, unit_capacity);
            drop_near(&single_drop, 0, py, px);
        }
    }
    else
    {
        drop_near(&drop, 0, py, px);
    }

    p_ptr->redraw |= (PR_MAP | PR_LIGHT);
    p_ptr->window |= (PW_MESSAGE | PW_EQUIP | PW_INVEN);
}

/*
 * Drop (some of) a non-cursed inventory/equipment item
 *
 * The object will be dropped "near" the current location
 */
void inven_drop(int item, int amt)
{
    int py = p_ptr->py;
    int px = p_ptr->px;
    int oil_to_drop = 0;

    object_type* o_ptr;

    object_type* i_ptr;
    object_type object_type_body;

    char o_name[OBJECT_DESC_LOG_SIZE];

    if (!inven_index_valid(item, "inven_drop"))
        return;

    /* Get the original object */
    o_ptr = player_inventory_object(item);

    /* Error check */
    if (amt <= 0)
        return;

    /* Not too many */
    if (amt > o_ptr->number)
        amt = o_ptr->number;
    if (amt <= 0)
        return;

    if ((item == INVEN_LITE) && supplies_is_supply_object(o_ptr))
    {
        inven_drop_equipped_supply_light(item, amt, py, px);
        return;
    }

    /* Get local object */
    i_ptr = &object_type_body;

    /* Obtain local object */
    object_copy(i_ptr, o_ptr);

    /* Pack is a carried location, not an intrinsic property of a loose
     * Harness-stowable item.  A dropped item returns to its ready state when
     * it is next picked up. */
    if (object_can_choose_pack_or_harness(i_ptr))
        i_ptr->storage = OBJECT_STORAGE_HARNESS;

    /* Modify quantity */
    i_ptr->number = amt;
    /* Drop equipped gear directly. Taking it off into carried inventory
     * first can spread a stack across multiple slots before it is dropped. */
    bool equipped = player_inventory_handle_is_equipped(item);
    if (equipped)
        forget_carried_object_location(i_ptr);
    if (equipped || inventory_slot_is_quivered_arrow(item))
    {
        i_ptr->pickup = false;
        i_ptr->pickup_slot = -1;
    }

    if (player_oil_container_object(i_ptr))
    {
        if (!player_prepare_oil_container_drop(i_ptr, amt, &oil_to_drop,
                NULL))
            return;
    }

    /* Describe local object */
    object_desc(o_name, sizeof(o_name), i_ptr, true, 3);
    item_sentence_case(o_name, sizeof(o_name), log_language());

    if (player_light_destroyed_on_drop(i_ptr))
    {
        msg_format(i_ptr->number > 1
                ? "You discard %s; they are too spent to keep."
                : "You discard %s; it is too spent to keep.",
            o_name);

        inven_item_increase(item, -amt);
        inven_item_describe(item);
        inven_item_optimize(item);
        p_ptr->redraw |= (PR_MAP | PR_LIGHT);
        p_ptr->window |= (PW_MESSAGE);
        handle_stuff();
        return;
    }

    /* Message */
    msg_format("You drop %s (%c).", o_name, player_inventory_label(item));

    /* Drop it near the player */
    if (player_oil_container_object(i_ptr) && oil_to_drop > 0)
    {
        int oil_remaining = oil_to_drop;
        int unit_capacity = player_oil_container_unit_capacity(i_ptr);
        for (int n = 0; n < amt; n++)
        {
            object_type single_drop;
            object_wipe(&single_drop);
            object_copy(&single_drop, i_ptr);
            single_drop.number = 1;
            player_oil_container_set_fuel(&single_drop,
                MIN(oil_remaining, unit_capacity));
            oil_remaining -= MIN(oil_remaining, unit_capacity);
            drop_near(&single_drop, 0, py, px);
        }
    }
    else
    {
        drop_near(i_ptr, 0, py, px);
    }

    /* Modify, Describe, Optimize */
    inven_item_increase(item, -amt);
    inven_item_describe(item);
    inven_item_optimize(item);
}

/*
 * Combine items in the pack
 *
 * Note special handling of the "overflow" slot
 */
void combine_pack(void)
{
    bool flag = false;
    bool removed;

    /* Restart after a source entry disappears because physical compaction can
     * promote an expandable entry into the compatibility range. */
    do
    {
        removed = false;
        for (int i = player_pack_entry_count() - 1; i > 0 && !removed; i--)
        {
            int source_handle = player_pack_entry_handle_at(i);
            object_type* source = player_inventory_object(source_handle);

            if (!source || !source->k_idx)
                continue;

            for (int j = 0; j < i; j++)
            {
                object_type* target = player_pack_entry_at(j);

                if (!target || !target->k_idx || !object_similar(target, source))
                    continue;

                flag = true;
                object_absorb(target, source);
                p_ptr->window |= PW_INVEN;

                if (source->number == 0)
                {
                    inven_item_optimize(source_handle);
                    removed = true;
                }
                break;
            }
        }
    } while (removed);

    /* Message */
    if (flag)
        msg_print("You combine some items in your pack.");
}

static int pack_object_order_compare(const void* lhs, const void* rhs)
{
    const object_type* a = lhs;
    const object_type* b = rhs;
    bool a_known;
    bool b_known;
    s32b a_value;
    s32b b_value;

    if (a->tval != b->tval)
        return a->tval > b->tval ? -1 : 1;
    if (object_aware_p(a) != object_aware_p(b))
        return object_aware_p(a) ? -1 : 1;
    if (a->sval != b->sval)
        return a->sval < b->sval ? -1 : 1;

    a_known = object_known_p(a) && artefact_p(a);
    b_known = object_known_p(b) && artefact_p(b);
    if (a_known != b_known)
        return a_known ? -1 : 1;

    a_known = !object_known_p(a) && artefact_pseudo_p(a);
    b_known = !object_known_p(b) && artefact_pseudo_p(b);
    if (a_known != b_known)
        return a_known ? -1 : 1;

    a_known = object_known_p(a) && ego_item_p(a);
    b_known = object_known_p(b) && ego_item_p(b);
    if (a_known != b_known)
        return a_known ? -1 : 1;

    a_known = !object_known_p(a) && special_pseudo_p(a);
    b_known = !object_known_p(b) && special_pseudo_p(b);
    if (a_known != b_known)
        return a_known ? -1 : 1;

    if (a->tval == TV_LIGHT && a->timeout != b->timeout)
        return a->timeout > b->timeout ? -1 : 1;

    a_value = object_value(a);
    b_value = object_value(b);
    if (a_value != b_value)
        return a_value > b_value ? -1 : 1;
    if (a->weight != b->weight)
        return a->weight < b->weight ? -1 : 1;
    return 0;
}

/*
 * Silently reorder items in the pack after inventory changes.
 *
 * Note special handling of the "overflow" slot
 */
void reorder_pack(void)
{
    int count = player_pack_entry_count();
    object_type* ordered;
    bool flag = false;

    if (count < 2)
        return;

    ordered = mem_alloc_array(count, object_type);
    if (!ordered)
        return;

    for (int i = 0; i < count; i++)
        object_copy(&ordered[i], player_pack_entry_at(i));

    qsort(ordered, (size_t)count, sizeof(*ordered),
        pack_object_order_compare);

    for (int i = 0; i < count; i++)
    {
        object_type* destination = player_pack_entry_at(i);

        if (memcmp(destination, &ordered[i], sizeof(*destination)) != 0)
            flag = true;
        object_copy(destination, &ordered[i]);
    }
    ordered = mem_free(ordered);

    if (flag)
        p_ptr->window |= PW_INVEN;
}

/*
 * Check ground artifacts within 33-cell radius of player and mark as seen
 * Only checks changed positions (tracked via lastpx/lastpy) for efficiency
 */
void check_artifact_visibility(void)
{
    int x, y;
    int px = p_ptr->px;
    int py = p_ptr->py;
    static int last_px = -1;
    static int last_py = -1;
    
    /* First call - mark everything in radius */
    if (last_px < 0 || last_py < 0)
    {
        for (y = py - 33; y <= py + 33; y++)
        {
            for (x = px - 33; x <= px + 33; x++)
            {
                if (!in_bounds(y, x)) continue;
                
                /* Check objects at this location */
                s16b this_o_idx = cave_o_idx[y][x];
                while (this_o_idx)
                {
                    object_type* o_ptr = &o_list[this_o_idx];
                    
                    /* If artifact and not already seen */
                    if (o_ptr->name1 && !(o_ptr->ident & IDENT_ARTIFACT_SEEN))
                    {
                        /* Mark as seen */
                        o_ptr->ident |= IDENT_ARTIFACT_SEEN;
                        log_trace("Artifact %d marked as seen at (%d,%d)", o_ptr->name1, y, x);
                    }
                    
                    this_o_idx = o_ptr->next_o_idx;
                }
            }
        }
        last_px = px;
        last_py = py;
        return;
    }
    
    /* Player moved - check only new cells that entered the radius */
    int dx = px - last_px;
    int dy = py - last_py;
    
    if (dx == 0 && dy == 0) return; /* No movement */
    
    /* Check cells that entered the 66x66 radius */
    for (y = py - 33; y <= py + 33; y++)
    {
        for (x = px - 33; x <= px + 33; x++)
        {
            if (!in_bounds(y, x)) continue;
            
            /* Only check if this cell wasn't in the old radius */
            int old_dx = x - last_px;
            int old_dy = y - last_py;
            if (old_dx >= -33 && old_dx <= 33 && old_dy >= -33 && old_dy <= 33)
                continue; /* Was already checked */
            
            /* Check objects at this new location */
            s16b this_o_idx = cave_o_idx[y][x];
            while (this_o_idx)
            {
                object_type* o_ptr = &o_list[this_o_idx];
                
                /* If artifact and not already seen */
                if (o_ptr->name1 && !(o_ptr->ident & IDENT_ARTIFACT_SEEN))
                {
                    /* Mark as seen */
                    o_ptr->ident |= IDENT_ARTIFACT_SEEN;
                    log_trace("Artifact %d marked as seen at (%d,%d)", o_ptr->name1, y, x);
                }
                
                this_o_idx = o_ptr->next_o_idx;
            }
        }
    }
    
    last_px = px;
    last_py = py;
}
