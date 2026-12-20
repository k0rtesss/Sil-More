/* File: monster-lore.c */

#include "monster-internal.h"
#include "ui/ui-language.h"
#include "monster-ai.h"
#include "monster-social.h"
#include "fs/path.h"

/*
 * Pronoun arrays, by gender.
 */
cptr wd_he[3] = { "it", "he", "she" };
cptr wd_his[3] = { "its", "his", "her" };
cptr wd_him[3] = { "it", "him", "her" };

#define PLAYER_GHOST_TRIES_MAX 30

#define MANY_MANY_KILLS 10000

/* These catalogues put health and skill labels before their values. */
static bool recall_label_first(void)
{
    return language_is_cjk(ui_language()) || streq(ui_language(), "uk")
        || streq(ui_language(), "bg") || language_uses_nordic_articles(ui_language()) || streq(ui_language(), "nl")
        || streq(ui_language(), "fi") || streq(ui_language(), "hu") || language_is_west_slavic(ui_language())
        || streq(ui_language(), "ro") || streq(ui_language(), "tr");
}

/* These clauses can retain the preceding subject in some languages.
 * Repeating an English-style pronoun can also disagree with the visible noun. */
static cptr lore_pronoun(int msex)
{
    return streq(ui_language(), "it") || language_is_west_slavic(ui_language())
        || language_uses_nordic_articles(ui_language()) || streq(ui_language(), "nl") || streq(ui_language(), "pt")
        || streq(ui_language(), "fi") || streq(ui_language(), "hu") || streq(ui_language(), "tr")
        || streq(ui_language(), "ro")
        ? "" : ui_text(wd_he[msex]);
}

/*
 * Determine if the "armour" is known
 * One kill is needed.
 */
static bool know_armour(s32b kills)
{
    /* Normal monsters */
    if (kills > 0)
        return (true);

    /* Assume false */
    return (false);
}

/*
 * Determine if the "damage" of the given attack is known.
 * One attack is needed.
 */
bool know_damage(const monster_lore* l_ptr, int i)
{
    /* Unique monsters */
    if (l_ptr->blows[i])
        return (true);

    /* Assume false */
    return (false);
}

static bool lore_knows_contest_stats(const monster_lore* l_ptr)
{
    return ((l_ptr->song_lore_flags & MONSTER_LORE_SONG_CONTEST) != 0);
}

bool lore_knows_lament_stats(const monster_lore* l_ptr)
{
    return ((l_ptr->song_lore_flags & MONSTER_LORE_SONG_LAMENT) != 0);
}

static int monster_lore_live_index(const monster_type* m_ptr)
{
    if (!m_ptr)
        return 0;

    for (int i = 1; i < mon_max; i++)
    {
        if (&mon_list[i] == m_ptr)
            return i;
    }

    return 0;
}

static bool monster_lore_is_current_duel_target(
    const monster_type* m_ptr, int song)
{
    int m_idx = monster_lore_live_index(m_ptr);

    return (m_idx > 0) && (p_ptr->song_target_idx == m_idx)
        && (p_ptr->song_target_song == song);
}

static bool monster_lore_has_damage_dice_reduction(const monster_type* m_ptr)
{
    for (int i = 0; i < MONSTER_BLOW_MAX; i++)
    {
        if (m_ptr->blow_dd_reduction[i] > 0)
            return true;
    }

    return false;
}

static void monster_lore_learn_live_song_duels(
    monster_lore* l_ptr, const monster_type* m_ptr)
{
    if (!m_ptr)
        return;

    if (monster_lore_is_current_duel_target(m_ptr, SNG_CONTEST)
        || (m_ptr->song_contest_stacks > 0) || m_ptr->song_contest_completed
        || (m_ptr->song_stealth_penalty > 0) || (m_ptr->song_evasion_penalty > 0)
        || (m_ptr->song_armor_dice_penalty > 0))
    {
        l_ptr->song_lore_flags |= MONSTER_LORE_SONG_CONTEST;
    }

    if (monster_lore_is_current_duel_target(m_ptr, SNG_LAMENT)
        || (m_ptr->song_lament_stacks > 0) || m_ptr->song_lament_completed
        || (monster_song_hp_loss(m_ptr) > 0)
        || monster_lore_has_damage_dice_reduction(m_ptr))
    {
        l_ptr->song_lore_flags |= MONSTER_LORE_SONG_LAMENT;
    }
}

static void describe_monster_desc(int r_idx)
{
    const monster_race* r_ptr = &r_info[r_idx];
    cptr description = monster_translated_description(r_idx, false);
    if (description)
        lore_output_localized(text_out, description);
    else
        text_out(r_text + r_ptr->text);
    text_out("\n");
}

/* The optional short description is authored separately from learned traits. */
static void describe_monster_minimum_text(int r_idx)
{
    static bool attempted;
    static char* catalog;
    char path[1024];
    size_t size = 0;
    cptr line;

    cptr translated = monster_translated_description(r_idx, true);
    if (translated)
    {
        lore_output_localized(text_out, translated);
        text_out("\n");
        return;
    }

    if (!attempted)
    {
        attempted = true;
        if (ANGBAND_DIR_EDIT && path_build(path, sizeof(path), ANGBAND_DIR_EDIT,
                "monster-minimum.txt"))
            catalog = SDL_LoadFile(path, &size);
        if (!catalog)
            log_warn("Minimum monster descriptions unavailable");
    }
    line = catalog;
    while (line && *line)
    {
        cptr end = strchr(line, '\n');
        char* after;
        long id;
        if (!end) end = line + strlen(line);
        if (line[0] == 'R' && line + 2 < end && line[1] == ':')
        {
            id = strtol(line + 2, &after, 10);
            if (after > line + 2 && after < end && *after == ':' && id == r_idx)
            {
                char description[512];
                size_t length = (size_t)(end - after - 1);
                while (length && (after[length] == '\r' || after[length] == ' '))
                    length--;
                length = MIN(length, sizeof(description) - 1);
                memcpy(description, after + 1, length);
                description[length] = '\0';
                if (description[0])
                {
                    text_out(lore_text(description));
                    text_out("\n");
                }
                return;
            }
        }
        line = *end ? end + 1 : end;
    }
}

static void describe_monster_kills(int r_idx, const monster_lore* l_ptr)
{
    const monster_race* r_ptr = &r_info[r_idx];

    int msex = 0;

    bool out = true;

    int real_tkills;

    /* Extract a gender (if applicable) */
    if (r_ptr->flags1 & RF1_FEMALE)
        msex = 2;
    else if (r_ptr->flags1 & RF1_MALE)
        msex = 1;

    // determine the real number of ancestor kills for printing purposes
    if (l_ptr->tkills < MANY_MANY_KILLS)
        real_tkills = l_ptr->tkills;
    else
        real_tkills = l_ptr->tkills - MANY_MANY_KILLS;

    /* Treat uniques differently */
    if (l_ptr->flags1 & RF1_UNIQUE)
    {
        /* Determine if the unique is "dead" */
        bool dead = (r_ptr->max_num == 0) ? true : false;

        /* We've been killed... */
        if (l_ptr->deaths)
        {
            /* The Bulgarian noun need not share the race's innate sex,
             * especially with a different story or name language. */
            cptr subject = streq(ui_language(), "bg")
                ? ui_text("This creature") : lore_pronoun(msex);
            text_out(format(ui_text("%^s has slain %d of your predecessors"),
                subject, l_ptr->deaths));

            /* But we've also killed it */
            if (dead)
            {
                text_out(ui_text(", but you have taken revenge!  "));
            }

            /* Unavenged (ever) */
            else
            {
                text_out(ui_text(plural(l_ptr->deaths,
                    ", who remains unavenged.  ", ", who remain unavenged.  ")));
            }
        }

        /* Dead unique who never hurt us */
        else if (dead)
        {
            text_out(ui_text("You have slain this foe.  "));
        }

        if (!dead)
        {
            if (l_ptr->psights)
            {
                text_out(ui_text("You have encountered this foe.  "));
            }
            else
            {
                text_out(ui_text("You are yet to encounter this foe.  "));
            }
        }
    }

    /* Not unique, but killed us */
    else if (l_ptr->deaths)
    {
        /* Dead predecessors */
        text_out(
            format(ui_text(plural(l_ptr->deaths,
                "%d of your predecessors has been killed by this creature, ",
                "%d of your predecessors have been killed by this creature, ")),
                l_ptr->deaths));

        /* Some kills this life */
        if (l_ptr->pkills)
        {
            text_out(format(
                ui_text("and you have slain %d of the %d you have encountered.  "),
                l_ptr->pkills, l_ptr->psights));
        }

        /* Some kills past lives */
        else if (real_tkills)
        {
            text_out(format(ui_text("and %s have slain %d in return.  "),
                ui_text("your predecessors"), real_tkills));

            if (l_ptr->psights)
            {
                text_out(format(ui_text("You have encountered %d.  "), l_ptr->psights));
            }
            else
            {
                text_out(ui_text("You are yet to encounter one.  "));
            }
        }

        /* No kills */
        else
        {
            text_out_c(TERM_RED,
                format(ui_text("and it is not known to have been defeated.  ")));

            if (l_ptr->psights)
            {
                text_out(format(ui_text("You have encountered %d.  "), l_ptr->psights));
            }
            else
            {
                text_out(ui_text("You are yet to encounter one.  "));
            }
        }
    }

    /* Normal monsters */
    else
    {
        /* Encountered some this life */
        if (l_ptr->psights && !l_ptr->pkills)
        {
            text_out(format(ui_text("You have encountered %d of these creatures, "),
                l_ptr->psights));

            /* Killed some last life */
            if (real_tkills)
            {
                text_out(format(
                    ui_text("and your predecessors have slain %d.  "), real_tkills));
            }

            /* Killed none */
            else
            {
                text_out(ui_text("but no battles to the death are recalled.  "));
            }
        }

        /* Killed some this life */
        else if (l_ptr->pkills)
        {
            text_out(
                format(ui_text("You have slain %d of the %d you have encountered.  "),
                    l_ptr->pkills, l_ptr->psights));
        }

        /* Encountered some this life */
        else
        {
            text_out(format(ui_text("You have encountered none of these creatures, "),
                l_ptr->psights));

            /* Killed some this life -- should be impossible to reach here */
            if (l_ptr->pkills)
            {
                text_out(format(ui_text("but slain %d.  "), l_ptr->pkills));
            }

            /* Killed some last life */
            else if (real_tkills)
            {
                text_out(format(
                    ui_text("but your predecessors have slain %d.  "), real_tkills));
            }

            /* Killed none */
            else
            {
                text_out(ui_text("and no battles to the death are recalled.  "));
            }
        }
    }

    /* Separate */
    if (out)
        text_out("\n");
}

static void describe_monster_toughness(
    int r_idx, const monster_lore* l_ptr, const monster_type* m_ptr)
{
    const monster_race* r_ptr = &r_info[r_idx];
    bool knows_full_toughness = ((know_armour(l_ptr->tkills))
        || (l_ptr->tsights == MAX_SHORT) || (l_ptr->ranged == MAX_UCHAR));
    bool knows_hp = knows_full_toughness || lore_knows_lament_stats(l_ptr);
    bool knows_defence = knows_full_toughness || lore_knows_contest_stats(l_ptr);

    int msex = 0;

    /* Extract a gender (if applicable) */
    if (r_ptr->flags1 & RF1_FEMALE)
        msex = 2;
    else if (r_ptr->flags1 & RF1_MALE)
        msex = 1;

    /* Describe monster "toughness" */
    if (knows_hp || knows_defence)
    {
        int evn = r_ptr->evn;
        int prot_dice = r_ptr->pd;
        int prot_sides = r_ptr->ps;

        /* Health */
        char hp_text[32];
        if (r_ptr->hdice > 0 && r_ptr->hside > 0)
            strnfmt(hp_text, sizeof(hp_text), "%dd%d", r_ptr->hdice, r_ptr->hside);
        else if (r_ptr->hdice > 0)
            strnfmt(hp_text, sizeof(hp_text), "%d", r_ptr->hdice);
        else
            strnfmt(hp_text, sizeof(hp_text), "%d", r_ptr->hside);

        if (knows_hp)
        {
            if (recall_label_first())
                text_out(ui_text(" hp"));
            else
                text_out(format(ui_text("%^s has "), lore_pronoun(msex)));
            text_out_c(TERM_GREEN, hp_text);
            if (m_ptr)
            {
                int hp_loss = monster_song_hp_loss(m_ptr);
                if (hp_loss > 0)
                    text_out_c(TERM_L_RED, format("-%d", hp_loss));
            }
            if (!recall_label_first()) text_out(ui_text(" hp"));
        }

        /* Defence */
        if (knows_defence && m_ptr)
        {
            monster_type* live = (monster_type*)m_ptr;
            evn = total_monster_evasion(live, false);

            int base_dice = r_ptr->pd + monster_blocking_bonus_dice(live)
                - m_ptr->song_armor_dice_penalty;
            if (base_dice < 0)
                base_dice = 0;
            prot_dice = base_dice + curse_flag_delta_cur(CUR_MON_ARM_DICE);
            if (prot_dice < 0)
                prot_dice = 0;

            int base_sides = monster_base_armour_sides(live);
            base_sides += curse_flag_delta_cur(CUR_MON_ARM_SIDE);
            if (base_sides < 0)
                base_sides = 0;
            prot_sides = base_sides;

            if (prot_dice > 0 && prot_sides < 1)
                prot_sides = 1;
        }

        if (knows_hp && knows_defence)
            text_out(ui_text(" and a defence of "));
        else if (knows_defence)
            text_out(format(ui_text("%^s has a defence of "), lore_pronoun(msex)));

        if (knows_defence && (prot_dice > 0) && (prot_sides > 0))
        {
            text_out_c(
                TERM_SLATE, format("[%+d, %dd%d]", evn, prot_dice, prot_sides));
        }
        else if (knows_defence)
        {
            text_out_c(TERM_SLATE, format("[%+d]", evn));
        }

        text_out(ui_sentence_end());
    }
}

static void describe_recall_skill(cptr label, int score)
{
    bool label_first = recall_label_first();
    if (label_first) text_out(ui_text(label));
    text_out_c(TERM_L_GREEN, format("%d", score));
    if (!label_first) text_out(ui_text(label));
}

static void describe_monster_skills(
    int r_idx, const monster_lore* l_ptr, const monster_type* m_ptr)
{
    const monster_race* r_ptr = &r_info[r_idx];

    int msex = 0;
    cptr act;
    bool knows_normal_skills;
    bool knows_will;
    bool knows_stealth;

    /* Extract a gender (if applicable) */
    if (r_ptr->flags1 & RF1_FEMALE)
        msex = 2;
    else if (r_ptr->flags1 & RF1_MALE)
        msex = 1;

    knows_normal_skills = ((l_ptr->ranged == MAX_UCHAR)
        || ((l_ptr->tsights > 1)
            && (10 - l_ptr->tsights < p_ptr->skill_use[S_PER])));
    knows_will = knows_normal_skills || lore_knows_contest_stats(l_ptr)
        || lore_knows_lament_stats(l_ptr);
    knows_stealth = (knows_normal_skills
        && p_ptr->active_ability[S_PER][PER_LISTEN])
        || lore_knows_contest_stats(l_ptr);

    /* Describe experience if known */
    if (knows_will || knows_stealth || knows_normal_skills)
    {
        int will = r_ptr->wil;
        int stealth = r_ptr->stl;
        int perception = r_ptr->per;
        bool printed = false;

        if (m_ptr)
        {
            monster_type* live = (monster_type*)m_ptr;
            will = monster_skill(live, S_WIL);
            stealth = monster_skill(live, S_STL);
            perception = monster_skill(live, S_PER);
        }

        if (!recall_label_first())
            text_out(format(ui_text("%^s has "), lore_pronoun(msex)));
        if (knows_will)
        {
            describe_recall_skill(" Will", will);
            printed = true;
        }
        if (knows_stealth)
        {
            if (printed)
                text_out(ui_uses_ideographic_punctuation() ? "、" : ", ");
            describe_recall_skill(" Stealth", stealth);
            printed = true;
        }
        if (knows_normal_skills)
        {
            if (printed)
                text_out(ui_uses_ideographic_punctuation() ? "、" : ", ");
            describe_recall_skill(" Perception", perception);
        }

        if (r_ptr->sleep > 20) // 21 +
        {
            act = "is usually found asleep";
        }
        else if (r_ptr->sleep > 15) // 16 to 20
        {
            act = "is often found asleep";
        }
        else if (r_ptr->sleep > 10) // 11 to 15
        {
            act = "is sometimes found asleep";
        }
        else if (r_ptr->sleep > 5) // 6 to 10
        {
            act = "is never found asleep";
        }
        else if (r_ptr->sleep > 1) // 2 to 5
        {
            act = "is quick to notice intruders";
        }
        else if (r_ptr->sleep > 0) // 1
        {
            act = "is very quick to notice intruders";
        }
        else // 0
        {
            act = "is ever vigilant";
        }

        if (!knows_normal_skills || (r_ptr->flags2 & (RF2_MINDLESS)))
        {
            text_out(ui_sentence_end());
        }
        else
        {
            text_out(format(ui_text(", and %s.  "), ui_text(act)));
        }
    }
}

static void describe_monster_song_duel_progress(
    const monster_lore* l_ptr, const monster_type* m_ptr)
{
    bool printed = false;

    if (!m_ptr)
        return;

    if (lore_knows_contest_stats(l_ptr) && !m_ptr->song_contest_completed)
    {
        text_out_c(TERM_YELLOW,
            format(ui_text("Song of Contest pressure: %d/%d"),
                m_ptr->song_contest_stacks, SONG_DUEL_STACK_LIMIT));
        printed = true;
    }

    if (lore_knows_lament_stats(l_ptr) && !m_ptr->song_lament_completed)
    {
        if (printed)
            text_out(ui_uses_ideographic_punctuation() ? "、" : "; ");
        text_out_c(TERM_YELLOW,
            format(ui_text("Song of Lament pressure: %d/%d"),
                m_ptr->song_lament_stacks, SONG_DUEL_STACK_LIMIT));
        printed = true;
    }

    if (printed)
        text_out(ui_sentence_end());
}

static byte monster_observation_color(int feature, int confidence)
{
    switch (feature)
    {
    case MON_AI_FIRE: case MON_AI_COLD: case MON_AI_POISON:
    case MON_AI_DARK: case MON_AI_FEAR: case MON_AI_SLOW:
    case MON_AI_CONFUSION: case MON_AI_HOLD: case MON_AI_WEB:
    case MON_AI_DISARM: case MON_AI_ACCURACY: case MON_AI_ARMOUR:
        return confidence > 0 ? TERM_L_GREEN : TERM_L_RED;
    case MON_AI_WOUNDED: case MON_AI_POISON_PRESSURE:
        return TERM_L_RED;
    default:
        return TERM_YELLOW;
    }
}

/* These are this monster's impressions, not the player's actual abilities. */
static void describe_monster_observations(const monster_type* m_ptr)
{
    static const struct
    {
        cptr positive;
        cptr negative;
    } descriptions[MON_AI_FEATURE_COUNT] = {
        [MON_AI_FIRE] = { "fire resistance", "fire vulnerability" },
        [MON_AI_COLD] = { "cold resistance", "cold vulnerability" },
        [MON_AI_POISON] = { "poison resistance", "poison vulnerability" },
        [MON_AI_DARK] = { "dark resistance", "dark vulnerability" },
        [MON_AI_FEAR] = { "fear resistance", "fear vulnerability" },
        [MON_AI_SLOW] = { "slow resistance", "slow vulnerability" },
        [MON_AI_CONFUSION] = { "confusion resistance", "confusion vulnerability" },
        [MON_AI_HOLD] = { "entrancement resistance", "entrancement vulnerability" },
        [MON_AI_WEB] = { "web resistance", "web vulnerability" },
        [MON_AI_DISARM] = { "disarm resistance", "disarm vulnerability" },
        [MON_AI_FLANKING] = { "flanking attack", NULL },
        [MON_AI_CONTROLLED_RETREAT] = { "controlled retreat", NULL },
        [MON_AI_OPPORTUNIST] = { "opportunist attack", NULL },
        [MON_AI_ZONE] = { "zone of control", NULL },
        [MON_AI_POLEARM] = { "polearm attack", NULL },
        [MON_AI_RIPOSTE] = { "riposte", NULL },
        [MON_AI_CHARGE] = { "Charge", NULL },
        [MON_AI_KNOCKBACK] = { "knockback", NULL },
        [MON_AI_EXCHANGE] = { "exchange places", NULL },
        [MON_AI_KITING] = { "kiting", NULL },
        [MON_AI_FOCUS] = { "prepared attack", NULL },
        [MON_AI_CONCENTRATION] = { "repeated attacks", NULL },
        [MON_AI_IMPALE] = { "impale", NULL },
        [MON_AI_WHIRLWIND] = { "sweeping attacks", NULL },
        [MON_AI_FOLLOW_THROUGH] = { "follow-through", NULL },
        [MON_AI_SLAY_FEAR] = { "weapon fear", NULL },
        [MON_AI_STEALTH] = { "stealth", NULL },
        [MON_AI_SONG] = { "singing", NULL },
        [MON_AI_ACCURACY] = { "high evasion", "being hit" },
        [MON_AI_ARMOUR] = { "armour blocking blows", "blows penetrate armour" },
        [MON_AI_WOUNDED] = { "wounded", NULL },
        [MON_AI_POISON_PRESSURE] = { "poisoned", NULL },
    };
    bool printed = false;

    text_out("\n");
    text_out_c(TERM_L_BLUE, ui_text("Observations about you: "));
    for (int feature = 0; feature < MON_AI_FEATURE_COUNT; feature++)
    {
        /* Use the AI accessor so forgotten or disabled memories stay hidden. */
        int confidence = monster_ai_confidence(m_ptr, feature);
        cptr description = confidence > 0 ? descriptions[feature].positive
                                          : descriptions[feature].negative;
        if (!confidence || !description)
            continue;

        if (printed)
            text_out(ui_uses_ideographic_punctuation() ? "、" : "; ");
        text_out_c(monster_observation_color(feature, confidence), ui_text(description));
        text_out_c(TERM_SLATE, format(" (%s)",
            ui_text(ABS(confidence) == 1 ? "weak"
                : ABS(confidence) == 2 ? "moderate" : "strong")));
        printed = true;
    }
    if (!printed)
        text_out(ui_text("none remembered"));
    text_out(ui_sentence_end());
}

static void describe_monster_live_state(const monster_type* m_ptr)
{
    if (!m_ptr || !m_ptr->r_idx || !m_ptr->ml)
        return;

    text_out_c(m_ptr->poisoned > 0 ? TERM_GREEN : TERM_SLATE,
        format(ui_text("Poison stacks: %d.  "), m_ptr->poisoned));
    if (!(r_info[m_ptr->r_idx].flags2 & RF2_MINDLESS))
    {
        int morale = m_ptr->morale >= 0
            ? (m_ptr->morale + 9) / 10 : m_ptr->morale / 10;
        text_out_c(m_ptr->morale < 0 ? TERM_L_RED : TERM_SLATE,
            format(ui_text("Morale: %d.  "), morale));
    }
    switch (m_ptr->social_state)
    {
        case MON_SOCIAL_CHALLENGE: text_out(ui_text("It is confronting a rival.  ")); break;
        case MON_SOCIAL_FIGHT: text_out(ui_text("It has an ongoing quarrel.  ")); break;
        case MON_SOCIAL_HELP: text_out(ui_text("It has taken an ally's side in a quarrel.  ")); break;
        case MON_SOCIAL_AVOID: text_out(ui_text("It is trying to withdraw from a disturbance.  ")); break;
        default: break;
    }
    if (monster_ai_confidence(m_ptr, MON_AI_SLAY_FEAR) > 0)
        text_out(ui_text("It remembers weapon strikes that frightened its kind.  "));
    describe_monster_observations(m_ptr);
}

/* Localized lore uses the known name to avoid declining an object pronoun. */
static void describe_unique_monster_exp(cptr english, int r_idx, cptr pronoun)
{
    cptr phrase = ui_text(english);
    if (streq(phrase, english))
    {
        text_out(format(english, pronoun));
        return;
    }

    /* A Bulgarian epithet can take a short article after a preposition.
     * Finnish and several Slavic languages have separate object forms. */
    bool inflected = streq(ui_language(), "fi") || streq(ui_language(), "hu");
    cptr name = (streq(ui_language(), "uk") || streq(ui_language(), "bg")
            || inflected || language_is_west_slavic(ui_language()))
        ? monster_ui_object_name(r_idx) : monster_display_name(r_idx);
    char mixed[MONSTER_DESC_SIZE];
    if (inflected && name == monster_display_name(r_idx))
    {
        strnfmt(mixed, sizeof(mixed), ui_text("the creature %s (accusative)"), name);
        name = mixed;
    }
    text_out(format(phrase, name));
}

static void describe_monster_exp(int r_idx, const monster_lore* l_ptr)
{
    const monster_race* r_ptr = &r_info[r_idx];

    long i;

    int msex = 0;

    /* Extract a gender (if applicable) */
    if (r_ptr->flags1 & RF1_FEMALE)
        msex = 2;
    else if (r_ptr->flags1 & RF1_MALE)
        msex = 1;

    /* Describe experience if known */
    if (l_ptr->tkills || l_ptr->tsights)
    {
        /* Introduction for Encounters */
        if (l_ptr->psights)
        {
            if (l_ptr->flags1 & RF1_UNIQUE)
            {
                describe_unique_monster_exp("Encountering %s was worth",
                    r_idx, wd_him[msex]);
            }
            else
                text_out(ui_text("Encountering another would be worth"));
        }
        else
        {
            if (l_ptr->flags1 & RF1_UNIQUE)
                describe_unique_monster_exp("Encountering %s would be worth",
                    r_idx, wd_him[msex]);
            else
                text_out(ui_text("Encountering one would be worth"));
        }

        /* calculate the integer exp part */
        i = adjusted_mon_exp(r_ptr, false);

        /* Mention the experience */
        text_out(format(ui_text(" %ld experience.  "), (long)i));

        /* Introduction for Kills */
        if (!(r_ptr->flags1 & (RF1_PEACEFUL)))
        {
            if (l_ptr->pkills)
            {
                if (l_ptr->flags1 & RF1_UNIQUE)
                    describe_unique_monster_exp("Killing %s was worth",
                        r_idx, wd_him[msex]);
                else
                    text_out(ui_text("Killing another would be worth"));
            }
            else
            {
                if (l_ptr->flags1 & RF1_UNIQUE)
                    describe_unique_monster_exp("Killing %s would be worth",
                        r_idx, wd_him[msex]);
                else
                    text_out(ui_text("Killing one would be worth"));
            }

            /* calculate the integer exp part */
            i = adjusted_mon_exp(r_ptr, true);

            /* Mention the experience */
            text_out(format((streq(ui_language(), "zh") || streq(ui_language(), "bg")
                    || streq(ui_language(), "it") || language_is_west_slavic(ui_language())
                    || language_uses_nordic_articles(ui_language()) || streq(ui_language(), "nl") || streq(ui_language(), "pt")
                    || streq(ui_language(), "fi") || streq(ui_language(), "hu") || streq(ui_language(), "tr")
                    || streq(ui_language(), "ro"))
                ? ui_text(" %ld experience.  ")
                : streq(ui_language(), "ja") ? "%ld。  " : " %ld.  ", (long)i));
        }
    }
}

static int monster_lore_encounter_depth(const monster_race* race)
{
    /* These reserved guardians inhabit authored areas beyond the ordinary
     * dungeon. Their threat rank does not describe the encounter location. */
    if (race->guid == 0x7222d6d7c82f6571ULL
        || race->guid == 0x23eb4b3c8f754c0aULL)
        return UTUMNO_DEPTH;
    if (race->guid == 0xf1f38a4b25dfcc33ULL)
        return UTUMNO_FORGE_DEPTH;
    return MIN(race->level, MORGOTH_DEPTH);
}

static void describe_monster_movement(
    int r_idx, const monster_lore* l_ptr, const monster_type* m_ptr,
    bool compact)
{
    const monster_race* r_ptr = &r_info[r_idx];
    bool japanese = streq(ui_language(), "ja");
    bool turkish = streq(ui_language(), "tr");
    bool korean = streq(ui_language(), "ko");
    bool verb_last = japanese || korean || turkish;
    bool own_movement_sentence = streq(ui_language(), "fi") || streq(ui_language(), "hu")
        || streq(ui_language(), "ro") || streq(ui_language(), "sv");
    bool separate_kind = own_movement_sentence || streq(ui_language(), "bg") || language_uses_nordic_articles(ui_language())
        || streq(ui_language(), "it")
        || language_is_west_slavic(ui_language()) || streq(ui_language(), "nl")
        || streq(ui_language(), "pt");

    bool old = false;

    int display_speed = r_ptr->speed;
    bool is_hasted = false;
    bool is_slowed = false;

    if (m_ptr)
    {
        if (m_ptr->mspeed)
            display_speed = m_ptr->mspeed;
        is_hasted = (m_ptr->hasted > 0);
        is_slowed = (m_ptr->slowed > 0);
    }

    cptr kind = NULL;
    if (l_ptr->flags3 & RF3_DRAGON)
        kind = ui_text(" dragon");
    else if (l_ptr->flags3 & RF3_SERPENT)
        kind = ui_text(" serpent");
    else if (l_ptr->flags3 & RF3_VAMPIRE)
        kind = ui_text(" vampire");
    else if ((l_ptr->flags3 & (RF3_RAUKO | RF3_MAN))
        == (RF3_RAUKO | RF3_MAN))
        kind = ui_text(" rauko in an assumed human form");
    else if ((l_ptr->flags3 & (RF3_RAUKO | RF3_ORC))
        == (RF3_RAUKO | RF3_ORC))
        kind = ui_text(" rauko in an assumed Orc form");
    else if (l_ptr->flags3 & RF3_RAUKO)
        kind = ui_text(" rauko");
    else if (l_ptr->flags3 & RF3_TROLL)
        kind = ui_text(" troll");
    else if (l_ptr->flags3 & RF3_ORC)
        kind = ui_text(" orc");
    else if (l_ptr->flags3 & RF3_GIANT)
        kind = ui_text(" giant");
    else if (l_ptr->flags3 & RF3_WOLF)
        kind = ui_text(" wolf");
    else if (l_ptr->flags3 & RF3_SPIDER)
        kind = ui_text(" spider");
    else if (l_ptr->flags3 & RF3_CAT)
        kind = ui_text(" cat");
    else if (l_ptr->flags3 & RF3_HORROR)
        kind = ui_text(" horror");
    else if (l_ptr->flags3 & RF3_MAN)
        kind = ui_text(" man");
    else if (l_ptr->flags3 & RF3_ELF)
        kind = ui_text(" elf");

    if (!kind && !(l_ptr->flags3 & RF3_UNDEAD))
    {
        if (!separate_kind) text_out(ui_text("This creature"));
    }
    else
    {
        text_out(ui_text("This"));
        if (l_ptr->flags3 & RF3_UNDEAD)
            text_out_c(TERM_L_BLUE, ui_text(" undead"));
        if (kind && (l_ptr->flags3 & RF3_UNDEAD)
            && (own_movement_sentence || streq(ui_language(), "it") || language_is_west_slavic(ui_language())
                || language_uses_nordic_articles(ui_language()) || streq(ui_language(), "nl") || streq(ui_language(), "pt")))
            text_out(",");
        if (kind)
            text_out_c(TERM_L_BLUE, kind);
        /* These translations already supply the noun before the parenthetical
         * type, so an unclassified undead needs no second "creature". */
        else if (!language_has_full_translation(ui_language()))
            text_out(ui_text(" creature"));
        if (separate_kind) text_out(ui_sentence_end());
    }

    /* Describe location */
    if (r_ptr->level == 0)
    {
        text_out_c(TERM_YELLOW, ui_text(" dwells at the gates of Angband"));
        old = true;
    }
    else
    {
        if (l_ptr->flags1 & RF1_FORCE_DEPTH)
            text_out(turkish ? " " : ui_text(" is found "));
        else
            text_out(ui_text(" is normally found "));

        if (r_idx == R_IDX_CARCHAROTH)
        {
            text_out_c(TERM_YELLOW, ui_text("guarding the gates of Angband"));
        }
        else if (own_movement_sentence)
        {
            /* A location needs a different unit or postposition from
             * the standalone depth shown during level generation. */
            text_out_c(TERM_YELLOW, format(ui_text("at %d feet"),
                monster_lore_encounter_depth(r_ptr) * 50));
        }
        else
        {
            /* Turkish, Japanese and Korean place location and movement verbs after
             * their modifiers. Keep the same coloured number and speed. */
            if (!verb_last) text_out(ui_text("at depths of "));
            text_out_c(TERM_YELLOW,
                format(ui_text("%d feet"), monster_lore_encounter_depth(r_ptr) * 50));
            if (verb_last) text_out(ui_text("at depths of "));
        }
        old = true;
    }

    /* A separate movement sentence can still connect adverbs with a conjunction. */
    cptr movement_intro = own_movement_sentence ? ui_sentence_end() : ui_text(", and");

    /* Deal with non-moving creatures */
    if (!compact && (l_ptr->flags1 & RF1_NEVER_MOVE))
    {
        if (old)
            text_out(movement_intro);
        text_out(ui_text(" cannot move"));
    }

    /* Deal with non-moving creatures */
    else if (!compact && (l_ptr->flags1 & RF1_HIDDEN_MOVE))
    {
        if (old)
            text_out(movement_intro);
        text_out(ui_text(" never moves when you are looking"));
    }

    /* most other creatures display their speed */
    else if (!compact && ((display_speed != 2) || (l_ptr->flags1 & RF1_RAND_50)
        || (l_ptr->flags1 & RF1_RAND_25)))
    {
        if (old)
            text_out(movement_intro);
        if (!verb_last) text_out(ui_text(" moves"));

        /* Random-ness */
        if ((l_ptr->flags1 & RF1_RAND_50) || (l_ptr->flags1 & RF1_RAND_25))
        {
            /* Adverb */
            if ((l_ptr->flags1 & RF1_RAND_50) && (l_ptr->flags1 & RF1_RAND_25))
            {
                /* Turkish describes how often the creature changes direction.
                 * The speed qualifier below still describes intensity. */
                text_out(ui_text(turkish ? " most of the time" : " extremely"));
            }
            else if (l_ptr->flags1 & RF1_RAND_50)
            {
                text_out(ui_text(" somewhat"));
            }
            else if (l_ptr->flags1 & RF1_RAND_25)
            {
                text_out(ui_text(" a bit"));
            }

            /* Adjective */
            text_out(ui_text(" erratically"));

            /* Hack -- Occasional conjunction */
            if (display_speed != 2 && !turkish)
            {
                if (streq(ui_language(), "zh"))
                {
                    text_out("，");
                    text_out(ui_text("Actions"));
                }
                else
                    text_out(japanese ? "、" : (recall_label_first() && !own_movement_sentence
                            && !language_uses_nordic_articles(ui_language()) && !streq(ui_language(), "nl"))
                        ? "," : ui_text(", and"));
            }
        }

        /* Speed */
        if (display_speed > 2)
        {
            if (display_speed > 5)
                text_out_c(TERM_ORANGE, ui_text(" incredibly"));
            else if (display_speed > 4)
                text_out_c(TERM_ORANGE, ui_text(" extremely"));
            else if (display_speed > 3)
                text_out_c(TERM_ORANGE, ui_text(" very"));
            text_out_c(TERM_ORANGE, ui_text(" quickly"));
        }
        else if (display_speed < 2)
        {
            text_out_c(TERM_L_BLUE, ui_text(" slowly"));
        }

        if (verb_last) text_out(ui_text(" moves"));
        {
            int speed_index = MAX(0, MIN(display_speed, 7));
            text_out_c(TERM_L_BLUE,
                format(ui_text(" (speed %d; %d%% of normal)"), display_speed,
                    (extract_energy[speed_index] * 100) / extract_energy[2]));
        }

        if (m_ptr)
        {
            if (is_hasted && is_slowed)
                text_out(ui_text(" while hasted and slowed"));
            else if (is_hasted)
                text_out(ui_text(" while hasted"));
            else if (is_slowed)
                text_out(ui_text(" while slowed"));
        }
    }

    /* End this sentence */
    text_out(ui_sentence_end());

    /* Known territorial behavior describes local defense, not immobility. */
    if (l_ptr->flags2 & (RF2_TERRITORIAL))
    {
        int msex = 0;

        /* Extract a gender (if applicable) */
        if (r_ptr->flags1 & RF1_FEMALE)
            msex = 2;
        else if (r_ptr->flags1 & RF1_MALE)
            msex = 1;

        /* Translators can use a reflexive possessive, or omit it altogether.
         * The English fallback retains the known creature's pronouns. */
        cptr guard = "It defends its lair but will not pursue you beyond it.  ";
        cptr translated = ui_text(guard);
        text_out(translated != guard ? translated
            : format("%^s defends %s lair but will not pursue you beyond it.  ",
                wd_he[msex], wd_his[msex]));
        if (r_ptr->flags3 & RF3_DRAGON)
        {
            cptr scent = "It can follow your scent within its lair.  ";
            translated = ui_text(scent);
            text_out(translated != scent ? translated
                : format("%^s can follow your scent within %s lair.  ",
                    wd_he[msex], wd_his[msex]));
        }
    }
}

/*
 * Learn everything about a monster (by cheating)
 */
static void cheat_monster_lore(int r_idx, monster_lore* l_ptr)
{
    const monster_race* r_ptr = &r_info[r_idx];

    int i;

    /* Hack -- Maximal predecessors kills */
    if (l_ptr->tkills < MANY_MANY_KILLS)
        l_ptr->tkills += MANY_MANY_KILLS;

    /* Hack -- Maximal info */
    l_ptr->notice = l_ptr->ignore = MAX_UCHAR;

    /* Observe "maximal" attacks */
    for (i = 0; i < MONSTER_BLOW_MAX; i++)
    {
        /* Examine "actual" blows */
        if (r_ptr->blow[i].effect || r_ptr->blow[i].method)
        {
            /* Hack -- maximal observations */
            l_ptr->blows[i] = MAX_UCHAR;
        }
    }

    /* Hack -- maximal drops */
    l_ptr->drop_item = (((r_ptr->flags1 & RF1_DROP_4D2) ? 8 : 0)
        + ((r_ptr->flags1 & RF1_DROP_3D2) ? 6 : 0)
        + ((r_ptr->flags1 & RF1_DROP_2D2) ? 4 : 0)
        + ((r_ptr->flags1 & RF1_DROP_1D2) ? 2 : 0)
        + ((r_ptr->flags1 & RF1_DROP_100) ? 1 : 0)
        + ((r_ptr->flags1 & RF1_DROP_33) ? 1 : 0)
        + ((r_ptr->flags3 & RF3_DROP_1D3) ? 3 : 0));

    /* DROP_ARTEFACT always yields at least one drop slot at runtime (see
     * monster_death), so reflect that here even when the monster carries no
     * count flag of its own (e.g. Ancalagon, Gorthaur). */
    if ((r_ptr->flags3 & RF3_DROP_ARTEFACT) && l_ptr->drop_item < 1)
        l_ptr->drop_item = 1;

    /* Hack -- observe many spells */
    l_ptr->ranged = MAX_UCHAR;

    /* Hack -- know all the flags */
    l_ptr->flags1 = r_ptr->flags1;
    l_ptr->flags2 = r_ptr->flags2;
    l_ptr->flags3 = r_ptr->flags3;
    l_ptr->flags4 = r_ptr->flags4;
    l_ptr->flags5 = r_ptr->flags5;
}

/*
 * Hack -- display monster information using "roff()"
 *
 * Note that there is now a compiler option to only read the monster
 * descriptions from the raw file when they are actually needed, which
 * saves about 60K of memory at the cost of disk access during monster
 * recall, which is optional to the user.
 *
 * This function should only be called with the cursor placed at the
 * left edge of the screen, on a cleared line, in which the recall is
 * to take place.  One extra blank line is left after the recall.
 */
bool monster_recall_blocked_by_hallucination(void)
{
    return (p_ptr && p_ptr->image);
}

void monster_recall_show_hallucination_block(void)
{
    msg_print("Your vision is too distorted to study monsters carefully.");
    window_stuff();
    Term_fresh();
}

void describe_monster_mode(int r_idx, bool spoilers, const monster_type* m_ptr,
    bool compact)
{
    monster_lore lore;

    monster_lore save_mem;

    /* Get the race and lore */
    const monster_race* r_ptr = &r_info[r_idx];
    monster_lore* l_ptr = &l_list[r_idx];

    monster_lore_learn_live_song_duels(l_ptr, m_ptr);

    /* Cheat -- know everything */
    if ((cheat_know) || know_monster_info)
    {
        /* XXX XXX XXX */

        /* Hack -- save memory */
        memcpy(&save_mem, l_ptr, sizeof(monster_lore));
    }

    /* Hack -- create a copy of the monster-memory */
    memcpy(&lore, l_ptr, sizeof(monster_lore));

    /* Assume some "obvious" flags */
    lore.flags1 |= (r_ptr->flags1 & RF1_OBVIOUS_MASK);

    /* Killing a monster reveals some properties */
    if (lore.tkills)
    {
        /* Know "race" flags */
        lore.flags3 |= (r_ptr->flags3 & RF3_RACE_MASK);

        /* Know "forced" flags */
        lore.flags1 |= (r_ptr->flags1 & (RF1_FORCE_DEPTH));
    }

    /* Cheat -- know everything */
    if ((cheat_know) || know_monster_info || spoilers)
    {
        cheat_monster_lore(r_idx, &lore);
    }

    if (compact)
    {
        describe_monster_minimum_text(r_idx);
        describe_monster_compact(r_idx, &lore, m_ptr);
        text_out("\n");
    }

    /* Show kills of monster vs. player(s) */
    if (!spoilers)
        describe_monster_kills(r_idx, &lore);

    /* Describe experience */
    if (!spoilers)
        describe_monster_exp(r_idx, &lore);

    /* Monster description */
    if (!compact)
        describe_monster_desc(r_idx);

    /* Describe the movement and level of the monster */
    describe_monster_movement(r_idx, &lore, m_ptr, compact);

    /* Describe spells and innate attacks */
    if (!compact)
        describe_monster_spells(r_idx, &lore);

    /* Describe the abilities of the monster */
    describe_monster_abilities(r_idx, &lore, compact);

    /* Describe the known attacks */
    if (!compact)
        describe_monster_attack(r_idx, &lore, m_ptr);

    /* Describe monster "toughness" */
    describe_monster_toughness(r_idx, &lore, m_ptr);

    /* Describe the known skills */
    describe_monster_skills(r_idx, &lore, m_ptr);

    /* Describe duel-song pressure on this individual monster */
    describe_monster_song_duel_progress(&lore, m_ptr);

    /* Describe the monster drop */
    describe_monster_drop(r_idx, &lore);

    /* Individual state belongs only in live recall, never race spoilers. */
    if (!spoilers && m_ptr && m_ptr->r_idx == r_idx)
        describe_monster_live_state(m_ptr);

    /* All done */
    text_out("\n");

    /* Cheat -- know everything */
    if ((cheat_know) || know_monster_info)
    {
        /* Hack -- restore memory */
        memcpy(l_ptr, &save_mem, sizeof(monster_lore));
    }
}

/* Spoiler exports keep their complete description regardless of UI preference. */
void describe_monster(int r_idx, bool spoilers, const monster_type* m_ptr)
{
    describe_monster_mode(r_idx, spoilers, m_ptr,
        minimum_text_mode && !spoilers);
}
