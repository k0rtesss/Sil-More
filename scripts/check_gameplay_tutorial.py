#!/usr/bin/env python3
"""Compile and exercise the real tutorial core in an isolated SDL/CJSON harness.

Uses the configured CMake include paths and SDL library. All progress writes go
to scripts/output/tutorial-check; no player preferences or Tales are opened.
"""
from pathlib import Path
import json
import os
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/tutorial-check"

HARNESS = r'''
#include "angband.h"
#include <assert.h>
#include <stdlib.h>
#include "tutorial/tutorial.c"

static metarun test_tale;
static player_other options_body;
player_other *op_ptr = &options_body;
static bool test_blitz;
cptr ANGBAND_DIR_HELP = ".";
cptr lore_text(cptr text) { return text; } /* Core state tests use the default theme. */
const metarun *metarun_current(void) { return &test_tale; }
bool run_mode_is_blitz(void) { return test_blitz; }
void ensure_run_dir(const metarun *m) { (void)m; }
bool build_meta_path(char *buf, size_t size, const metarun *m, const char *leaf)
{ return SDL_snprintf(buf, size, "tale-%u-%s", m->id, leaf) < (int)size; }
bool path_build(char *buf, size_t size, const char *base, const char *leaf)
{ return SDL_snprintf(buf, size, "%s/%s", base, leaf) < (int)size; }
size_t strnfmt(char *buf, size_t max, const char *fmt, ...)
{
    va_list args; va_start(args, fmt);
    int size = SDL_vsnprintf(buf, max, fmt, args);
    va_end(args); return size < 0 ? 0 : (size_t)size;
}
void log_log(int level, const char *file, int line, const char *fmt, ...)
{ (void)level; (void)file; (void)line; (void)fmt; }

static void write_text(const char *path, const char *text)
{
    SDL_IOStream *file = SDL_IOFromFile(path, "wb");
    assert(file);
    assert(SDL_WriteIO(file, text, strlen(text)) == strlen(text));
    assert(SDL_CloseIO(file));
}

static void offer(const char *id)
{ tutorial_observe(id, NULL); tutorial_checkpoint(true); }

int main(int argc, char **argv)
{
    tutorial_view view;
    tutorial_context context = {0};
    bool exists;
    cJSON *disk;
    assert(SDL_Init(0));
    assert(tutorial_get_mode()==TUTORIAL_MODE_EXTENDED);
    write_text("catalogue.json",
        "{\"version\":1,\"lessons\":["
        "{\"id\":\"move\",\"title\":\"Movement\",\"priority\":1,\"steps\":["
        "{\"text\":\"Look at {subject}: {context}\"},"
        "{\"text\":\"Move.\",\"action\":\"move\"},{\"text\":\"Movement complete.\"}]},"
        "{\"id\":\"attack\",\"title\":\"Attack\",\"priority\":10,\"steps\":["
        "{\"text\":\"Attack or move.\",\"kind\":\"action\",\"action\":\"attack|move\"}]},"
        "{\"id\":\"examine\",\"title\":\"Examine\",\"steps\":["
        "{\"text\":\"Examine a weapon.\",\"action\":\"examine\",\"subject_type\":\"weapon\"}]},"
        "{\"id\":\"purchase\",\"title\":\"Decision\",\"steps\":["
        "{\"text\":\"Read before purchasing.\",\"kind\":\"decision\"}]}]}"
    );
    write_text("tale-101-tutorials.json", "{\"version\":1,\"lessons\":{\"future-lesson\":{\"status\":\"completed\",\"extra\":9},\"item.skeleton\":{\"status\":\"completed\"},\"item.chest\":{\"status\":\"skipped\"}}}");
    test_tale.id = 101;
    /* Settings can select a language before the English catalogue is loaded.
     * A mislabeled sidecar, or a missing entry in a valid one, uses English. */
    tutorial_set_language("fr");
    write_text("tutorials.fr.json", "{\"version\":1,\"language\":\"de\",\"strings\":{\"Continue\":\"Weiter\"}}");
    assert(tutorial_load_catalogue("catalogue.json"));
    assert(!strcmp(tutorial_translate("Continue"),"Continue"));
    write_text("tutorials.fr.json", "{\"version\":1,\"language\":\"fr\",\"strings\":{\"Continue\":\"Continuer\"}}");
    assert(tutorial_load_catalogue("catalogue.json"));
    assert(!strcmp(tutorial_translate("Continue"),"Continuer"));
    assert(!strcmp(tutorial_translate("Back"),"Back"));
    assert(tutorial_archive_entry(0,&view,NULL) && !strcmp(view.title,"Movement"));
    tutorial_set_language("en");
    assert(SDL_RemovePath("tutorials.fr.json"));
    tutorial_sync_tale();
    SDL_strlcpy(context.subject, "visible orc", sizeof(context.subject));
    SDL_strlcpy(context.text, "public detail", sizeof(context.text));
    tutorial_observe("move", &context);
    memset(&context, 0, sizeof(context));
    tutorial_observe("attack", NULL);
    tutorial_observe("attack", NULL);
    assert(queue_count == 2);
    tutorial_checkpoint(false);
    assert(!tutorial_get_view(&view));
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "attack"));
    assert(!view.can_continue && view.kind == TUTORIAL_STEP_ACTION);
    assert(tutorial_action_permitted("attack"));
    assert(tutorial_action_permitted("move"));
    assert(tutorial_action_permitted("open-menu"));
    assert(!tutorial_action_permitted("use-item"));
    tutorial_action_finished("attack", NULL, false);
    tutorial_continue();
    assert(tutorial_is_active());
    tutorial_action_finished("attack", NULL, true); /* A miss is a committed attack. */
    assert(tutorial_lesson_status("attack") == TUTORIAL_COMPLETED);
    assert(!tutorial_is_active());
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && strstr(view.body, "visible orc: public detail"));
    assert(view.can_continue && !tutorial_action_permitted("move"));
    tutorial_continue();
    assert(!tutorial_is_active());
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && view.step == 2);
    tutorial_shutdown(); /* Restart resumes step only after another observation. */
    assert(tutorial_load_catalogue("catalogue.json"));
    tutorial_sync_tale();
    assert(!tutorial_is_active());
    offer("move");
    assert(tutorial_get_view(&view) && view.step == 2);
    tutorial_action_finished("move", NULL, true);
    tutorial_checkpoint(true); tutorial_continue();
    offer("examine");
    tutorial_action_finished("examine", "potion", true);
    assert(tutorial_is_active());
    tutorial_checkpoint(false); /* An authorized Pack transaction is in flight. */
    assert(!tutorial_is_active() && tutorial_action_waiting());
    tutorial_action_finished("examine", "weapon", true);
    assert(tutorial_lesson_status("examine") == TUTORIAL_COMPLETED);
    disk = read_json("tale-101-tutorials.json", &exists);
    assert(disk && cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(disk, "lessons"), "future-lesson"));
    cJSON_Delete(disk);
    test_tale.id = 102;
    SDL_RemovePath("tale-102-tutorials.json");
    tutorial_sync_tale();
    assert(tutorial_lesson_status("attack") == TUTORIAL_UNSEEN);
    offer("attack"); tutorial_skip();
    offer("attack"); assert(!tutorial_is_active());
    tutorial_reset_tale(); offer("attack"); assert(tutorial_is_active());
    tutorial_disable(); assert(!tutorial_is_active());
    assert(tutorial_replay("attack")); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && view.can_continue && !tutorial_enabled());
    tutorial_continue(); assert(!tutorial_enabled());
    tutorial_set_enabled(true);
    test_blitz = true; offer("attack"); assert(!tutorial_is_active());
    test_blitz = false;
    test_tale.id = 101;
    tutorial_sync_tale();
    assert(tutorial_lesson_status("attack") == TUTORIAL_COMPLETED);
    assert(tutorial_replay("attack")); tutorial_checkpoint(true); tutorial_skip();
    assert(tutorial_lesson_status("attack") == TUTORIAL_COMPLETED);
    assert(tutorial_replay("attack")); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && view.can_continue);
    assert(!tutorial_action_waiting() && !tutorial_action_permitted("attack"));
    tutorial_continue();
    assert(tutorial_lesson_status("attack") == TUTORIAL_COMPLETED);
    tutorial_reset_tale();
    assert(tutorial_lesson_status("future-lesson") == TUTORIAL_COMPLETED);
    assert(tutorial_lesson_status("item.skeleton") == TUTORIAL_COMPLETED);
    assert(tutorial_lesson_status("item.chest") == TUTORIAL_SKIPPED);
    assert(tutorial_lesson_status("move") == TUTORIAL_UNSEEN);
    write_text("bad.json", "{\"version\":1,\"lessons\":[{\"id\":\"bad\"}]}");
    assert(!tutorial_load_catalogue("bad.json"));
    assert(tutorial_archive_count() == 4);
    test_tale.id = 105;
    SDL_RemovePath("tale-105-tutorials.json");
    tutorial_sync_tale(); offer("purchase");
    assert(tutorial_get_view(&view) && view.can_continue && view.kind == TUTORIAL_STEP_DECISION);
    assert(!tutorial_action_permitted("purchase"));
    tutorial_action_finished("purchase", NULL, true);
    assert(tutorial_is_active());
    tutorial_continue(); assert(tutorial_lesson_status("purchase") == TUTORIAL_COMPLETED);
    offer("move"); tutorial_continue(); tutorial_checkpoint(true);
    tutorial_observe("attack", NULL);
    tutorial_action_finished("move", NULL, true);
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "attack"));
    tutorial_action_finished("attack", NULL, true);
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "move") && view.step == 3);
    tutorial_continue();
    test_tale.id = 106;
    SDL_RemovePath("tale-106-tutorials.json");
    tutorial_sync_tale();
    tutorial_observe("move", NULL); tutorial_observe("attack", NULL);
    tutorial_forget_observation("move");
    assert(queue_count == 1);
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "attack"));
    tutorial_forget_observation("attack");
    assert(!tutorial_is_active() && tutorial_lesson_status("attack") == TUTORIAL_IN_PROGRESS);
    offer("attack"); assert(tutorial_is_active()); tutorial_skip();
    test_tale.id = 103;
    write_text("tale-103-tutorials.json", "{broken");
    tutorial_sync_tale();
    offer("attack"); tutorial_skip();
    size_t len;
    char *raw = SDL_LoadFile("tale-103-tutorials.json", &len);
    assert(raw && !strcmp(raw, "{broken")); SDL_free(raw);
    test_tale.id = 104;
    write_text("tale-104-tutorials.json", "{\"version\":2,\"lessons\":{}}");
    tutorial_sync_tale(); offer("attack"); tutorial_skip();
    disk = read_json("tale-104-tutorials.json", &exists);
    assert(cJSON_GetObjectItemCaseSensitive(disk, "version")->valueint == 2);
    cJSON_Delete(disk);
    test_tale.id = 109;
    SDL_RemovePath("tale-109-tutorials.json");
    tutorial_sync_tale();
    SDL_strlcpy(context.subject, "original observation", sizeof(context.subject));
    tutorial_observe("move", &context); tutorial_checkpoint(true);
    tutorial_continue(); tutorial_checkpoint(true);
    tutorial_observe("attack", NULL);
    assert(tutorial_get_view(&view) && view.step == 2 && queue_count == 1);
    tutorial_archive_begin();
    assert(!tutorial_is_active() && queue_count == 0 && !tutorial_action_waiting());
    assert(tutorial_replay("move")); tutorial_checkpoint(true);
    while (tutorial_get_view(&view)) {
        assert(view.can_continue && view.kind == TUTORIAL_STEP_INFO);
        tutorial_continue(); tutorial_checkpoint(true);
    }
    assert(!tutorial_is_active()); /* Original is still suspended in archive. */
    assert(tutorial_lesson_status("move") == TUTORIAL_IN_PROGRESS);
    assert(tutorial_replay("attack")); tutorial_checkpoint(true); tutorial_skip();
    tutorial_observe("examine", NULL);
    assert(queue_count == 0 && tutorial_lesson_status("attack") == TUTORIAL_UNSEEN);
    tutorial_archive_end();
    assert(tutorial_get_view(&view) && !strcmp(view.id, "move") && view.step == 2);
    assert(!strcmp(view.context.subject, "original observation") && queue_count == 1);
    tutorial_action_finished("move", NULL, true); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "attack"));
    tutorial_action_finished("attack", NULL, true); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "move") && view.step == 3);
    tutorial_continue();
    assert(tutorial_lesson_status("move") == TUTORIAL_COMPLETED);
    test_tale.id = 110;
    SDL_RemovePath("tale-110-tutorials.json");
    tutorial_sync_tale(); offer("attack");
    tutorial_archive_begin(); tutorial_set_enabled(false);
    assert(tutorial_replay("move")); tutorial_checkpoint(true);
    while (tutorial_get_view(&view)) { tutorial_continue(); tutorial_checkpoint(true); }
    tutorial_archive_end();
    assert(!tutorial_enabled() && !tutorial_is_active() && queue_count == 0);
    tutorial_set_enabled(true); tutorial_checkpoint(true);
    assert(!tutorial_is_active()); /* Off discarded the suspended action. */
    assert(tutorial_lesson_status("attack") == TUTORIAL_IN_PROGRESS);
    offer("attack"); tutorial_archive_begin();
    assert(tutorial_replay("move")); tutorial_checkpoint(true);
    test_tale.id = 111;
    SDL_RemovePath("tale-111-tutorials.json");
    tutorial_archive_end();
    assert(!tutorial_is_active() && queue_count == 0);
    assert(tutorial_lesson_status("attack") == TUTORIAL_UNSEEN);
    offer("attack"); tutorial_checkpoint(false);
    tutorial_archive_begin();
    assert(tutorial_replay("move")); tutorial_checkpoint(true); tutorial_skip();
    tutorial_archive_end();
    assert(!tutorial_get_view(&view) && tutorial_action_waiting());
    assert(tutorial_peek_view(&view) && !strcmp(view.id, "attack"));
    tutorial_checkpoint(true); assert(tutorial_is_active()); tutorial_skip();
    write_text("double.json", "{\"version\":1,\"lessons\":[{\"id\":\"double\",\"title\":\"Two actions\",\"steps\":[{\"text\":\"First move\",\"action\":\"move\"},{\"text\":\"Second move\",\"action\":\"move\"}]}]}");
    assert(tutorial_load_catalogue("double.json"));
    test_tale.id = 108;
    SDL_RemovePath("tale-108-tutorials.json");
    tutorial_sync_tale(); offer("double");
    tutorial_action_finished("move", NULL, true);
    tutorial_action_finished("move", NULL, true); /* Duplicate producer for one commit. */
    assert(tutorial_lesson_status("double") == TUTORIAL_IN_PROGRESS);
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && view.step == 2);
    tutorial_action_finished("move", NULL, true);
    assert(tutorial_lesson_status("double") == TUTORIAL_COMPLETED);
    write_text("modes.json", "{\"version\":1,\"lessons\":["
        "{\"id\":\"basic\",\"title\":\"Basic\",\"level\":\"normal\",\"steps\":[{\"text\":\"Basic info\"}]},"
        "{\"id\":\"queued-normal\",\"title\":\"Queued basic\",\"level\":\"normal\",\"steps\":[{\"text\":\"Basic info\"}]},"
        "{\"id\":\"detail\",\"title\":\"Detail\",\"level\":\"extended\",\"steps\":[{\"text\":\"Detail info\"},{\"text\":\"Examine\",\"action\":\"examine\"}]},"
        "{\"id\":\"later\",\"title\":\"Later detail\",\"level\":\"extended\",\"steps\":[{\"text\":\"Later\"}]}]}");
    assert(tutorial_load_catalogue("modes.json"));
    test_tale.id=120; SDL_RemovePath("tale-120-tutorials.json"); tutorial_sync_tale();
    tutorial_set_mode(TUTORIAL_MODE_NORMAL);
    tutorial_set_enabled(true); assert(tutorial_get_mode()==TUTORIAL_MODE_NORMAL);
    assert(tutorial_lesson_enabled("basic") && !tutorial_lesson_enabled("detail"));
    assert(!tutorial_lesson_enabled("not-in-catalogue"));
    offer("detail"); assert(!tutorial_is_active());
    assert(tutorial_lesson_status("detail")==TUTORIAL_UNSEEN);
    offer("basic"); assert(tutorial_get_view(&view) && view.level==TUTORIAL_MODE_NORMAL);
    tutorial_set_mode(TUTORIAL_MODE_EXTENDED);
    assert(tutorial_lesson_enabled("detail"));
    assert(tutorial_get_view(&view) && !strcmp(view.id,"basic"));
    tutorial_continue();
    offer("detail"); tutorial_continue(); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && view.level==TUTORIAL_MODE_EXTENDED && view.step==2);
    tutorial_observe("queued-normal",NULL); tutorial_observe("later",NULL);
    tutorial_set_mode(TUTORIAL_MODE_NORMAL);
    assert(!tutorial_is_active() && queue_count==1);
    assert(tutorial_lesson_status("detail")==TUTORIAL_IN_PROGRESS);
    assert(tutorial_lesson_status("later")==TUTORIAL_UNSEEN);
    tutorial_checkpoint(true); assert(tutorial_get_view(&view) && !strcmp(view.id,"queued-normal"));
    tutorial_continue();
    tutorial_set_mode(TUTORIAL_MODE_EXTENDED); offer("detail");
    assert(tutorial_get_view(&view) && view.step==2);
    tutorial_action_finished("examine",NULL,true);
    assert(tutorial_lesson_status("detail")==TUTORIAL_COMPLETED);
    tutorial_set_mode(TUTORIAL_MODE_NORMAL); tutorial_archive_begin();
    assert(tutorial_replay("detail")); tutorial_checkpoint(true);
    while(tutorial_get_view(&view)) { assert(view.can_continue); tutorial_continue(); tutorial_checkpoint(true); }
    tutorial_archive_end(); assert(tutorial_lesson_status("detail")==TUTORIAL_COMPLETED);
    test_tale.id=121; SDL_RemovePath("tale-121-tutorials.json"); tutorial_sync_tale();
    tutorial_set_mode(TUTORIAL_MODE_EXTENDED); offer("detail");
    tutorial_set_character_blocked(true);
    assert(!tutorial_lesson_enabled("basic"));
    assert(tutorial_character_blocked() && tutorial_get_mode()==TUTORIAL_MODE_EXTENDED);
    offer("basic"); assert(!tutorial_is_active() && queue_count==0);
    assert(tutorial_lesson_status("basic")==TUTORIAL_UNSEEN);
    tutorial_set_mode(TUTORIAL_MODE_NORMAL); tutorial_set_mode(TUTORIAL_MODE_EXTENDED);
    tutorial_reset_tale(); offer("detail");
    assert(tutorial_character_blocked() && !tutorial_is_active());
    tutorial_archive_begin(); assert(tutorial_replay("detail")); tutorial_checkpoint(true);
    while(tutorial_get_view(&view)) { assert(view.can_continue); tutorial_continue(); tutorial_checkpoint(true); }
    tutorial_archive_end(); assert(tutorial_character_blocked() && !tutorial_is_active());
    assert(tutorial_lesson_status("detail")==TUTORIAL_UNSEEN);
    tutorial_set_mode(TUTORIAL_MODE_DISABLED);
    assert(tutorial_cycle_mode()==TUTORIAL_MODE_NORMAL);
    assert(tutorial_cycle_mode()==TUTORIAL_MODE_EXTENDED);
    assert(tutorial_cycle_mode()==TUTORIAL_MODE_DISABLED);
    assert(!strcmp(tutorial_mode_name(TUTORIAL_MODE_DISABLED),"Disabled"));
    assert(!strcmp(tutorial_mode_name(TUTORIAL_MODE_NORMAL),"Normal"));
    assert(!strcmp(tutorial_mode_name(TUTORIAL_MODE_EXTENDED),"Extended"));
    tutorial_set_character_blocked(false); assert(!tutorial_enabled());
    tutorial_set_mode(TUTORIAL_MODE_EXTENDED); offer("detail");
    tutorial_observe("queued-normal",NULL);
    tutorial_archive_begin(); assert(tutorial_replay("detail")); tutorial_checkpoint(true);
    tutorial_set_mode(TUTORIAL_MODE_NORMAL);
    assert(tutorial_get_view(&view) && view.can_continue); /* Archive ignores level filtering. */
    tutorial_skip(); tutorial_archive_end(); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id,"queued-normal"));
    assert(tutorial_lesson_status("detail")==TUTORIAL_IN_PROGRESS);
    tutorial_continue(); tutorial_set_mode(TUTORIAL_MODE_EXTENDED);
    write_text("bad-level.json", "{\"version\":1,\"lessons\":[{\"id\":\"bad\",\"title\":\"Bad level\",\"level\":2,\"steps\":[{\"text\":\"Bad\"}]}]}");
    assert(!tutorial_load_catalogue("bad-level.json"));
    assert(tutorial_archive_count()==4);
    write_text("bad-kind.json", "{\"version\":1,\"lessons\":[{\"id\":\"bad\",\"title\":\"Bad kind\",\"steps\":[{\"text\":\"Bad\",\"kind\":42}]}]}");
    assert(!tutorial_load_catalogue("bad-kind.json"));
    write_text("bad-action.json", "{\"version\":1,\"lessons\":[{\"id\":\"bad\",\"title\":\"Bad action\",\"steps\":[{\"text\":\"Bad\",\"action\":42}]}]}");
    assert(!tutorial_load_catalogue("bad-action.json"));
    write_text("unsafe-decision.json", "{\"version\":1,\"lessons\":[{\"id\":\"bad\",\"title\":\"Bad decision\",\"steps\":[{\"text\":\"Read only\",\"kind\":\"decision\",\"action\":\"purchase\"}]}]}");
    assert(!tutorial_load_catalogue("unsafe-decision.json"));
    assert(tutorial_archive_count()==4); /* Invalid reloads retain the catalogue. */

    /* A large one-time burst must retain every observation in priority order,
     * including low-priority discoveries that have no repeating producer. */
    cJSON *burst = cJSON_CreateObject();
    cJSON_AddNumberToObject(burst, "version", 1);
    cJSON *burst_lessons = cJSON_AddArrayToObject(burst, "lessons");
    for (int i = 0; i < 48; ++i) {
        char id[80]; SDL_snprintf(id, sizeof(id), "discovery.%d", i);
        cJSON *lesson = cJSON_CreateObject();
        cJSON_AddItemToArray(burst_lessons, lesson);
        cJSON_AddStringToObject(lesson, "id", id);
        cJSON_AddStringToObject(lesson, "title", "Discovered feature");
        cJSON_AddNumberToObject(lesson, "priority", i);
        cJSON *steps = cJSON_AddArrayToObject(lesson, "steps");
        cJSON *entry = cJSON_CreateObject(); cJSON_AddItemToArray(steps, entry);
        cJSON_AddStringToObject(entry, "text", "Read this discovery.");
    }
    char *burst_text = cJSON_Print(burst);
    assert(burst_text); write_text("burst.json", burst_text);
    cJSON_free(burst_text); cJSON_Delete(burst);
    assert(tutorial_load_catalogue("burst.json"));
    test_tale.id = 122; SDL_RemovePath("tale-122-tutorials.json");
    tutorial_sync_tale();
    for (int i = 0; i < 48; ++i) {
        char id[80]; SDL_snprintf(id, sizeof(id), "discovery.%d", i);
        tutorial_observe(id, NULL); tutorial_observe(id, NULL);
    }
    assert(queue_count == 48 && !tutorial_is_active());
    for (int i = 47; i >= 0; --i) {
        char id[80]; SDL_snprintf(id, sizeof(id), "discovery.%d", i);
        tutorial_checkpoint(true);
        assert(tutorial_get_view(&view) && !strcmp(view.id, id));
        tutorial_continue();
        assert(tutorial_lesson_status(id) == TUTORIAL_COMPLETED);
    }
    assert(queue_count == 0);
    assert(tutorial_load_catalogue("catalogue.json"));
    test_tale.id = 123;
    write_text("tale-123-tutorials.json", "{\"version\":1,\"lessons\":{\"move\":{\"status\":\"unrecognized\",\"step\":2},\"examine\":{\"status\":\"in-progress\",\"step\":0.5}}}");
    tutorial_sync_tale(); offer("move");
    assert(tutorial_get_view(&view) && view.step == 1);
    tutorial_skip(); offer("examine");
    assert(tutorial_get_view(&view) && view.step == 1);
    test_tale.id = 125;
    write_text("tale-125-tutorials.json", "{\"version\":1,\"lessons\":{\"move\":{\"status\":\"in-progress\",\"step\":1.5}}}");
    tutorial_sync_tale(); offer("move");
    assert(tutorial_get_view(&view) && view.step == 1);
    tutorial_continue(); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && view.step == 2 && tutorial_action_waiting());
    /* A low-priority purchase explanation belongs before the actual choice,
     * even while an unrelated high-priority gameplay action is suspended. */
    tutorial_observe("purchase", NULL);
    assert(tutorial_focus_observation("purchase"));
    assert(!tutorial_is_active());
    tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "purchase"));
    assert(!tutorial_focus_observation("not-queued"));
    tutorial_continue(); tutorial_checkpoint(true);
    assert(tutorial_get_view(&view) && !strcmp(view.id, "move") && view.step == 2);
    assert(tutorial_lesson_status("move") == TUTORIAL_IN_PROGRESS);
    tutorial_archive_begin();
    assert(tutorial_replay("purchase")); tutorial_checkpoint(true);
    assert(!tutorial_focus_observation("move"));
    tutorial_skip(); tutorial_archive_end();
    assert(tutorial_get_view(&view) && !strcmp(view.id, "move") && view.step == 2);
    tutorial_shutdown();
    if (argc > 1) {
        int abilities = 0;
        assert(tutorial_load_catalogue(argv[1]));
        assert(tutorial_archive_count() > 100);
        for (int i = 0; i < tutorial_archive_count(); ++i) {
            assert(tutorial_archive_entry(i, &view, NULL));
            if (!strncmp(view.id, "ability.", 8)) ++abilities;
        }
        assert(argc > 2);
        assert(abilities == atoi(argv[2]));
        tutorial_set_language("ru");
        assert(!strcmp(tutorial_language(),"ru"));
        assert(!strcmp(tutorial_translate("Continue"),"Далее"));
        for (int i=0;i<catalogue_count;++i) {
            for (int j=0;j<catalogue[i].count;++j) {
                tutorial_context empty={0};
                fill_view(&view,i,j,&empty);
                assert(strcmp(view.title,catalogue[i].title));
                assert(strcmp(view.body,catalogue[i].steps[j].text));
            }
        }
        char localized[2048];
        assert(!strcmp(context_translation("Severity 15; at this value the next damage tick is 3 Health.",localized,sizeof(localized)),
            "Тяжесть — 15. Если она не изменится, следующая потеря здоровья составит 3."));
        assert(!strcmp(context_translation("Pack space: 12.5/24.0 qt.",localized,sizeof(localized)),
            "В рюкзаке занято 12,5 из 24,0 кварты."));
        assert(strstr(context_translation("Strength drain changed from -1 to -2. Check the attribute breakdown; drain differs from equipment penalties or an expiring buff.",localized,sizeof(localized)),"Сила"));
        assert(strstr(context_translation("Your hit margin was 12 with a 3.0 lb weapon, adding 1 critical dice. Damage now rolls 3d5 before Protection.",localized,sizeof(localized)),"3d5"));
        assert(!strcmp(context_translation("Unknown public item",localized,sizeof(localized)),"Unknown public item"));
        tutorial_set_language("en");

        tutorial_shutdown();
        char help_directory[1024];
        SDL_strlcpy(help_directory, argv[1], sizeof(help_directory));
        char *separator = strrchr(help_directory, '\\');
        char *forward = strrchr(help_directory, '/');
        if (!separator || (forward && forward > separator)) separator = forward;
        assert(separator); *separator = '\0';
        ANGBAND_DIR_HELP = help_directory;
        /* Reset is valid before any card/archive has loaded the catalogue. */
        test_tale.id = 124;
        write_text("tale-124-tutorials.json", "{\"version\":1,\"lessons\":{\"opening.move\":{\"status\":\"completed\",\"step\":3},\"future-id\":{\"status\":\"completed\"}}}");
        tutorial_reset_tale();
        assert(tutorial_lesson_status("opening.move") == TUTORIAL_UNSEEN);
        assert(tutorial_lesson_status("future-id") == TUTORIAL_COMPLETED);
        assert(tutorial_archive_count() > 100); /* Real lazy installed-resource route. */
        assert(tutorial_replay("combat.first_monster")); tutorial_checkpoint(true);
        assert(tutorial_get_view(&view) && strstr(view.body, "This creature"));
        assert(!view.context.text[0] && !view.action[0] && view.can_continue);
        unsigned int old_revision=tutorial_revision();
        int old_step=view.step;
        tutorial_status old_status=tutorial_lesson_status(view.id);
        tutorial_set_language("ru");
        assert(tutorial_get_view(&view) && view.step==old_step);
        assert(strstr(view.body,"Это существо"));
        assert(tutorial_revision()>old_revision);
        assert(tutorial_lesson_status(view.id)==old_status);
        size_t locale_count;
        const tutorial_locale *locales=tutorial_available_locales(&locale_count);
        assert(argc==3+(int)locale_count-1);
        for (int i=3;i<argc;++i) {
            tutorial_set_language(argv[i]);
            assert(!strcmp(tutorial_language(),argv[i]));
            assert(strcmp(tutorial_translate("Continue"),"Continue"));
            assert(strcmp(tutorial_translate("Language"),"Language"));
            assert(strcmp(tutorial_help_text("Tutorials & Help"),"Tutorials & Help"));
            assert(strcmp(tutorial_device_text("Choose Touch Preset"),"Choose Touch Preset"));
            assert(locales[language_index].name[0]);
            assert(tutorial_get_view(&view) && view.step==old_step);
            assert(strstr(view.body,tutorial_translate("This creature")));
            assert(tutorial_lesson_status(view.id)==old_status);
            const char *space=context_translation("Pack space: 12.5/24.0 qt.",localized,sizeof(localized));
            if (!strcmp(argv[i],"ko"))
                assert(!strcmp(space,"배낭 공간: 12.5/24.0 qt."));
            else if (!strcmp(argv[i],"ru"))
                assert(strstr(space,"12,5 из 24,0"));
            else if (!strcmp(argv[i],"uk"))
                assert(strstr(space,"12,5 із 24,0"));
            else {
                const bool decimal_point = !strcmp(argv[i],"ja") || !strcmp(argv[i],"zh");
                assert(strstr(space,decimal_point ? "12.5/24.0" : "12,5/24,0"));
            }
            const char *damage=context_translation("Your hit margin was 12 with a 3.0 lb weapon, adding 1 critical dice. Damage now rolls 3d5 before Protection.",localized,sizeof(localized));
            assert(strstr(damage,"3d5"));
            if (!strcmp(argv[i],"ko")) {
                assert(!strcmp(damage, "명중 차이 12점, 무기 무게 3.0 lb로 치명타 주사위가 1개 추가됩니다. 방호를 빼기 전 피해는 3d5입니다."));
                assert(!strcmp(context_translation("Severity 15; at this value the next damage tick is 3 Health.",localized,sizeof(localized)),
                    "현재 수치가 15이므로 다음 피해로 생명력을 3만큼 잃습니다."));
            }
            const cJSON *lessons=cJSON_GetObjectItemCaseSensitive(translations[language_index],"lessons");
            int alternate_pages=0, alternate_titles=0;
            for (int lesson=0;lesson<catalogue_count;++lesson) {
                const cJSON *entry=cJSON_GetObjectItemCaseSensitive(lessons,catalogue[lesson].id);
                const cJSON *pages=cJSON_GetObjectItemCaseSensitive(entry,"steps");
                const cJSON *alternate=cJSON_GetObjectItemCaseSensitive(entry,"emberfall");
                const char *other_title=json_string(alternate,"title");
                if (other_title) alternate_titles++;
                assert(entry && cJSON_GetArraySize(pages)==catalogue[lesson].count);
                for (int page=0;page<catalogue[lesson].count;++page) {
                    tutorial_context empty={0};
                    tutorial_view localized_view;
                    char expected[sizeof(localized_view.body)];
                    const cJSON *body=cJSON_GetArrayItem(pages,page);
                    assert(cJSON_IsString(body));
                    render_text(expected,sizeof(expected),body->valuestring,&empty);
                    fill_view(&localized_view,lesson,page,&empty);
                    assert(!strcmp(localized_view.title,json_string(entry,"title")));
                    assert(!strcmp(localized_view.body,expected));
                    op_ptr->opt[OPT_generic]=true;
                    const cJSON *other=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(alternate,"steps"),page);
                    if (cJSON_IsString(other)) {
                        render_text(expected,sizeof(expected),other->valuestring,&empty);
                        alternate_pages++;
                    }
                    fill_view(&localized_view,lesson,page,&empty);
                    assert(!strcmp(localized_view.title,other_title?other_title:json_string(entry,"title")));
                    assert(!strcmp(localized_view.body,expected));
                    op_ptr->opt[OPT_generic]=false;
                }
            }
            assert(alternate_pages>=62 && alternate_titles>=24);
            const char *heading="SIL-MORE: SHINING DARKNESS - HELP [%d/%d]";
            const char *standard=tutorial_help_text(heading);
            const char *echo=tutorial_translate("Elbereth echo");
            op_ptr->opt[OPT_generic]=true;
            assert(strcmp(standard,tutorial_help_text(heading)));
            assert(strcmp(echo,tutorial_translate("Elbereth echo")));
            const char *song=context_translation("Elbereth echo 7. A song has left a temporary effect. Read your current skill breakdown.",localized,sizeof(localized));
            assert(strstr(song,"7") && strstr(song,tutorial_translate("Elbereth echo")));
            op_ptr->opt[OPT_generic]=false;
            assert(!strcmp(standard,tutorial_help_text(heading)));
        }
        tutorial_set_language("en");
        assert(!strcmp(tutorial_language(),"en"));
        assert(tutorial_get_view(&view) && strstr(view.body,"This creature"));
        tutorial_set_language("unsupported");
        assert(!strcmp(tutorial_language(),"en"));

        tutorial_shutdown();
    }
    SDL_Quit();
    puts("Gameplay tutorial core: PASS (queue, safe checkpoints, actions, Tale persistence, restart, replay/reset, future IDs, corrupt/future data)");
    return 0;
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    source.write_text(HARNESS, encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin",
        str(BUILD / "_deps/SDL"), env["PATH"]])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17",
                    "-Wall", "-Wextra", "-O0", "-g",
                    "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source),
                    str(ROOT / "src/cJSON.c"), "_deps/SDL/libSDL3.dll.a",
                    "-o", str(exe)], cwd=BUILD, env=env, check=True)
    catalogue = ROOT / 'lib/help/tutorials.json'
    command = [str(exe)]
    if catalogue.exists():
        data = json.loads(catalogue.read_text(encoding='utf-8'))
        expected_abilities = sum(
            1 for lesson in data['lessons']
            if lesson['id'].startswith('ability.'))
        command.extend([str(catalogue), str(expected_abilities)])
        command.extend(sorted(p.name.split(".")[1] for p in catalogue.parent.glob("tutorials.*.json")))
    subprocess.run(command, cwd=OUT, env=env, check=True, timeout=30)


if __name__ == "__main__":
    main()
