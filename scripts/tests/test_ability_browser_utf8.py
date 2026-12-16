"""Exercise the ability browser's real layout, wrapping and SDL text pass.

The phone case uses a 45-cell viewport. Only the terminal, game state and the
last SDL pixel operation are fixtures. The UTF-8 width code is production C.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]


def section(source, first, after):
    start = source.index(first)
    return source[start:source.index(after, start)]


browser = (ROOT / "src/cmd/ui/cmd-ui-abilities.c").read_text(encoding="utf-8")
present = (ROOT / "src/sdl/render/sdl-present.c").read_text(encoding="utf-8")
utf8 = (ROOT / "src/support/utf8.c").read_text(encoding="utf-8")
def catalogue(code):
    help_dir = ROOT / "lib/help"
    abilities = json.loads((help_dir / f"abilities.{code}.json").read_bytes())["abilities"]
    ui = json.loads((help_dir / f"ui.{code}.json").read_bytes())["strings"]
    skills = ("Melee", "Archery", "Evasion", "Stealth", "Perception", "Will", "Smithing", "Song", "Special")
    names = [abilities[str(i)]["name"] for i in range(17)]
    heading = ui["Lvl Ability                       State"]
    price = ui["%d XP"] % 1000
    summary = ui["XP %ld | %s %d (%d)"] % (45630, ui["Melee"], 20, 27)
    state_width = max(8, len(heading.split("  ")[-1].strip()), len(price))

    def literal(text):
        return json.dumps(text, ensure_ascii=False)

    return "\n".join([
        "static cptr names[]={" + ",".join(map(literal, names)) + "};",
        "static cptr skill_names_full[]={" + ",".join(literal(ui[k]) for k in skills) + "};",
        f"static cptr heading={literal(heading)}, price_text={literal(price)}, summary={literal(summary)};",
        f"enum {{ expected_state_width = {state_width} }};",
    ])


fixture = r'''
#include <assert.h>
#include <stdbool.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef const char *cptr;
typedef unsigned char byte;
typedef unsigned u32b;
typedef struct {int level; cptr state;} ability_type;
typedef struct {int wid,hgt;} term;
typedef struct {int term_ready,canvas,cell_w,cell_h,rows;
    int font_atlas,font_atlas_cell_w,font_atlas_cell_h; term t;} sdl_view;
typedef struct {float x,y,w,h;} SDL_FRect;
typedef int TTF_Font;
static sdl_view g_views[]={{1,1,16,32,49,1,16,32,{45,49}}};
static term *Term=&g_views[0].t;
static struct {bool need_present;} g_state;
static struct {char monospace_font[32];} config;
static int character_icky=1, rendered, clicks[64];
static bool localized=true;
/* Opening an ability dialog has no smithing sheet underneath it. */
static bool sdl_smithing_backdrop(int depth){return false;}
/* LOCALIZED_DATA */
static cptr *skill_names=skill_names_full;
static void *p_ptr,*rp_ptr,*current_character_profile;
#define PANE_MAIN 0
#define USE_SDL 1
#define S_MAX 9
#define S_SPC 8
#define MAX(a,b) ((a)>(b)?(a):(b))
#define MIN(a,b) ((a)<(b)?(a):(b))
#define TERM_UI_SELECTED 192
#define TERM_SLATE 1
#define TERM_L_BLUE 2
#define TERM_L_DARK 3
#define TERM_DARK 4
#define TERM_WHITE 5
#define ABILITY_MENU_CLICK_ABILITY_BASE 2000
#define SDL_free free
#define SDL_realloc realloc
#define SDL_memcpy memcpy
#define SDL_memset memset
#define SDL_strlcpy(d,s,n) snprintf(d,n,"%s",s)
#define SDL_strlcat(d,s,n) strncat(d,s,n-strlen(d)-1)
#define strnfmt snprintf
#define sdl_color_from_attr(a) (a)
#define sdl_ui_text_fg_attr(a) ((a)>=TERM_UI_SELECTED ? TERM_DARK : (a))
#define log_debug(...) ((void)0)
#define get_sdl_menu_bigger_font() false
#define indexed_menu_letters_enabled() false
#define sdl_mobile_portrait_layout_active() true
#define sdl_touch_only_device_active() true
#define sdl_touch_menu_button_reserved_rows() 3
#define sdl_main_view_visible_col0() 0
#define sdl_main_view_visible_cols() Term->wid
#define sdl_menu_font_button_available_columns(y,w) ((y)<3 ? (w)-12 : (w))
#define sdl_is_story_font_enabled() false
#define sdl_is_story_font_grid() true
#define sdl_story_font_text_width(s,n) 0
#define sdl_get_cell_width() 16
#define affinity_level(i) 0
#define indexed_menu_focus_prefix(s,n,i) strcpy(s,"> ")
#define indexed_menu_normal_prefix(s,n,i) strcpy(s,"  ")
static void Term_get_size(int*w,int*h){*w=Term->wid;*h=Term->hgt;}
static void Term_putstr(int x,int y,int n,byte a,cptr s){
    assert(x>=0 && x+MIN(n,(int)strlen(s))<=Term->wid && y>=0 && y<Term->hgt);
}
static void ui_menu_click_add(int id,int x,int y,int w){clicks[y]=id;}
static cptr format(cptr f,...){
    static char buf[128];va_list ap;va_start(ap,f);vsnprintf(buf,sizeof(buf),f,ap);va_end(ap);return buf;
}
static cptr ui_text(cptr s){
    return localized && !strncmp(s,"Lvl Ability",11) ? heading : s;
}
static TTF_Font* sdl_acquire_mono_font_cells(cptr path,int cw,int ch){
    static int font;return &font;
}
static bool sdl_main_cell_rect(int x,int y,int w,int h,SDL_FRect*r){
    int cw=g_views[0].cell_w,ch=g_views[0].cell_h;
    *r=(SDL_FRect){x*cw,y*ch,w*cw,h*ch};
    assert(x>=0 && y>=0 && x+w<=Term->wid && y+h<=Term->hgt);
    return true;
}
static void sdl_render_mono_utf8_text_cells_at(int atlas,int aw,int ah,TTF_Font *font,
        float w,float h,float x,float y,int col,int row,int n,cptr s,byte ink){
    assert(w==g_views[0].cell_w && h==g_views[0].cell_h);
    assert(x>=0 && x+utf8_display_width_n(s,n)*w<=Term->wid*w);
    assert(y>=0 && y+h<=Term->hgt*h && n==strlen(s));
    if(!strcmp(s,names[0]))assert(x==6*w && ink==TERM_DARK);
    ++rendered;
}
'''

state = r'''
static void ability_browser_entry_state(char *s,size_t n,int skill,const ability_browser_entry*e){
    SDL_strlcpy(s,e->b_ptr->state,n);
}
'''

main = r'''
int main(void){
    ability_browser_layout l;
    ability_type facts={1,price_text};
    ability_browser_entry entries[17]={0};
    for(int i=0;i<17;i++){
        entries[i].b_ptr=&facts;
        SDL_strlcpy(entries[i].name,names[i],sizeof(entries[i].name));
    }
    ability_browser_grid_text=sdl_menu_grid_text_reset(true);
    assert(ability_browser_grid_text);
    ability_browser_init_layout(&l,17,summary,8,0);
    assert(l.summary_rows==1 && l.skill_rows<=3);
    ability_browser_size_entry_cards(&l,0,entries,17);
    assert(l.ability_entry_rows==1 && l.ability_rows==17 && l.ability_state_w==expected_state_width);
    ability_browser_draw_ability_list(&l,0,entries,17,0,0,true);
    assert(clicks[l.ability_row]==2000 && clicks[l.ability_row+16]==2016);
    assert(menu_grid_text.count==36);
    for(int i=0;i<17;i++){
        const menu_grid_run *name=&menu_grid_text.runs[2+i*2],*price=name+1;
        assert(name->row==l.ability_row+i && name->col==6 && !strcmp(name->text,names[i]));
        assert(price->col==Term->wid-expected_state_width && !strcmp(price->text,facts.state));
    }
    ++character_icky;
    sdl_render_menu_grid_text(g_views);
    assert(!rendered);
    --character_icky;
    sdl_render_menu_grid_text(g_views);
    assert(rendered==36);
    g_views[0].cell_w=20;g_views[0].cell_h=40;
    sdl_render_menu_grid_text(g_views);
    assert(rendered==72);
    assert(sdl_menu_grid_text_reset(true));
    l.ability_rows=3;
    ability_browser_draw_ability_list(&l,0,entries,17,9,8,true);
    assert(clicks[l.ability_row]==2008 && clicks[l.ability_row+2]==2010);
    assert(menu_grid_text.count==8 && !strcmp(menu_grid_text.runs[2].text,names[8]));
    assert(!sdl_menu_grid_text_reset(false) && !menu_grid_text.runs);
    sdl_render_menu_grid_text(g_views);
    assert(rendered==72);
    ability_browser_desc_line lines[ABILITY_BROWSER_DESC_MAX_LINES];
    int n=0;
    ability_desc_add_wrapped_segment(lines,&n,TERM_WHITE,"Стоимость навыка зависит от его уровня.",43);
    assert(n==1 && !strcmp(lines[0].text,"Стоимость навыка зависит от его уровня."));
    cptr examples[]={"A wrapped English description.","Длинноенеразрывноеслово", "技能説明の文章", "Eté", "école"};
    for(int i=0;i<5;i++){
        cptr cursor=examples[i];char line[11],joined[128]="",expected[128]="";
        for(cptr p=cursor;*p;p++)if(*p!=' ')strncat(expected,p,1);
        while(ability_browser_wrap_next(&cursor,7,line,sizeof(line))){
            assert(utf8_display_width_n(line,strlen(line))<=7);
            assert(utf8_safe_prefix_len(line,strlen(line))==strlen(line));
            for(cptr p=line;*p;p++)if(*p!=' ')strncat(joined,p,1);
        }
        assert(!strcmp(joined,expected));
    }
    localized=false;
    facts.state="1000 XP";
    strcpy(entries[0].name,"Power");
    ability_browser_size_entry_cards(&l,0,entries,1);
    assert(l.ability_state_w==8 && l.ability_entry_rows==1);
    puts("Ability phone grid: 17 localized entries, scroll, modal restore, zoom and UTF-8 wrapping passed.");
}
'''

source = "\n".join([
    fixture.split("static void sdl_render_mono")[0],
    utf8[utf8.index("static bool utf8_is_continuation"):],
    fixture[fixture.index("static void sdl_render_mono"):],
    section(present, "/* The terminal stores one byte per cell.", "static struct {\n    bool active;"),
    section(browser, "#define ABILITY_BROWSER_DESC_MAX_LINES", "static bool ability_menu_use_compact_layout"),
    section(browser, "typedef struct ability_browser_skill_tab", "static void ability_desc_add_wrapped("),
    state,
    section(browser, "static char ability_browser_entry_letter", "static bool ability_browser_song_bonus_text"),
    main,
])

msys = Path(r"C:\msys64\mingw64\bin")
env = os.environ.copy()
if msys.exists():
    env["PATH"] = os.pathsep.join((str(msys), str(msys.parent / "usr/bin"), env["PATH"]))
with tempfile.TemporaryDirectory(prefix="sil-ability-utf8-") as directory:
    src = Path(directory) / "ability.c"
    exe = src.with_name("ability.exe" if os.name == "nt" else "ability")
    cc = env.get("CC") or shutil.which("gcc", path=env["PATH"]) or "cc"
    for language in ("ru", "uk", "bg"):
        print(language, flush=True)
        src.write_text(source.replace("/* LOCALIZED_DATA */", catalogue(language)), encoding="utf-8")
        subprocess.run([cc, "-std=c17", str(src), "-o", str(exe)], env=env, check=True)
        subprocess.run([str(exe)], env=env, check=True)
