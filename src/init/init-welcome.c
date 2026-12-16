#include "angband.h"
#include "externs.h"
#include "init-lifecycle.h"
#include "sdl-config.h"
#include "ui/question.h"
#include "ui/ui-language.h"

/* App-wide setup shared by startup and Options. The last page applies the draft. */
bool show_welcome_setup(void)
{
    size_t count;
    const tutorial_locale* locales = tutorial_available_locales(&count);
    ui_question_option* languages;
    const char* original_ui = ui_preferred_language();
    int language_highlight = 0;
    int page = 0;
    tutorial_mode mode = get_sdl_gameplay_tutorial_mode();
    bool less_text = minimum_text_mode;
    bool prefer_blitz = load_blitz_by_default;
    /* Returning players can keep their separately configured tutorial language
     * by continuing from the language page without selecting a language. */
    bool use_shared_language = !sdl_config_welcome_complete();
    bool complete = false;

    languages = calloc(count + 1, sizeof(*languages));
    if (!languages) return false;
    for (size_t i = 0; i < count; ++i) {
        bool english = streq(locales[i].code, "en");
        languages[i].key = english ? 'e' : 0;
        languages[i].label = english ? "English (strongly recommended)" : locales[i].name;
        languages[i].attr = english ? TERM_L_GREEN : TERM_WHITE;
        if (streq(locales[i].code, original_ui)) language_highlight = (int)i;
    }

    screen_save();
    screen_push_supporting_panes_hidden();
    screen_push_touch_pane_hidden();
    while (!complete) {
        int choice;
        if (page == 0) {
            char description[8192];
            /* Rebuild translated chrome after every language selection, including
             * when returning here from a later page. Keep endonyms unchanged. */
            for (size_t i = 0; i < count; ++i)
                if (streq(locales[i].code, "en"))
                    languages[i].label = ui_text("English (strongly recommended)");
            languages[count] = (ui_question_option){
                'c', ui_text("Continue"), TERM_L_GREEN, false };
            strnfmt(description, sizeof(description), "%s\n\n%s",
                ui_text("Welcome to Sil-More, and thank you for playing! Before you begin, "
                    "let's choose the experience that suits you.\n\n"
                    "I strongly recommend English if you can comfortably read it. "
                    "Other languages use machine translation and may contain errors, "
                    "awkward wording, or untranslated passages.\n\n"
                    "Choose a language for the interface, tutorials, and Help. "
                    "You can change these preferences later in Options."),
                ui_text("Select a language to preview this message, then choose Continue."));
            choice = ui_question_ask_language(ui_text("A word from the developer"),
                description, languages, (int)count + 1, language_highlight);
            if (choice < 0) break;
            language_highlight = (int)count;
            /* Let players read the developer's message in their chosen language
             * before moving on to tutorial, reading and Blitz preferences. */
            if ((size_t)choice < count) {
                ui_preview_language(locales[choice].code);
                use_shared_language = true;
            }
            else page++;
        }
        else if (page == 1) {
            const ui_question_option options[] = {
                { 'e', "Expanded - for beginners", TERM_L_GREEN, false },
                { 'o', "Ordinary - for RPG lovers", TERM_WHITE, false },
                { 'n', "No tutorial - discover it yourself", TERM_WHITE, false },
                { 'b', "Back", TERM_SLATE, false }
            };
            choice = ui_question_ask_overlay("Choose your tutorial",
                "Expanded offers extra guidance for beginners. Ordinary suits players "
                "familiar with RPGs. Choose no tutorial if you are a seasoned player "
                "or would rather figure things out for yourself.",
                options, N_ELEMENTS(options), UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL,
                mode == TUTORIAL_MODE_EXTENDED ? 0 : mode == TUTORIAL_MODE_NORMAL ? 1 : 2);
            if (choice < 0 || choice == 3) { page--; continue; }
            mode = choice == 0 ? TUTORIAL_MODE_EXTENDED
                : choice == 1 ? TUTORIAL_MODE_NORMAL : TUTORIAL_MODE_DISABLED;
            page++;
        }
        else if (page == 2) {
            const ui_question_option options[] = {
                { 'n', "Normal text - story and reading", TERM_L_GREEN, false },
                { 'l', "Less text - focus on gameplay", TERM_WHITE, false },
                { 'b', "Back", TERM_SLATE, false }
            };
            choice = ui_question_ask_overlay("How much would you like to read?",
                "Choose normal text if you enjoy reading and want to follow the story. "
                "Choose less text if you mainly want to play: it reduces story passages "
                "and narrative interruptions. Your tutorial choice is independent of this.",
                options, N_ELEMENTS(options), UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL,
                less_text ? 1 : 0);
            if (choice < 0 || choice == 2) { page--; continue; }
            less_text = choice == 1;
            page++;
        }
        else {
            const ui_question_option options[] = {
                { 's', "Keep Story as default", TERM_WHITE, false },
                { 'z', "Make Blitz default", TERM_L_GREEN, false },
                { 'b', "Back", TERM_SLATE, false }
            };
            choice = ui_question_ask_overlay("Finally, a word about Blitz",
                "Story mode follows a Tale with progression across runs. Blitz is a "
                "self-contained run outside that metaprogression, with its own character "
                "and scores. It leaves your Tale's progress and saves untouched.\n\n"
                "I recommend Blitz if you don't enjoy metaprogression, or want to "
                "experiment freely. You can configure your character, blessings, and "
                "curses before a new run.\n\n"
                "Make Blitz default to resume a living Blitz character first, or start "
                "a new Blitz run if there are no living characters to resume. "
                "A living Story character is still resumed if no Blitz character exists. "
                "You can change this in Gameplay Options.\n\n"
                "Choose your default to finish setup. Enjoy your journey!",
                options, N_ELEMENTS(options), UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL,
                prefer_blitz ? 1 : 0);
            if (choice < 0 || choice == 2) { page--; continue; }
            prefer_blitz = choice == 1;
            complete = true;
        }
    }

    free(languages);
    if (complete) {
        ui_set_language(ui_language());
        if (use_shared_language) tutorial_set_language(ui_language());
        /* Apply the full Cyrillic language selection only on initial setup. Reopening
         * Game Setup must preserve separately chosen content languages.
         * Abilities and the log already follow the interface by default. */
        if (!sdl_config_welcome_complete() && language_is_cyrillic(ui_language())) {
            monster_set_language(ui_language());
            character_set_language(ui_language());
            item_set_language(ui_language());
        }
        op_ptr->opt[OPT_minimum_text_mode] = less_text;
        op_ptr->opt[OPT_load_blitz_by_default] = prefer_blitz;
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
