/*
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
 *
 * This software may be copied and distributed for educational, research,
 * and not for profit purposes provided that this copyright and statement
 * are included in all such copies.  Other copyrights may also apply.
 */
#include "angband.h"
#include "ui/ui-language.h"
#include "ui/character-dump.h"
#include "ui/character-screen.h"
#include "object/object-desc.h"
#include "support/utf8.h"
#include "score/score_entry.h"
#include "score/score_logic.h"
#include "fs/io_sdl.h"
#include "fs/path.h"
#include "externs.h"
#include <stdio.h>
#include <string.h>

/* The save journal has no record IDs. Translate only recognisable game
 * entries, leaving free-form player text and unfamiliar old entries intact. */
static cptr journal_monster(cptr name, int object_case)
{
    cptr bare = prefix(name, "an ") ? name + 3 : prefix(name, "a ") ? name + 2 : name;
    for (int i = 1; z_info && r_info && r_name && i < z_info->r_max; ++i)
    {
        if (!r_info[i].name || !streq(bare, r_name + r_info[i].name))
            continue;
        if (streq(monster_language(), "en") && streq(ui_language(), "en"))
            return lore_text(name);
        if (object_case && streq(ui_language(), "hu"))
            return monster_ui_case_name(i, object_case);
        if (object_case && (streq(ui_language(), "bg") || language_uses_nordic_articles(ui_language())
            || streq(ui_language(), "nl")
            || language_is_west_slavic(ui_language())))
            return monster_ui_object_name(i);
        return monster_display_name(i);
    }
    return NULL;
}

void character_death_cause(char* out, size_t size, cptr cause)
{
    char name[256];
    SDL_utf8strlcpy(name, cause, sizeof(name));
    cptr hallucination = " (while hallucinating)", offscreen = " (offscreen)";
    bool hallucinating = suffix(name, hallucination);
    if (hallucinating) name[strlen(name) - strlen(hallucination)] = '\0';
    bool distant = suffix(name, offscreen);
    if (distant) name[strlen(name) - strlen(offscreen)] = '\0';
    cptr monster = journal_monster(name, 0);
    char display[512];
    strnfmt(display, sizeof(display), "%s%s", monster ? monster : ui_text(name),
        distant ? ui_text(offscreen) : "");
    if (hallucinating)
        strnfmt(out, size, ui_text("%s (while hallucinating)"), display);
    else
        SDL_utf8strlcpy(out, display, size);
}

bool character_note_date(char* out, size_t size, cptr date)
{
    static cptr const months[] = { "January", "February", "March", "April",
        "May", "June", "July", "August", "September", "October", "November", "December" };
    int day, year, used = 0;
    char month[24];
    if (sscanf(date, "%2d %23s %4d%n", &day, month, &year, &used) != 3 || date[used])
        return false;
    for (size_t i = 0; i < N_ELEMENTS(months); ++i)
    {
        if (!streq(month, months[i]) && !(strlen(month) == 3 && prefix(months[i], month)))
            continue;
        cptr translated = ui_text(months[i]);
        if (translated == months[i]) return false;
        /* Localize the displayed date only. Saved notes retain their
         * original English month and punctuation for later switches. */
        bool year_first = streq(ui_language(), "hu") || language_is_cjk(ui_language());
        strnfmt(out, size, ui_text("%d %s %d"), year_first ? year : day,
            translated, year_first ? day : year);
        return true;
    }
    return false;
}

static void journal_oath(char* out, size_t size, const ability_type* ability, int id)
{
    if (streq(ability_language(), "en"))
        strnfmt(out, size, "%s: %s", ability_display_name(ability), oath_name[id]);
    else
        SDL_utf8strlcpy(out, ability_story_text(oath_name_str(id)), size);
}

static bool journal_ability(char* out, size_t size, cptr note)
{
    if (!z_info || !b_info || !b_name || note[0] != '(' || !suffix(note, ")"))
        return false;
    for (int i = 0; i < z_info->b_max; ++i)
    {
        const ability_type* ability = &b_info[i];
        if (!ability->name) continue;
        cptr name = b_name + ability->name;
        if (streq(note, format("(%s)", name)))
        {
            strnfmt(out, size, "(%s)", ability_display_name(ability));
            return true;
        }
        if (ability->skilltype == S_PER && ability->abilitynum == PER_BANE
            && suffix(note, format("-%s)", name)))
        {
            /* A history record may belong to a different hero. */
            char label[256], target[96];
            int n = (int)strlen(note) - (int)strlen(name) - 3;
            if (n <= 0 || n >= (int)sizeof(target)) continue;
            strnfmt(target, sizeof(target), "%.*s", n, note + 1);
            ability_format_bane(label, sizeof(label), ability, target);
            strnfmt(out, size, "(%s)", label);
            return true;
        }
        if (ability->skilltype == S_WIL && ability->abilitynum == WIL_OATH)
        {
            for (int id = OATH_MERCY; id <= OATH_LIGHT; ++id)
            {
                if (!streq(note, format("(%s: %s)", name, oath_name[id]))) continue;
                char label[256];
                journal_oath(label, sizeof(label), ability, id);
                strnfmt(out, size, "(%s)", label);
                return true;
            }
        }
    }
    return false;
}

/* Old journals store the rendered artefact name, not a serial. Match the
 * full English name, including its kind, since several owners have more
 * than one artefact. Never regenerate a random or player-forged name. */
static cptr journal_artefact(char* out, size_t size, cptr name, bool owner_only)
{
    if (adult_rand_artefacts || !z_info || !a_info || !k_info || !k_name)
        return name;
    for (int id = 1; id < z_info->art_norm_max; ++id)
    {
        const artefact_type* art = &a_info[id];
        if (!art->name[0] || !suffix(name, art->name)) continue;
        if (owner_only)
        {
            if (!streq(name, art->name)) continue;
            /* The reward note stores only the name suffix. Multiple items
             * can belong to the same person, so do not infer a base kind. */
            cptr pattern = item_entry("A", id, false);
            if (!pattern) return lore_text(name);
            cptr slot = strchr(pattern, '#');
            if (!slot) return name;
            /* In Japanese, Korean and Chinese the owner comes first.
             * Keep the generic noun, since the archive gives no base kind. */
            if (language_is_cjk(item_language()))
            {
                cptr noun = item_translation("artefact", false);
                if (!noun || !*noun) return name;
                strnfmt(out, size, "%.*s%s%s", (int)(slot - pattern),
                    pattern, noun, slot + 1);
                return out;
            }
            strnfmt(out, size, "%.*s%s", (int)(slot - pattern), pattern,
                slot + 1 + strspn(slot + 1, " "));
            size_t len = strlen(out);
            while (len && out[len - 1] == ' ') out[--len] = '\0';
            return out;
        }
        int k = lookup_kind(art->tval, art->sval);
        if (!k || !k_info[k].name) continue;
        cptr base = k_name + k_info[k].name;
        if (prefix(base, "& ")) base += 2;
        char english[256];
        size_t n = 0;
        for (; *base && n + 1 < sizeof(english); ++base)
            if (*base != '~') english[n++] = *base;
        strnfmt(english + n, sizeof(english) - n, " %s", art->name);
        if (!streq(prefix(name, "The ") ? name + 4 : name, english)) continue;
        object_type obj = { 0 };
        obj.k_idx = k;
        obj.tval = art->tval;
        obj.sval = art->sval;
        obj.name1 = id;
        obj.number = 1;
        bool seen = k_info[k].everseen;
        object_desc_spoil(out, size, &obj, true, 0);
        k_info[k].everseen = seen;
        /* Known named weapons take the definite form in these journals.
         * Leave unknown labels and mixed item languages alone. */
        if (streq(ui_language(), "nb") || streq(ui_language(), "sv"))
            item_inflect(out, size, ui_language(), "definite");
        return out;
    }
    return name;
}

/* Older notes may already contain the local item name. Inflect a copy
 * only when a catalogued Hungarian noun is visible in the journal. */
static cptr journal_found_item(char* out, size_t size, cptr name)
{
    cptr item = journal_artefact(out, size, name, false);
    if (!streq(ui_language(), "hu")) return item;
    if (item != out) SDL_utf8strlcpy(out, item, size);
    hungarian_item_question_name(out, size, "accusative");
    return out;
}

/* An archived Ring of Strength can include a material from an earlier
 * run. Match the original flavour by its own name, never by today's
 * random assignment. The caller still checks the exact end of the kind. */
static cptr journal_forge_flavour(cptr bare, int tval, cptr kind, cptr* appearance)
{
    if (prefix(bare, kind)) return bare + strlen(kind);
    if (!flavor_info || !flavor_text) return NULL;
    for (int i = 1; i < z_info->flavor_max; i++)
    {
        if (flavor_info[i].tval != tval || !flavor_info[i].text) continue;
        cptr material = flavor_text + flavor_info[i].text;
        if (!prefix(bare, material)) continue;
        cptr rest = bare + strlen(material);
        if (*rest != ' ' || !prefix(rest + 1, kind)) continue;
        *appearance = item_entry("F", i, false);
        return *appearance ? rest + 1 + strlen(kind) : NULL;
    }
    return NULL;
}

/* Only match an entire English enchantment. The first pass finds the
 * base noun. Resolve repeated names like Stealthy against its actual kind. */
static int journal_forge_affix(cptr* text, const object_kind* kind, bool before)
{
    if (!e_info || !e_name || (!before && **text != ' ')) return 0;
    cptr start = before ? *text : *text + 1;
    for (int i = 1; i < z_info->e_max; ++i)
    {
        const ego_item_type* e = &e_info[i];
        if (!e->name) continue;
        cptr raw = e_name + e->name;
        if (ego_name_is_prefix(raw) != before) continue;
        size_t len = strlen(raw) - (before ? 2 : 0);
        if (!len || strncmp(start, before ? raw + 1 : raw, len)
            || (before && start[len] != ' '))
            continue;
        if (kind)
        {
            int n;
            for (n = 0; n < EGO_TVALS_MAX; ++n)
                if (kind->tval == e->tval[n] && kind->sval >= e->min_sval[n]
                    && kind->sval <= e->max_sval[n]) break;
            if (n == EGO_TVALS_MAX) continue;
        }
        *text = start + len + (before ? 1 : 0);
        return i;
    }
    return 0;
}

/* Older forge notes contain a rendered English name and combat stats.
 * Only replace a complete base kind and, for artefacts, the exact default
 * owner. Custom names, inscriptions and unknown formats remain untouched. */
static cptr journal_forged_item(char* out, size_t size, cptr name,
    int hero_id, cptr hero_name)
{
    if (!z_info || !k_info || !k_name || !language_has_full_translation(item_language()))
        return name;
    bool artefact = prefix(name, "The ");
    cptr bare = artefact ? name + 4 : prefix(name, "an ") ? name + 3
        : prefix(name, "a ") ? name + 2 : NULL;
    bool cjk = language_is_cjk(item_language());
    int count = 1;
    if (!bare && cjk)
    {
        /* Some armour has no article, and a quantity replaces the article
         * for a bundle of throwing weapons or arrows. */
        bare = name;
        size_t digits = strspn(name, "0123456789");
        if (digits > 0 && digits <= 3 && name[digits] == ' ')
        {
            count = atoi(name);
            if (count < 2 || count > 255) return name;
            bare = name + digits + 1;
        }
    }
    if (!bare || (artefact && (!hero_name || !*hero_name)))
        return name;

    cptr unmodified = bare;
    if (cjk && !artefact) journal_forge_affix(&bare, NULL, true);
    for (int k = 1; k < z_info->k_max; ++k)
    {
        if (!k_info[k].name) continue;
        cptr raw = k_name + k_info[k].name;
        int tval = k_info[k].tval;
        char kind[256], owner[128];
        if (strlen(raw) >= sizeof(kind)) continue;
        cptr appearance = NULL, stats;
        cptr type = tval == TV_RING ? "Ring" : tval == TV_AMULET ? "Amulet"
            : tval == TV_HORN ? "Horn" : NULL;
        if (cjk && type && !artefact && count == 1 && unmodified != name
            && !prefix(raw, "& "))
        {
            strnfmt(kind, sizeof(kind), "%s of %s", type, raw);
            stats = journal_forge_flavour(bare, tval, kind, &appearance);
            if (!stats) continue;
        }
        else
        {
            if (!prefix(raw, "& ") && !(cjk && tval == TV_SOFT_ARMOR)) continue;
            if (unmodified == name && prefix(raw, "& ")) continue;
            strip_name(kind, k);
            if (count > 1)
            {
                int sval = k_info[k].sval;
                if (tval != TV_ARROW && !(tval == TV_SWORD && sval == SV_DAGGER)
                    && !(tval == TV_POLEARM && (sval == SV_SPEAR || sval == SV_HAND_AXE)))
                    continue;
                SDL_strlcat(kind, "s", sizeof(kind));
            }
            if (!prefix(bare, kind)) continue;
            stats = bare + strlen(kind);
        }
        int pre = 0, post = 0;
        if (cjk && !artefact)
        {
            if (bare != unmodified)
            {
                cptr check = unmodified;
                pre = journal_forge_affix(&check, &k_info[k], true);
                if (!pre || check != bare) continue;
            }
            post = journal_forge_affix(&stats, &k_info[k], false);
        }
        /* A number replaces "The" on a bundle forged as an artefact.
         * Prefer a real enchantment if it matches the same suffix. */
        bool owned = artefact;
        if (artefact || (count > 1 && !pre && !post && hero_name && *hero_name))
        {
            strnfmt(owner, sizeof(owner), " of %s", hero_name);
            owned = prefix(stats, owner);
            if (artefact && !owned) continue;
            if (owned) stats += strlen(owner);
        }
        if (*stats && !prefix(stats, " (") && !prefix(stats, " [")
            && !prefix(stats, " <") && !prefix(stats, " {"))
            continue;
        if (!object_kind_translated_name(out, size, k)) return name;
        if (owned) object_append_forged_name_for(out, size, k, owner + 1, hero_id, hero_name);
        if (count > 1 || pre || post)
        {
            object_type stack = { 0 };
            stack.k_idx = k;
            stack.tval = tval;
            stack.sval = k_info[k].sval;
            stack.number = (byte)count;
            if (owned)
            {
                char label[512];
                SDL_utf8strlcpy(label, out, sizeof(label));
                object_counted_name(out, size, &stack, label);
            }
            else
            {
                object_set_ego_prefix(&stack, pre);
                object_set_ego_suffix(&stack, post);
                bool seen = k_info[k].everseen;
                object_desc_spoil(out, size, &stack, true, 0);
                k_info[k].everseen = seen;
            }
        }
        if (appearance)
        {
            SDL_strlcat(out, " (", size);
            SDL_strlcat(out, appearance, size);
            SDL_strlcat(out, ")", size);
        }
        if (cjk && tval == TV_LIGHT && prefix(stats, " ("))
        {
            int turns = 0, used = 0;
            cptr units = item_translation("turns", false);
            cptr slot = units ? strchr(units, '#') : NULL;
            if (slot && sscanf(stats, " (%6d turns)%n", &turns, &used) == 1
                && used > 0 && turns >= 0)
            {
                SDL_strlcat(out, format(" (%.*s%d%s)", (int)(slot - units),
                    units, turns, slot + 1), size);
                stats += used;
            }
        }
        SDL_strlcat(out, stats, size);
        return out;
    }
    return name;
}

/* Keep automatic entries readable after a language switch, using the
 * existing save format. Do not lose a custom label or inscription if the
 * old English spelling cannot reproduce the actual inventory text. */
cptr character_note_item_name(char* buf, size_t size, const object_type* obj,
    cptr display, bool forged)
{
    if (!language_is_cjk(item_language())) return display;
    char check[1024];
    object_desc_journal(buf, size, obj, forged);
    cptr restored = forged ? journal_forged_item(check, sizeof(check), buf,
        p_ptr ? p_ptr->pcharacter : -1, op_ptr ? op_ptr->full_name : NULL)
        : journal_artefact(check, sizeof(check), buf, false);
    return restored == check && streq(restored, display) ? buf : display;
}

void character_note_format(char* out, size_t size, cptr note)
{
    character_note_format_for_hero(out, size, note, p_ptr ? p_ptr->pcharacter : -1,
        op_ptr ? op_ptr->full_name : NULL);
}

void character_note_format_for_hero(char* out, size_t size, cptr note,
    int hero_id, cptr hero_name)
{
    static cptr const fixed[] = {
        "You returned empty handed.",
        "You brought back a Silmaril from Morgoth's crown!",
        "You brought back two Silmarils from Morgoth's crown!",
        "You brought back all three Silmarils from Morgoth's crown!",
        "You brought back so many Silmarils that people should be suspicious!",
        "You kept your oath to the very end.",
        "You passed from the world, but the stain of a faithless heart remains. You will be remembered not for your deeds, but as a shameful Oathbreaker.",
        "The Valar hail your impossible triumph and pour out their blessing.",
        "Fell through a crumbling stair", "Broke your oath", "Fell into a chasm",
        "Fell through a false floor", "Fell through the floor with a horn blast.",
        "Destroyed one of Morgoth's forges", "Entered the forge 'Orodruth'",
        "Heard the summons of the Dark Lord", "Cut a Silmaril from Morgoth's crown",
        "Varda unlocked the Oath of Light.",
        "Failed Varda's quest by leaving Duruin's Bastion behind.",
        "Varda sent me to destroy Duruin and cleanse his bastion.",
        "Aulë has challenged me to use his forge to create an item."
    };
    for (size_t i = 0; i < N_ELEMENTS(fixed); ++i)
    {
        /* Previous journals cut notes at 119 bytes. The separately saved
         * milestone record has a 95-byte text field. */
        if (streq(note, fixed[i]) || ((strlen(note) == 119 || strlen(note) == 95)
            && prefix(fixed[i], note)))
        {
            SDL_utf8strlcpy(out, ui_text(fixed[i]), size);
            return;
        }
    }
    if (oath_info && oath_name_text && z_info && prefix(note, "You "))
    {
        for (int id = OATH_MERCY; id <= OATH_LIGHT; ++id)
        {
            cptr death = oath_death_message(id);
            if (death && *death && (streq(note, death)
                    || ((strlen(note) == 119 || strlen(note) == 95) && prefix(death, note))))
            {
                SDL_utf8strlcpy(out, ability_story_text(death), size);
                return;
            }
        }
    }
    if (journal_ability(out, size, note)) return;

    static cptr const patterns[] = {
        "Slain by %s.", "Died on %s.", "You escaped the Iron Hells on %s.",
        "On %s you broke the illusion binding Morgoth to his throne.",
        "Encountered %s", "Destroyed %s", "Slew %s", "Entered %s",
        "Left without entering %s", "Challenge: %s", "Dark Lord's summons drained %s",
        "Varda blessed me with the radiant artefact %s and unlocked the Oath of Light."
    };
    for (size_t i = 0; i < N_ELEMENTS(patterns); ++i)
    {
        cptr pattern = patterns[i];
        cptr slot = strstr(pattern, "%s");
        size_t start = (size_t)(slot - pattern);
        size_t end = strlen(slot + 2);
        if (strncmp(note, pattern, start) || strlen(note) <= start + end
            || !suffix(note, slot + 2))
            continue;
        char arg[512], translated[512];
        strnfmt(arg, sizeof(arg), "%.*s", (int)(strlen(note) - start - end), note + start);
        cptr value = arg;
        if (prefix(pattern, "Slain by "))
        {
            character_death_cause(translated, sizeof(translated), arg);
            value = translated;
        }
        else if (prefix(pattern, "Died on ") || prefix(pattern, "You escaped ")
            || prefix(pattern, "On "))
        {
            if (character_note_date(translated, sizeof(translated), arg)) value = translated;
        }
        else if (prefix(pattern, "Encountered ") || prefix(pattern, "Destroyed ")
            || prefix(pattern, "Slew "))
        {
            bool hu = streq(ui_language(), "hu");
            bool with = hu && prefix(pattern, "Encountered ");
            cptr monster = journal_monster(arg, with ? MDESC_INSTRUMENTAL : MDESC_OBJE);
            if (hu && !monster) break;
            if (monster) value = monster;
            if (hu && !streq(monster_language(), "hu"))
            {
                strnfmt(translated, sizeof(translated), ui_text(with
                    ? "the creature %s (instrumental)" : "the creature %s (accusative)"),
                    monster);
                value = translated;
            }
        }
        else if (prefix(pattern, "Varda "))
        {
            value = journal_artefact(translated, sizeof(translated), arg, true);
            if (value == translated && language_is_cjk(item_language()))
            {
                cptr whole = "Varda blessed me with the radiant %s and unlocked the Oath of Light.";
                if (streq(ui_language(), "en") || ui_text(whole) != whole)
                    pattern = whole;
            }
        }
        else
        {
            cptr key = arg;
            if (streq(ui_language(), "hu") && prefix(pattern, "Dark Lord's summons"))
            {
                strnfmt(translated, sizeof(translated), "my %s", arg);
                key = translated;
            }
            value = ui_text(key);
            if (value == key && !streq(ui_language(), "en")) break;
        }
        strnfmt(out, size, ui_text(pattern), value);
        return;
    }
    if (prefix(note, "Found "))
    {
        char name[512], translated[512];
        SDL_utf8strlcpy(name, note + 6, sizeof(name));
        char* from = strstr(name, " (from ");
        int depth, consumed = 0;
        if (from && sscanf(from, " (from %d ft)%n", &depth, &consumed) == 1
            && consumed > 0 && !from[consumed])
        {
            *from = '\0';
            strnfmt(out, size, ui_text("Found %s (from %d ft)"),
                journal_found_item(translated, sizeof(translated), name), depth);
        }
        else
            strnfmt(out, size, ui_text("Found %s"),
                journal_found_item(translated, sizeof(translated), name));
        return;
    }
    if (prefix(note, "Made ") && suffix(note, " lb"))
    {
        cptr weight = strrchr(note, '.');
        if (weight)
        {
            while (weight > note + 5 && weight[-1] >= '0' && weight[-1] <= '9')
                --weight;
            int whole, fraction, used = 0;
            if (weight > note + 6 && weight[-1] == ' '
                && sscanf(weight, "%8d.%1d lb%n", &whole, &fraction, &used) == 2
                && used > 0 && !weight[used])
            {
                /* The ledger rejoins wrapped rows with one space. The live
                 * journal has two spaces before the final weight. */
                cptr end = weight - 1;
                while (end > note + 5 && end[-1] == ' ') --end;
                char name[768], translated[1024];
                strnfmt(name, sizeof(name), "%.*s", (int)(end - note - 5), note + 5);
                cptr item = journal_forged_item(translated, sizeof(translated), name,
                    hero_id, hero_name);
                if (item == name && end == weight - 1)
                    SDL_utf8strlcpy(out, note, size);
                else
                    strnfmt(out, size, ui_text("Made %s  %d.%d lb"), item, whole, fraction);
                return;
            }
        }
    }
    /* No automatic event matched. Player notes may contain '%' and names. */
    SDL_utf8strlcpy(out, note, size);
}

static void journal_line(char* out, size_t size, cptr line, bool first)
{
    cptr start = "Entered Angband on ";
    if (prefix(line, start))
    {
        char date[96];
        cptr raw = line + strlen(start);
        strnfmt(out, size, ui_text("Entered Angband on %s"),
            character_note_date(date, sizeof(date), raw) ? date : raw);
        return;
    }
    if (first && p_info && p_name && z_info)
    {
        for (int race = 0; race < z_info->p_max; ++race)
        {
            if (!p_info[race].name) continue;
            cptr race_name = p_name + p_info[race].name;
            cptr ending = format(" of the %s", race_name);
            if (!suffix(line, ending)) continue;
            char player[256];
            strnfmt(player, sizeof(player), "%.*s", (int)(strlen(line) - strlen(ending)), line);
            strnfmt(out, size, ui_text("%s of the %s"),
                character_display_name(p_ptr->pcharacter, player), ui_story_text(race_name));
            return;
        }
    }
    if (streq(line, "   Turn     Depth   Note"))
    {
        SDL_utf8strlcpy(out, ui_text("   Turn     Depth   Note"), size);
        return;
    }

    /* A saved entry starts with the turn, two spaces, a padded depth and
     * three spaces. Older saves can have a translated depth label. */
    cptr turn_start = line + strspn(line, " ");
    cptr after_turn = turn_start + strspn(turn_start, "0123456789,");
    if (turn_start != after_turn && prefix(after_turn, "  "))
    {
        cptr field = after_turn + strspn(after_turn, " ");
        cptr end = strstr(field, "   ");
        if (end && end - field < 48)
        {
            char depth[48], display[96], body[1536];
            strnfmt(depth, sizeof(depth), "%.*s", (int)(end - field), field);
            if (suffix(depth, " ft"))
            {
                depth[strlen(depth) - 3] = '\0';
                strnfmt(display, sizeof(display), ui_text("%s ft"), depth);
            }
            else SDL_utf8strlcpy(display, ui_text(depth), sizeof(display));
            character_note_format(body, sizeof(body), end + 3);
            size_t used = strnfmt(out, size, "%.*s  %*s%s   ", (int)(after_turn - line), line,
                MAX(0, 8 - utf8_display_width_n(display, (int)strlen(display))), "", display);
            /* Only localize the archived number columns, never a player's note. */
            if (language_uses_nordic_articles(ui_language())
                || streq(ui_language(), "nl") || streq(ui_language(), "hu"))
            {
                bool spaced = streq(ui_language(), "nb") || streq(ui_language(), "sv")
                || streq(ui_language(), "hu");
                char separator = spaced ? ' ' : '.';
                for (size_t i = 1; i + 1 < used; ++i)
                    if (out[i] == ',' && SDL_isdigit(out[i-1]) && SDL_isdigit(out[i+1]))
                        out[i] = separator;
            }
            strnfcat(out, size, &used, "%s", body);
            return;
        }
    }
    SDL_utf8strlcpy(out, line, size);
}

char* character_notes_display(void)
{
    if (streq(ui_language(), "en") && streq(ability_language(), "en")
        && streq(monster_language(), "en") && streq(character_language(), "en")
        && streq(item_language(), "en"))
        return SDL_strdup(lore_text(notes_buffer));

    size_t capacity = strlen(notes_buffer) + 1, used = 0;
    char* result = SDL_malloc(capacity);
    if (!result) return NULL;
    result[0] = '\0';
    for (cptr cursor = notes_buffer; *cursor;)
    {
        bool first = cursor == notes_buffer;
        char line[1024] = "", display[2048];
        /* Reassemble legacy hard wraps before matching a game event.
         * The writer keeps the separating space or hyphen on the first row. */
        for (;;)
        {
            size_t length = strcspn(cursor, "\n");
            size_t offset = strlen(line);
            size_t take = MIN(length, sizeof(line) - offset - 1);
            memcpy(line + offset, cursor, take);
            line[offset + take] = '\0';
            cursor += length;
            if (*cursor) ++cursor;
            if (!prefix(cursor, "                    ")) break;
            cursor += 20;
        }
        /* Older writers added a space after the last wrapped word. */
        size_t length = strlen(line);
        if (length && line[length - 1] == ' ') line[length - 1] = '\0';
        journal_line(display, sizeof(display), line, first);
        length = strlen(display);
        if (used + length + 2 > capacity)
        {
            capacity = MAX(capacity * 2, used + length + 2);
            char* next = SDL_realloc(result, capacity);
            if (!next)
            {
                SDL_free(result);
                return NULL;
            }
            result = next;
        }
        memcpy(result + used, display, length);
        used += length;
        result[used++] = '\n';
        result[used] = '\0';
    }
    return result;
}

static char mini_screenshot_char[7][7];
static byte mini_screenshot_attr[7][7];

errr file_character(cptr name, bool full)
{
    int i;

    SDL_IOStream* fd;

    SDL_IOStream* fff = NULL;

    char o_name[1024];

    char buf[1024];
    bool has_effective_equipment = false;

    ability_type* b_ptr;

    bool challenges = false;

    high_score the_score;

    /* Unused parameter */
    (void)full;

    /* Build the filename */
    path_build(buf, sizeof(buf), ANGBAND_DIR_USER, name);

    /* File type is "TEXT" */
    FILE_TYPE(FILE_TYPE_TEXT);

    /* Check for existing file */
    fd = sdl_fopen(buf, "rb");

    /* Existing file */
    if (fd)
    {
        char out_val[1280];

        /* Close the file */
        sdl_fclose(fd);

        /* Build query */
        strnfmt(out_val, sizeof(out_val), ui_text("Replace existing file %s? "), buf);

        /* Ask */
        if (get_check(out_val))
            fd = NULL;
    }

    /* Open the non-existing file */
    if (!fd)
        fff = sdl_fopen(buf, "w");

    /* Invalid file */
    if (!fff)
        return (-1);

    void (*old_hook)(byte, cptr) = text_out_hook;
    void (*old_flags)(const object_type*, u32b*, u32b*, u32b*) = object_info_out_flags;
    SDL_IOStream* old_file = text_out_file;
    int old_wrap = text_out_wrap, old_indent = text_out_indent;
    text_out_hook = text_out_to_file;
    text_out_file = fff;

    /* Begin dump */
    SDL_IOprintf(fff, "  [%s %s %s]\n\n", lore_text(VERSION_NAME), VERSION_STRING,
        ui_text("Character Dump"));

    if (!streq(ui_language(), "en") || !streq(ability_language(), "en")
        || !streq(character_language(), "en") || utf8_has_non_ascii(op_ptr->full_name)
        || utf8_has_non_ascii(p_ptr->history))
        character_sheet_export(fff);
    else
    {
        int x, y;
        byte a;
        char c;
        /* Export a complete sheet independently of the current phone viewport.
         * The name and first attribute occupy rows 0 and 1, and history may
         * extend beyond the visible screen.  Keep the caller's screen intact. */
        term dump_term;
        term* caller_term = Term;
        int last_row = 0;
        term_init(&dump_term, 80, 255, 16);
        Term_activate(&dump_term);
        display_player(0);

        for (y = 0; y < dump_term.hgt; y++)
        {
            for (x = 0; x < dump_term.wid; x++)
            {
                if (dump_term.scr->c[y][x] != ' ')
                    last_row = y;
            }
        }

        for (y = 0; y <= last_row; y++)
        {
            /* Dump each row */
            for (x = 0; x < dump_term.wid; x++)
            {
                /* Get the attr/char */
                (void)(Term_what(x, y, &a, &c));

                /* Dump it */
                buf[x] = c;
            }

            /* Back up over spaces */
            while ((x > 0) && (buf[x - 1] == ' '))
                --x;

            /* Terminate */
            buf[x] = '\0';

            /* End the row */
            SDL_IOprintf(fff, "%s\n", buf);
        }

        Term_activate(caller_term);
        term_nuke(&dump_term);
    }

    /* If dead, dump last messages and a mini screenshot */
    if (p_ptr->is_dead)
    {
        int x, y;

        i = message_num();
        if (i > 15)
            i = 15;
        SDL_IOprintf(fff, "\n  [%s]\n\n", ui_text("Last Messages"));
        while (i-- > 0)
        {
            SDL_IOprintf(fff, "> %s\n", log_text(message_str((s16b)i)));
        }
        SDL_IOprintf(fff, "\n");

        SDL_IOprintf(fff, "\n  [%s]\n\n", ui_text("Screenshot"));

        // simple screenshot for those who died in Angband
        if (!p_ptr->escaped)
        {
            for (y = 0; y <= 6; y++)
            {
                SDL_IOprintf(fff, "  ");
                for (x = 0; x <= 6; x++)
                {
                    unsigned char cell = (unsigned char)mini_screenshot_char[y][x];
                    SDL_IOprintf(fff, "%c", cell >= 32 && cell < 127 ? cell : ' ');
                }
                SDL_IOprintf(fff, "\n");
            }
        }

        // Special Screenshot for escapees
        else
        {
            // grass
            SDL_IOprintf(fff, "  .......\n");
            SDL_IOprintf(fff, "  ~...#..\n");
            SDL_IOprintf(fff, "  ~~.....\n");
            SDL_IOprintf(fff, "  .~.@...\n");
            SDL_IOprintf(fff, "  .~~...#\n");
            SDL_IOprintf(fff, "  ..~~...\n");
            SDL_IOprintf(fff, "  ...~...\n");
        }
        SDL_IOprintf(fff, "\n");
    }

    for (i = INVEN_WIELD; i < INVEN_TOTAL; i++)
    {
        if (inventory[i].k_idx
            && player_equipment_slot_counts_as_equipped(i))
        {
            has_effective_equipment = true;
            break;
        }
    }

    /* Dump the equipment */
    if (has_effective_equipment)
    {
        SDL_IOprintf(fff, "\n  [%s]\n\n", ui_text("Equipment"));
        for (i = INVEN_WIELD; i < INVEN_TOTAL; i++)
        {
            object_type* o_ptr = &inventory[i];

            if (!o_ptr->k_idx
                || !player_equipment_slot_counts_as_equipped(i))
            {
                continue;
            }
            object_desc_display(o_name, sizeof(o_name), o_ptr, true, 3);

            /* Display the weight if needed */
            if (o_ptr->weight
                && ((o_ptr->tval == TV_SWORD) || (o_ptr->tval == TV_POLEARM)
                    || (o_ptr->tval == TV_HAFTED) || (o_ptr->tval == TV_DIGGING)
                    || (o_ptr->tval == TV_BOW)))
            {
                int wgt = o_ptr->weight * o_ptr->number;
                char wgt_buf[80];

                strnfmt(wgt_buf, sizeof(wgt_buf), ui_text(" %d.%1d lb"), wgt / 10, wgt % 10);
                SDL_strlcat(o_name, wgt_buf, sizeof(o_name));
            }

            SDL_IOprintf(fff, "%c) %s\n", index_to_label(i), o_name);

            /* Describe random object attributes */
            identify_random_gen(o_ptr);
        }
        SDL_IOprintf(fff, "\n\n");
    }

    if (player_quiver_store_entry_count() > 0)
    {
        SDL_IOprintf(fff, "  [%s]\n\n", format(ui_text("Quiver: %d/%d arrows"),
            player_quiver_arrow_count(), QUIVER_ARROW_CAPACITY));
        for (i = 0; i < player_quiver_store_entry_count(); i++)
        {
            object_type* o_ptr = player_quiver_store_entry_at(i);
            object_desc_display(o_name, sizeof(o_name), o_ptr, true, 3);
            SDL_IOprintf(fff, "%c) %s\n", I2A(i), o_name);
            identify_random_gen(o_ptr);
        }
        SDL_IOprintf(fff, "\n");
    }

    /* Dump the inventory */
    SDL_IOprintf(fff, "  [%s]\n\n", ui_text("Inventory"));
    for (i = 0; i < player_pack_entry_count(); i++)
    {
        object_type* o_ptr = player_pack_entry_at(i);

        object_desc_display(o_name, sizeof(o_name), o_ptr, true, 3);

        /* Display the weight if needed */
        if (o_ptr->weight
            && ((o_ptr->tval == TV_SWORD) || (o_ptr->tval == TV_POLEARM)
                || (o_ptr->tval == TV_HAFTED) || (o_ptr->tval == TV_DIGGING)
                || (o_ptr->tval == TV_BOW)))
        {
            int wgt = o_ptr->weight * o_ptr->number;
            char wgt_buf[80];

            strnfmt(wgt_buf, sizeof(wgt_buf), ui_text(" %d.%1d lb"), wgt / 10, wgt % 10);
            SDL_strlcat(o_name, wgt_buf, sizeof(o_name));
        }

        SDL_IOprintf(fff, "%c) %s\n", index_to_label(i), o_name);

        /* Describe random object attributes */
        identify_random_gen(o_ptr);
    }

    // Dump abilities.
    SDL_IOprintf(fff, "\n\n  [%s]\n\n", ui_text("Abilities"));
    for (i = 0; i < z_info->b_max; i++)
    {
        b_ptr = &b_info[i];

        if (!b_ptr->name)
            continue;

        if (p_ptr->innate_ability[b_ptr->skilltype][b_ptr->abilitynum])
        {
            if (b_ptr->skilltype == S_PER && b_ptr->abilitynum == PER_BANE
                && p_ptr->bane_type > 0)
            {
                char label[128];
                ability_format_bane(label, sizeof(label), b_ptr, bane_name[p_ptr->bane_type]);
                SDL_IOprintf(fff, "%s\n", label);
            }
            else if (b_ptr->skilltype == S_WIL && b_ptr->abilitynum == WIL_OATH
                && p_ptr->oath_type > 0)
            {
                char label[256];
                journal_oath(label, sizeof(label), b_ptr, p_ptr->oath_type);
                SDL_IOprintf(fff, "%s%s\n", label,
                    oath_invalid(p_ptr->oath_type) ? ui_text(" (Broken)") : "");
            }
            else
                SDL_IOprintf(fff, "%s\n", ability_display_name(b_ptr));
        }
    }

    SDL_IOprintf(fff, "\n\n  [%s]\n\n", ui_text("Enemies"));

    for (i = 1; i < z_info->r_max - 1; i++)
    {
        monster_race* r_ptr = &r_info[i];
        monster_lore* l_ptr = &l_list[i];

        if (!l_ptr->psights && !l_ptr->pkills)
        {
            continue;
        }

        if (r_ptr->flags1 & (RF1_UNIQUE))
        {
            /* Print a message */
            SDL_IOprintf(fff, "  %-7s %s \n", ui_text(l_ptr->pkills ? "(slain)" : "(seen)"),
                monster_display_name(i));
        }
        else
        {
            /* Print a message */
            SDL_IOprintf(fff, "%3d /%3d  %-40s\n", l_ptr->pkills, l_ptr->psights,
                monster_display_name(i));
        }
    }

    // Dump found artefacts if dead.
    if (p_ptr->is_dead)
    {
        SDL_IOprintf(fff, "\n\n  [%s]\n\n", ui_text("Artefacts"));

        // Just go to the end of the normal artefacts list, don't also grab
        // forged artefacts.
        for (i = 0; i < z_info->art_norm_max; i++)
        {
            artefact_type* a_ptr;
            object_type* o_ptr;
            object_type object_type_body;
            o_ptr = &object_type_body;

            a_ptr = &a_info[i];
            if (a_ptr->cur_num == 0)
                continue;

            u64b saved_state = Rand_state_export();
            bool made = make_fake_artefact(o_ptr, i);
            Rand_state_pop(saved_state);
            if (!made) continue;
            bool seen = k_info[o_ptr->k_idx].everseen;
            object_desc_spoil(o_name, sizeof(o_name), o_ptr, true, 0);
            k_info[o_ptr->k_idx].everseen = seen;

            SDL_IOprintf(
                fff, "%s %s\n", lore_text(o_name), a_ptr->found_num > 0 ? ui_text("(found)") : "");
        }
    }

    SDL_IOprintf(fff, "\n\n  [%s]\n\n", ui_text("Notes"));

    /* Translate whole notes for export; the saved journal stays canonical. */
    char* journal = character_notes_display();
    SDL_IOprintf(fff, "%s", journal ? journal : notes_buffer);
    SDL_free(journal);

    SDL_IOprintf(fff, "\n");

    /* Count options */
    for (i = OPT_BIRTH; i < OPT_CHEAT; i++)
    {
        if (option_desc[i] && op_ptr->opt[i])
        {
            challenges = true;
        }
    }

    if (challenges)
    {
        /* Dump options */
        SDL_IOprintf(fff, "  [%s]\n\n", ui_text("Challenges"));

        /* Dump options */
        for (i = OPT_BIRTH; i < OPT_CHEAT; i++)
        {
            if (option_desc[i] && op_ptr->opt[i])
            {
                SDL_IOprintf(fff, "%-45s\n", ui_text(option_desc[i]));
            }
        }
    }

    /* Skip some lines */
    SDL_IOprintf(fff, "\n\n");

    // display a "score"
    create_score(&the_score);
    SDL_IOprintf(fff, "  ['%s' %.9d]\n\n", ui_text("Score"), score_points(&the_score));

    /* Close it */
    sdl_fclose(fff);

    text_out_file = old_file;
    text_out_hook = old_hook;
    object_info_out_flags = old_flags;
    text_out_wrap = old_wrap;
    text_out_indent = old_indent;

    /* Success */
    return (0);
}


static void get_tile(int row, int col, byte* a_def, char* c_def)
{
    byte a;
    char c;

    /* Get the tile from the screen */
    a = Term->scr->a[row][col];
    c = Term->scr->c[row][col];

    /* Return the tile */
    *a_def = a;
    *c_def = c;
}

void mini_screenshot(void)
{
    int x, y, wid, hgt;
    byte a;
    char c;

    int player_y = 0, player_x = 0;

    // These widths and heights are meant to be bigger than the biggest possible
    // terminal window They are a bit of a hack.
    char screen_char[100][200];
    byte screen_attr[100][200];

    /* Retrieve current screen size */
    Term_get_size(&wid, &hgt);

    /* Initialize the arrays */
    for (y = 0; y < 100; y++)
    {
        for (x = 0; x < 200; x++)
        {
            screen_char[y][x] = ' ';
            screen_attr[y][x] = TERM_DARK;
        }
    }

    /* Save the screen */
    for (y = 0; y < hgt; y++)
    {
        for (x = 0; x < wid; x++)
        {
            /* Get the ASCII tile */
            get_tile(y, x, &a, &c);

            // check to see if it is the player
            if ((c == '@')
                && ((a == TERM_WHITE) || (a == TERM_YELLOW)
                    || (a == TERM_ORANGE) || (a == TERM_L_RED)
                    || (a == TERM_RED)))
            {
                player_x = x;
                player_y = y;
            }

            screen_char[y][x] = c;
            screen_attr[y][x] = a;
        }
    }

    if (player_y > 0)
    {
        for (y = 0; y <= 6; y++)
        {
            for (x = 0; x <= 6; x++)
            {
                mini_screenshot_char[y][x]
                    = screen_char[player_y - 3 + y][player_x - 3 + x];
                mini_screenshot_attr[y][x]
                    = screen_attr[player_y - 3 + y][player_x - 3 + x];
            }
        }
    }
    else
    {
        for (y = 0; y <= 6; y++)
        {
            for (x = 0; x <= 6; x++)
            {
                /* Fallback: blank miniature with dark attributes */
                mini_screenshot_char[y][x] = ' ';
                mini_screenshot_attr[y][x] = TERM_DARK;
            }
        }
    }
}

void prt_mini_screenshot(int col, int row)
{
    int x, y;

    if (!p_ptr->escaped)
    {
        for (y = 0; y <= 6; y++)
        {
            for (x = 0; x <= 6; x++)
            {
                if ((x == 3) && (y == 3))
                {
                    Term_putch(
                        col + x, row + y, TERM_RED, mini_screenshot_char[y][x]);
                }
                else
                {
                    Term_putch(col + x, row + y, mini_screenshot_attr[y][x],
                        mini_screenshot_char[y][x]);
                }
            }
        }
    }
    else
    {
        // grass
        Term_putstr(col, row, -1, TERM_L_GREEN, ".......");
        Term_putstr(col, row + 1, -1, TERM_L_GREEN, ".......");
        Term_putstr(col, row + 2, -1, TERM_L_GREEN, ".......");
        Term_putstr(col, row + 3, -1, TERM_L_GREEN, ".......");
        Term_putstr(col, row + 4, -1, TERM_L_GREEN, ".......");
        Term_putstr(col, row + 5, -1, TERM_L_GREEN, ".......");
        Term_putstr(col, row + 6, -1, TERM_L_GREEN, ".......");

        // river
        Term_putch(col, row + 1, TERM_BLUE, '~');
        Term_putch(col, row + 2, TERM_BLUE, '~');
        Term_putch(col + 1, row + 2, TERM_L_BLUE, '~');
        Term_putch(col + 1, row + 3, TERM_BLUE, '~');
        Term_putch(col + 1, row + 4, TERM_L_BLUE, '~');
        Term_putch(col + 2, row + 4, TERM_BLUE, '~');
        Term_putch(col + 2, row + 5, TERM_BLUE, '~');
        Term_putch(col + 3, row + 5, TERM_L_BLUE, '~');
        Term_putch(col + 3, row + 6, TERM_BLUE, '~');

        // trees
        Term_putch(col + 4, row + 1, TERM_GREEN, '#');
        Term_putch(col + 6, row + 4, TERM_GREEN, '#');

        // player
        Term_putch(col + 3, row + 3, TERM_WHITE, '@');
    }
}

/*
 * Attempt to auto-load the first "alive" character found in the scorefile.
 * If a corresponding savefile cannot be loaded, mark the score entry as
 * dead (cause: "their own hand"), increment the metarun death counter, show
 * a warning, and continue scanning. Returns true if a character was loaded;
 * false if no alive entries remain or none could be loaded.
 */
