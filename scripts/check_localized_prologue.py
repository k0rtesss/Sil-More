#!/usr/bin/env python3
"""Verify the translated typewriter manuscript on offscreen phone and desktop SDL."""

import check_phone_welcome_poetry as welcome


CHECK = r'''
/* The first summons has three stanzas. Blank rows must leave the final
 * warning reachable when pause_with_text() walks the sentinel array. */
static void check_summons(void)
{
    SUMMONS_LINES
    fixture_assert(sdl_pause_text_screen_begin());
    int line_count = 0, col = 8, origin_col = 8;
    const char (*desc)[100] = lines;
    SUMMONS_RENDER
    fixture_assert(line_count == 8 && g_sdl_pause_text_screen.line_count == line_count);
    for (int i = 0; i < line_count; ++i) {
        cptr shown = g_sdl_pause_text_screen.lines[i].text;
        if (i == 2 || i == 5) { fixture_assert(!*shown); continue; }
        cptr expected = ui_story_text(desc[i]);
        fixture_assert(*shown && streq(shown, expected + strspn(expected, " ")));
        if (!streq(ui_language(), "en")) fixture_assert(!streq(expected, desc[i]));
    }
    sdl_pause_text_screen_set_visible_lines(line_count);
    SDL_Rect canvas = {0, 0, fixture_width, fixture_height};
    sdl_pause_text_screen_render_canvas(&canvas);
    sdl_pause_text_screen_hide();
}

static void check_manuscript(void)
{
    sdl_tale_screen_state *s=&g_sdl_tale_screen;
    sdl_tale_layout_metrics metrics;
    char prompt[128];
    int total=N_ELEMENTS(intro_texts);
    fixture_assert(total==9);
    /* Open the same nine passages as the game without entering its key loop. */
    OPEN_PROLOGUE
    fixture_assert(s->active && s->manuscript && s->entry_count==total);
    fixture_assert(sdl_tale_screen_ensure_layout(&metrics));
    const int pages=s->page_count;
    fixture_assert(pages>0 && pages<SDL_TALE_MAX_PAGES);
    int seen=0;
    for(int e=0;e<total;e++) {
        const char *text=s->entries[e].body;
        bool english = streq(ui_language(), "en");
        cptr source = lore_text(intro_texts[e]);
        fixture_assert(streq(text, english ? source : ui_text(intro_texts[e])));
        fixture_assert(english || !streq(text, source));
        /* Wrapping consumes whitespace but must preserve every other byte. */
        for(int i=0;i<s->layout_line_count;i++) {
            const sdl_tale_layout_line *line=&s->layout_lines[i];
            if(line->entry!=e) continue;
            while(*text==' ') text++;
            size_t len=strlen(line->text);
            fixture_assert(len && !strncmp(text,line->text,len));
            fixture_assert(!sdl_char_sheet_closing_punctuation(line->text));
            text+=len;
            int width=0, height=0;
            fixture_assert(TTF_GetStringSize(metrics.body_font,line->text,0,&width,&height));
            fixture_assert(width<=metrics.column_w+1 && height<=metrics.body_line_h+1);
            int chars=sdl_tale_utf8_character_count(line->text);
            fixture_assert(chars==(int)SDL_utf8strlen(line->text));
            for(int n=0;n<=chars;n++) {
                int bytes=sdl_tale_utf8_prefix_bytes(line->text,n);
                fixture_assert((size_t)bytes<=len && (line->text[bytes]&0xc0)!=0x80);
            }
        }
        fixture_assert(!*text);
    }
    do {
        int first=s->page_starts[s->page], last=s->page_starts[s->page+1];
        int entries=sdl_tale_screen_current_page_entry_count();
        fixture_assert(entries>0 && first<last);
        float height=(last-first)*metrics.body_line_h+(entries-1)*metrics.entry_gap;
        fixture_assert(height<=metrics.body_h+1);
        for(int pos=0;pos<entries;pos++) {
            int e=sdl_tale_screen_current_page_entry_at(pos);
            fixture_assert(e>=0 && e<total);
            seen|=1<<e;
            int count=sdl_tale_screen_entry_character_count(e), expected=0;
            for(int i=first;i<last;i++)
                if(s->layout_lines[i].entry==e)
                    expected+=(int)SDL_utf8strlen(s->layout_lines[i].text);
            fixture_assert(count>0 && count==expected);
            fixture_assert(sdl_tale_screen_entry_character_at(e,count-1)!=0);
            fixture_assert(sdl_tale_screen_entry_character_at(e,count)==0);
            sdl_tale_screen_set_typewriter_entry(e,count/2,true);
            if(pos==0 && !s->page) sdl_tale_screen_render_canvas(&metrics.canvas);
            sdl_tale_screen_set_typewriter_entry(e,count,false);
        }
        bool final=sdl_tale_screen_is_last_page();
        story_intro_prompt_text(final?STORY_INTRO_PROMPT_FINISH:STORY_INTRO_PROMPT_TURN_PAGE,
            prompt,sizeof(prompt));
        sdl_tale_screen_set_prompt(prompt,true,final);
        sdl_tale_screen_render_canvas(&metrics.canvas);
        fixture_assert(s->page_count==pages && s->page_starts[s->page]==first
            && s->page_starts[s->page+1]==last);
    } while(sdl_tale_screen_advance_page());
    fixture_assert(seen==(1<<total)-1);
    sdl_tale_screen_hide();
}

static void localized_manuscripts(void)
{
    size_t count;
    const tutorial_locale* locales=tutorial_available_locales(&count);
    ANGBAND_DIR_HELP=SDL_getenv("SIL_WELCOME_HELP");
    ANGBAND_DIR_XTRA=SDL_getenv("SIL_WELCOME_XTRA");
    fixture_touch_only=SIL_SDL_MOBILE_BUILD;
    char pref[1024];
    fixture_assert(path_build(pref,sizeof(pref),ANGBAND_DIR_HELP,"../pref"));
    ANGBAND_DIR_PREF=pref;
    for(size_t n=0;n<count;n++) {
        ui_set_language(locales[n].code);
        for(int setting=0;setting<2;setting++) {
            fixture_assert(lore_set_generic(setting!=0));
            for(int big=0;big<2;big++) {
                config.bigger_font=big;
                for(int m=0;m<SDL_MENU_FONT_COUNT;m++) config.menu_bigger_font[m]=big;
                strnfmt(fixture_id,sizeof(fixture_id),"prologue-%s-%d-%d",
                    ui_language(),setting,big);
                check_manuscript();
                check_summons();
            }
        }
    }
    lore_cleanup();
    printf("Prologue %dx%d: %zu languages, both settings, normal and large text PASS\n",
        fixture_width,fixture_height,count);
}
'''


def main():
    source = (welcome.ROOT / "src/dungeon/dungeon-story.c").read_text(encoding="utf-8")
    passages = source[source.index("static cptr intro_texts[]"):source.index("    bool saved_cursor_state")]
    opening = source[source.index("if (!sdl_tale_screen_begin"):source.index("    screen_push_supporting_panes_hidden")]
    # Take the real prompt builders without pulling the dungeon event loop
    # and its unrelated declarations into the SDL test translation unit.
    prefix = "void morgoth_prompt_controller_label(int, const char*, char*, size_t);\n"
    prefix += source[source.index("enum story_intro_prompt"):source.index("static bool story_intro_back_key")]
    prefix += source[source.index("static void story_intro_prompt_label"):source.index("static int story_intro_poll_input")]
    prefix += source[source.index("static void story_intro_prompt_text"):source.index("static int story_intro_wait_for_key")]
    call = (welcome.ROOT / "src/cmd/movement/cmd-depth-bonus.c").read_text(encoding="utf-8")
    call = call.split("static void show_morgoth_call_first_screen(void)", 1)[1]
    lines = call[call.index("const char lines"):call.index("pause_with_text(lines")]
    pause = (welcome.ROOT / "src/ui/story/pause-with-text.c").read_text(encoding="utf-8")
    prefix += pause[pause.index("static void pause_with_text_semantic_add"):
                    pause.index("static void pause_with_text_sdl")]
    render = pause[pause.index("for (int i = 0; desc &&"):pause.index("sdl_pause_text_screen_set_visible_lines(0)")]
    check = prefix + passages + CHECK.replace("OPEN_PROLOGUE", opening.replace("return;", "fixture_assert(false);"))
    check = check.replace("SUMMONS_LINES", lines).replace("SUMMONS_RENDER", render)
    welcome.HARNESS = welcome.HARNESS.replace("static void localized_welcome(void)", check +
        "\nstatic void localized_welcome(void)").replace("localized_welcome();", "localized_manuscripts();")
    welcome.OUT = welcome.ROOT / "scripts/output/localized-prologue"
    for mobile in (True, False):
        welcome.main(mobile=mobile, localized_only=True)


if __name__ == "__main__":
    main()
