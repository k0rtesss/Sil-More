#include "angband.h"
#include "sdl/main-sdl-private.h"
#include "init/init2-internal.h"
#include <assert.h>
#include "cJSON.h"

static term test_term;
static cptr settings_keys;
static int setting_saves;
char __wrap_inkey(void)
{
    assert(settings_keys && *settings_keys);
    return *settings_keys++;
}
bool __wrap_save_pane_config_to_json(void)
{
    ++setting_saves;
    return true;
}
static errr terminal_extra(int action, int value)
{ (void)action; (void)value; return 0; }

static void check_terminal(cptr canonical)
{
    Term_clear();
    Term_putstr(0, 0, -1, TERM_WHITE, canonical);
    cptr expected = lore_text(canonical);
    size_t length = MIN(strlen(expected), 79);
    for (size_t i = 0; i < length; ++i) {
        byte attr;
        char ch;
        assert(!Term_what((int)i, 0, &attr, &ch));
        assert(ch == expected[i]);
    }
}

static int checked_fields;
static void check_field(cptr kind, int id, cptr raw)
{
    if (!raw || !raw[0])
        return;
    char original[16384];
    assert(strlen(raw) < sizeof(original));
    SDL_strlcpy(original, raw, sizeof(original));
    assert(lore_set_generic(false));
    assert(lore_text(raw) == raw);
    assert(lore_set_generic(true));
    if (!lore_has_description(raw) || !strcmp(raw, lore_text(raw))) {
        fprintf(stderr, "Missing loaded whole-field rewrite: %s %d: %.100s\n", kind, id, raw);
        abort();
    }
    assert(!strcmp(raw, original));
    ++checked_fields;
}

#define CHECK_POOL(KIND, COUNT, INFO, POOL, FIELD) \
    do { \
        for (int index = 0; index < (COUNT); ++index) \
            if ((INFO)[index].FIELD) \
                check_field(KIND, index, (POOL) + (INFO)[index].FIELD); \
    } while (0)

int main(int argc, char** argv)
{
    assert(argc == 3);
    setbuf(stdout, NULL);
    log_set_level(LOG_ERROR);
    assert(SDL_Init(SDL_INIT_EVENTS));
    ANGBAND_DIR_EDIT = argv[1];
    ANGBAND_DIR_DATA = ANGBAND_DIR_USER = ANGBAND_DIR_PREF = argv[2];
    assert(!term_init(&test_term, 80, 24, 256));
    test_term.xtra_hook = terminal_extra;
    angband_term[0] = &test_term;
    Term_activate(&test_term);
    assert(!init_z_info() && !init_f_info());
    assert(!init_k_info() && !init_b_info());
    assert(!init_flavor_info());
    assert(!init_a_info() && !init_e_info());
    assert(!init_r_info() && !init_v_info());
    assert(!init_p_info() && !init_c_info());
    assert(!init_oath_info() && !init_cu_info() && !init_mb_info());
    assert(!init_h_info() && !init_st_info());
    assert(!init_quest_info() && !init_skeleton_note_info());
    assert(!init_style_info() && !init_other() && !init_alloc());
    rp_ptr = &p_info[0];
    current_character_profile = &c_info[0];
    char pref[1024];
    assert(path_build(pref, sizeof(pref), argv[1], "../pref"));
    ANGBAND_DIR_PREF = pref;
    assert(lore_init());
    u64b random_state;

    random_state = Rand_state_export();
    CHECK_POOL("ability lore", z_info->b_max, b_info, b_text, text);
    CHECK_POOL("ability effect", z_info->b_max, b_info, b_text, effect);
    CHECK_POOL("monster", z_info->r_max, r_info, r_text, text);
    CHECK_POOL("object", z_info->k_max, k_info, k_text, text);
    CHECK_POOL("ego", z_info->e_max, e_info, e_text, text);
    CHECK_POOL("artefact", z_info->art_max, a_info, a_text, text);
    CHECK_POOL("race", z_info->p_max, p_info, p_text, text);
    CHECK_POOL("character", z_info->c_max, c_info, c_text, text);
    CHECK_POOL("history", z_info->h_max, h_info, h_text, text);
    CHECK_POOL("story", z_info->st_max, st_info, st_text, text);
    CHECK_POOL("curse", z_info->cu_max, cu_info, cu_text, text);
    CHECK_POOL("blessing", z_info->cu_max, cu_info, cu_text, blessing_text);
    CHECK_POOL("curse effect", z_info->cu_max, cu_info, cu_text, power);
    CHECK_POOL("blessing effect", z_info->cu_max, cu_info, cu_text, blessing_power);
    CHECK_POOL("major blessing", z_info->mb_max, mb_info, mb_text, detail_desc);
    CHECK_POOL("major blessing summary", z_info->mb_max, mb_info, mb_text, short_desc);
    CHECK_POOL("major blessing message", z_info->mb_max, mb_info, mb_text, unlock_msg);
    CHECK_POOL("oath", z_info->oath_max, oath_info, oath_desc_text, text);
    CHECK_POOL("oath pledge", z_info->oath_max, oath_info, oath_name_text, pledge_text);
    CHECK_POOL("oath restriction", z_info->oath_max, oath_info, oath_name_text, forbidden_text);
    CHECK_POOL("oath reward", z_info->oath_max, oath_info, oath_name_text, reward_text);
    CHECK_POOL("oath confirmation", z_info->oath_max, oath_info, oath_name_text, confirmation_prompt);
    CHECK_POOL("oath curse", z_info->oath_max, oath_info, oath_name_text, curse_message);
    CHECK_POOL("oath consequence", z_info->oath_max, oath_info, oath_name_text, permanent_message);
    CHECK_POOL("oath death", z_info->oath_max, oath_info, oath_name_text, death_message);
    CHECK_POOL("oath banned", z_info->oath_max, oath_info, oath_desc_text, banned_text);
    CHECK_POOL("quest title", z_info->quest_max, quest_info, q_text, title_text);
    CHECK_POOL("quest challenge", z_info->quest_max, quest_info, q_text, challenge_text);
    CHECK_POOL("quest introduction", z_info->quest_max, quest_info, q_text, init_text);
    CHECK_POOL("quest completion", z_info->quest_max, quest_info, q_text, completion_text);
    CHECK_POOL("vault message", z_info->v_max, v_info, v_text, message);
    CHECK_POOL("vault hint", z_info->v_max, v_info, v_text, skeleton_hint);
    CHECK_POOL("skeleton note", z_info->skeleton_note_max, skeleton_note_info, skeleton_note_text, text);
    CHECK_POOL("skeleton companion", z_info->skeleton_note_max, skeleton_note_info, skeleton_note_text, extra_text);
    assert(random_state == Rand_state_export());
    printf("Loaded content: %d actual description/effect fields fully rewritten and reversible PASS\n", checked_fields);

    int changed = 0;
    for (int i = 1; i < z_info->art_max && i < 256; ++i) {
        object_type item;
        if (!a_info[i].name[0] || !make_fake_artefact(&item, (byte)i))
            continue;
        random_state = Rand_state_export();
        item.ident |= IDENT_SPOIL;
        char identity[sizeof(a_info[i].name)];
        memcpy(identity, a_info[i].name, sizeof(identity));
        char original[1024], generic[1024], stored[1024];
        assert(lore_set_generic(false));
        object_desc(original, sizeof(original), &item, true, 3);
        object_desc_display(stored, sizeof(stored), &item, true, 3);
        assert(!strcmp(original, stored));
        assert(random_state == Rand_state_export());
        assert(lore_set_generic(true));
        object_desc_display(generic, sizeof(generic), &item, true, 3);
        object_desc(stored, sizeof(stored), &item, true, 3);
        assert(!strcmp(original, stored));
        assert(!memcmp(identity, a_info[i].name, sizeof(identity)));
        changed += strcmp(original, generic) != 0;
        assert(lore_set_generic(false));
        object_desc_display(stored, sizeof(stored), &item, true, 3);
        assert(!strcmp(original, stored));
    }
    assert(changed > 40);
    printf("Actual artefacts: %d generic display names, canonical stats/names and reversibility PASS\n", changed);
    random_state = Rand_state_export();

    char monster_identity[128];
    SDL_strlcpy(monster_identity, r_name + r_info[R_IDX_MORGOTH].name,
        sizeof(monster_identity));
    assert(lore_set_generic(true));
    check_terminal(monster_identity);
    assert(!strcmp(monster_identity, r_name + r_info[R_IDX_MORGOTH].name));
    assert(lore_set_generic(false));
    check_terminal(monster_identity);
    assert(lore_set_generic(true));
    check_terminal(monster_identity);
    puts("Terminal rendering: immediate on/off/on with canonical monster identity PASS");

    int quotes = 0;
    for (int style = 0; style < INTRO_STYLE_RANDOM; ++style) {
        const sdl_welcome_intro_line* lines = sdl_welcome_intro_lines_for_style(style);
        for (; lines->text; ++lines) {
            if (lines->role == SDL_WELCOME_LINE_QUOTE
                || lines->role == SDL_WELCOME_LINE_BODY) {
                assert(strcmp(lines->text, lore_text(lines->text)) != 0);
                ++quotes;
            }
        }
    }
    assert(quotes >= 14);
    printf("SDL opening content: %d complete prose/poem blocks rewritten before layout PASS\n", quotes);

    p_ptr->playing = false;
    settings_keys = "e\r\033o";
    do_cmd_options();
    if (*settings_keys || op_ptr->opt[OPT_generic] || setting_saves != 1)
        fprintf(stderr, "Settings result: remaining=%d generic=%d saves=%d letters=%d\n",
            *settings_keys, op_ptr->opt[OPT_generic], setting_saves, sdl_menu_letters_enabled());
    assert(!*settings_keys && !op_ptr->opt[OPT_generic] && setting_saves == 1);
    settings_keys = "e\r\033\033";
    do_cmd_options();
    assert(!*settings_keys && op_ptr->opt[OPT_generic] && setting_saves == 2);
    puts("Text Options: Names and Lore toggles both directions, saves preference, Return/Escape work PASS");

    for (int i = 0; i < z_info->st_max; ++i)
        if (st_info[i].text)
            assert(strcmp(st_text + st_info[i].text,
                lore_text(st_text + st_info[i].text)) != 0);
    assert(random_state == Rand_state_export());
    puts("Parsed story pools and unchanged gameplay RNG PASS");
    check_generic_ui();
    check_minimum_text_ui();
    check_minimum_quests_and_monsters();
    check_generic_quest_ui(false);
    check_generic_help_ui();
    char tutorials[1024];
    assert(path_build(tutorials, sizeof(tutorials), argv[1], "../help/tutorials.json"));
    check_generic_tutorial_ui(tutorials);
    char help[1024];
    assert(path_build(help, sizeof(help), argv[1], "../help"));
    ANGBAND_DIR_HELP = help;
    size_t count;
    const tutorial_locale* locales = tutorial_available_locales(&count);
    random_state = Rand_state_export();
    int variants_checked = 0;
    for (size_t lang = 1; lang < count; ++lang) {
        ui_set_language(locales[lang].code);
        assert(streq(ui_language(), locales[lang].code));
        p_ptr->tulkas_target_r_idx = 51;
        p_ptr->tulkas_prize_a_idx = 1;
        monster_set_language(locales[lang].code);
        item_set_language(locales[lang].code);
        check_generic_quest_ui(true);
        char filename[1024], path[1024];
        strnfmt(filename, sizeof(filename), "ui.%s.json", locales[lang].code);
        assert(path_build(path, sizeof(path), help, filename));
        char* bytes = SDL_LoadFile(path, NULL);
        cJSON* doc = cJSON_Parse(bytes);
        SDL_free(bytes);
        assert(doc);
        cJSON* alternate = cJSON_GetObjectItemCaseSensitive(doc, "emberfall");
        cJSON* messages = cJSON_GetObjectItemCaseSensitive(doc, "messages");
        cJSON* strings = cJSON_GetObjectItemCaseSensitive(doc, "strings");
        cJSON* entry;
        assert(cJSON_IsObject(alternate));
        log_set_language("en");
        for (int setting = 0; setting < 2; ++setting) {
            assert(lore_set_generic(setting != 0));
            cJSON_ArrayForEach(entry, alternate) {
                cptr key = entry->string;
                cJSON* base = cJSON_GetObjectItemCaseSensitive(messages, key);
                bool msg = base != NULL;
                if (!base) base = cJSON_GetObjectItemCaseSensitive(strings, key);
                assert(base);
                cptr expected = setting ? entry->valuestring : base->valuestring;
                assert(streq(ui_text(key), expected));
                assert(streq(ui_render_text(ui_text(key)), expected));
                assert(ui_message_text(key) == key);
                log_set_language(locales[lang].code);
                assert(streq(ui_message_text(key), msg ? expected : key));
                log_set_language("en");
                ++variants_checked;
            }
            for (int i = OATH_MERCY; i <= OATH_LIGHT; ++i) {
                cptr fields[] = { oath_description(i), oath_pledge(i),
                    oath_forbidden(i), oath_reward_text(i), oath_confirmation_prompt(i),
                    oath_permanent_message(i), oath_death_message(i), oath_banned_text(i) };
                for (size_t j = 0; j < N_ELEMENTS(fields); ++j) {
                    cptr value = ui_story_text(fields[j]);
                    assert(value && *value && strcmp(value, lore_text(fields[j])));
                    assert(strlen(value) < 1024);
                }
            }
            for (int i = 0; i < z_info->mb_max; ++i) {
                if (!mb_info[i].detail_desc) continue;
                cptr fields[] = { mb_text + mb_info[i].detail_desc,
                    mb_text + mb_info[i].short_desc, mb_text + mb_info[i].unlock_msg };
                for (size_t j = 0; j < N_ELEMENTS(fields); ++j)
                    assert(strcmp(ui_story_text(fields[j]), lore_text(fields[j])));
            }
            for (int i = 0; i < z_info->st_max; ++i) {
                if (!st_info[i].text) continue;
                cptr raw = st_text + st_info[i].text;
                assert(strcmp(ui_story_text(raw), lore_text(raw)));
                assert(strlen(ui_story_text(raw)) < 2048);
            }
            for (int i = 0; i < z_info->p_max; ++i) {
                if (!p_info[i].text) continue;
                cptr raw = p_text + p_info[i].text;
                assert(strcmp(ui_story_text(raw), lore_text(raw)));
                assert(strlen(ui_story_text(raw)) < 2048);
            }
            for (int i = 1; i < z_info->quest_max; ++i) {
                if (!quest_info[i].challenge_text) continue;
                cptr raw = q_text + quest_info[i].challenge_text;
                assert(strcmp(ui_story_text(raw), lore_text(raw)));
                char summary[1024];
                quest_minimum_summary(i, false, summary, sizeof(summary));
                assert(summary[0] && !strstr(summary, "[monster name]"));
                assert(strstr(summary, format(ui_text("%d XP"), QUEST_COMPLETION_EXP)));
                assert(strlen(summary) < sizeof(summary) - 1);
                assert(!strstr(summary, "return to ") && !strstr(summary, "before any creature"));
                assert(!strstr(summary, "leaving that level"));
            }
        }
        cJSON_Delete(doc);
    }
    ui_set_language("en");
    log_set_language("ro");
    assert(streq(ui_text("Morgoth"), "Varkesh"));
    assert(streq(ui_text("None"), "None"));
    assert(streq(ui_text("Angband keys"), "Angband keys"));
    cptr log_line = ui_message_text("%^s is dazed.");
    assert(streq(log_line, "%^s amețește."));
    assert(streq(ui_render_text(log_line), log_line));
    ui_set_language("fi");
    assert(streq(ui_render_text("Armon vala"), "Armon vala"));
    ui_set_language("nl");
    assert(streq(ui_render_text("op de grond"), "op de grond"));
    log_set_language("ui");
    monster_set_language("en");
    item_set_language("en");
    assert(random_state == Rand_state_export());
    printf("UI and independent log selections: %d setting lookups PASS\n",
        variants_checked);
    printf("Translated stories, lineages, quests, oaths and blessings in both settings: %zu locales PASS\n",
        count - 1);
    ui_set_language("en");
    ui_language_cleanup();
    lore_cleanup();
    term_nuke(&test_term);
    SDL_Quit();
    return 0;
}
