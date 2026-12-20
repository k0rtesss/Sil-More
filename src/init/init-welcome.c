#include "angband.h"
#include "externs.h"
#include "init-lifecycle.h"
#include "metarun.h"
#include "sdl-config.h"
#include "ui/question.h"
#include "ui/ui-language.h"

enum welcome_page {
    WELCOME_NOTE,
    WELCOME_LANGUAGE,
    WELCOME_TUTORIAL,
    WELCOME_TEXT,
    WELCOME_LEVELS,
    WELCOME_MODE
};

static const struct {
    char key;
    cptr label;
    tutorial_mode mode;
} welcome_tutorials[] = {
    { 'e', "Extended tutorial", TUTORIAL_MODE_EXTENDED },
    { 'o', "Normal tutorial", TUTORIAL_MODE_NORMAL },
    { 'n', "No tutorial", TUTORIAL_MODE_DISABLED }
};

/* The focus rectangle moves independently of the current selection. */
static ui_question_option welcome_choice(char key, cptr label, bool selected,
    char* buffer, size_t size)
{
    /* A separate column keeps proportional text from rewrapping on toggle. */
    strnfmt(buffer, size, "[%c]\t%s", selected ? 'x' : ' ', ui_text(label));
    return (ui_question_option){ key, buffer, selected ? TERM_L_GREEN : TERM_WHITE, false };
}

/* Startup and Options share one draft. Only the language is previewed live. */
bool show_welcome_setup(void)
{
    size_t count;
    const tutorial_locale* locales = tutorial_available_locales(&count);
    const char* original_ui = ui_preferred_language();
    bool first = !sdl_config_welcome_complete();
    bool use_shared_language = first;
    tutorial_mode mode = get_sdl_gameplay_tutorial_mode();
    bool less_text = minimum_text_mode;
    bool small = smaller_level_size;
    bool extra = more_stairs;
    bool blitz = load_blitz_by_default;
    bool defaults = false;
    bool complete = false;
    int page = WELCOME_NOTE;
    int focus = 0;
    ui_question_page layout = { 0 };
    ui_question_option* options = calloc(MAX(count, N_ELEMENTS(welcome_tutorials)) + 3,
        sizeof(*options));
    if (!options) return false;

    screen_save();
    screen_push_supporting_panes_hidden();
    screen_push_touch_pane_hidden();
    while (!complete) {
        char title[512], labels[N_ELEMENTS(welcome_tutorials)][512];
        cptr heading, desc;
        int rows;
        if (page == WELCOME_NOTE) {
            heading = "A word from the developers";
            desc = "Welcome, and thanks for playing! We want you to play your way. "
                "Customize the game now, or jump straight in with the defaults.\n\n"
                "You can revisit these choices in Options under Game Setup.";
            options[0] = (ui_question_option){ 'c', ui_text("Customize"), TERM_L_GREEN, false };
            rows = 1;
        }
        else if (page == WELCOME_LANGUAGE) {
            heading = "Choose your language";
            desc = "We recommend playing in English if you can. It's the original version. "
                "Other languages use machine translation and may contain errors. "
                "Please send suggested corrections to the.two.tree.production@gmail.com.\n\n"
                "Choose a language to preview it.";
            rows = (int)count;
            for (int i = 0; i < rows; ++i) {
                bool selected = streq(locales[i].code, ui_language());
                if (selected) {
                    strnfmt(labels[0], sizeof(labels[0]), "[x] %s", locales[i].name);
                    if (focus < 0) focus = i;
                }
                options[i] = (ui_question_option){
                    streq(locales[i].code, "en") ? 'e' : 0,
                    selected ? labels[0] : locales[i].name, selected ? TERM_L_GREEN : TERM_WHITE, false };
            }
        }
        else if (page == WELCOME_TUTORIAL) {
            heading = "Choose your tutorial";
            desc = "The normal tutorial covers the controls and the basics of survival. "
                "The extended tutorial adds detailed lessons on how the game works. "
                "Choose no tutorial to explore on your own.";
            rows = N_ELEMENTS(welcome_tutorials);
            for (int i = 0; i < rows; ++i) {
                options[i] = welcome_choice(welcome_tutorials[i].key,
                    welcome_tutorials[i].label, mode == welcome_tutorials[i].mode,
                    labels[i], sizeof(labels[i]));
            }
        }
        else if (page == WELCOME_TEXT) {
            heading = "How much would you like to read?";
            desc = "Minimum text skips most story scenes and shortens descriptions. "
                "It also turns off guided door and chest checks and the dice overlay. "
                "You can turn these back on in Gameplay Options. Your tutorial setting stays the same.";
            options[0] = welcome_choice('n', "Normal text - story and reading",
                !less_text, labels[0], sizeof(labels[0]));
            options[1] = welcome_choice('l', "Minimum text - focus on gameplay",
                less_text, labels[1], sizeof(labels[1]));
            rows = 2;
        }
        else if (page == WELCOME_LEVELS) {
            heading = "Level size and stairs";
            desc = "The default level size is what the original developers intended. "
                "For quicker runs with less grinding, try smaller levels, extra stairs, or both.\n\n"
                "Smaller levels halve the width and height of ordinary floors. "
                "Extra stairs give you more ways to move between floors.";
            options[0] = welcome_choice('s', "Smaller levels", small, labels[0], sizeof(labels[0]));
            options[1] = welcome_choice('e', "Extra stairs", extra, labels[1], sizeof(labels[1]));
            rows = 2;
        }
        else {
            heading = "Default game mode";
            desc = "Story connects your characters in one Tale. Some progress carries over "
                "from one run to the next. This is called metaprogression.\n\n"
                "Blitz gives you a fresh start every run. Choose your blessings and curses "
                "up front. Your Story saves and progress stay untouched.";
            options[0] = welcome_choice('s', "Story", !blitz, labels[0], sizeof(labels[0]));
            options[1] = welcome_choice('z', "Blitz", blitz, labels[1], sizeof(labels[1]));
            rows = 2;
        }

        int total = rows;
        if (page == WELCOME_NOTE) {
            SDL_strlcpy(title, ui_text(heading), sizeof(title));
        }
        else {
            strnfmt(title, sizeof(title), "%d/%d  %s", page, WELCOME_MODE, ui_text(heading));
            bool last = page == WELCOME_MODE;
            options[total++] = (ui_question_option){ last ? 'f' : 'c',
                ui_text(last ? "Finish setup" : "Continue"), TERM_L_GREEN, false };
            options[total++] = (ui_question_option){ 'b', ui_text("Back"), TERM_WHITE, false };
        }
        options[total++] = (ui_question_option){ 'd', ui_text("Go all default"), TERM_WHITE, false };
        layout.footer_count = page == WELCOME_NOTE ? total : total - rows;
        int choice = ui_question_ask_page(title, ui_text(desc), options, total,
            &layout, focus < 0 ? rows : focus, page == WELCOME_LANGUAGE);
        /* Only a page change or a new language needs a fresh reading position. */
        if (choice < 0 || choice >= rows || page <= WELCOME_LANGUAGE)
            layout.scroll = 0;
        focus = -1;
        if (choice < 0 || (page != WELCOME_NOTE && choice == rows + 1)) {
            if (page == WELCOME_NOTE) break;
            if (--page == WELCOME_NOTE) focus = 0;
        }
        else if (choice == total - 1) {
            defaults = true;
            complete = true;
        }
        else if (page == WELCOME_NOTE || choice == rows) {
            if (page == WELCOME_MODE) complete = true;
            else ++page;
        }
        else if (page == WELCOME_LANGUAGE) {
            ui_preview_language(locales[choice].code);
            use_shared_language = true;
            focus = rows;
        }
        else if (page == WELCOME_TUTORIAL) mode = welcome_tutorials[choice].mode;
        else if (page == WELCOME_TEXT) less_text = choice == 1;
        else if (page == WELCOME_LEVELS) {
            if (choice == 0) small = !small;
            else extra = !extra;
            focus = choice;
        }
        else blitz = choice == 1;
    }
    free(options);

    if (complete) {
        if (defaults) {
            mode = TUTORIAL_MODE_EXTENDED;
            less_text = option_norm[OPT_minimum_text_mode];
            small = option_norm[OPT_smaller_level_size];
            extra = option_norm[OPT_more_stairs];
            blitz = option_norm[OPT_load_blitz_by_default];
            lockpick_minigame = option_norm[OPT_lockpick_minigame];
            chest_trap_minigame = option_norm[OPT_chest_trap_minigame];
            op_ptr->opt[OPT_show_interaction_rolls] = option_norm[OPT_show_interaction_rolls];
        }
        ui_set_language(defaults ? "en" : ui_language());
        if (defaults || use_shared_language) tutorial_set_language(ui_language());
        /* Reopening Game Setup preserves separately chosen content languages. */
        if (first) {
            monster_set_language(ui_language());
            character_set_language(ui_language());
            item_set_language(ui_language());
        }
        sdl_config_set_minimum_text_mode(less_text);
        load_blitz_by_default = blitz;
        bool world_changed = small != smaller_level_size || extra != more_stairs;
        if (first || defaults || world_changed) {
            sdl_config_set_new_game_world_options(small, extra);
            sdl_config_apply_new_game_world_options();
            if (!first && world_changed && character_generated && !run_mode_is_blitz())
                metarun_save_persistent_settings();
        }
        sdl_config_mark_welcome_complete();
        /* This setter persists all app options, including the completion flag. */
        set_sdl_gameplay_tutorial_mode(mode);
    }
    else {
        ui_set_language(original_ui);
    }
    screen_pop_touch_pane_hidden();
    screen_pop_supporting_panes_hidden();
    screen_load();
    return complete;
}

bool first_start_welcome(void)
{
    return sdl_config_welcome_complete() || show_welcome_setup();
}
