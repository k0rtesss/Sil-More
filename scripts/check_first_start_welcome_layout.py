#!/usr/bin/env python3
"""Render the production first-start pages at phone sizes and test every row."""
from pathlib import Path
import check_phone_short_question as question

ROOT = Path(__file__).resolve().parents[1]

CHECKS = r'''
#include "ui/question.h"
#include "ui/ui-language.h"
#include "init/init-lifecycle.h"
static int welcome_page;
static int welcome_locale;
static bool welcome_capture;
static void check_description(const sdl_question_menu_layout_info* layout)
{
    TTF_Font* font = sdl_story_font_for_height_slot(layout->desc_font_px,
        sdl_question_menu_body_slot());
    int width = (int)((layout->description_in_list
        ? layout->entries_rect.w : layout->desc_rect.w) + 0.5f);
    int height = (int)(layout->description_in_list
        ? layout->scrolling_desc_h : layout->desc_rect.h);
    cptr source = sdl_question_menu_description();
    const question_description_lines* lines = sdl_question_menu_desc_lines(font, width);
    int w, h;
    if ((!streq(ui_language(),"ja") && !streq(ui_language(),"zh"))
        || !utf8_has_non_ascii(source)) {
        fixture_assert(!lines);
        fixture_assert(TTF_GetStringSizeWrapped(font,source,0,width,&w,&h));
        fixture_assert(h == height);
        return;
    }
    fixture_assert(lines && lines->height == height);
    fixture_assert(lines == sdl_question_menu_desc_lines(font,width));
    fixture_assert(sdl_ui_text_texture(font,lines->text,g_state.palette[TERM_L_WHITE],&w,&h));
    fixture_assert(w <= width && h == height);
    for (cptr p = lines->text; *p; ++p) {
        if (*p == '\n' && *source != '\n') {
            fixture_assert(!strchr(".,%)",p[1]) && !prefix(p+1,"。")
                && !prefix(p+1,"、") && !prefix(p+1,"」") && !prefix(p+1,"，")
                && !prefix(p+1,"）") && !prefix(p+1,"”"));
            continue;
        }
        fixture_assert(*source && *p == *source);
        ++source;
    }
    fixture_assert(!*source);
}
static int welcome_render(cptr title, cptr desc, const ui_question_option* options,
    int count, bool languages)
{
    int scroll=0;
    char name[80];
    ui_menu_click_begin();
    sdl_question_menu_begin(languages ? title : ui_text(title));
    if(languages) sdl_question_menu_use_language_picker_fonts();
    sdl_question_menu_set_desc(languages ? desc : ui_text(desc));
    sdl_question_menu_set_scroll_offset_target(&scroll,true);
    for(int i=0;i<count;i++) {
        char key[4]; strnfmt(key,sizeof(key),"%c)",options[i].key);
        sdl_question_menu_add_entry(i,options[i].key?key:"",
            languages ? options[i].label : ui_text(options[i].label),options[i].attr);
    }
    sdl_question_menu_finish();
    sdl_question_menu_layout_info layout;
    fixture_assert(sdl_question_menu_layout(&layout)); inside(layout.panel);
    fixture_assert(scroll == 0); /* Read the description before scrolling to choices. */
    check_description(&layout);
    strnfmt(name,sizeof(name),"welcome-%s-%d-first",ui_language(),welcome_page);
    inventory_background();sdl_question_menu_render();if(welcome_capture) capture(name);
    for(int i=0;i<count;i++) {
        /* Endonyms are unchanged across locales. Exercise every one once, then
         * the translated English recommendation and Continue on each preview. */
        if(languages && welcome_locale != 0 && i != 0 && i != welcome_locale && i != count-1)
            continue;
        sdl_question_menu_set_highlight(i);
        g_question_menu.scroll_follow_highlight=true;
        fixture_assert(sdl_question_menu_layout(&layout));
        SDL_FRect hit;
        fixture_assert(SDL_GetRectIntersectionFloat(&layout.rows[i],&layout.entries_rect,&hit));
        fixture_assert(hit.h>0 && hit.w>0);
        fixture_assert(sdl_question_menu_handle_pointer(hit.x+hit.w/2,hit.y+hit.h/2,UI_MENU_CLICK_PRIMARY));
        int choice=-1,action=0;
        fixture_assert(ui_menu_click_take_action(&choice,&action));
        fixture_assert(choice==i);
    }
    strnfmt(name,sizeof(name),"welcome-%s-%d-last",ui_language(),welcome_page++);
    inventory_background();sdl_question_menu_render();if(welcome_capture) capture(name);
    sdl_question_menu_clear();ui_menu_click_clear();
    return 0;
}
static int welcome_language(cptr t,cptr d,const ui_question_option* o,int n,int s)
{
    welcome_render(t,d,o,n,true);
    return welcome_page == 1 ? welcome_locale : n - 1;
}
static int welcome_question(cptr t,cptr d,const ui_question_option* o,int n,int y,int x,int s)
{return welcome_render(t,d,o,n,false);}
#define first_start_welcome fixture_first_start_welcome
#define show_welcome_setup fixture_show_welcome_setup
#define ui_question_ask_language welcome_language
#define ui_question_ask_overlay welcome_question
#define sdl_config_welcome_complete() false
#define sdl_config_mark_welcome_complete() ((void)0)
#define set_sdl_gameplay_tutorial_mode(mode) ((void)0)
#define screen_save() ((void)0)
#define screen_load() ((void)0)
#define screen_push_supporting_panes_hidden() ((void)0)
#define screen_pop_supporting_panes_hidden() ((void)0)
#define screen_push_touch_pane_hidden() ((void)0)
#define screen_pop_touch_pane_hidden() ((void)0)
#include "init/init-welcome.c"
#undef first_start_welcome
#undef show_welcome_setup
#undef ui_question_ask_language
#undef ui_question_ask_overlay
#undef sdl_config_welcome_complete
#undef sdl_config_mark_welcome_complete
#undef set_sdl_gameplay_tutorial_mode
#undef screen_save
#undef screen_load
#undef screen_push_supporting_panes_hidden
#undef screen_pop_supporting_panes_hidden
#undef screen_push_touch_pane_hidden
#undef screen_pop_touch_pane_hidden
static void check_welcome(void)
{
    size_t count;
    const tutorial_locale* locales = tutorial_available_locales(&count);
    ANGBAND_DIR_HELP = "HELP_PATH";
    ANGBAND_DIR_XTRA = "XTRA_PATH";
    for(size_t i=0;i<count;i++) {
        printf("Welcome layout %dx%d font=%d locale=%s\n",fixture_width,fixture_height,
            config.bigger_font,locales[i].code);
        welcome_page=0;welcome_locale=(int)i;
        welcome_capture=config.bigger_font && (fixture_width==582 || fixture_height==582)
            && (streq(locales[i].code,"de") || streq(locales[i].code,"ru")
                || streq(locales[i].code,"ja") || streq(locales[i].code,"ko")
                || streq(locales[i].code,"zh"));
        ui_set_language("en");tutorial_set_language("en");
        strnfmt(fixture_id,sizeof(fixture_id),"first-start-welcome-%s",locales[i].code);
        fixture_assert(fixture_first_start_welcome());
        fixture_assert(welcome_page==5);
        fixture_assert(streq(ui_language(),locales[i].code));
        if (streq(ui_language(),"ja") || streq(ui_language(),"zh")) {
            cptr sample = "「標準」を選ぶ。\n\n攻撃は 2d10、成功率は 12.5%。";
            sdl_question_menu_begin("Test");
            sdl_question_menu_set_desc(sample);
            TTF_Font* font = sdl_story_font_for_height_slot(24,SDL_STORY_FONT_SLOT_MENU);
            int width;
            fixture_assert(TTF_GetStringSize(font,"「標準」を選ぶ",0,&width,NULL));
            const question_description_lines* lines = sdl_question_menu_desc_lines(font,width);
            fixture_assert(lines && strstr(lines->text,"ぶ。\n\n") &&
                strstr(lines->text,"2d10") && strstr(lines->text,"12.5%"));
            fixture_assert(streq(sdl_question_menu_description(),sample));
            sdl_question_menu_set_help("今度は「別の説明」です。");
            lines = sdl_question_menu_desc_lines(font,width);
            fixture_assert(lines && prefix(lines->text,"今度"));
            sdl_question_menu_clear();
        }
    }
    ui_set_language("en");tutorial_set_language("en");
}
'''

if __name__ == "__main__":
    question.OUT = ROOT / "scripts/output/first-start-welcome-layout"
    production = (ROOT / "src/init/init-welcome.c").read_text(encoding="utf-8")
    production = "\n".join(line for line in production.splitlines()
                           if not line.startswith("#include"))
    CHECKS = CHECKS.replace('#include "init/init-welcome.c"', production)
    CHECKS = CHECKS.replace("HELP_PATH", (ROOT / "lib/help").as_posix())
    CHECKS = CHECKS.replace("XTRA_PATH", (ROOT / "lib/xtra").as_posix())
    question.HARNESS = question.HARNESS.replace(
        "int main(int argc,char **argv)", CHECKS + "\nint main(int argc,char **argv)")
    question.HARNESS = question.HARNESS.replace(
        "short_question(); short_title(); quantity_title(); wrapped_setup_columns();",
        "check_welcome();")
    question.HARNESS = question.HARNESS.replace(
        "Short question %dx%d @%.3f Off/On natural height, Help paging, IDs: PASS",
        "First-start welcome %dx%d @%.3f all locales, both font sizes, all pages and choices: PASS")
    # The narrowest supported portrait and landscape fixture, both font sizes.
    question.main(sizes=[(582, 1280, 2)], timeout=180)
