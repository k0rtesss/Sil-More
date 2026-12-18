"""Check mobile browser headings with the production wrapping/layout code.

This compiles the header and summary functions against a small terminal
fixture; it does not use a shared build, device, or player save.
"""
from pathlib import Path
import json
import os
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "src/cmd/ui/cmd-ui-knowledge.c").read_text(encoding="utf-8")


def function(marker, source=SOURCE):
    start = source.rindex(marker)
    opening = source.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


markers = [
    "static int browser_group_content_width(",
    "static int supply_text_width_n(",
    "static int supply_text_width(",
    "static int supply_browser_selection_width(",
    "static void supply_browser_fill_row(",
    "static int equipment_entry_wrap_take(",
    "static bool equipment_entry_wrap_next(",
    "static int equipment_entry_wrapped_rows(",
    "static void supply_put_fitted(",
    "static void supply_init_columns(",
    "static void supply_draw_column_labels(",
    "static int supply_put_wrapped(",
    "static cptr supply_browser_page_text(",
    "static supply_menu_page supply_browser_turn_page(",
    "static int supply_browser_page_tab_col(",
    "static int supply_browser_page_token_width(",
    "static byte supply_browser_page_tab_attr(",
    "static bool supply_page_header_uses_wrapped_title(",
    "static int supply_page_header_width(",
    "static bool supply_page_tabs_need_paging(",
    "static int supply_paged_next_tab_col(",
    "static int supply_page_summary_row(",
    "static bool supply_page_summary_lines(",
    "static void supply_reserve_page_summary(",
    "static void supply_draw_page_summary(",
    "static void supply_draw_page_header(",
    "static int supply_browser_page_click_choice(",
    "static void supply_register_page_tabs(",
    "static void equipment_entry_init_columns(",
    "static cptr supply_touch_row_action_text(",
]
columns = SOURCE[SOURCE.index("typedef struct equipment_entry_columns"):
                 SOURCE.index("static void equipment_entry_init_columns(")]
utf8 = (ROOT / "src/support/utf8.c").read_text(encoding="utf-8")
settings = (ROOT / "src/cmd/ui/cmd-ui-settings.c").read_text(encoding="utf-8")
production = (utf8[utf8.index("static bool utf8_is_continuation("):] + "\n"
              + function("int settings_utf8_prefix_len(", settings) + "\n"
              + function("void settings_ui_fit_text(", settings) + "\n"
              + columns + "\n".join(function(marker) for marker in markers))

HARNESS = r"""
#include <assert.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef const char* cptr;
typedef unsigned char byte;
typedef unsigned int u32b;
typedef enum { SUPPLY_MENU_PAGE_EQUIPPED, SUPPLY_MENU_PAGE_INVENTORY,
    SUPPLY_MENU_PAGE_JEWELRY, SUPPLY_MENU_PAGE_SUPPLIES } supply_menu_page;
typedef struct {
 int title_row,tabs_row,header_row,divider_row,list_row,list_rows,term_wid;
 int group_col,group_row,group_rows,entry_header_row,entry_row,entry_rows,list_col,list_w;
 bool stacked;
} knowledge_browser_layout;
static struct {int wid,hgt;} state={77,24},*Term=&state;
static bool handheld,touch_only,bigger,portrait,supply_grid_text;
#define USE_SDL
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define TERM_L_BLUE 14
#define TERM_SLATE 2
#define TERM_L_DARK 8
#define TERM_L_WHITE 9
#define TERM_SHADE 16
#define SUPPLY_CLICK_PAGE_EQUIPPED 201
#define SUPPLY_CLICK_PAGE_INVENTORY 202
#define SUPPLY_CLICK_PAGE_JEWELRY 203
#define SUPPLY_CLICK_PAGE_SUPPLIES 204
#define SDL_memcpy memcpy
#define SDL_memset memset
#define SDL_utf8strlcpy(s,v,n) snprintf(s,n,"%s",v)
#define SDL_strlcat(s,v,n) strncat(s,v,(n)-1-strlen(s))
#define streq(a,b) (strcmp((a),(b))==0)
static char screen[24][160];
static int click_choice[10],click_col[10],click_width[10],click_count;
static bool sdl_handheld_ui_active(void){return handheld;}
static bool sdl_touch_only_device_active(void){return touch_only;}
static bool get_sdl_menu_bigger_font(void){return bigger;}
static bool sdl_mobile_portrait_layout_active(void){return portrait;}
static int font_controls_start, font_controls_rows;
static int sdl_menu_font_button_available_columns(int row,int columns){
 return row<font_controls_rows?MIN(columns,font_controls_start):columns;
}
static bool use_bigtile;
enum {SUPPLY_GROUP_FOOD, SUPPLY_GROUP_LIGHTS, SUPPLY_GROUP_SUPPLY,
      SUPPLY_GROUP_JEWELRY_PRESETS};
typedef struct supply_list_columns supply_list_columns;
typedef struct {cptr where;} equipment_list_entry;
static cptr equipment_entry_source_text(equipment_list_entry *entry,char *buf,size_t n){
 return entry->where;
}
static cptr keys[]={"Volume","Weight","V(qt)","W(lb)","Where","delete",
 "Inventory","Equipped","Jewelry","Supplies",
 "Pack, Harness, Quiver, Jewelry; equipment and floor finds",
 "Active gear; slots include available items","Symbol","Item name","Set",
 "Wt","Turns","Qty","Jewelry Pouch"};
static cptr *translations;
static cptr ui_text(cptr text){
 if(translations)for(int i=0;i<sizeof(keys)/sizeof(*keys);i++)if(!strcmp(keys[i],text))return translations[i];
 return text;
}
static char runs[24][256];
static int run_x[24],run_attr[24];
static char header_runs[160][80];
static bool sdl_menu_grid_text_add(int col,int row,byte attr,cptr text){
 assert(row>=0&&row<Term->hgt&&col>=0&&strlen(text)<sizeof(runs[row]));
 if(row==6)snprintf(header_runs[col],sizeof(header_runs[col]),"%s",text);
 run_x[row]=col;run_attr[row]=attr;strcpy(runs[row],text);return true;
}
static void strnfmt(char* s,size_t n,cptr fmt,...){va_list a;va_start(a,fmt);vsnprintf(s,n,fmt,a);va_end(a);}
static void Term_erase(int col,int row,int n){
 assert(row>=0&&row<Term->hgt);if(col<0)col=0;
 for(int i=col;i<Term->wid&&i<col+n;i++)screen[row][i]=' ';
}
static void Term_putstr(int col,int row,int n,byte attr,cptr text){
 (void)attr;int len=(int)strlen(text);if(n>=0&&len>n)len=n;
 assert(col>=0&&row>=0&&row<Term->hgt);
 for(int i=0;i<len&&col+i<Term->wid;i++)screen[row][col+i]=text[i];
}
static void ui_menu_click_add(int choice,int col,int row,int width){
 assert(row>=0&&col>=0&&col+width<=Term->wid&&click_count<10);
 click_choice[click_count]=choice;click_col[click_count]=col;
 click_width[click_count++]=width;
}
"""

MAIN = r"""
static void clear(void){memset(screen,' ',sizeof(screen));memset(runs,0,sizeof(runs));
 for(int i=0;i<24;i++)screen[i][Term->wid]='\0';click_count=0;}
int main(void){
 cptr title="Supplies - Supply, Herbs, Food, Potions, Gems, Lights/Oil";
 cptr inventory="Pack, Harness, Quiver, and Jewelry Pouch items, equipment, and floor finds";
 cptr equipped="All equipped shows active gear; slots include available items";
 cptr jewelry="Browse jewelry and save or name equipment sets";
 const int widths[]={25,30,44,55,77,120};
 for(int controller=0;controller<2;controller++)
 for(int big=0;big<2;big++)for(int p=0;p<2;p++)
 for(unsigned n=0;n<sizeof(widths)/sizeof(widths[0]);n++){
  handheld=true;touch_only=!controller;bigger=big;portrait=p;Term->wid=widths[n];
  assert(sdl_handheld_ui_active());
  assert(sdl_touch_only_device_active()==!controller);
  knowledge_browser_layout l={.title_row=0,.tabs_row=1,
   .header_row=p?4:2,.term_wid=Term->wid};
  /* Full-width counts must clear the scrollbar, split panes have a gutter. */
  assert(browser_group_content_width(&l,Term->wid)==Term->wid-1);
  assert(browser_group_content_width(&l,Term->wid/3)==Term->wid/3);
  clear();supply_draw_page_header(&l,SUPPLY_MENU_PAGE_SUPPLIES,-1,title);
  supply_register_page_tabs(&l,SUPPLY_MENU_PAGE_SUPPLIES);
  assert(!strstr(screen[0],"..."));
  assert(strstr(screen[0],"Supplies"));
  assert(!strstr(screen[0],"Supply, Herbs"));
  if(supply_page_tabs_need_paging(&l)){
   assert(strstr(screen[0],"< Supplies >")&&click_count==2);
   assert(click_choice[0]==SUPPLY_CLICK_PAGE_JEWELRY);
   assert(click_choice[1]==SUPPLY_CLICK_PAGE_EQUIPPED);
  }else assert(click_count==4);
  for(int k=0;k<3;k++){
   clear();supply_draw_page_summary(&l,TERM_SLATE,k==0?inventory:k==1?equipped:jewelry);
   int summary_row=supply_page_summary_row(&l);
   for(int row=summary_row;row<l.header_row;row++)assert(!strstr(screen[row],"..."));
   if(k==0&&Term->wid>=30){
    assert(strstr(screen[summary_row],"Pack"));
    assert(strstr(screen[summary_row],"Harness"));
    assert(strstr(screen[summary_row],"Quiver"));
    assert(strstr(screen[summary_row],"Jewelry"));
   }
  }
 }
 /* Desktop leaves the full tabs visible and only prints a title that fits. */
 handheld=false;touch_only=false;bigger=false;portrait=false;Term->wid=77;
 knowledge_browser_layout l={.title_row=0,.tabs_row=1,.header_row=2,
  .divider_row=3,.list_row=4,.list_rows=18,.group_row=4,.group_rows=18,
  .entry_header_row=2,.entry_row=4,.entry_rows=18,.term_wid=77};
 clear();supply_draw_page_header(&l,SUPPLY_MENU_PAGE_SUPPLIES,-1,title);
 assert(strstr(screen[0],"[Supplies]")&&!strstr(screen[0],"..."));
 clear();supply_draw_page_summary(&l,TERM_SLATE,inventory);
 assert(strstr(screen[1],inventory)&&!strstr(screen[1],"..."));

 font_controls_start=60;font_controls_rows=3;
 supply_reserve_page_summary(&l,inventory);
 assert(l.header_row==3&&l.list_row==5&&l.entry_row==5&&l.entry_rows==17);
 clear();supply_draw_page_header(&l,SUPPLY_MENU_PAGE_INVENTORY,-1,"Inventory");
 supply_register_page_tabs(&l,SUPPLY_MENU_PAGE_INVENTORY);
 supply_draw_page_summary(&l,TERM_SLATE,inventory);
 assert(strstr(screen[1],"Jewelry Pouch items")&&strstr(screen[2],"floor finds"));
 assert(!strstr(screen[1],"...")&&!strstr(screen[2],"...")&&click_count==4);
 for(int y=0;y<font_controls_rows;y++)
  for(int x=font_controls_start;x<Term->wid;x++)assert(screen[y][x]==' ');

 font_controls_start=10;
 clear();supply_draw_page_header(&l,SUPPLY_MENU_PAGE_SUPPLIES,-1,title);
 supply_register_page_tabs(&l,SUPPLY_MENU_PAGE_SUPPLIES);
 assert(screen[0][9]=='>'&&screen[0][10]==' '&&click_count==2);
 assert(click_col[1]==9&&click_width[1]==1);
 /* Long translated captions must fit in the actual byte-counted columns.
    If the columns cannot fit, keep all values on the item's wrapped lines. */
 equipment_list_entry item={"A very long translated destination slot name"};
 for(int i=0;i<sizeof(catalogs)/sizeof(catalogs[0]);i++){
  translations=catalogs[i];
  assert(!strcmp(supply_touch_row_action_text(false,false,true,"use"),translations[5]));
  for(int mode=0;mode<16;mode++)for(int width=20;width<=100;width++){
   bool equipped=mode&1,source=mode&2;
   portrait=mode&4;bigger=mode&8;
   l.term_wid=width;l.list_col=width>=60?22:0;l.list_w=width-l.list_col;
   equipment_entry_columns cols;
   equipment_entry_init_columns(&l,&item,1,source,equipped,true,&cols);
   assert(cols.name_w>=12);
   if(cols.inline_metadata){
    assert(cols.inline_source==source&&cols.name_col+cols.name_w==width);
    assert(!cols.show_weight&&!cols.show_volume&&!cols.show_source);
    continue;
   }
   assert(cols.show_weight&&cols.show_volume&&cols.show_source==source);
   assert(cols.name_col+cols.name_w<cols.volume_col);
   assert(cols.volume_w>=strlen(ui_text(portrait?"V(qt)":"Volume")));
   assert(cols.weight_w>=strlen(ui_text(portrait?"W(lb)":"Weight")));
   assert(cols.volume_col+cols.volume_w<cols.weight_col);
   assert(cols.weight_col+cols.weight_w<=width);
   if(source){
    assert(cols.source_w>=strlen(ui_text("Where")));
    assert(cols.weight_col+cols.weight_w<cols.source_col);
    assert(cols.source_col+cols.source_w==width);
   }
  }
 }
 equipment_list_entry long_slot={"Светлина"};
 equipment_entry_columns narrow;
 portrait=false;bigger=true;translations=catalogs[0];
 l.term_wid=80;l.list_col=31;l.list_w=49;
 equipment_entry_init_columns(&l,&long_slot,1,true,true,true,&narrow);
 assert(narrow.inline_metadata && narrow.inline_source);
 assert(narrow.name_col+narrow.name_w==80);
 /* 720x1600 portrait with a 45-cell grid and the real Russian catalog. */
 supply_grid_text=handheld=portrait=use_bigtile=true;bigger=false;
 l.term_wid=Term->wid=45;l.list_col=0;l.list_w=45;l.header_row=5;
 translations=catalogs[russian];font_controls_start=33;font_controls_rows=3;
 for(int i=0;i<=1;i++){
  clear();supply_draw_page_header(&l,i,-1,"");
  supply_register_page_tabs(&l,i);
  assert(click_count==2&&run_x[0]==2&&!strcmp(runs[0],translations[i?6:7]));
  assert(click_col[1]==3+supply_text_width(runs[0])&&screen[0][click_col[1]]=='>');
  supply_draw_page_summary(&l,TERM_SLATE,i?inventory:equipped);
  char summary[512];snprintf(summary,sizeof(summary),"%s %s",runs[3],runs[4]);
  assert(!strcmp(summary,translations[i?10:11]));
  for(int row=3;row<=4;++row)assert(supply_text_width(runs[row])<=45);
 }
 equipment_entry_init_columns(&l,&item,1,false,false,false,&narrow);
 assert(narrow.name_w==30&&narrow.volume_col==34&&narrow.weight_col==40);
 cptr name="Короткий меч (+0,1d7) [+1]\n[активно]";
 assert(equipment_entry_wrapped_rows(name,narrow.name_w)==2);
 assert(supply_put_wrapped(3,7,narrow.name_w,3,14,name)==2);
 assert(!strcmp(runs[7],"Короткий меч (+0,1d7) [+1]")&&!strcmp(runs[8],"[активно]"));
 assert(run_attr[7]==14&&run_x[7]==3);
 assert(supply_browser_selection_width(0,3,narrow.name_w,runs[7],45)==29);
 assert(equipment_entry_wrapped_rows("Кольцо (гагат) (+1) {неизвестно}",narrow.name_w)==2);
 equipment_entry_init_columns(&l,&item,1,true,true,true,&narrow);
 assert(narrow.inline_metadata&&narrow.name_w==42);
 assert(equipment_entry_wrapped_rows("Деревянный факел (Ходы: 999)",narrow.name_w)==1);
 /* Hard byte caps may shorten a line, but never split or lose a glyph. */
 char line[6];cptr cursor="Кольцо";
 assert(equipment_entry_wrap_next(&cursor,30,line,sizeof(line))&&!strcmp(line,"Ко"));
 assert(!strcmp(cursor,"льцо"));
 cursor="矢矢矢";
 assert(equipment_entry_wrap_next(&cursor,3,line,sizeof(line))&&!strcmp(line,"矢"));
 assert(!strcmp(cursor,"矢矢"));
 /* The same captions must fit in portrait and landscape, even when
    three Cyrillic letters need six bytes in the quantity column. */
 for(int w=45;w<=100;w+=55){
  Term->wid=w;portrait=w==45;
  l.term_wid=w;l.list_col=w==45?0:36;l.list_w=w-l.list_col;
  supply_list_columns c;
  supply_init_columns(&l,SUPPLY_GROUP_SUPPLY,&c);
  clear();supply_draw_column_labels(&c,6,ui_text("Item name"));
  assert(!strcmp(header_runs[c.sym_hdr_col],"С"));
  assert(!strcmp(header_runs[c.name_col],"Название"));
  assert(!strcmp(header_runs[c.weight_col],"Вес"));
  assert(!strcmp(header_runs[c.turns_col],"Ходы"));
  assert(!strcmp(header_runs[c.qty_col],"Шт."));
  supply_draw_column_labels(&c,6,ui_text("Set"));
  assert(!strcmp(header_runs[c.name_col],"Набор"));
  supply_put_fitted(2,7,28,14,ui_text("Jewelry Pouch"));
  assert(!strcmp(runs[7],"Мешочек для украшений"));
  for(int n=0;n<sizeof(catalogs)/sizeof(*catalogs);++n) {
    translations=catalogs[n];
    supply_init_columns(&l,SUPPLY_GROUP_LIGHTS,&c);
    assert(c.turns_col+c.turns_w<c.qty_col && c.qty_col+4==w);
    assert(c.turns_w>=5 && c.turns_w<=6);
    if(!strcmp(ui_text("Turns"),"ターン")) {
      assert(c.turns_w==6);
      supply_draw_column_labels(&c,6,ui_text("Item name"));
      assert(!strcmp(header_runs[c.turns_col],"ターン"));
    }
  }
  translations=catalogs[russian];
 }
 puts("Inventory header wrapping, translated columns and tab navigation PASS");
}
"""

msys = Path("C:/msys64/mingw64/bin")
cc = os.environ.get("CC") or shutil.which("gcc") or str(msys / "gcc.exe")
env = os.environ.copy()
if msys.exists():
    env["PATH"] = os.pathsep.join((str(msys), str(msys.parent / "usr/bin"), env.get("PATH", "")))
with tempfile.TemporaryDirectory(prefix="sil-mobile-headers-") as directory:
    source = Path(directory) / "test.c"
    exe = Path(directory) / ("test.exe" if os.name == "nt" else "test")
    keys = ("Volume", "Weight", "V(qt)", "W(lb)", "Where", "delete",
            "Inventory", "Equipped", "Jewelry", "Supplies",
            "Pack, Harness, Quiver, Jewelry; equipment and floor finds",
            "Active gear; slots include available items", "Symbol", "Item name",
            "Set", "Wt", "Turns", "Qty", "Jewelry Pouch")
    rows = [keys]
    for path in sorted((ROOT / "lib/help").glob("ui.??.json")):
        if path.name == "ui.ru.json":
            russian = len(rows)
        catalog = json.loads(path.read_text(encoding="utf-8-sig"))["strings"]
        rows.append([catalog.get(key, key) for key in keys])
    catalogs = f"static int russian={russian};\nstatic cptr catalogs[][{len(keys)}]={{\n" + ",\n".join(
        "{" + ",".join(json.dumps(value, ensure_ascii=False) for value in row) + "}"
        for row in rows
    ) + "};\n"
    header = (ROOT / "src/cmd/ui/cmd-ui-internal.h").read_text(encoding="utf-8")
    start = header.index("struct supply_list_columns\n{")
    layout = header[start:header.index("};", start) + 2]
    source.write_text(HARNESS + layout + catalogs + production + MAIN, encoding="utf-8")
    subprocess.run([cc, "-std=c17", str(source), "-o", str(exe)], check=True, env=env)
    subprocess.run([str(exe)], check=True, env=env)
