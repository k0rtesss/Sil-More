#ifndef INCLUDED_OBJECT_AFFIX_H
#define INCLUDED_OBJECT_AFFIX_H

#include "angband.h"
#include "object/object-pval.h"

/* A signed C: bonus is a roll from one to its magnitude, or no roll at
 * zero. The low end of a penalty is the full penalty. */
static inline int ego_bonus_min(int bonus)
{
    return bonus > 0 ? 1 : bonus;
}

static inline int ego_bonus_max(int bonus)
{
    return bonus < 0 ? -1 : bonus;
}

/* Stats and skills have their own arrays. When an item also uses pval for
 * damage sides or tunneling, only those components may change that value.
 * Otherwise keep the traditional aggregate pval for existing callers. */
static inline bool object_pval_uses_component(u32b object_mask, u32b component_mask)
{
    u32b scalar = object_mask & (TR1_DAMAGE_SIDES | TR1_TUNNEL);
    return !scalar || (scalar & component_mask) != 0;
}

static inline void object_apply_affix_pval(object_type* item, u32b object_mask,
    u32b component_mask, int amount)
{
    if (object_pval_uses_component(object_mask, component_mask))
        item->pval += (s16b)amount;
    object_apply_pval_delta_with_mask(item, component_mask, amount);
}

/* Preserve the forge's conversion of e.g. 4d1 minus a side into 3d1.
 * Zero dice on non-weapons and zero protection on worn gear are valid. */
static inline void object_normalize_damage_dice(object_type* item,
    const object_kind* kind)
{
    if (kind->dd > 0)
    {
        if (!item->dd)
            item->dd = 1;
        if (!item->ds)
        {
            item->ds = 1;
            if (item->dd > 1)
                item->dd--;
        }
    }
}

#endif /* INCLUDED_OBJECT_AFFIX_H */
