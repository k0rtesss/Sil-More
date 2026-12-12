#include "angband.h"
#include "ui/ui-language.h"
#include "cJSON.h"
#include "externs.h"
#include "fs/path.h"
#include "log/log.h"
#include "tutorial/tutorial.h"

typedef struct ui_catalogue_index {
    const cJSON **entries;
    size_t count;
} ui_catalogue_index;

typedef struct serial_catalogue {
    cJSON *document;
    const cJSON **entries;
    size_t count;
    bool attempted;
} serial_catalogue;

typedef struct ui_catalogue {
    cJSON *document;
    ui_catalogue_index strings;
    ui_catalogue_index messages;
    bool attempted;
    serial_catalogue monsters;
    serial_catalogue abilities;
    cJSON *items;
    ui_catalogue_index item_names;
    ui_catalogue_index item_descriptions;
    bool items_attempted;
} ui_catalogue;

/* Share the tutorial locale list while keeping the preferences independent.
 * Menus may retain translated labels across a switch, so keep loaded catalogues
 * until shutdown. */
static size_t language_index;
/* A preview may be open while another preference is saved. */
static size_t preferred_language_index;
/* Explicit English is index zero. Older configurations follow the UI. */
static size_t ability_language_index = SIZE_MAX;
static size_t monster_language_index;
static size_t item_language_index;
static ui_catalogue *catalogues;

static int compare_entries(const void *a, const void *b)
{
    const cJSON *const *left = a;
    const cJSON *const *right = b;
    return strcmp((*left)->string, (*right)->string);
}

/* Format entries are also passed to C's printf family and the game's
 * formatter. Preserve argument types, widths and order, including %^. */
static const char *skip_position(const char *start)
{
    const char *end = start + strspn(start, "0123456789");
    return end != start && *end == '$' ? end + 1 : start;
}

static size_t format_token_length(const char *start)
{
    const char *end = skip_position(start + 1);
    end += strspn(end, "#0- +'^I");
    if (*end == '*') end = skip_position(end + 1);
    else end += strspn(end, "0123456789");
    if (*end == '.') {
        ++end;
        if (*end == '*') end = skip_position(end + 1);
        else end += strspn(end, "0123456789");
    }
    end += strspn(end, "hljztLqZ");
    if (*end && strchr("diouxXfFeEgGaAcCsSpnrvbB%", *end))
        return (size_t)(end + 1 - start);
    return 1;
}

static bool matching_format(const char *source, const char *translation)
{
    while (true) {
        source = strchr(source, '%');
        translation = strchr(translation, '%');
        if (!source || !translation) return !source && !translation;
        size_t len = format_token_length(source);
        if (len != format_token_length(translation)
            || (len > 1 && source[len - 1] == 'n')
            || strncmp(source, translation, len) != 0)
            return false;
        source += len;
        translation += len;
    }
}

static bool uses_literal_percent(const char *source)
{
    /* Keep this list in sync with check_ui_translation.py. These descriptions
     * are displayed as text, so translations may spell the percentage out. */
    return streq(source, "Enlarge gameplay UI text by 50%. Each menu keeps its own font choice.")
        || streq(source, "Enlarge this menu's text by 50%. You can also tap B in its corner.")
        || streq(source, "More stairs (50% more; double max)")
        || streq(source, "Rings cost 30 percent less to create and ring slots are treated as major slots.");
}

typedef enum { UI_FORMAT, MESSAGE_FORMAT, PLAIN_TEXT } catalogue_format;

static bool index_catalogue(ui_catalogue_index *index, const cJSON *group,
    const char *code, catalogue_format format)
{
    if (!cJSON_IsObject(group)) return false;
    size_t capacity = (size_t)cJSON_GetArraySize(group);
    if (!capacity) return true;
    index->entries = calloc(capacity, sizeof(*index->entries));
    if (!index->entries) return false;

    size_t entry_count = 0;
    const cJSON *entry;
    cJSON_ArrayForEach(entry, group)
        index->entries[entry_count++] = entry;
    qsort(index->entries, entry_count, sizeof(*index->entries), compare_entries);
    const cJSON *previous = NULL;
    for (size_t i = 0; i < entry_count; ++i) {
        entry = index->entries[i];
        if (previous && streq(previous->string, entry->string)) return false;
        previous = entry;
        if (cJSON_IsString(entry) && entry->string[0] && entry->valuestring[0]
            && (format == PLAIN_TEXT || matching_format(entry->string, entry->valuestring)
                || (format == UI_FORMAT && uses_literal_percent(entry->string))))
            index->entries[index->count++] = entry;
        else
            log_warn("Ignoring invalid UI translation for '%s' in locale '%s'",
                entry->string, code);
    }
    return true;
}

static void clear_catalogue(ui_catalogue *catalogue)
{
    free(catalogue->strings.entries);
    free(catalogue->messages.entries);
    catalogue->strings = (ui_catalogue_index){0};
    catalogue->messages = (ui_catalogue_index){0};
    cJSON_Delete(catalogue->document);
    catalogue->document = NULL;
}

static ui_catalogue *catalogue_for(size_t index)
{
    if (!index || !ANGBAND_DIR_HELP || !*ANGBAND_DIR_HELP) return NULL;
    if (!catalogues) {
        size_t count;
        tutorial_available_locales(&count);
        catalogues = calloc(count, sizeof(*catalogues));
        if (!catalogues) return NULL;
    }
    return &catalogues[index];
}

static cJSON *read_catalogue(const char *group, const char *code)
{
    char filename[32];
    char path[1024];
    size_t len = 0;
    cJSON *document = NULL;
    strnfmt(filename, sizeof(filename), "%s.%s.json", group, code);
    if (!path_build(path, sizeof(path), ANGBAND_DIR_HELP, filename)) return NULL;
    char *json = SDL_LoadFile(path, &len);
    if (json && len <= 2 * 1024 * 1024)
        document = cJSON_ParseWithLengthOpts(json, len + 1, NULL, true);
    SDL_free(json);
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(document, "version");
    const cJSON *language = cJSON_GetObjectItemCaseSensitive(document, "language");
    if (!cJSON_IsNumber(version) || version->valuedouble != 1
        || (language && (!cJSON_IsString(language) || !streq(language->valuestring, code)))) {
        cJSON_Delete(document);
        return NULL;
    }
    return document;
}

static const ui_catalogue *load_catalogue(size_t index)
{
    ui_catalogue *catalogue = catalogue_for(index);
    if (!catalogue || catalogue->attempted) return catalogue;
    catalogue->attempted = true;
    size_t count;
    const char *code = tutorial_available_locales(&count)[index].code;
    const cJSON *document = catalogue->document = read_catalogue("ui", code);
    if (!index_catalogue(&catalogue->strings,
            cJSON_GetObjectItemCaseSensitive(document, "strings"), code, UI_FORMAT)
        || !index_catalogue(&catalogue->messages,
            cJSON_GetObjectItemCaseSensitive(document, "messages"), code, MESSAGE_FORMAT)) {
        clear_catalogue(catalogue);
        log_warn("Could not load UI translations for locale '%s'", code);
    }
    return catalogue;
}

static const char *find_text(const ui_catalogue_index *index, const char *english)
{
    size_t first = 0;
    size_t last = index->count;
    while (first < last) {
        size_t mid = first + (last - first) / 2;
        int order = strcmp(index->entries[mid]->string, english);
        if (order == 0) return index->entries[mid]->valuestring;
        if (order < 0) first = mid + 1;
        else last = mid;
    }
    return english;
}

const char *ui_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[language_index].code;
}

const char *ui_preferred_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[preferred_language_index].code;
}

static size_t find_language_index(const char *code)
{
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    for (size_t i = 1; code && i < count; ++i) {
        if (streq(code, locales[i].code)) return i;
    }
    return 0;
}

static void show_language(size_t next)
{
    if (next == language_index) return;
    language_index = next;
#ifdef USE_SDL
    sdl_ui_language_changed();
#endif
}

void ui_set_language(const char *code)
{
    preferred_language_index = find_language_index(code);
    show_language(preferred_language_index);
}

void ui_preview_language(const char *code)
{
    show_language(find_language_index(code));
}

const char *monster_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[monster_language_index].code;
}

void monster_set_language(const char *code)
{
    size_t next = find_language_index(code);
    if (next == monster_language_index) return;
    monster_language_index = next;
#ifdef USE_SDL
    sdl_ui_language_changed();
#endif
}

/* Template serials are sparse. Index once without touching the canonical
 * name/text pools used by gameplay, saves and history. */
static void load_serials(serial_catalogue *catalogue, const char *group_name,
    const char *code, size_t count)
{
    catalogue->attempted = true;
    catalogue->document = read_catalogue(group_name, code);
    const cJSON *group = cJSON_GetObjectItemCaseSensitive(catalogue->document, group_name);
    if (!cJSON_IsObject(group)) {
        log_warn("Could not load %s translations for locale '%s'", group_name, code);
        return;
    }
    catalogue->entries = calloc(count, sizeof(*catalogue->entries));
    if (!catalogue->entries) return;
    catalogue->count = count;
    const cJSON *entry;
    cJSON_ArrayForEach(entry, group) {
        char *end;
        long id = strtol(entry->string, &end, 10);
        if (end == entry->string || *end || id < 0 || (size_t)id >= count
            || !cJSON_IsObject(entry))
            continue;
        catalogue->entries[id] = entry;
    }
}

static const char *monster_field(int r_idx, const char *field)
{
    if (!monster_language_index || !z_info || r_idx <= 0) return NULL;
    ui_catalogue *catalogue = catalogue_for(monster_language_index);
    if (!catalogue) return NULL;
    serial_catalogue *monsters = &catalogue->monsters;
    if (!monsters->attempted)
        load_serials(monsters, "monsters", monster_language(), z_info->r_max);
    if ((size_t)r_idx >= monsters->count) return NULL;
    const cJSON *entry = monsters->entries[r_idx];
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(entry, field);
    if (op_ptr && op_ptr->opt[OPT_generic]) {
        /* Names and short descriptions may be shared. Full Emberfall lore is
         * always distinct, so a missing version must use the English setting. */
        const cJSON *alternate = cJSON_GetObjectItemCaseSensitive(entry, "emberfall");
        if (!cJSON_IsObject(alternate)) return NULL;
        const cJSON *replacement = cJSON_GetObjectItemCaseSensitive(alternate, field);
        if (replacement || streq(field, "description")) value = replacement;
    }
    return cJSON_IsString(value) && value->valuestring[0] ? value->valuestring : NULL;
}

const char *monster_display_name(int r_idx)
{
    const char *name = monster_field(r_idx, "name");
    return name ? name : r_name + r_info[r_idx].name;
}

const char *monster_translated_description(int r_idx, bool minimum)
{
    return monster_field(r_idx, minimum ? "minimum" : "description");
}

static size_t active_ability_language(void)
{
    return ability_language_index == SIZE_MAX ? language_index : ability_language_index;
}

const char *ability_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[active_ability_language()].code;
}

const char *ability_preferred_language(void)
{
    return ability_language_index == SIZE_MAX ? "ui" : ability_language();
}

void ability_set_language(const char *code)
{
    size_t next = code && streq(code, "ui") ? SIZE_MAX : find_language_index(code);
    if (next == ability_language_index) return;
    ability_language_index = next;
#ifdef USE_SDL
    sdl_ui_language_changed();
#endif
}

static const char *ability_field(const ability_type *ability, const char *field,
    const char *english)
{
    ui_catalogue *catalogue = catalogue_for(active_ability_language());
    if (!catalogue || !b_info || !z_info) return lore_text(english);

    serial_catalogue *abilities = &catalogue->abilities;
    if (!abilities->attempted)
        load_serials(abilities, "abilities", ability_language(), z_info->b_max);
    size_t id = (size_t)(ability - b_info);
    if (id >= abilities->count) return lore_text(english);
    const cJSON *entry = abilities->entries[id];
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(entry, field);
    if (op_ptr && op_ptr->opt[OPT_generic]) {
        const cJSON *alternate = cJSON_GetObjectItemCaseSensitive(entry, "emberfall");
        const cJSON *replacement = cJSON_GetObjectItemCaseSensitive(alternate, field);
        if (replacement || streq(field, "lore")) value = replacement;
    }
    return cJSON_IsString(value) && value->valuestring[0] ? value->valuestring
                                                        : lore_text(english);
}

const char *ability_display_name(const ability_type *ability)
{
    return ability && ability->name
        ? ability_field(ability, "name", b_name + ability->name) : "";
}

void ability_format_bane(char *out, size_t size, const ability_type *ability,
    const char *target)
{
    const char *name = ability_display_name(ability);
    if (active_ability_language())
        strnfmt(out, size, "%s (%s)", name, ability_text(target));
    else
        strnfmt(out, size, "%s-%s", target, name);
}

const char *ability_display_effect(const ability_type *ability)
{
    return ability && ability->effect
        ? ability_field(ability, "effect", b_text + ability->effect) : NULL;
}

const char *ability_display_lore(const ability_type *ability)
{
    return ability && ability->text
        ? ability_field(ability, "lore", b_text + ability->text) : NULL;
}

const char *ability_broken_oath_text(const ability_type *ability, int oath_id, bool dead)
{
    return dead ? ability_field(ability, "death", oath_death_message(oath_id))
                : ability_field(ability, "broken", oath_permanent_message(oath_id));
}

const char *item_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[item_language_index].code;
}

void item_set_language(const char *code)
{
    size_t next = find_language_index(code);
    if (next == item_language_index) return;
    item_language_index = next;
#ifdef USE_SDL
    sdl_ui_language_changed();
#endif
}

static void clear_items(ui_catalogue *catalogue)
{
    free(catalogue->item_names.entries);
    free(catalogue->item_descriptions.entries);
    catalogue->item_names = (ui_catalogue_index){0};
    catalogue->item_descriptions = (ui_catalogue_index){0};
    cJSON_Delete(catalogue->items);
    catalogue->items = NULL;
}

const char *item_translation(const char *key, bool description)
{
    ui_catalogue *catalogue = catalogue_for(item_language_index);
    if (!catalogue || !key) return NULL;
    if (!catalogue->items_attempted) {
        const char *code = item_language();
        catalogue->items_attempted = true;
        const cJSON *items = catalogue->items = read_catalogue("items", code);
        if (!index_catalogue(&catalogue->item_names,
                cJSON_GetObjectItemCaseSensitive(items, "names"), code, PLAIN_TEXT)
            || !index_catalogue(&catalogue->item_descriptions,
                cJSON_GetObjectItemCaseSensitive(items, "descriptions"), code, PLAIN_TEXT)) {
            clear_items(catalogue);
            log_warn("Could not load item translations for locale '%s'", code);
        }
    }
    const char *text = find_text(description ? &catalogue->item_descriptions
                                            : &catalogue->item_names, key);
    return text != key ? text : NULL;
}

/* K, A, E and F use the serials from the source templates. M selects
 * minimum lore. G overrides only entries changed by Generic Fantasy. */
const char *item_entry(const char *prefix, int id, bool description)
{
    if (!item_language_index) return NULL;
    char key[24];
    strnfmt(key, sizeof(key), "G%s%d", prefix, id);
    if (op_ptr && op_ptr->opt[OPT_generic]) {
        const char *alternate = item_translation(key, description);
        if (alternate) return alternate;
    }
    return item_translation(key + 1, description);
}

const char *item_text(const char *english)
{
    const char *text = item_translation(english, false);
    return text ? text : english;
}

static const char *catalogue_text(size_t index, const char *english)
{
    if (!english || !*english) return english;
    const ui_catalogue *catalogue = load_catalogue(index);
    if (!catalogue) return english;
    const char *text = find_text(&catalogue->strings, english);
    return text == english ? find_text(&catalogue->messages, english) : text;
}

const char *ui_text(const char *english)
{
    return catalogue_text(language_index, english);
}

const char *ability_text(const char *english)
{
    return catalogue_text(active_ability_language(), english);
}

const char *ui_message_text(const char *english)
{
    if (!english || !*english) return english;
    const ui_catalogue *catalogue = load_catalogue(language_index);
    return catalogue ? find_text(&catalogue->messages, english) : english;
}

void ui_language_cleanup(void)
{
    if (!catalogues) return;
    size_t count;
    tutorial_available_locales(&count);
    for (size_t i = 1; i < count; ++i) {
        clear_catalogue(&catalogues[i]);
        clear_items(&catalogues[i]);
        free(catalogues[i].monsters.entries);
        cJSON_Delete(catalogues[i].monsters.document);
        free(catalogues[i].abilities.entries);
        cJSON_Delete(catalogues[i].abilities.document);
    }
    free(catalogues);
    catalogues = NULL;
}
