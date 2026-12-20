/* File: monster-desc.c */

#include "monster-internal.h"
#include "ui/ui-language.h"
#include "support/utf8.h"

static void display_monlist_with_health_bars(void)
{
    int line = 0;

    for (int idx = 1; idx < mon_max && line < Term->hgt; idx++)
    {
        monster_type* m_ptr = &mon_list[idx];
        monster_race* r_ptr;
        char m_name[MONSTER_DESC_SIZE];
        int symbol_cols;
        int name_col;
        int name_cols;
        int bar_col;

        if (!m_ptr->r_idx || !m_ptr->ml)
            continue;

        r_ptr = &r_info[m_ptr->r_idx];
        monster_desc_race(m_name, sizeof(m_name), m_ptr->r_idx);
        symbol_cols = use_bigtile ? 2 : 1;
        name_col = symbol_cols + 2;
        bar_col = MAX(name_col + 4, Term->wid - 9);
        name_cols = bar_col - name_col - 1;

        Term_erase(0, line, 255);
        Term_putch(1, line, monster_attr(r_ptr), monster_char(r_ptr));
        if (use_bigtile && 2 < Term->wid)
            Term_putch(2, line, 255, -1);

        if (name_cols > 0)
        {
            Term_putstr(name_col, line, name_cols, TERM_WHITE, m_name);
        }

        if (bar_col + 8 <= Term->wid)
        {
            Term_gotoxy(bar_col, line);
            monster_health_bar_put(m_ptr, 8);
        }

        line++;
    }

    for (; line < Term->hgt; line++)
        Term_erase(0, line, 255);
}

/*
 * Display visible monsters in a window
 */
void display_monlist(void)
{
    int idx, n;
    int line = 0;

    cptr m_name;
    char buf[80];

    monster_type* m_ptr;
    monster_race* r_ptr;

    u16b* race_counts;

    if (p_ptr->image)
    {
        /* Erase the rest of the window */
        for (idx = 0; idx < Term->hgt; idx++)
        {
            /* Erase the line */
            Term_erase(0, idx, 255);
        }
        Term_putstr(
            3, 3, 35, TERM_L_WHITE, ui_text("What you see is not to be believed."));

        return;
    }

    if (styled_monster_health_bars)
    {
        display_monlist_with_health_bars();
        return;
    }

    /* Allocate the array */
    race_counts = mem_alloc_array(z_info->r_max, u16b);

    /* Iterate over mon_list */
    for (idx = 1; idx < mon_max; idx++)
    {
        m_ptr = &mon_list[idx];

        /* Only visible monsters */
        if (!m_ptr->ml)
            continue;

        /* Bump the count for this race */
        race_counts[m_ptr->r_idx]++;
    }

    /* Iterate over mon_list ( again :-/ ) */
    for (idx = 1; idx < mon_max; idx++)
    {
        m_ptr = &mon_list[idx];

        n = 0;

        /* Only visible monsters */
        if (!m_ptr->ml)
            continue;

        /* Do each race only once */
        if (!race_counts[m_ptr->r_idx])
            continue;

        /* Get monster race */
        r_ptr = &r_info[m_ptr->r_idx];

        // Start a line
        Term_putstr(0, line, 1, TERM_WHITE, " ");

        /* Append the "standard" attr/char info */
        Term_addch(r_ptr->d_attr, r_ptr->d_char);

        n += 2;

        if (use_graphics)
        {
            /* Append the "optional" attr/char info */
            Term_addstr(-1, TERM_WHITE, " / ");

            Term_addch(r_ptr->x_attr, r_ptr->x_char);
            n += 4;

            if (use_bigtile)
            {
                if (r_ptr->x_attr & 0x80)
                    Term_addch(255, -1);
                else
                    Term_addch(0, ' ');

                n++;
            }
        }

        /* Add race count */
        sprintf(buf, "%3d  ", race_counts[m_ptr->r_idx]);
        Term_addstr(strlen(buf), TERM_WHITE, buf);
        n += 5;

        /* Don't do this race again */
        race_counts[m_ptr->r_idx] = 0;

        /* Get the monster name */
        m_name = monster_display_name(m_ptr->r_idx);

        /* Obtain the length of the description */
        n += strlen(m_name);

        /* Display the entry itself */
        Term_addstr(strlen(m_name), TERM_WHITE, m_name);

        /* Erase the rest of the line */
        Term_erase(n, line, 255);

        /* Bump line counter */
        line++;
    }

    /* Free the race counters */
    mem_free_null(race_counts);

    /* Erase the rest of the window */
    for (idx = line; idx < Term->hgt; idx++)
    {
        /* Erase the line */
        Term_erase(0, idx, 255);
    }
}

/*
 * Build a string describing a monster in some way.
 *
 * We can correctly describe monsters based on their visibility.
 * We can force all monsters to be treated as visible or invisible.
 * We can build nominatives, objectives, possessives, or reflexives.
 * We can selectively pronominalize hidden, visible, or all monsters.
 * We can use definite or indefinite descriptions for hidden monsters.
 * We can use definite or indefinite descriptions for visible monsters.
 *
 * Pronominalization involves the gender whenever possible and allowed,
 * so that by cleverly requesting pronominalization / visibility, you
 * can get messages like "You hit someone.  She screams in agony!".
 *
 * Reflexives are acquired by requesting Objective plus Possessive.
 *
 * Note that the "possessive" for certain unique monsters will look
 * really silly, as in "Morgoth, Lord of Darkness's".  We should
 * perhaps add a flag to "remove" any "descriptives" in the name.
 *
 * Note that "offscreen" monsters will get a special "(offscreen)"
 * notation in their name if they are visible but offscreen.  This
 * may look silly with possessives, as in "the rat's (offscreen)".
 * Perhaps the "offscreen" descriptor should be abbreviated.
 *
 * Mode Flags:
 *   0x01 --> Objective (or Reflexive)
 *   0x02 --> Possessive (or Reflexive)
 *   0x04 --> Use indefinites for hidden monsters ("something")
 *   0x08 --> Use indefinites for visible monsters ("a kobold")
 *   0x10 --> Pronominalize hidden monsters
 *   0x20 --> Pronominalize visible monsters
 *   0x40 --> Assume the monster is hidden
 *   0x80 --> Assume the monster is visible
 *   0x100 -> Indirect object in languages with a dative form
 *   0x200 -> Genitive complement
 *   0x400 -> Instrumental complement
 *
 * Useful Modes:
 *   0x00 --> Full nominative name ("the kobold") or "it"
 *   0x04 --> Full nominative name ("the kobold") or "something"
 *   0x80 --> Banishment resistance name ("the kobold")
 *   0x88 --> Killing name ("a kobold")
 *   0x22 --> Possessive, genderized if visable ("his") or "its"
 *   0x23 --> Reflexive, genderized if visable ("himself") or "itself"
 */
typedef enum { MON_DESC_LOG, MON_DESC_UI, MON_DESC_KILLER } monster_desc_context;

static void monster_desc_aux(char* desc, size_t max, const monster_type* m_ptr,
    int mode, monster_desc_context context)
{
    bool canonical = context == MON_DESC_KILLER;
    cptr (*translate)(cptr) = context == MON_DESC_UI ? ui_text : log_text;
    cptr res;
    bool seen, pron;
    int r_idx = p_ptr->image ? m_ptr->image_r_idx : m_ptr->r_idx;
    const monster_race* r_ptr = &r_info[r_idx];

    /* Can we "see" it (forced, or not hidden + visible) */
    seen = ((mode & (0x80)) || (!(mode & (0x40)) && m_ptr->ml));

    /* Sexed Pronouns (seen and forced, or unseen and allowed) */
    pron = ((seen && (mode & (0x20))) || (!seen && (mode & (0x10))));

    /* Finnish takes the genitive before kanssa, ohi and alta. Ordinary
     * Look headings still use the display name, independent of the log. */
    bool finnish = (context == MON_DESC_LOG && streq(log_language(), "fi"))
        || (context == MON_DESC_UI && (mode & MDESC_INSTRUMENTAL)
            && streq(ui_language(), "fi"));
    if (finnish && (mode & MDESC_INSTRUMENTAL)) mode |= MDESC_GENITIVE;
    if (finnish && !seen && !(mode & MDESC_POSS))
    {
        cptr key = (mode & MDESC_PARTITIVE) ? "something (partitive)"
            : (mode & MDESC_ILLATIVE) ? "something (illative)"
            : (mode & MDESC_GENITIVE) ? "something's"
            : (mode & MDESC_OBJE) ? "something (accusative)" : NULL;
        if (key)
        {
            cptr word = translate(key);
            SDL_utf8strlcpy(desc, word == key ? translate("something") : word, max);
            return;
        }
    }

    /* The visible noun may have an independent language. An unseen
     * object still needs to agree with the definite Hungarian verb. */
    bool hungarian = (context == MON_DESC_LOG && streq(log_language(), "hu"))
        || (context == MON_DESC_UI && (mode & MDESC_INSTRUMENTAL)
            && streq(ui_language(), "hu"));
    bool companion = (mode & MDESC_INSTRUMENTAL) && !(mode & MDESC_DATIVE);
    if (hungarian && !seen && !(mode & MDESC_POSS))
    {
        cptr key = companion ? "something (instrumental)"
            : (mode & MDESC_OBJE) ? "something (accusative)" : "something";
        cptr word = translate(key);
        SDL_utf8strlcpy(desc, word == key ? translate("something") : word, max);
        return;
    }

    /* The Czech and Polish templates name the owner after "armour" and "will".
     * A hidden target must stay anonymous even if a pronoun was requested. */
    if (context == MON_DESC_LOG && language_is_west_slavic(log_language()))
    {
        if ((mode & 0x07) == MDESC_POSS)
        {
            if (!seen || !streq(monster_language(), log_language()))
            {
                SDL_utf8strlcpy(desc, log_text("its"), max);
                return;
            }
            mode = (mode & ~(MDESC_POSS | MDESC_PRO2)) | MDESC_GENITIVE;
            pron = false;
        }
        if (!seen)
        {
            cptr key = (mode & MDESC_GENITIVE) ? "something's"
                : (mode & MDESC_INSTRUMENTAL) ? "something (instrumental)"
                : (mode & MDESC_DATIVE) ? "something (dative)" : NULL;
            if (key)
            {
                cptr word = log_text(key);
                SDL_utf8strlcpy(desc, word == key ? log_text("something") : word, max);
                return;
            }
        }
    }

    /* A hidden target takes the same Turkish ending regardless of its sex.
     * The owner of a zone or a weapon is in the genitive. */
    bool turkish = context == MON_DESC_LOG && streq(log_language(), "tr");
    if (turkish && (!seen || pron) && !(mode & MDESC_POSS))
    {
        if (mode & MDESC_GENITIVE)
        {
            SDL_utf8strlcpy(desc, log_text(seen ? "its" : "something's"), max);
            return;
        }
        if (mode & MDESC_OBJE)
        {
            cptr key = (mode & MDESC_IND1) ? "something (accusative)" : "him";
            cptr word = log_text(key);
            SDL_utf8strlcpy(desc, word == key ? log_text("something") : word, max);
            return;
        }
    }

    bool romanian = seen && context == MON_DESC_LOG && streq(log_language(), "ro")
        && streq(monster_language(), "ro");

    /* First, try using pronouns, or describing hidden monsters */
    if (!seen || pron)
    {
        /* an encoding of the monster "sex" */
        int kind = 0x00;

        /* Extract the gender (if applicable) */
        if (r_ptr->flags1 & (RF1_FEMALE))
            kind = 0x20;
        else if (r_ptr->flags1 & (RF1_MALE))
            kind = 0x10;

        /* A visible noun can determine the pronoun even without a sex flag. */
        if (romanian && pron)
            kind = romanian_monster_feminine(r_idx) ? 0x20 : 0x10;
        else if (seen && pron && context == MON_DESC_LOG
            && (streq(log_language(), "de") || streq(log_language(), "pt"))
            && streq(monster_language(), log_language())
            && !(r_ptr->flags1 & RF1_UNIQUE))
        {
            cptr subject = monster_log_name(r_idx, false, 0);
            if (prefix(subject, "die ") || prefix(subject, "a ")) kind = 0x20;
            else if (prefix(subject, "der ") || prefix(subject, "o ")) kind = 0x10;
            else if (prefix(subject, "das ")) kind = 0x00;
        }

        /* Ignore the gender (if desired) */
        if (!m_ptr || !pron)
            kind = 0x00;

        /* Assume simple result */
        res = "it";

        /* Brute force: split on the possibilities */
        switch (kind + (mode & 0x07))
        {
        /* Neuter, or unknown */
        case 0x00:
            res = "it";
            break;
        case 0x01:
            /* All three Cyrillic catalogues share a masculine and neuter
             * object pronoun. Do not reveal an unseen creature's sex. */
            res = context == MON_DESC_LOG && language_is_cyrillic(log_language())
                ? "him" : "it";
            break;
        case 0x02:
            res = "its";
            break;
        case 0x03:
            res = "itself";
            break;
        case 0x04:
            res = "something";
            break;
        case 0x05:
            res = "something";
            break;
        case 0x06:
            res = "something's";
            break;
        case 0x07:
            res = "itself";
            break;

        /* Male (assume human if vague) */
        case 0x10:
            res = "he";
            break;
        case 0x11:
            res = "him";
            break;
        case 0x12:
            res = "his";
            break;
        case 0x13:
            res = "himself";
            break;
        case 0x14:
            res = "someone";
            break;
        case 0x15:
            res = "someone";
            break;
        case 0x16:
            res = "someone's";
            break;
        case 0x17:
            res = "himself";
            break;

        /* Female (assume human if vague) */
        case 0x20:
            res = "she";
            break;
        case 0x21:
            res = "her";
            break;
        case 0x22:
            /* English "her" doubles as an object pronoun. The armour
             * and will messages need the possessive form specifically. */
            if (!canonical)
            {
                cptr key = "her (possessive)";
                cptr possessive = translate(key);
                if (possessive != key)
                {
                    SDL_utf8strlcpy(desc, possessive, max);
                    return;
                }
            }
            res = "her";
            break;
        case 0x23:
            res = "herself";
            break;
        case 0x24:
            res = "someone";
            break;
        case 0x25:
            res = "someone";
            break;
        case 0x26:
            res = "someone's";
            break;
        case 0x27:
            res = "herself";
            break;
        }

        /* German needs a neutral indirect object when the target is
         * hidden. Do not infer identity or gender from an unseen race. */
        if (!seen && context == MON_DESC_LOG && (mode & MDESC_DATIVE)
            && streq(log_language(), "de"))
            res = "something";
        SDL_utf8strlcpy(desc, canonical ? res : translate(res), max);
    }

    /* Handle visible monsters, "reflexive" request */
    else if ((mode & 0x02) && (mode & 0x01))
    {
        /* The monster is visible, so use its gender */
        res = romanian ? (romanian_monster_feminine(r_idx) ? "herself" : "himself")
            : (r_ptr->flags1 & RF1_FEMALE) ? "herself"
            : (r_ptr->flags1 & RF1_MALE) ? "himself" : "itself";
        SDL_utf8strlcpy(desc, canonical ? res : translate(res), max);
    }

    /* Handle all other visible monster requests */
    else
    {
        cptr original = r_name + r_ptr->name;
        cptr name;
        if (canonical)
            name = original;
        else if (context == MON_DESC_LOG && !(mode & MDESC_POSS))
            name = monster_log_name(r_idx, (mode & MDESC_IND2) != 0,
                mode & (MDESC_OBJE | MDESC_DATIVE | MDESC_GENITIVE | MDESC_INSTRUMENTAL
                    | MDESC_PARTITIVE | MDESC_ILLATIVE));
        else if (context == MON_DESC_UI && ((mode & MDESC_INSTRUMENTAL)
            || ((mode & MDESC_OBJE) && (language_uses_nordic_articles(ui_language())
                || streq(ui_language(), "nl") || streq(ui_language(), "ro")))))
            name = monster_ui_case_name(r_idx, mode);
        else
            name = monster_display_name(r_idx);
        /* For a missing form or a name in another language, inflect
         * the surrounding noun and keep the original name intact. */
        char mixed[MONSTER_DESC_SIZE];
        if (hungarian && (companion || (mode & MDESC_OBJE))
            && name == monster_display_name(r_idx) && !(mode & MDESC_POSS))
        {
            cptr key = companion ? "the creature %s (instrumental)"
                                 : "the creature %s (accusative)";
            cptr phrase = translate(key);
            if (phrase != key)
            {
                strnfmt(mixed, sizeof(mixed), phrase, name);
                name = mixed;
            }
        }
        else if ((turkish || finnish) && (mode & (MDESC_OBJE | MDESC_GENITIVE))
            && name == monster_display_name(r_idx))
        {
            cptr key = finnish && (mode & MDESC_PARTITIVE) ? "the creature %s (partitive)"
                : finnish && (mode & MDESC_ILLATIVE) ? "the creature %s (illative)"
                : (mode & MDESC_GENITIVE) ? "the creature %s (genitive)"
                : "the creature %s (accusative)";
            cptr phrase = translate(key);
            if (phrase != key)
            {
                strnfmt(mixed, sizeof(mixed), phrase, name);
                name = mixed;
            }
        }
        bool english = canonical
            || streq(context == MON_DESC_UI ? ui_language() : log_language(), "en");
        cptr article = "";
        /* Only the English template names need an English article. */
        if (english && name == original && !(r_ptr->flags1 & RF1_UNIQUE))
            article = (mode & 0x08) ? (is_a_vowel(name[0]) ? "an " : "a ") : "the ";
        if (!max) return;
        size_t used = SDL_utf8strlcpy(desc, article, max);
        used += SDL_utf8strlcpy(desc + used, name, max - used);
        if (english && (mode & 0x02))
            used += SDL_utf8strlcpy(desc + used, "'s", max - used);
        if (!panel_contains(m_ptr->fy, m_ptr->fx))
            SDL_utf8strlcpy(desc + used, canonical ? " (offscreen)"
                : translate(" (offscreen)"), max - used);
    }
}

void monster_desc(char* desc, size_t max, const monster_type* m_ptr, int mode)
{
    monster_desc_aux(desc, max, m_ptr, mode, MON_DESC_LOG);
    if ((mode & MDESC_TR_INITIAL) && streq(log_language(), "tr"))
        utf8_turkish_initial_case(desc, max, true);
}

/* Prompts, tooltips and tutorial subject matching keep interface grammar. */
void monster_ui_desc(char* desc, size_t max, const monster_type* m_ptr, int mode)
{
    monster_desc_aux(desc, max, m_ptr, mode, MON_DESC_UI);
}

/* Preserve the cause of death stored in scores and saves in its original
 * form, including the hallucination and offscreen rules. */
void monster_killer_desc(char* desc, size_t max, const monster_type* m_ptr)
{
    monster_desc_aux(desc, max, m_ptr, 0x88, MON_DESC_KILLER);
}

/*
 * Build a string describing a monster race, currently used for quests.
 *
 * Assumes a singular monster.  This may need to be run through the
 * plural_aux function in the quest.c file.  (Changes "wolf" to
 * wolves, etc.....)
 *
 */
void monster_desc_race(char* desc, size_t max, int r_idx)
{
    SDL_utf8strlcpy(desc, monster_display_name(r_idx), max);
}

/*
 * Take note that the given monster just dropped some treasure
 *
 * Note that learning the "CHEST/GOOD"/"GREAT" flags gives information
 * about the treasure (even when the monster is killed for the first
 * time, such as uniques, and the treasure has not been examined yet).
 *
 * This "indirect" method is used to prevent the player from learning
 * exactly how much treasure a monster can drop from observing only
 * a single example of a drop.  This method actually observes how many
 * items are dropped, and remembers that information to be
 * described later by the monster recall code.
 */
void lore_treasure(int m_idx, int num_item)
{
    monster_type* m_ptr = &mon_list[m_idx];
    monster_race* r_ptr = &r_info[m_ptr->r_idx];
    monster_lore* l_ptr = &l_list[m_ptr->r_idx];

    /* Note the number of things dropped */
    if (num_item > l_ptr->drop_item)
        l_ptr->drop_item = num_item;

    /* Hack -- memorize the chest/good/great/superb/artefact flags */
    if (r_ptr->flags1 & (RF1_DROP_CHEST))
        l_ptr->flags1 |= (RF1_DROP_CHEST);
    if (r_ptr->flags1 & (RF1_DROP_GOOD))
        l_ptr->flags1 |= (RF1_DROP_GOOD);
    if (r_ptr->flags1 & (RF1_DROP_GREAT))
        l_ptr->flags1 |= (RF1_DROP_GREAT);
    if (r_ptr->flags2 & (RF2_DROP_SUPERB))
        l_ptr->flags2 |= (RF2_DROP_SUPERB);
    if (r_ptr->flags3 & (RF3_DROP_ARTEFACT))
        l_ptr->flags3 |= (RF3_DROP_ARTEFACT);

    /* Update monster recall window */
    if (p_ptr->monster_race_idx == m_ptr->r_idx)
    {
        /* Window stuff */
        p_ptr->window |= (PW_MONSTER);
    }
}
