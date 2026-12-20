#!/usr/bin/env python3
"""Check complete character text exports independently of the live viewport."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build-standard'
OUT = ROOT / 'scripts/output/character-dump-layout'

HARNESS = r'''
#include "angband.h"
#include "init/init2-internal.h"
#include "ui/character-dump.h"
#include "ui/ui-language.h"
#include "fs/path.h"
#include "log/log.h"
#include "externs.h"
#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

const char* __wrap_get_sdl_config_path(void) { return "isolated-sdl.json"; }
static errr terminal_extra(int action, int value)
{
    (void)value;
    if (action == TERM_XTRA_EVENT) Term_keypress(' ');
    return 0;
}
static void squeeze(char* dest, const char* src)
{
    while (*src) {
        if (!isspace((unsigned char)*src)) *dest++ = *src;
        src++;
    }
    *dest = '\0';
}
int main(int argc, char** argv)
{
    term caller;
    assert(argc == 5);
    setbuf(stdout, NULL);
    log_set_quiet(true);
    assert(SDL_Init(SDL_INIT_EVENTS));
    ANGBAND_DIR_EDIT = argv[1];
    ANGBAND_DIR_DATA = ANGBAND_DIR_USER = ANGBAND_DIR_PREF = argv[2];
    ANGBAND_DIR_SAVE = ANGBAND_DIR_APEX = argv[2];
    assert(term_init(&caller, 80, 24, 32) == 0);
    caller.xtra_hook = terminal_extra;
    angband_term[0] = &caller;
    Term_activate(&caller);
    assert(init_z_info() == 0); assert(init_f_info() == 0);
    assert(init_k_info() == 0); assert(init_b_info() == 0);
    assert(init_a_info() == 0); assert(init_e_info() == 0);
    assert(init_r_info() == 0); assert(init_v_info() == 0);
    assert(init_p_info() == 0); assert(init_c_info() == 0);
    assert(init_oath_info() == 0); assert(init_cu_info() == 0);
    assert(init_mb_info() == 0); assert(init_style_info() == 0);
    assert(init_other() == 0); assert(init_alloc() == 0);
    rp_ptr = &p_info[0];
    current_character_profile = &c_info[0];
    SDL_strlcpy(op_ptr->full_name, "Export Hero", sizeof(op_ptr->full_name));
    p_ptr->chp = 44; p_ptr->mhp = 61;
    p_ptr->csp = 42; p_ptr->msp = 49;
    p_ptr->depth = 15; playerturn = 1461; turn = 14010;
    for (int stat = 0; stat < A_MAX; stat++)
        p_ptr->stat_base[stat] = p_ptr->stat_use[stat] = 5;
    for (int skill = 0; skill < S_MAX; skill++)
        p_ptr->skill_base[skill] = p_ptr->skill_use[skill] = 8;
    p_ptr->history[0] = '\0';
    for (int i = 0; i < 6; i++)
        SDL_strlcat(p_ptr->history,
            "Every word of the long biography must survive a narrow phone and a wide desktop. ",
            sizeof(p_ptr->history));
    SDL_strlcat(p_ptr->history, "EXPORT_HISTORY_END", sizeof(p_ptr->history));
    const int sizes[][2] = {{100, 22}, {50, 18}, {80, 24}, {160, 48}};
    char expected[sizeof(p_ptr->history)];
    squeeze(expected, p_ptr->history);
    for (int n = 0; n < 8; n++) {
        int width = sizes[n % 4][0], height = sizes[n % 4][1];
        bool dead = n >= 4;
        p_ptr->is_dead = dead;
        assert(Term_resize(width, height) == 0);
        Term_clear(); Term_putstr(1, 1, -1, TERM_WHITE, "LIVE_SCREEN_SENTINEL");
        Term_keypress('x');
        int key_head = caller.key_head, key_tail = caller.key_tail;
        char name[80], path[1024], text[65536], condensed[65536];
        strnfmt(name, sizeof(name), "export-%s-%dx%d.txt", dead ? "dead" : "alive", width, height);
        assert(file_character(name, false) == 0);
        path_build(path, sizeof(path), argv[2], name);
        FILE* file = fopen(path, "rb"); assert(file);
        size_t len = fread(text, 1, sizeof(text) - 1, file);
        assert(!ferror(file)); fclose(file); text[len] = '\0';
        assert(strstr(text, "Export Hero"));
        assert(strstr(text, "Str")); assert(strstr(text, "Dex"));
        assert(strstr(text, "Con")); assert(strstr(text, "Gra"));
        assert(strstr(text, "Melee")); assert(strstr(text, "Song"));
        squeeze(condensed, text);
        assert(strstr(condensed, expected));
        assert(Term == &caller);
        assert(caller.wid == width && caller.hgt == height);
        assert(caller.key_head == key_head && caller.key_tail == key_tail);
        byte attr; char cell;
        assert(Term_what(1, 1, &attr, &cell) == 0 && cell == 'L');
        assert(playerturn == 1461 && turn == 14010 && p_ptr->depth == 15);
        assert(p_ptr->chp == 44 && p_ptr->csp == 42 && p_ptr->is_dead == dead);
        assert(!dead || strstr(text, "[Last Messages]"));
        printf("Character export %s %dx%d: full header, attributes, skills and biography; caller state preserved PASS\n",
            dead ? "dead" : "alive", width, height);
    }
    ANGBAND_DIR_HELP = argv[3];
    ANGBAND_DIR_PREF = argv[4];
    assert(lore_init());
    ui_set_language("ru"); item_set_language("ru");
    monster_set_language("ru"); character_set_language("ru");
    p_ptr->innate_ability[S_MEL][MEL_POWER] = true;
    p_ptr->innate_ability[S_WIL][WIL_OATH] = true;
    p_ptr->oath_type = OATH_MERCY;
    p_ptr->oaths_broken = OATH_MERCY_FLAG;
    p_ptr->is_dead = true;
    op_ptr->opt[OPT_birth_ironman] = true;
    l_list[11].pkills = l_list[11].psights = 1;
    SDL_strlcpy(notes_buffer,"Export Hero of the Fëanorians\nEntered Angband on 3 Mar 2026\n"
        "\n   Turn     Depth   Note\n\n", sizeof(notes_buffer));
    do_cmd_note("(Power)", 1);
    do_cmd_note("(Wolf-Bane)", 1);
    do_cmd_note("(Oath: Mercy)", 2);
    do_cmd_note("Broke your oath", 0);
    do_cmd_note("Slain by a Wolf (offscreen) (while hallucinating).", 15);
    do_cmd_note("Died on 03 March 2026.", 15);
    do_cmd_note("Varda sent me to destroy Duruin and cleanse his bastion.", 15);
    do_cmd_note("Found The Longsword 'Orcrist' (from 350 ft)", 9);
    do_cmd_note("Made Нагрудник  4.2 lb", 9);
    do_cmd_note("Entered Morgoth's throne room", 20);
    do_cmd_note("Encountered Nienna, Lady of Pity", 15);
    do_cmd_note("Inventory", 15);
    do_cmd_note("Entered my own note, please keep it.", 1);
    do_cmd_note("Сверхдлинноесловобезпробеловкотороенельзяразрыватьпосерединебуквы", 5);
    message_add("You die.", MSG_DEATH);
    a_info[64].cur_num = a_info[64].found_num = 1;
    k_info[64].everseen = false;
    do_cmd_note("Длинная заметка игрока с числами 100% и собственными именами. КОНЕЦ", 15);
    assert(strstr(notes_buffer, "Broke your oath") && strstr(notes_buffer, "Gates"));
    char *original = SDL_strdup(notes_buffer);
    for (int generic=0;generic<2;generic++) {
        assert(lore_set_generic(generic));
        char* journal = character_notes_display();
        assert(journal && strstr(journal, "КОНЕЦ") && strstr(journal, "100%"));
        assert(strstr(journal, "Дата гибели — 3 марта 2026."));
        assert(strstr(journal, "Волк (вне экрана) (во время галлюцинаций)"));
        assert(strstr(journal, generic ? "Солен" : "Варда"));
        assert(strstr(journal, generic ? "Варкеша" : "Моргота"));
        assert(strstr(journal, generic ? "Клык пролома" : "Оркрист"));
        assert(strstr(journal, generic ? "Илира" : "Ниэнна"));
        assert(strstr(journal,"Нагрудник  4,2") && strstr(journal,"Inventory"));
        assert(strstr(journal, "Клятва милосердия"));
        assert(strstr(journal, "Погибель (Волк)"));
        assert(strstr(journal, "Entered my own note, please keep it."));
        assert(strstr(journal, "Сверхдлинноесловобезпробеловкотороенельзяразрыватьпосерединебуквы"));
        assert(strstr(journal, "(Мощь)") && strstr(journal, "Клятва нарушена"));
        assert(!strcmp(original, notes_buffer));
        SDL_free(journal);
        char *name = generic ? "export-ru-emberfall.txt" : "export-ru.txt";
        u64b saved_state = Rand_state_export();
        assert(file_character(name, false) == 0);
        assert(!k_info[64].everseen && Rand_state_export() == saved_state);
        assert(!strcmp(original, notes_buffer) && Term==&caller);
    }
    assert(lore_set_generic(false));
    item_set_language("en"); monster_set_language("en"); ability_set_language("en");
    char *mixed = character_notes_display();
    assert(mixed && strstr(mixed,"(Power)") && strstr(mixed,"(Oath: Mercy)"));
    assert(strstr(mixed,"Причина гибели — Wolf (вне экрана)"));
    assert(strstr(mixed,"Находка — The Longsword 'Orcrist'"));
    assert(!strcmp(original,notes_buffer));
    SDL_free(mixed);
    /* Only presentation changes. The next launch can use another language. */
    ui_set_language("nl");
    ability_set_language("nl");
    assert(strstr(original,"1,461") && strstr(original,"1,000 ft"));
    char grouped[32];
    ui_grouped_number(grouped, sizeof(grouped), 1234567);
    assert(streq(grouped,"1.234.567"));
    for (int generic = 0; generic < 2; ++generic) {
        assert(lore_set_generic(generic));
        char *dutch = character_notes_display();
        assert(dutch && strstr(dutch,"1.461") && strstr(dutch,"1.000 voet"));
        assert(strstr(dutch,"(Eed van genade)"));
        assert(strstr(dutch,generic ? "Ik betrad de troonzaal van Varkesh"
                                    : "Ik betrad de troonzaal van Morgoth"));
        assert(strstr(dutch,"Entered my own note, please keep it."));
        assert(streq(original,notes_buffer));
        SDL_free(dutch);
    }
    ui_set_language("da");
    ability_set_language("da");
    ui_grouped_number(grouped, sizeof(grouped), 1234567);
    assert(streq(grouped,"1.234.567"));
    for (int generic = 0; generic < 2; ++generic) {
        assert(lore_set_generic(generic));
        char *danish = character_notes_display();
        assert(danish && strstr(danish,"1.461") && strstr(danish,"1.000 fod"));
        assert(strstr(danish,"(Barmhjertighedens ed)"));
        assert(strstr(danish,generic ? "Jeg trådte ind i Varkeshs tronsal"
                                     : "Jeg trådte ind i Morgoths tronsal"));
        assert(strstr(danish,"Entered my own note, please keep it."));
        assert(streq(original,notes_buffer));
        SDL_free(danish);
    }
    ui_set_language("nb");
    ability_set_language("nb");
    ui_grouped_number(grouped, sizeof(grouped), 1234567);
    assert(streq(grouped,"1 234 567"));
    for (int generic = 0; generic < 2; ++generic) {
        assert(lore_set_generic(generic));
        char *bokmal = character_notes_display();
        assert(bokmal && strstr(bokmal,"1 461") && strstr(bokmal,"1 000 fot"));
        assert(strstr(bokmal,"(Barmhjertighetens ed)"));
        assert(strstr(bokmal,generic ? "Jeg gikk inn i Varkeshs tronsal"
                                     : "Jeg gikk inn i Morgoths tronsal"));
        assert(strstr(bokmal,"3. mars 2026"));
        assert(strstr(bokmal,"Entered my own note, please keep it."));
        assert(streq(original,notes_buffer));
        SDL_free(bokmal);
    }
    ui_set_language("sv");
    ability_set_language("sv");
    ui_grouped_number(grouped, sizeof(grouped), 1234567);
    assert(streq(grouped,"1 234 567"));
    for (int generic = 0; generic < 2; ++generic) {
        assert(lore_set_generic(generic));
        char *swedish = character_notes_display();
        assert(swedish && strstr(swedish,"1 461") && strstr(swedish,"1 000 fot"));
        assert(strstr(swedish,"(Barmhärtighetens ed)"));
        assert(strstr(swedish,generic ? "Jag gick in i Varkeshs tronsal"
                                      : "Jag gick in i Morgoths tronsal"));
        assert(strstr(swedish,"3 mars 2026"));
        assert(strstr(swedish,"Entered my own note, please keep it."));
        assert(streq(original,notes_buffer));
        SDL_free(swedish);
    }
    ui_set_language("hu");
    item_set_language("hu");
    monster_set_language("hu");
    log_set_language("de");
    for (int generic = 0; generic < 2; ++generic) {
        char row[1024];
        assert(lore_set_generic(generic));
        character_note_format(row, sizeof(row), "Encountered Nienna, Lady of Pity");
        assert(streq(row, generic ? "Találkoztam Ilyrával, az Irgalom Úrnőjével"
                                  : "Találkoztam Niennával, az Irgalom Úrnőjével"));
        character_note_format(row, sizeof(row), "Slew Gorgol, the Butcher");
        assert(streq(row, generic ? "Megöltem Urzheket" : "Megöltem Gorgolt"));
        character_note_format(row, sizeof(row), "Destroyed Duruin, Least of the Balrogs");
        assert(streq(row, generic ? "Elpusztítottam Ashveket" : "Elpusztítottam Duruint"));
        character_note_format(row, sizeof(row), "Dark Lord's summons drained dexterity");
        assert(suffix(row, "megfogyatkozott az ügyességem"));
        character_note_format(row, sizeof(row), "Found The Longsword 'Orcrist' (from 350 ft)");
        assert(streq(row, generic ? "Megtaláltam a „Réstépő agyar” hosszúkardot (350 láb mélyről)"
                                  : "Megtaláltam az „Orcrist” hosszúkardot (350 láb mélyről)"));
        character_note_format(row, sizeof(row), "Found Azaghâl tőre");
        assert(streq(row, "Megtaláltam Azaghâl tőrét"));
        character_note_format(row, sizeof(row), "Encountered my own note 100% %s");
        assert(streq(row, "Encountered my own note 100% %s"));
        char *hungarian = character_notes_display();
        assert(hungarian && strstr(hungarian, "Entered my own note, please keep it."));
        ui_grouped_number(grouped, sizeof(grouped), 1234567);
        assert(streq(grouped, "1 234 567"));
        assert(strstr(hungarian, "1 461") && strstr(hungarian, "1 000 láb"));
        assert(strstr(hungarian, "2026. március 3."));
        assert(streq(ui_text("%d.%d"), "%d,%d"));
        assert(streq(ui_text(" %d.%1d"), " %d,%1d"));
        assert(strstr(hungarian, generic ? "Ilyrával" : "Niennával"));
        assert(strstr(hungarian,"100%") && streq(original,notes_buffer));
        SDL_free(hungarian);
    }
    assert(lore_set_generic(false));
    monster_set_language("en"); item_set_language("en");
    char foreign[512];
    character_note_format(foreign, sizeof(foreign), "Encountered Nienna, Lady of Pity");
    assert(streq(foreign, "Találkoztam a lénnyel (Nienna, Lady of Pity)"));
    character_note_format(foreign, sizeof(foreign), "Found The Longsword 'Orcrist'");
    assert(streq(foreign, "Megtaláltam ezt a tárgyat (The Longsword 'Orcrist')"));
    assert(streq(original,notes_buffer));
    puts("Hungarian journal cases, names, summons and mixed languages PASS");
    SDL_free(original); ui_language_cleanup(); lore_cleanup();
    Term_activate(NULL); term_nuke(&caller); SDL_Quit();
    return 0;
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / 'check.c'
    source.write_text(HARNESS, encoding='utf-8')
    cmake = BUILD / 'CMakeFiles/sil-more.dir'
    objects = shlex.split((cmake / 'objects1.rsp').read_text())
    response = OUT / 'objects.rsp'
    response.write_text('\n'.join('"' + name + '"' for name in objects
                                  if not name.endswith('/src/main.c.obj')))
    env = os.environ.copy()
    env['PATH'] = os.pathsep.join([
        *(str(BUILD / '_deps' / dep) for dep in ('SDL', 'SDL_ttf', 'SDL_image', 'SDL_mixer')),
        'C:/msys64/mingw64/bin', 'C:/msys64/usr/bin', env['PATH']])
    exe = OUT / 'check.exe'
    subprocess.run(['C:/msys64/mingw64/bin/cc.exe', '-DUSE_SDL', '-std=c17', '-O0', '-g',
                    '@CMakeFiles/sil-more.dir/includes_C.rsp', str(source), '@' + str(response),
                    '@CMakeFiles/sil-more.dir/linkLibs.rsp', '-Wl,--wrap=get_sdl_config_path',
                    '-o', str(exe)], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix='profile-', dir=OUT) as private:
        subprocess.run([str(exe), str(ROOT / 'lib/edit'), private,
                        str(ROOT / 'lib/help'), str(ROOT / 'lib/pref')],
                       cwd=private, env=env, check=True, timeout=45)
        for export in Path(private).glob('export-*.txt'):
            (OUT / export.name).write_bytes(export.read_bytes())
            text = export.read_text(encoding="utf-8")
            if export.name.startswith('export-ru'):
                for phrase in ('Отчёт о герое', 'Ближний бой', 'Внимательность',
                               'Кузнечное дело', 'телосложение', '44/61',
                               '[Последние сообщения]', '[Враги]',
                               '[Способности]', '[Заметки]', '[Инвентарь]', '[Испытания]',
                               'КОНЕЦ', 'Волк', 'Вы погибли.', '(найден)', 'EXPORT_HISTORY_END'):
                    assert phrase in text, (export, phrase)
                assert 'Character Dump' not in text and 'Slain by' not in text
                print(f"{export.name}: translated stats, notes and death report in valid UTF-8 PASS")


if __name__ == '__main__':
    main()
