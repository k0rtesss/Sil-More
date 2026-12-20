#include "angband.h"
#include "ui/ui-language.h"
#include "cJSON.h"
#include "externs.h"
#include "fs/path.h"
#include "log/log.h"
#include "object/object-desc.h"
#include "support/utf8.h"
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

/* Explicit roles for individual substitutions in a translated phrase.
 * Romanian also marks personal names that act as direct objects. */
typedef struct item_case_rule {
    const char *format;
    const cJSON *fields;
} item_case_rule;

typedef struct ui_catalogue {
    cJSON *document;
    ui_catalogue_index strings;
    ui_catalogue_index messages;
    ui_catalogue_index effects;
    ui_catalogue_index narrative;
    ui_catalogue_index emberfall;
    ui_catalogue_index hint_terms;
    item_case_rule *item_cases;
    size_t item_case_count;
    bool attempted;
    serial_catalogue monsters;
    serial_catalogue characters;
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
static size_t log_language_index = SIZE_MAX;
static size_t monster_language_index;
static size_t character_language_index;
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

static bool matching_format(const char *source, const char *translation,
    const char *code)
{
    while (true) {
        source = strchr(source, '%');
        translation = strchr(translation, '%');
        if (!source || !translation) return !source && !translation;
        size_t len = format_token_length(source);
        /* Turkish writes %75. The literal percent may precede the same
         * number, including a fixed-precision roll. Preserve every field. */
        if (streq(code, "tr") && len > 1 && strchr("df", source[len - 1])
            && !strncmp(source + len, "%%", 2)
            && !strncmp(translation, "%%", 2)
            && !strncmp(source, translation + 2, len)) {
            source += len + 2;
            translation += len + 2;
            continue;
        }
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
        || streq(source, "Succeed at a skill check with a success chance of 10% or less.")
        || streq(source, "melting ice: grounded -2 attack and -2 Evasion; 20% break chance; may become deep water away from ground; cold reinforces it")
        || streq(source, "The Open anyway percentage is only the chance to pick the lock. If the lock is picked, the trap triggers with 100% certainty, then the chest opens.")
        || streq(source, "Slippery footing gives grounded creatures -2 attack and -2 Evasion. Movement costs normally. Each grounded entry or later turn on this ice has a 20% chance to break it into water. Flying monsters and successful leaps avoid breaking it. Near dry ground it becomes shallow water; deep water is possible only with water or ice on all eight neighboring squares, at least two tiles from ground. Deep water prevents attacks and costs four times normal movement energy. Fire also melts this ice; cold reinforces it into solid ice.")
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
            && (format == PLAIN_TEXT || matching_format(entry->string, entry->valuestring, code)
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
    free(catalogue->effects.entries);
    free(catalogue->narrative.entries);
    free(catalogue->emberfall.entries);
    free(catalogue->hint_terms.entries);
    free(catalogue->item_cases);
    catalogue->item_cases = NULL;
    catalogue->item_case_count = 0;
    catalogue->strings = (ui_catalogue_index){0};
    catalogue->messages = (ui_catalogue_index){0};
    catalogue->effects = (ui_catalogue_index){0};
    catalogue->narrative = (ui_catalogue_index){0};
    catalogue->emberfall = (ui_catalogue_index){0};
    catalogue->hint_terms = (ui_catalogue_index){0};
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

static void index_optional(ui_catalogue_index *index, const cJSON *document,
    const char *group, const char *code, catalogue_format format)
{
    const cJSON *entries = cJSON_GetObjectItemCaseSensitive(document, group);
    if (entries && !index_catalogue(index, entries, code, format)) {
        free(index->entries);
        *index = (ui_catalogue_index){0};
        log_warn("Could not load %s translations for locale '%s'", group, code);
    }
}

static size_t active_log_language(void);
static const char *lookup_text(const ui_catalogue_index *index, const char *english);

/* Bind case hints only to validated templates in the same setting.
 * Alternate dialogue can use a different verb or quote the item label. */
static void index_item_cases(ui_catalogue *catalogue)
{
    const cJSON *rules[] = {
        cJSON_GetObjectItemCaseSensitive(catalogue->document, "item_cases"),
        cJSON_GetObjectItemCaseSensitive(catalogue->document, "emberfall_item_cases"),
        cJSON_GetObjectItemCaseSensitive(catalogue->document, "string_item_cases"),
    };
    const ui_catalogue_index *messages[] = {
        &catalogue->messages, &catalogue->emberfall, &catalogue->strings
    };
    size_t count = 0;
    for (size_t i = 0; i < N_ELEMENTS(rules); ++i)
        if (cJSON_IsObject(rules[i])) count += (size_t)cJSON_GetArraySize(rules[i]);
    if (!count) return;
    catalogue->item_cases = calloc(count, sizeof(*catalogue->item_cases));
    if (!catalogue->item_cases) return;
    for (size_t i = 0; i < N_ELEMENTS(rules); ++i) {
        if (!cJSON_IsObject(rules[i])) continue;
        const cJSON *rule;
        cJSON_ArrayForEach(rule, rules[i]) {
            if (!cJSON_IsArray(rule) || !rule->string) continue;
            cptr fmt = lookup_text(messages[i], rule->string);
            if (!fmt) continue;
            catalogue->item_cases[catalogue->item_case_count++] = (item_case_rule){ fmt, rule };
        }
    }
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
    } else {
        /* Effect percentages are literal. Scenes can contain printf templates
         * too, so validate those against the selected world's source. */
        index_optional(&catalogue->effects, document, "effects", code, PLAIN_TEXT);
        index_optional(&catalogue->narrative, document, "narrative", code, UI_FORMAT);
        index_optional(&catalogue->emberfall, document, "emberfall", code, UI_FORMAT);
        index_optional(&catalogue->hint_terms, document, "hint_terms", code, PLAIN_TEXT);
        index_item_cases(catalogue);
    }
    return catalogue;
}

static const char *lookup_text(const ui_catalogue_index *index, const char *english)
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
    return NULL;
}

static const char *find_text(const ui_catalogue_index *index, const char *english)
{
    const char *value = lookup_text(index, english);
    return value ? value : english;
}

bool language_is_east_slavic(const char *code)
{
    return streq(code, "ru") || streq(code, "uk");
}

bool language_is_west_slavic(const char *code)
{
    return streq(code, "cs") || streq(code, "pl");
}

bool language_uses_nordic_articles(const char *code)
{
    return streq(code, "da") || streq(code, "nb") || streq(code, "sv");
}

bool language_is_cyrillic(const char *code)
{
    return language_is_east_slavic(code) || streq(code, "bg");
}

bool language_is_cjk(const char *code)
{
    return streq(code, "ja") || streq(code, "ko") || streq(code, "zh");
}

/* Item properties and monster recall assemble prose from coloured fragments.
 * The UI controls their punctuation, independently of the name catalogue. */
bool ui_uses_ideographic_punctuation(void)
{
    const char *code = ui_language();
    return streq(code, "ja") || streq(code, "zh");
}

/* Directions use the keypad layout. Literal keycaps such as N and E
 * are separate, even when the localized compass uses another alphabet. */
const char *ui_compass_label(int dir)
{
    static const char *const names[] = {
        "", "Southwest", "South", "Southeast", "West", "",
        "East", "Northwest", "North", "Northeast"
    };
    static const char *const short_names[] = {
        "", "SW", "S", "SE", "W", "", "E", "NW", "N", "NE"
    };
    if (dir < 1 || dir > 9 || dir == 5) return "";
    /* Localize compass labels independently of literal key names (WASD). */
    return language_is_cjk(ui_language()) || language_is_cyrillic(ui_language())
        || streq(ui_language(), "it") || language_is_west_slavic(ui_language())
        || language_uses_nordic_articles(ui_language())
        || streq(ui_language(), "nl") || streq(ui_language(), "pt") || streq(ui_language(), "ro")
        || streq(ui_language(), "fi") || streq(ui_language(), "hu") || streq(ui_language(), "tr")
        ? ui_text(names[dir]) : short_names[dir];
}

const char *ui_sentence_end(void)
{
    return ui_uses_ideographic_punctuation() ? "。  " : ".  ";
}

/* Separates independently translated labels and values. */
const char *ui_label_separator(void)
{
    return streq(ui_language(), "fr") ? " : " : ": ";
}

/* Romanian links a quantity to the following noun with "de" from
 * twenty onwards, except when the final two digits are 01 through 19. */
bool language_count_needs_de(const char *code, int count)
{
    return streq(code, "ro") && count >= 20
        && (count % 100 == 0 || count % 100 >= 20);
}

int language_count_form(const char *code, int count)
{
    if (count == 1) return 0;
    if (language_count_needs_de(code, count)) return 2;
    if (streq(code, "cs")) return count >= 2 && count <= 4 ? 1 : 2;
    if (language_is_east_slavic(code) || streq(code, "pl")) {
        int last = count % 10, last_two = count % 100;
        if (last == 1 && last_two != 11 && !streq(code, "pl")) return 0;
        if (last >= 2 && last <= 4 && (last_two < 12 || last_two > 14)) return 1;
        return 2;
    }
    return 1;
}

const char *ui_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[language_index].code;
}

void ui_grouped_number(char *out, size_t size, int value)
{
    char digits[32];
    comma_number(digits, value);
    if (streq(ui_language(), "da") || streq(ui_language(), "nl") || streq(ui_language(), "ro")
        || streq(ui_language(), "tr")) {
        for (char *p = digits; *p; ++p)
            if (*p == ',') *p = '.';
    } else if (streq(ui_language(), "nb") || streq(ui_language(), "sv")
            || streq(ui_language(), "hu")) {
        for (char *p = digits; *p; ++p)
            if (*p == ',') *p = ' ';
    }
    SDL_strlcpy(out, digits, size);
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

/* Every selectable translation ships the content catalogues and inline
 * help. English and unknown codes keep the original English formatting. */
bool language_has_full_translation(const char *code)
{
    return find_language_index(code) != 0;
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

const char *character_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[character_language_index].code;
}

void character_set_language(const char *code)
{
    size_t next = find_language_index(code);
    if (next == character_language_index) return;
    character_language_index = next;
#ifdef USE_SDL
    sdl_ui_language_changed();
#endif
}

static bool character_exists(int id)
{
    return z_info && c_info && c_name && id >= 0 && id < z_info->c_max;
}

static const char *character_field(int id, const char *field)
{
    if (!character_language_index || !character_exists(id)) return NULL;
    ui_catalogue *catalogue = catalogue_for(character_language_index);
    if (!catalogue) return NULL;
    serial_catalogue *characters = &catalogue->characters;
    if (!characters->attempted)
        load_serials(characters, "characters", character_language(), z_info->c_max);
    if ((size_t)id >= characters->count) return NULL;
    const cJSON *entry = characters->entries[id];
    if (op_ptr && op_ptr->opt[OPT_generic])
        entry = cJSON_GetObjectItemCaseSensitive(entry, "emberfall");
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(entry, field);
    return cJSON_IsString(value) && value->valuestring[0] ? value->valuestring : NULL;
}

const char *character_display_name(int id, const char *saved_name)
{
    if (!character_exists(id)) return saved_name ? saved_name : "";
    const char *canonical = c_name + c_info[id].name;
    if (saved_name && !streq(saved_name, canonical)) return saved_name;
    const char *name = character_field(id, "name");
    return name ? name : lore_text(canonical);
}

/* Only the forge's default "of <hero>" is a template. Keep the saved suffix
 * in its original form so changing languages never renames an artefact. */
bool character_forged_name(char *out, size_t size, const char *stored)
{
    return character_forged_name_for(out, size, stored, p_ptr ? p_ptr->pcharacter : -1,
        p_ptr && op_ptr ? op_ptr->full_name : NULL);
}

bool character_forged_name_for(char *out, size_t size, const char *stored,
    int id, const char *saved_name)
{
    if (saved_name && *saved_name && language_has_full_translation(item_language())
        && prefix(stored, "of ") && streq(stored + 3, saved_name))
    {
        cptr display = character_display_name(id, saved_name);
        /* These possessives attach to the displayed name, including a
         * custom name. The stored English owner remains unchanged. */
        cptr particle = streq(item_language(), "ja") ? "の"
            : streq(item_language(), "ko") ? "의"
            : streq(item_language(), "zh") ? "之" : NULL;
        if (particle)
        {
            strnfmt(out, size, "%s%s", display, particle);
            return true;
        }
        if (streq(item_language(), "hu"))
        {
            /* Only a known hero can safely be matched again as an owner
             * in prose. Preserve custom and foreign names as labels. */
            if (streq(character_language(), "hu") && character_exists(id)
                && streq(saved_name, c_name + c_info[id].name))
            {
                SDL_utf8strlcpy(out, display, size);
                return true;
            }
            strnfmt(out, size, "(%s)", display);
            return false;
        }
        if (streq(item_language(), "bg") || streq(item_language(), "es")
            || streq(item_language(), "pt"))
        {
            strnfmt(out, size, "%s %s", streq(item_language(), "bg") ? "на" : "de",
                display);
            return false;
        }
        if (character_exists(id) && streq(saved_name, c_name + c_info[id].name)
            && streq(character_language(), item_language()))
        {
            const char *owner = character_field(id, "genitive");
            if (owner)
            {
                SDL_utf8strlcpy(out, owner, size);
                return streq(item_language(), "da") || streq(item_language(), "de")
                    || streq(item_language(), "nb") || streq(item_language(), "fi")
                    || streq(item_language(), "sv") || streq(item_language(), "tr");
            }
        }
        /* There is no reliable declension for a custom character name. */
        strnfmt(out, size, "«%s»", display);
        return false;
    }
    SDL_utf8strlcpy(out, stored, size);
    return false;
}

void character_format_title(char *out, size_t size, int id, const char *saved_name)
{
    if (!character_exists(id)) {
        SDL_strlcpy(out, saved_name ? saved_name : "", size);
        return;
    }
    const char *name = c_name + c_info[id].name;
    const char *title = character_field(id, "title");
    if (title) {
        if (!saved_name || streq(saved_name, name)) {
            SDL_utf8strlcpy(out, title, size);
            return;
        }
        /* A renamed hero keeps the translated epithet, which can come
         * before the name. Never interpret a player's name as a format. */
        cptr original = character_field(id, "name");
        cptr at = original ? strstr(title, original) : NULL;
        if (at && !strstr(at + strlen(original), original)) {
            strnfmt(out, size, "%.*s%s%s", (int)(at - title), title,
                saved_name, at + strlen(original));
            return;
        }
    }
    const char *suffix = c_name + c_info[id].alt_name;
    char english[256];
    strnfmt(english, sizeof(english), "%s%s", saved_name ? saved_name : name,
        streq(name, suffix) ? "" : suffix);
    SDL_strlcpy(out, lore_text(english), size);
}

const char *character_display_welcome(int id)
{
    const char *text = character_field(id, "welcome");
    if (text) return text;
    return character_exists(id) ? lore_text(c_name + c_info[id].start_string) : "";
}

const char *character_display_description(int id)
{
    const char *text = character_field(id, "description");
    if (text) return text;
    return character_exists(id) && c_text ? lore_text(c_text + c_info[id].text) : "";
}

const char *character_display_history(void)
{
    if (!p_ptr || !p_ptr->history[0]) return "";
    int id = p_ptr->pcharacter;
    /* Birth stores a bounded copy of the English text. Recognize that copy
     * even if it was truncated, but leave custom and legacy histories alone. */
    if (character_exists(id) && c_text
        && !strncmp(p_ptr->history, c_text + c_info[id].text,
            sizeof(p_ptr->history) - 1))
        return character_display_description(id);
    return p_ptr->history;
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
        /* Only the display name and compact description can be shared.
         * Inflections always belong to the visible name in this setting. */
        if (replacement || streq(field, "description")
            || (!streq(field, "name") && !streq(field, "minimum")
                && cJSON_GetObjectItemCaseSensitive(alternate, "name")))
            value = replacement;
    }
    return cJSON_IsString(value) && value->valuestring[0] ? value->valuestring : NULL;
}

const char *monster_display_name(int r_idx)
{
    const char *name = monster_field(r_idx, "name");
    return name ? name : lore_text(r_name + r_info[r_idx].name);
}

/* Use only for a visible Romanian name. Ordinary nouns carry their
 * gender on the article. An alternate character may replace a named
 * character of a different gender without changing the race flags. */
bool romanian_monster_feminine(int r_idx)
{
    const char *article = monster_field(r_idx, "indefinite");
    if (article && prefix(article, "o ")) return true;
    if (article && prefix(article, "un ")) return false;
    const char *gender = monster_field(r_idx, "gender");
    if (gender) return streq(gender, "f");
    return (r_info[r_idx].flags1 & RF1_FEMALE) != 0;
}

/* The same action can take different cases in different languages.
 * For example, "under" takes the dative in German and the instrumental
 * in Czech and Polish. Request only forms the current catalogue supplies. */
static const char *monster_case(int r_idx, int flags)
{
    /* Hungarian uses an uninflected noun before postpositions like
     * "alatt" (under) and "mellett" (beside). A companion instead
     * takes the instrumental, e.g. "helyet cserélsz az orkkal". */
    if ((flags & MDESC_DATIVE) && (flags & MDESC_INSTRUMENTAL)
        && streq(monster_language(), "hu")) return NULL;
    if (flags && streq(monster_language(), "fi")) {
        if (flags & MDESC_PARTITIVE) return monster_field(r_idx, "partitive");
        if (flags & MDESC_ILLATIVE) return monster_field(r_idx, "illative");
        /* A total object such as the victim of a killing blow takes
         * the genitive form of the singular name. */
        if (flags & MDESC_OBJE) return monster_field(r_idx, "genitive");
    }
    if (flags & MDESC_GENITIVE) {
        const char *name = monster_field(r_idx, "genitive");
        if (name) return name;
    }
    if (flags & MDESC_INSTRUMENTAL) {
        const char *name = monster_field(r_idx, "instrumental");
        if (name) return name;
    }
    if (flags & MDESC_DATIVE) {
        const char *name = monster_field(r_idx, "dative");
        if (name) return name;
    }
    return (flags & MDESC_OBJE) ? monster_field(r_idx, "accusative") : NULL;
}

/* Interface prose follows the UI even if the log is in another language. */
const char *monster_ui_case_name(int r_idx, int case_flags)
{
    if (streq(monster_language(), ui_language())) {
        const char *target = monster_case(r_idx, case_flags);
        if (target) return target;
        if ((language_uses_nordic_articles(ui_language()) || streq(ui_language(), "nl")
                || streq(ui_language(), "ro"))
            && !(r_info[r_idx].flags1 & RF1_UNIQUE)) {
            const char *phrase = monster_field(r_idx,
                (case_flags & MDESC_IND2) ? "indefinite" : "definite");
            if (phrase) return phrase;
        }
    }
    return monster_display_name(r_idx);
}

const char *monster_ui_object_name(int r_idx)
{
    return monster_ui_case_name(r_idx, MDESC_OBJE);
}

/* A label such as "Wolf" can have different forms in running text.
 * Only use these when the sentence and monster name share a language.
 * The ordinary display name is still used for lists and mixed settings. */
const char *monster_log_name(int r_idx, bool indefinite, int case_flags)
{
    if (streq(monster_language(), log_language()))
    {
        /* A Bulgarian object can carry the short definite article. An
         * explicit request for an indefinite name still omits the article. */
        bool common = !(r_info[r_idx].flags1 & RF1_UNIQUE);
        if (common && indefinite) {
            const char *bare = monster_field(r_idx, "indefinite");
            if (bare) return bare;
        }
        const char *target = monster_case(r_idx, case_flags);
        if (target) return target;
        if (common && !indefinite) {
            const char *phrase = monster_field(r_idx, "definite");
            if (phrase) return phrase;
        }
    }
    return monster_display_name(r_idx);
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
    cptr source = dead ? oath_death_message(oath_id) : oath_permanent_message(oath_id);
    /* The event, journal and ability panel describe the same consequence.
     * Prefer its story translation, including the selected world's wording.
     * Older ability packs also have a standalone copy for the original story. */
    cptr story = ability_story_text(source);
    if (story != source || !ability || (op_ptr && op_ptr->opt[OPT_generic]))
        return story;
    return ability_field(ability, dead ? "death" : "broken", source);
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

static const ui_catalogue *item_catalogue(void)
{
    ui_catalogue *catalogue = catalogue_for(item_language_index);
    if (!catalogue) return NULL;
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
    return catalogue;
}

const char *item_translation(const char *key, bool description)
{
    const ui_catalogue *catalogue = item_catalogue();
    if (!catalogue || !key) return NULL;
    return lookup_text(description ? &catalogue->item_descriptions
                                   : &catalogue->item_names, key);
}

/* K, A, E and F use the serials from the source templates. P gives the
 * Romanian possessive article or Turkish possessed noun. M selects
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

/* Preserve proper nouns at the start of phrases such as the Finnish
 * "Fëanorin lamppu", even after a number or another owner's name. */
void item_lowercase_initial(char *name, size_t size)
{
    const ui_catalogue *catalogue = catalogue_for(item_language_index);
    if (catalogue && catalogue->items) {
        const cJSON *words = cJSON_GetObjectItemCaseSensitive(catalogue->items, "proper_initials");
        const cJSON *word;
        size_t length = strcspn(name, " ");
        cJSON_ArrayForEach(word, words) {
            if (cJSON_IsString(word) && strlen(word->valuestring) == length
                && !strncmp(name, word->valuestring, length)) return;
        }
    }
    if (streq(item_language(), "tr"))
        utf8_turkish_initial_case(name, size, false);
    else
        utf8_initial_case(name, false);
}

/* Use the visible noun, never an unidentified item's hidden kind. In
 * Spanish the first adjective can change the article ("un hacha" but
 * "una gran hacha"). Counted stacks don't match a singular heading. */
static const cJSON *item_article_in(const char *name, const char *table)
{
    const ui_catalogue *catalogue = catalogue_for(item_language_index);
    if (!catalogue || !catalogue->items || !name || !*name) return NULL;
    const cJSON *articles = cJSON_GetObjectItemCaseSensitive(catalogue->items, table);
    const cJSON *entry;
    cJSON_ArrayForEach(entry, articles) {
        if (!entry->string || !cJSON_IsString(entry)) continue;
        size_t len = strlen(entry->string);
        if (strncmp(name, entry->string, len) || (name[len] && name[len] != ' '))
            continue;
        return entry;
    }
    return NULL;
}

static const cJSON *item_article_entry(const char *name)
{
    return item_article_in(name, "sentence_articles");
}

/* The catalogue records the indefinite accusative used for picking up
 * items. That distinguishes all three German genders. A two-word entry
 * is an adjective followed by its noun. Owner names, affixes, quantities
 * and inscriptions are not part of this declension. */
enum german_case { GERMAN_NOM, GERMAN_ACC, GERMAN_DAT };

static bool german_item_phrase(char *out, size_t size, const char *name,
    const cJSON *entry, const char *article, enum german_case grammatical_case,
    bool definite)
{
    const char *space = strchr(entry->string, ' ');
    if (strlen(name) + strlen(article) + 3 > size) return false;
    if (!space) {
        strnfmt(out, size, "%s %s", article, name);
        return true;
    }

    size_t stem = (size_t)(space - entry->string);
    if (stem < 3) return false;
    size_t ending = space[-1] == 'e' ? 1 : 2;
    if (name[stem - ending] != 'e') return false;
    bool weak = grammatical_case == GERMAN_DAT
        || (grammatical_case == GERMAN_ACC && streq(entry->valuestring, "einen"));
    const char *suffix = weak ? "en" : definite ? "e" : NULL;
    if (suffix)
        strnfmt(out, size, "%s %.*s%s%s", article, (int)(stem - ending),
            name, suffix, name + stem);
    else
        strnfmt(out, size, "%s %s", article, name);
    utf8_initial_case(out + strlen(article) + 1, false);
    return true;
}

/* Match a complete literal word directly before an item field. This
 * keeps matching text in player names and notes out of the grammar.
 * The masculine forms used in the templates distinguish the cases. */
static size_t german_log_article(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    static const struct {
        cptr forms[3]; /* masculine, feminine, neuter */
        enum german_case grammatical_case;
        bool definite;
    } table[] = {
        { { "der", "die", "das" }, GERMAN_NOM, true },
        { { "den", "die", "das" }, GERMAN_ACC, true },
        { { "dem", "der", "dem" }, GERMAN_DAT, true },
        { { "dein", "deine", "dein" }, GERMAN_NOM, false },
        { { "deinen", "deine", "dein" }, GERMAN_ACC, false },
        { { "deinem", "deiner", "deinem" }, GERMAN_DAT, false },
        { { "einen", "eine", "ein" }, GERMAN_ACC, false },
    };
    if (field == fmt || field[-1] != ' ' || !*noun) return 0;
    cptr start = field - 1;
    while (start > fmt && start[-1] != ' ' && start[-1] != '\n') --start;
    size_t len = (size_t)(field - start);
    if (len == 4 && !SDL_strncasecmp(start, "von ", 4)
        && prefix(noun, "dem ") && streq(monster_language(), "de")
        && strlen(noun) < size) {
        strnfmt(out, size, "%s %s", *start == 'V' ? "Vom" : "vom", noun + 4);
        return len;
    }
    if (!streq(item_language(), "de")) return 0;
    for (size_t i = 0; i < N_ELEMENTS(table); ++i) {
        cptr key = table[i].forms[0];
        if (strlen(key) + 1 != len || SDL_strncasecmp(start, key, len - 1))
            continue;
        const cJSON *entry = item_article_entry(noun);
        if (!entry) {
            /* A number or an owner ("Amrods Langschwert") already
             * determines the noun. Do not add a second determiner. */
            cptr tail = strchr(noun, ' ');
            if (!tail || strlen(noun) >= size
                || ((*noun < '0' || *noun > '9') && !item_article_entry(tail + 1)))
                return 0;
            SDL_strlcpy(out, noun, size);
            return len;
        }
        int gender = streq(entry->valuestring, "einen") ? 0
            : streq(entry->valuestring, "eine") ? 1 : 2;
        if (!german_item_phrase(out, size, noun, entry, table[i].forms[gender],
                table[i].grammatical_case, table[i].definite))
            return 0;
        if (*start >= 'A' && *start <= 'Z') utf8_initial_case(out, true);
        return len;
    }
    return 0;
}

/* Only the literal preceding the field can be an article or preposition.
 * A matching word supplied as a previous argument may be a player's name. */
static bool literal_before_field(cptr fmt, cptr field, cptr literal)
{
    size_t len = strlen(literal);
    if ((size_t)(field - fmt) < len) return false;
    cptr start = field - len;
    return (start == fmt || SDL_isspace((unsigned char)start[-1]))
        && !SDL_strncasecmp(start, literal, len);
}

/* The noun itself chooses the article: l'arciere, lo spettro, la spia.
 * Join it to a preceding preposition without touching the rest of the name. */
static size_t italian_log_article(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    enum { IL, LO, LA, ELIDED, PLURAL_I, PLURAL_GLI, PLURAL_LE };
    static const char *const articles[] = { "il ", "lo ", "la ", "l’", "i ", "gli ", "le " };
    static const struct {
        cptr before;
        cptr joined[N_ELEMENTS(articles)];
    } preps[] = {
        { "di ", { "del ", "dello ", "della ", "dell’", "dei ", "degli ", "delle " } },
        { "a ",  { "al ", "allo ", "alla ", "all’", "ai ", "agli ", "alle " } },
        { "da ", { "dal ", "dallo ", "dalla ", "dall’", "dai ", "dagli ", "dalle " } },
        { "in ", { "nel ", "nello ", "nella ", "nell’", "nei ", "negli ", "nelle " } },
        { "su ", { "sul ", "sullo ", "sulla ", "sull’", "sui ", "sugli ", "sulle " } },
    };
    if (field == fmt || field[-1] != ' ' || !*noun) return 0;
    if (streq(monster_language(), "it") || streq(item_language(), "it")) {
        for (size_t j = 0; j < N_ELEMENTS(articles); ++j) {
            if (!prefix(noun, articles[j])) continue;
            cptr tail = noun + strlen(articles[j]);
            for (size_t i = 0; i < N_ELEMENTS(preps); ++i) {
                if (!literal_before_field(fmt, field, preps[i].before)) continue;
                size_t len = strlen(preps[i].before);
                if (strlen(preps[i].joined[j]) + strlen(tail) >= size) return 0;
                strnfmt(out, size, "%s%s", preps[i].joined[j], tail);
                if (SDL_isupper((unsigned char)*(field - len))) utf8_initial_case(out, true);
                return len;
            }
            return 0;
        }
    }

    if (!streq(item_language(), "it")) return 0;
    /* A possessive takes il/la even before a vowel. Use the actual plural
     * when addressing a stack: un paio / le paia, un uovo / le uova. */
    static const struct {
        cptr masculine;
        cptr feminine;
        bool plural;
    } possessives[] = {
        { "il tuo ", "la tua ", false },
        { "il tuo ultimo ", "la tua ultima ", false },
        { "del tuo ", "della tua ", false },
        { "sul tuo ", "sulla tua ", false },
        { "nel tuo ", "nella tua ", false },
        { "i tuoi ", "le tue ", true },
        { "uno dei tuoi ", "una delle tue ", true },
        { "dei tuoi ", "delle tue ", true },
    };
    cptr determiner = NULL;
    size_t back = 0;
    for (size_t i = 0; i < N_ELEMENTS(possessives); ++i) {
        if (!literal_before_field(fmt, field, possessives[i].masculine)) continue;
        const cJSON *entry = possessives[i].plural
            ? item_article_in(noun, "plural_articles") : item_article_entry(noun);
        if (!entry) return 0;
        cptr word = entry->valuestring;
        bool female = streq(word, "una") || streq(word, "un’") || streq(word, "le");
        determiner = female ? possessives[i].feminine : possessives[i].masculine;
        back = strlen(possessives[i].masculine);
        break;
    }
    if (!determiner) {
        /* Bare weapon names take il, lo, la or l’. An articulated
         * preposition in the translated template changes with it. */
        for (size_t i = 0; i <= N_ELEMENTS(preps); ++i) {
            cptr key = i ? preps[i - 1].joined[IL] : articles[IL];
            if (!literal_before_field(fmt, field, key)) continue;
            back = strlen(key);
            /* An identification can name the whole stack. Its count
             * replaces the article ("di 3 pozioni", not "del 3 ..."). */
            size_t digits = strspn(noun, "0123456789");
            if (digits && noun[digits] == ' ') {
                determiner = i ? preps[i - 1].before : "";
                break;
            }
            const cJSON *entry = item_article_entry(noun);
            size_t j;
            if (entry)
                j = streq(entry->valuestring, "uno") ? LO
                    : streq(entry->valuestring, "una") ? LA
                    : streq(entry->valuestring, "un’") || strchr("AEIOU", *noun) ? ELIDED : IL;
            else {
                entry = item_article_in(noun, "plural_articles");
                if (!entry) return 0;
                j = streq(entry->valuestring, "le") ? PLURAL_LE
                    : streq(entry->valuestring, "gli") ? PLURAL_GLI : PLURAL_I;
            }
            determiner = i ? preps[i - 1].joined[j] : articles[j];
            break;
        }
    }
    if (!determiner || strlen(determiner) + strlen(noun) >= size) return 0;
    strnfmt(out, size, "%s%s", determiner, noun);
    item_lowercase_initial(out + strlen(determiner), size - strlen(determiner));
    if (SDL_isupper((unsigned char)*(field - back))) utf8_initial_case(out, true);
    return back;
}

/* In a Portuguese log a monster can supply its own article ("de" + "a
 * aranha" -> "da aranha"). A bare item instead takes the determiner from
 * the template ("seu" + "Espada" -> "sua espada"). Use only what is
 * visible, including the number of items, and leave inscriptions alone. */
static size_t portuguese_log_article(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    static const char *const articles[] = { "o ", "a ", "os ", "as " };
    static const struct {
        cptr before;
        cptr joined[4];
    } preps[] = {
        { "de ",  { "do ", "da ", "dos ", "das " } },
        { "em ",  { "no ", "na ", "nos ", "nas " } },
        { "a ",   { "ao ", "à ", "aos ", "às " } },
        { "por ", { "pelo ", "pela ", "pelos ", "pelas " } },
    };
    if (field == fmt || field[-1] != ' ' || !*noun) return 0;
    if (streq(monster_language(), "pt") || streq(item_language(), "pt")) {
        for (size_t j = 0; j < N_ELEMENTS(articles); ++j) {
            if (!prefix(noun, articles[j])) continue;
            cptr tail = noun + strlen(articles[j]);
            for (size_t i = 0; i < N_ELEMENTS(preps); ++i) {
                if (!literal_before_field(fmt, field, preps[i].before)) continue;
                size_t back = strlen(preps[i].before);
                if (strlen(preps[i].joined[j]) + strlen(tail) >= size) return 0;
                strnfmt(out, size, "%s%s", preps[i].joined[j], tail);
                if (SDL_isupper((unsigned char)*(field - back))) utf8_initial_case(out, true);
                return back;
            }
            return 0;
        }
    }

    if (!streq(item_language(), "pt")) return 0;
    /* A longer literal wins over its final word, e.g. "um dos seus". */
    static const struct {
        cptr singular, feminine, plural, feminine_plural, counted;
    } forms[] = {
        { "um dos seus ", "uma das suas ", "um dos seus ", "uma das suas ", NULL },
        { "seu último ", "sua última ", "seus últimos ", "suas últimas ", NULL },
        { "do seu ", "da sua ", "dos seus ", "das suas ", "de " },
        { "dos seus ", "das suas ", "dos seus ", "das suas ", "de " },
        { "seu ", "sua ", "seus ", "suas ", "" },
        { "seus ", "suas ", "seus ", "suas ", "" },
        { "do ", "da ", "dos ", "das ", "de " },
        { "no ", "na ", "nos ", "nas ", "em " },
        { "o ", "a ", "os ", "as ", "" },
        { "os ", "as ", "os ", "as ", "" },
    };
    for (size_t i = 0; i < N_ELEMENTS(forms); ++i) {
        if (!literal_before_field(fmt, field, forms[i].singular)) continue;
        cptr word = NULL;
        size_t digits = strspn(noun, "0123456789");
        if (digits && noun[digits] == ' ') {
            word = forms[i].counted;
        } else {
            const cJSON *entry = item_article_entry(noun);
            if (entry)
                word = streq(entry->valuestring, "uma") ? forms[i].feminine : forms[i].singular;
            else if ((entry = item_article_in(noun, "plural_articles")) != NULL)
                word = streq(entry->valuestring, "as") ? forms[i].feminine_plural : forms[i].plural;
        }
        if (!word || strlen(word) + strlen(noun) >= size) return 0;
        size_t back = strlen(forms[i].singular);
        strnfmt(out, size, "%s%s", word, noun);
        item_lowercase_initial(out + strlen(word), size - strlen(word));
        if (SDL_isupper((unsigned char)*(field - back))) utf8_initial_case(out, true);
        return back;
    }
    return 0;
}

/* Counted names already use the correct accusative ("2 strzały",
 * "5 strzał"). A negative statement takes the genitive even with two:
 * "Nie możesz podnieść 2 strzał". Reuse the plural of that same visible
 * name, without looking up the underlying object or changing its suffix. */
static bool polish_counted_genitive(char *name, size_t size, const ui_catalogue *catalogue)
{
    size_t digits = strspn(name, "0123456789");
    if (!digits || name[digits] != ' ') return false;
    char *noun = name + digits + 1;
    size_t length = strlen(noun), longest = 0;
    cptr replacement = NULL;
    for (size_t i = 0; i < catalogue->item_names.count; ++i) {
        cptr forms = catalogue->item_names.entries[i]->valuestring;
        cptr plural = strchr(forms, '|');
        if (!plural) continue;
        ++plural;
        cptr genitive = strchr(plural, '|');
        if (!genitive || !genitive[1]) continue;
        size_t bytes = (size_t)(genitive - plural);
        if (bytes <= longest || bytes > length || (noun[bytes] && noun[bytes] != ' ')
            || SDL_strncasecmp(noun, plural, bytes)) continue;
        longest = bytes;
        replacement = genitive + 1;
    }
    if (!replacement) return false;
    size_t bytes = strlen(replacement), tail = length - longest + 1;
    if (digits + 1 + bytes + tail > size) return false;
    memmove(noun + bytes, noun + longest, tail);
    memcpy(noun, replacement, bytes);
    item_lowercase_initial(noun, size - digits - 1);
    return true;
}

/* Match the complete visible noun, including any known adjective. The
 * appearance, owner's name, enchantments and inscription stay byte-for-byte
 * the same. Never infer the actual kind of an unidentified potion or ring. */
static const cJSON *item_noun_entry(cptr name, cptr table)
{
    const ui_catalogue *catalogue = item_catalogue();
    if (!catalogue || !catalogue->items || !name || !*name) return NULL;
    const cJSON *forms = cJSON_GetObjectItemCaseSensitive(catalogue->items, table);
    const cJSON *entry, *match = NULL;
    size_t longest = 0, bytes_available = strlen(name);
    cJSON_ArrayForEach(entry, forms) {
        if (!entry->string || !cJSON_IsString(entry)) continue;
        size_t len = strlen(entry->string);
        if (len <= longest || len > bytes_available || SDL_strncasecmp(name, entry->string, len)
            || (name[len] && name[len] != ' ')) continue;
        match = entry;
        longest = len;
    }
    return match;
}

const char *item_noun_gender(const char *name)
{
    const cJSON *entry = item_noun_entry(name, "genders");
    return entry ? entry->valuestring : NULL;
}

/* Romanian attaches the definite article to the noun. An immediately
 * following possessive loses its article ("inelul lui Barahir"), but an
 * intervening adjective keeps it ("sabia lungă a lui Amrod"). */
static bool romanian_item_phrase(char *name, size_t size, cptr form)
{
    bool subject = streq(form, "subject");
    bool definite = subject || streq(form, "definite");
    bool indefinite = streq(form, "indefinite");
    if (!definite && !indefinite && !streq(form, "bare")) return false;
    size_t digits = strspn(name, "0123456789");
    if (digits && name[digits] == ' ') return true;

    const cJSON *noun = item_noun_entry(name, "definite_forms");
    bool plural = !noun;
    if (plural) noun = item_noun_entry(name, "plural_definite_forms");
    if (!noun) return false;
    cptr tail = name + strlen(noun->string);
    if (indefinite && (prefix(tail, " „") || prefix(tail, " «"))) definite = true;
    cptr head = definite ? noun->valuestring : noun->string;
    cptr article = "";
    if (definite && !strchr(noun->string, ' ')) {
        static const char *const possessives[] = { " a ", " al ", " ai ", " ale " };
        for (size_t i = 0; i < N_ELEMENTS(possessives); ++i) {
            if (!prefix(tail, possessives[i])) continue;
            tail += strlen(possessives[i]) - 1;
            break;
        }
    } else if (indefinite && !definite && !plural) {
        const cJSON *entry = item_noun_entry(name, "sentence_articles");
        if (!entry || !streq(entry->string, noun->string)) return false;
        article = entry->valuestring;
    }

    size_t lead = *article ? strlen(article) + 1 : 0;
    size_t bytes = strlen(head), rest = strlen(tail) + 1;
    if (lead + bytes + rest > size) return false;
    memmove(name + lead + bytes, tail, rest);
    memcpy(name + lead, head, bytes);
    if (lead) {
        memcpy(name, article, lead - 1);
        name[lead - 1] = ' ';
    }
    if (!definite) item_lowercase_initial(name + lead, size - lead);
    if (subject) utf8_initial_case(name, true);
    return true;
}

/* Swedish and Bokmål mark the definite noun even after an adjective.
 * Their catalogues supply the entire possessive ("ditt svärd" and
 * "sverdet ditt"). A genitive already determines the noun.
 * Only inflect the visible base, leaving appearances and inscriptions alone. */
static bool nordic_item_phrase(char *name, size_t size, cptr form)
{
    bool swedish = streq(item_language(), "sv");
    bool explicit_forms = swedish || streq(item_language(), "nb");
    bool plural_only = prefix(form, "plural_");
    if (plural_only) form += strlen("plural_");
    bool subject = streq(form, "subject");
    bool definite = subject || streq(form, "definite");
    bool indefinite = streq(form, "indefinite");
    bool possessive = streq(form, "possessive");
    bool weak = streq(form, "weak");
    if (!definite && !indefinite && !possessive && !weak && !streq(form, "bare"))
        return false;

    size_t digits = strspn(name, "0123456789");
    if (digits && name[digits] == ' ') return true;

    /* Some words have identical singular and plural forms (sværd).
     * Prefer singular unless the message or original stack specifies more. */
    const cJSON *single = item_noun_entry(name, "sentence_articles");
    const cJSON *many = item_noun_entry(name, "plural_definite_forms");
    bool plural = many && (!single || strlen(many->string) > strlen(single->string)
        || (plural_only && strlen(many->string) == strlen(single->string)));
    const cJSON *entry = plural ? many : single;
    if (!entry) return false;
    size_t base = strlen(entry->string);
    bool genitive = plural ? !SDL_strcasecmp(entry->valuestring, entry->string)
        : streq(entry->valuestring, "-");
    cptr quote = swedish ? " ”" : streq(item_language(), "nb") ? " «" : " ‘";
    if (indefinite && prefix(name + base, quote)) definite = true;
    const cJSON *inflected = NULL;
    cptr article = "";
    if (genitive || definite) {
        inflected = plural ? many : item_noun_entry(name, "definite_forms");
    } else if (explicit_forms && possessive) {
        inflected = item_noun_entry(name, plural ? "plural_possessive_forms"
                                                 : "possessive_forms");
        if (!inflected) return false;
    } else if (explicit_forms && weak) {
        if (!plural) inflected = item_noun_entry(name, "weak_forms");
    } else if (possessive || weak) {
        if (!plural) inflected = item_noun_entry(name, "possessive_forms");
        if (!weak) article = plural ? "dine " : streq(entry->valuestring, "et") ? "dit " : "din ";
    } else if (indefinite && !plural) {
        article = streq(entry->valuestring, "ett") ? "ett "
            : streq(entry->valuestring, "et") ? "et " : "en ";
    }
    cptr head = inflected ? inflected->valuestring : entry->string;
    size_t lead = strlen(article), bytes = strlen(head), rest = strlen(name + base) + 1;
    if (lead + bytes + rest > size) return false;
    memmove(name + lead + bytes, name + base, rest);
    memcpy(name, article, lead);
    memcpy(name + lead, head, bytes);
    if (!inflected) item_lowercase_initial(name + lead, size - lead);
    if (subject) utf8_initial_case(name, true);
    return true;
}

/* Dutch neuter adjectives take -e after het or a possessive, but not
 * after een or geen. Use the visible name only. The rest of the label
 * (appearance, forge name, stats and inscription) is copied verbatim. */
static bool dutch_item_phrase(char *name, size_t size, cptr form)
{
    bool subject = streq(form, "subject");
    bool definite = subject || streq(form, "definite");
    bool indefinite = streq(form, "indefinite");
    bool possessive = streq(form, "possessive");
    if (!definite && !indefinite && !possessive && !streq(form, "bare")) return false;

    /* Counted names already have a determiner, including "2 paar ...".
     * A bare "paar" means exactly one pair. */
    size_t digits = strspn(name, "0123456789");
    if (digits && name[digits] == ' ') return true;
    const cJSON *entry = item_noun_entry(name, "definite_articles");
    bool plural = !entry;
    if (plural) entry = item_noun_entry(name, "plural_articles");
    if (!entry) return false;

    size_t base_len = strlen(entry->string);
    if (indefinite && prefix(name + base_len, " ‘")) definite = true;
    cptr article = definite ? entry->valuestring : indefinite && !plural ? "een" : "";
    size_t lead = *article ? strlen(article) + 1 : 0;
    const cJSON *adj = (definite || possessive) && !plural
        ? item_noun_entry(name, "definite_forms") : NULL;
    cptr replacement = adj ? adj->valuestring : entry->string;
    size_t bytes = strlen(replacement), tail = strlen(name + base_len) + 1;
    if (lead + bytes + tail > size) return false;
    memmove(name + lead + bytes, name + base_len, tail);
    memcpy(name + lead, replacement, bytes);
    item_lowercase_initial(name + lead, size - lead);
    if (lead) {
        memcpy(name, article, lead - 1);
        name[lead - 1] = ' ';
    }
    if (subject) utf8_initial_case(name, true);
    return true;
}

/* Finnish and Hungarian modifiers precede the noun. Only recognize an
 * authored affix or owner. Preserve custom labels and inscriptions. */
static size_t item_modifier_length(cptr text, bool *owner)
{
    const ui_catalogue *catalogue = item_catalogue();
    size_t longest = 0, available = strlen(text);
    *owner = false;
    /* A player-forged item can also begin with the current hero's
     * authored possessive, such as "Finrod Felagundin". */
    bool hu = streq(item_language(), "hu");
    if (p_ptr && op_ptr && (hu || streq(item_language(), "fi"))
        && streq(character_language(), item_language()) && character_exists(p_ptr->pcharacter)
        && streq(op_ptr->full_name, c_name + c_info[p_ptr->pcharacter].name)) {
        cptr hero = character_field(p_ptr->pcharacter, hu ? "name" : "genitive");
        if (hero && prefix(text, hero) && text[strlen(hero)] == ' ') {
            longest = strlen(hero);
            *owner = true;
        }
    }
    for (size_t i = 0; catalogue && i < catalogue->item_names.count; ++i) {
        const cJSON *entry = catalogue->item_names.entries[i];
        cptr key = entry->string;
        if (*key == 'G') ++key;
        if ((*key != 'E' && *key != 'A') || !suffix(entry->valuestring, " #")) continue;
        size_t length = strlen(entry->valuestring) - 2;
        if (length > longest && length < available
            && !SDL_strncasecmp(text, entry->valuestring, length + 1)) {
            *owner = *key == 'A';
            longest = length;
        }
    }
    return longest;
}

static bool finnish_item_phrase(char *name, size_t size, cptr form)
{
    /* A numbered stack already contains the partitive, e.g. 3 nuolta.
     * During stack construction only the modifiers still need agreement. */
    size_t digits = strspn(name, "0123456789");
    if (digits && name[digits] == ' ') return true;
    bool counted = streq(form, "counted");
    bool bare = streq(form, "nominative");
    bool partitive = counted || streq(form, "partitive");
    if (!bare && !partitive && !streq(form, "genitive")) return false;
    char result[1024] = "";
    cptr head = name;
    bool owner = false;
    /* The outer prefix can precede one inner modifier or an owner. */
    for (int i = 0; i <= 2; ++i) {
        const cJSON *base = counted ? NULL : item_noun_entry(head,
            partitive ? "partitive" : "genitive");
        if (base) {
            size_t offset = strlen(result);
            if (SDL_strlcat(result, bare ? base->string : base->valuestring,
                    sizeof(result)) >= sizeof(result)) return false;
            item_lowercase_initial(result + offset, sizeof(result) - offset);
            head += strlen(base->string);
            break;
        }
        bool proper = false;
        size_t length = i == 2 ? 0 : item_modifier_length(head, &proper);
        if (!length) {
            if (counted) break;
            return false;
        }
        const cJSON *adj = (bare || proper) ? NULL : item_noun_entry(head,
            partitive ? "partitive_prefixes" : "genitive_prefixes");
        if (i == 0) owner = proper;
        size_t offset = strlen(result);
        if (adj && strlen(adj->string) == length) {
            if (SDL_strlcat(result, adj->valuestring, sizeof(result)) >= sizeof(result))
                return false;
            item_lowercase_initial(result + offset, sizeof(result) - offset);
        } else {
            if (offset + length >= sizeof(result)) return false;
            SDL_strlcpy(result + offset, head, length + 1);
        }
        if (SDL_strlcat(result, " ", sizeof(result)) >= sizeof(result)) return false;
        head += length + 1;
    }
    if (SDL_strlcat(result, head, sizeof(result)) >= sizeof(result)
        || strlen(result) >= size) return false;
    if (!owner) item_lowercase_initial(result, sizeof(result));
    SDL_strlcpy(name, result, size);
    return true;
}

/* A quantity is pronounced before the item. 5, 50 and 500 begin with
 * "öt", but 10 and 100 start with "tíz" and "száz". Stack sizes fit
 * in a byte. A modifier such as "éles" also decides the article. */
static bool hungarian_vowel_start(cptr text)
{
    if (SDL_isdigit((unsigned char)*text))
        return *text == '5' || (*text == '1' && text[1] == ' ');
    if (prefix(text, "„")) text += strlen("„");
    cptr vowels = "aáeéiíoóöőuúüűAÁEÉIÍOÓÖŐUÚÜŰ";
    Uint32 first = SDL_StepUTF8(&text, NULL);
    while (*vowels)
        if (SDL_StepUTF8(&vowels, NULL) == first) return true;
    return false;
}

/* Case attaches to the visible head noun, before a name, appearance,
 * enchantment or inscription. Modifiers do not change case. */
static bool hungarian_item_phrase(char *name, size_t size, cptr form)
{
    if (streq(form, "possessive")) {
        const cJSON *entry = item_noun_entry(name, "possessive");
        if (!entry) return false;
        size_t len = strlen(entry->string), bytes = strlen(entry->valuestring);
        cptr tail = name + len;
        /* An appearance may follow an unidentified ring or amulet. */
        if ((*tail && !prefix(tail, " (")) || bytes + strlen(tail) >= size)
            return false;
        memmove(name + bytes, tail, strlen(tail) + 1);
        memcpy(name, entry->valuestring, bytes);
        return true;
    }
    bool bare = streq(form, "bare") || streq(form, "bare_accusative");
    bool subject = streq(form, "subject");
    bool accusative = streq(form, "accusative") || streq(form, "bare_accusative");
    bool instrumental = streq(form, "instrumental");
    if (!bare && !subject && !accusative && !instrumental && !streq(form, "nominative"))
        return false;

    size_t digits = strspn(name, "0123456789");
    cptr head = name + (digits && name[digits] == ' ' ? digits + 1 : 0);
    bool named = false;
    const cJSON *base = NULL;
    for (int i = 0; i <= 2; ++i) {
        base = item_noun_entry(head, instrumental ? "instrumental" : "accusative");
        if (base || i == 2) break;
        bool owner = false;
        size_t length = item_modifier_length(head, &owner);
        if (!length) return false;
        if (owner && !i) {
            /* "Azaghâl tőrét" needs no article. A weapon name such
             * as "az „Orcrist” hosszúkardot" still takes one. */
            named = true;
            if (head == name && !prefix(head, "„")) bare = true;
        }
        head += length + 1;
    }
    if (!base) return false;

    /* Some unmodified kinds also begin with a named possessor. */
    if (!bare && head == name) {
        const cJSON *words = cJSON_GetObjectItemCaseSensitive(item_catalogue()->items,
            "articleless");
        const cJSON *word;
        cJSON_ArrayForEach(word, words) {
            if (cJSON_IsString(word) && streq(base->string, word->valuestring)) {
                bare = true;
                break;
            }
        }
    }
    cptr article = bare ? "" : hungarian_vowel_start(name) ? "az " : "a ";
    cptr noun = (instrumental || accusative) ? base->valuestring : base->string;
    cptr tail = head + strlen(base->string);
    size_t offset = strlen(article), modifiers = (size_t)(head - name);
    size_t pos = offset + modifiers;
    char result[1024];
    if (pos + strlen(noun) + strlen(tail) >= MIN(size, sizeof(result)))
        return false;
    memcpy(result, article, offset);
    memcpy(result + offset, name, modifiers);
    SDL_strlcpy(result + pos, noun, sizeof(result) - pos);
    item_lowercase_initial(result + pos, sizeof(result) - pos);
    if (modifiers && !named)
        item_lowercase_initial(result + offset, sizeof(result) - offset);
    SDL_strlcat(result, tail, sizeof(result));
    if (subject) utf8_initial_case(result, true);
    SDL_strlcpy(name, result, size);
    return true;
}

bool item_inflect(char *name, size_t size, cptr language, cptr form)
{
    if (!name || !size || !*name || !form || !language
        || !streq(item_language(), language)) return false;
    if (streq(language, "fi")) return finnish_item_phrase(name, size, form);
    if (streq(language, "hu")) return hungarian_item_phrase(name, size, form);
    if (streq(language, "ro")) return romanian_item_phrase(name, size, form);
    if (language_uses_nordic_articles(language)) return nordic_item_phrase(name, size, form);
    if (streq(language, "nl")) return dutch_item_phrase(name, size, form);
    if (!language_is_west_slavic(language)) return false;

    if (SDL_isdigit((unsigned char)name[0])) {
        const ui_catalogue *catalogue = item_catalogue();
        return streq(language, "pl") && streq(form, "genitive") && catalogue
            && polish_counted_genitive(name, size, catalogue);
    }
    bool nominative = streq(form, "nominative");
    const cJSON *match = item_noun_entry(name, nominative ? "accusative" : form);
    if (!match) return false;
    if (!nominative) {
        size_t longest = strlen(match->string);
        size_t bytes = strlen(match->valuestring);
        size_t suffix = strlen(name + longest) + 1;
        if (!bytes || bytes >= size || suffix > size - bytes) return false;
        memmove(name + bytes, name + longest, suffix);
        memcpy(name, match->valuestring, bytes);
    }
    item_lowercase_initial(name, size);
    return true;
}

/* The strings are the actual catalogue formats, never text typed by the
 * player. Each array describes the %s arguments, skipping numbers and
 * leaving unrelated names, verbs and punctuation alone. */
static cptr log_item_case(cptr fmt, cptr field)
{
    const ui_catalogue *catalogue = load_catalogue(active_log_language());
    for (size_t i = 0; catalogue && i < catalogue->item_case_count; ++i) {
        const item_case_rule *rule = &catalogue->item_cases[i];
        if (rule->format != fmt) continue;
        int index = 0;
        for (cptr p = fmt; p < field;) {
            if (*p != '%') { ++p; continue; }
            size_t len = format_token_length(p);
            if (p[len - 1] == 's') ++index;
            p += len;
        }
        const cJSON *form = cJSON_GetArrayItem(rule->fields, index);
        return cJSON_IsString(form) ? form->valuestring : NULL;
    }
    return NULL;
}

/* The preposition z becomes ze before clusters such as those in
 * "ze szpiegiem", "ze zjawą" and "ze śnieżnym trollem". */
static bool polish_needs_ze(cptr noun)
{
    static const char *const clusters[] = {
        "sc", "sk", "sm", "st", "szm", "szp", "szr", "śm", "śn", "św", "zj", "zł"
    };
    for (size_t i = 0; i < N_ELEMENTS(clusters); ++i)
        if (!SDL_strncasecmp(noun, clusters[i], strlen(clusters[i]))) return true;
    return false;
}

/* Czech uses the longer prepositions before sibilants, e.g.
 * "se skřetem", "ze stínu", but "s vlkem", "z vlka". */
static bool czech_sibilant(cptr noun)
{
    return !SDL_strncasecmp(noun, "s", 1) || !SDL_strncasecmp(noun, "z", 1)
        || !SDL_strncasecmp(noun, "š", strlen("š"))
        || !SDL_strncasecmp(noun, "ž", strlen("ž"));
}

static size_t declined_log_phrase(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    if (field == fmt || field[-1] != ' ' || !*noun) return 0;
    bool czech = streq(log_language(), "cs");
    cptr form = log_item_case(fmt, field);
    if (form && streq(form, "storage")) {
        /* Czech also distinguishes "do batohu" from "na řemení". */
        cptr key = NULL;
        if (streq(noun, log_text("Pack")))
            key = czech ? "Pack (destination)" : "Pack (genitive)";
        else if (streq(noun, log_text("Harness")))
            key = czech ? "Harness (destination)" : "Harness (genitive)";
        if (!key || log_text(key) == key) return 0;
        strnfmt(out, size, " %s", log_text(key));
        return 1;
    }
    if (strlen(noun) + 1 >= size) return 0;
    bool inflected = false;
    if (form) {
        out[0] = ' ';
        SDL_strlcpy(out + 1, noun, size - 1);
        inflected = item_inflect(out + 1, size - 1, log_language(), form);
    }
    if (!form && streq(monster_language(), log_language()) && strlen(noun) + 3 < size
        && (literal_before_field(fmt, field, "z ")
            || (czech && literal_before_field(fmt, field, "s ")))
        && (czech ? czech_sibilant(noun) : polish_needs_ze(noun))) {
        strnfmt(out, size, "%ce %s", field[-2], noun);
        return 2;
    }
    return inflected ? 1 : 0;
}

/* A personal name takes both "pe" and a pronoun on the verb:
 * "Lovești lupul", but "Îl lovești pe Morgoth". Only tagged direct
 * objects can alter the preceding literal verb. Never infer an unseen
 * creature's identity or edit a name supplied in another language. */
static size_t romanian_named_object(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    if (!r_info || !z_info || field == fmt || field[-1] != ' '
        || (*noun >= 'a' && *noun <= 'z')
        || !streq(monster_language(), "ro")) return 0;
    cptr verb = field - 1;
    while (verb > fmt && verb[-1] != ' ') --verb;
    size_t len = (size_t)(field - 1 - verb);
    char word[64];
    if (!len || len >= sizeof(word) || memchr(verb, '%', len)) return 0;

    for (int i = 1; i < z_info->r_max; ++i) {
        u32b flags = r_info[i].flags1;
        if (!(flags & RF1_UNIQUE) || !(flags & (RF1_FEMALE | RF1_MALE))) continue;
        cptr name = monster_field(i, "name");
        if (!name || !prefix(noun, name)) continue;
        cptr tail = noun + strlen(name);
        if (*tail && !streq(tail, log_text(" (offscreen)"))) continue;

        bool female = romanian_monster_feminine(i);
        memcpy(word, verb, len);
        word[len] = '\0';
        utf8_initial_case(word, false);
        /* Past tense puts a feminine pronoun after the participle. */
        size_t used;
        if (verb - fmt == 3 && prefix(fmt, "Ai ")) {
            used = strnfmt(out, size, female ? "Ai %s-o pe %s" : "L-ai %s pe %s", word, noun);
            verb = fmt;
        } else {
            used = strnfmt(out, size, "%s %s pe %s", female ? "o" : "îl", word, noun);
            if (verb == fmt) utf8_initial_case(out, true);
        }
        return used < size - 1 ? (size_t)(field - verb) : 0;
    }
    return 0;
}

static size_t article_log_phrase(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    cptr form = log_item_case(fmt, field);
    if (!form || !*noun || strlen(noun) >= size) return 0;
    if (streq(form, "target") && streq(log_language(), "ro"))
        return romanian_named_object(out, size, fmt, field, noun);
    bool nordic = language_uses_nordic_articles(log_language());
    if (streq(form, "storage")) {
        /* Storage labels follow the log language, even with foreign items. */
        bool harness = streq(noun, log_text("Harness"));
        if (!harness && !streq(noun, log_text("Pack"))) return 0;
        if (nordic) {
            cptr key = harness ? "Harness (definite)" : "Pack (definite)";
            cptr label = log_text(key);
            if (label == key) return 0;
            if (harness && literal_before_field(fmt, field, "i ")) {
                strnfmt(out, size, "på %s", label);
                return 2;
            }
            SDL_strlcpy(out, label, size);
        } else {
            SDL_strlcpy(out, noun, size);
            utf8_initial_case(out, false);
        }
    } else {
        SDL_strlcpy(out, noun, size);
        if (!item_inflect(out, size, log_language(), form)) return 0;
    }
    if (nordic && field == fmt) utf8_initial_case(out, true);
    return FORMAT_REPLACE_FIELD;
}

static size_t finnish_log_phrase(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    cptr form = log_item_case(fmt, field);
    if (!form || !*noun || strlen(noun) >= size) return 0;
    SDL_strlcpy(out, noun, size);
    if (item_inflect(out, size, "fi", form)) return FORMAT_REPLACE_FIELD;
    /* Keep an independent item language, including player names, intact. */
    cptr key = streq(form, "genitive") ? "the item %s (genitive)"
        : streq(form, "partitive") ? "the item %s (partitive)" : NULL;
    if (!key || log_text(key) == key) return 0;
    strnfmt(out, size, log_text(key), noun);
    return FORMAT_REPLACE_FIELD;
}

/* When languages differ or the phrase is an unknown custom label,
 * keep it verbatim. Put the ending on the surrounding Hungarian noun. */
static cptr hungarian_item_wrapper(cptr form)
{
    return streq(form, "accusative") ? "the item %s (accusative)"
        : streq(form, "instrumental") ? "the item %s (instrumental)"
        : streq(form, "bare_accusative") ? "the item %s (bare_accusative)" : NULL;
}

void hungarian_item_question_name(char *name, size_t size, cptr form)
{
    if (item_inflect(name, size, "hu", form)) return;
    cptr key = hungarian_item_wrapper(form);
    if (key && ui_text(key) != key) {
        char label[OBJECT_DESC_LOG_SIZE + 64];
        size_t length = strnfmt(label, sizeof(label), ui_text(key), name);
        if (length < size) SDL_strlcpy(name, label, size);
    }
}

static size_t hungarian_log_phrase(char *out, size_t size, cptr fmt,
    cptr field, cptr noun)
{
    cptr form = log_item_case(fmt, field);
    if (!form || !*noun || strlen(noun) >= size) return 0;
    SDL_strlcpy(out, noun, size);
    if (item_inflect(out, size, "hu", form)) return FORMAT_REPLACE_FIELD;
    cptr key = hungarian_item_wrapper(form);
    if (!key || log_text(key) == key) return 0;
    strnfmt(out, size, log_text(key), noun);
    return FORMAT_REPLACE_FIELD;
}

size_t log_vformat(char *out, size_t size, cptr fmt, va_list args)
{
    cptr language = log_language();
    format_phrase_fn phrase = streq(language, "de") ? german_log_article
        : streq(language, "fi") ? finnish_log_phrase
        : streq(language, "hu") ? hungarian_log_phrase
        : streq(language, "it") ? italian_log_article
        : (language_uses_nordic_articles(language) || streq(language, "nl")
            || streq(language, "ro")) ? article_log_phrase
        : language_is_west_slavic(language) ? declined_log_phrase
        : streq(language, "pt") ? portuguese_log_article : NULL;
    return vstrnfmt_phrases(out, size, language, fmt, args, phrase);
}

size_t log_format(char *out, size_t size, cptr fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    size_t written = log_vformat(out, size, fmt, args);
    va_end(args);
    return written;
}

static void item_with_article(char *name, size_t size)
{
    /* A depleted stack is still described before the slot is cleared.
     * The visible plural already includes all known affixes. */
    if (name && size && streq(item_language(), "de") && prefix(name, "0 ")) {
        size_t bytes = strlen(name + 2);
        if (bytes + sizeof("keine  mehr") <= size) {
            memmove(name + 6, name + 2, bytes);
            memcpy(name, "keine ", 6);
            memcpy(name + 6 + bytes, " mehr", sizeof(" mehr"));
        }
        return;
    }
    const cJSON *entry = item_article_entry(name);
    if (!entry || !size) return;
    if (streq(item_language(), "de")) {
        char phrase[OBJECT_DESC_LOG_SIZE + 16];
        if (german_item_phrase(phrase, sizeof(phrase), name, entry,
                entry->valuestring, GERMAN_ACC, false) && strlen(phrase) < size)
            SDL_strlcpy(name, phrase, size);
        return;
    }
    size_t prefix_len = strlen(entry->valuestring);
    size_t gap = suffix(entry->valuestring, "’") ? 0 : 1;
    size_t bytes = strlen(name) + 1;
    if (bytes > size || prefix_len + gap > size - bytes) return;
    item_lowercase_initial(name, size);
    memmove(name + prefix_len + gap, name, bytes);
    memcpy(name, entry->valuestring, prefix_len);
    if (gap) name[prefix_len] = ' ';
}

/* Keep names in another item language as displayed in the list. */
void item_sentence_case(char *name, size_t size, const char *language)
{
    if (!streq(language, item_language())) return;
    if (streq(language, "de") || streq(language, "es") || streq(language, "fr")
        || streq(language, "it") || streq(language, "pt"))
        item_with_article(name, size);
    else if (streq(language, "bg"))
        item_lowercase_initial(name, size);
}

/* In these logs, pref requests a complete phrase ("une épée", "einen
 * Dolch", "un’ascia", "uma adaga"). A bare name follows a determiner.
 * Leave independent item languages, headings and journal entries alone. */
void object_desc_log_phrase(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode)
{
    object_desc(buf, max, o_ptr, pref, mode);
    if (!buf || !max || !streq(log_language(), item_language()))
        return;

    if (pref && (streq(log_language(), "fr") || streq(log_language(), "de")
            || streq(log_language(), "it") || streq(log_language(), "pt")))
        item_sentence_case(buf, max, log_language());
    else if (!pref && streq(log_language(), "fr"))
        item_lowercase_initial(buf, max);
}

void object_desc_log_subject(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode)
{
    bool complete = (streq(log_language(), "fr") || streq(log_language(), "it")
            || streq(log_language(), "fi") || streq(log_language(), "hu")
            || streq(log_language(), "pt"))
        && streq(log_language(), item_language());
    object_desc_log_phrase(buf, max, o_ptr, pref || complete, mode);
    if (buf && max && (complete
            || (streq(log_language(), "cs") && streq(item_language(), "cs"))))
        utf8_initial_case(buf, true);
}

/* Show how many items were lost. Finnish also needs the number to
 * select the right noun form when only part of a stack is gone. */
void object_desc_log_loss(char* buf, size_t max, const object_type* o_ptr,
    int amount, int mode)
{
    if ((streq(log_language(), "fi") || streq(log_language(), "hu")
            || streq(log_language(), "ro"))
        && streq(item_language(), log_language())) {
        object_type lost = *o_ptr;
        lost.number = (byte)amount;
        object_desc(buf, max, &lost, true, mode);
    } else {
        object_desc(buf, max, o_ptr, false, mode);
    }
}

void disease_remedy_list(char *out, size_t size, cptr specific, cptr conjunction)
{
    /* No identification or inventory lookup. The diagnosis reveals the
     * remedy, not which unidentified stack contains it. */
    const struct { int type, subtype; cptr name; } remedies[] = {
        { TV_FOOD, p_ptr->disease_cure, specific },
        { TV_FOOD, SV_FOOD_HEALING, "Herb of Healing" },
        { TV_POTION, SV_POTION_HEALING, "Potion of Healing" },
        { TV_POTION, SV_POTION_MIRUVOR, "Miruvor" },
    };
    if (!out || !size) return;
    out[0] = '\0';
    size_t used = 0;
    for (size_t i = 0; i < N_ELEMENTS(remedies); ++i) {
        if (!i && (!specific || p_ptr->disease_cure >= DISEASE_HERB_COUNT
                || p_ptr->disease_cure == SV_FOOD_HEALING
                || disease_is_angband_plague()))
            continue;
        if (used) strnfcat(out, size, &used, "%s",
            i + 1 == N_ELEMENTS(remedies) ? conjunction : ", ");
        char name[256];
        int k = lookup_kind(remedies[i].type, remedies[i].subtype);
        if (!k || !object_kind_translated_name(name, sizeof(name), k)) {
            if (!i) strnfmt(name, sizeof(name), "Herb of %s", specific);
            else strnfmt(name, sizeof(name), "%s", lore_text(remedies[i].name));
        }
        strnfcat(out, size, &used, "%s", name);
    }
}

static const char *catalogue_text(size_t index, const char *english)
{
    if (!english || !*english) return english;
    const ui_catalogue *catalogue = load_catalogue(index);
    /* Resolve English at the template boundary too. A translated log or
     * independent character language can share the same rendering surface. */
    if (!catalogue) return lore_text(english);
    if (op_ptr && op_ptr->opt[OPT_generic]) {
        const char *variant = find_text(&catalogue->emberfall, english);
        if (variant != english) return variant;
    }
    const char *text = find_text(&catalogue->strings, english);
    return text == english ? find_text(&catalogue->messages, english) : text;
}

const char *ui_text(const char *english)
{
    return catalogue_text(language_index, english);
}

/* The final number controls the noun and link word in Romanian distances:
 * "1 pătrat", "8–16 pătrate", "14–28 de pătrate". */
const char *ui_distance_format(const char *pattern, int squares)
{
    if (streq(ui_language(), "ro")
        && (squares == 1 || language_count_needs_de(ui_language(), squares))) {
        char key[128];
        strnfmt(key, sizeof(key), "%s (%s)", pattern, squares == 1 ? "one" : "many");
        cptr counted = ui_text(key);
        if (counted != key) return counted;
    }
    return ui_text(pattern);
}

/* Optional count forms are plain %s arguments, keyed by the English plural.
 * The noun belongs to the surrounding sentence, not the item-name locale. */
static const char *count_text(size_t index, int count, const char *one,
    const char *plural)
{
    const ui_catalogue *catalogue = load_catalogue(index);
    if (catalogue && catalogue->document) {
        const cJSON *group = cJSON_GetObjectItemCaseSensitive(catalogue->document, "count_forms");
        const cJSON *forms = cJSON_GetObjectItemCaseSensitive(group, plural);
        if (cJSON_IsArray(forms) && cJSON_GetArraySize(forms) == 3) {
            size_t n;
            const char *code = tutorial_available_locales(&n)[index].code;
            const cJSON *value = cJSON_GetArrayItem(forms, language_count_form(code, count));
            if (cJSON_IsString(value) && value->valuestring[0])
                return value->valuestring;
        }
    }
    return catalogue_text(index, count == 1 ? one : plural);
}

const char *ui_count_text(int count, const char *one, const char *plural)
{
    return count_text(language_index, count, one, plural);
}

const char *ui_space_action_label(const char *token)
{
    if (!token) return NULL;
    if (prefix(token, "Space ")) return token + strlen("Space ");
    const char *pattern = ui_text("Space %s");
    const char *slot = strstr(pattern, "%s");
    if (!slot || slot == pattern || slot[2]) return NULL;
    size_t prefix_size = (size_t)(slot - pattern);
    return !strncmp(token, pattern, prefix_size) ? token + prefix_size : NULL;
}

static const char *catalogue_story(size_t index, const char *english)
{
    if (!english || !*english) return english;
    const char *story = lore_text(english);
    const ui_catalogue *catalogue = load_catalogue(index);
    return catalogue ? find_text(&catalogue->narrative, story) : story;
}

const char *ui_story_text(const char *english)
{
    return catalogue_story(language_index, english);
}

const char *ui_hint_terms(const char *english)
{
    const ui_catalogue *catalogue = load_catalogue(language_index);
    if (!catalogue || !english) return NULL;
    const char *terms = find_text(&catalogue->hint_terms, english);
    return terms != english ? terms : NULL;
}

const char *ability_story_text(const char *english)
{
    return catalogue_story(active_ability_language(), english);
}

/* At this point text may be a reflowed line, a formatted message, or a
 * mixture of independently selected languages. Never run English name
 * substitutions on such fragments. Keep the English fallback for complete
 * authored fields and for the original all-English rendering path. */
const char *ui_render_text(const char *text)
{
    if (!text || !*text || !op_ptr || !op_ptr->opt[OPT_generic]) return text;
    if (language_index || monster_language_index || character_language_index
        || item_language_index || active_ability_language()
        || (log_language_index != SIZE_MAX && log_language_index)
        || !streq(tutorial_language(), "en"))
        return lore_has_description(text) ? lore_text(text) : text;
    return lore_text(text);
}

const char *ui_effect_text(const char *english)
{
    if (!english || !*english) return english;
    const char *story = lore_text(english);
    const ui_catalogue *catalogue = load_catalogue(language_index);
    if (!catalogue) return story;
    const char *text = find_text(&catalogue->effects, story);
    if (text != story || story == english) return text;
    /* Mechanical effects are shared even when the English variant
     * expresses the same modifier differently. */
    text = find_text(&catalogue->effects, english);
    return text != english ? text : story;
}

const char *ability_text(const char *english)
{
    return catalogue_text(active_ability_language(), english);
}

static size_t active_log_language(void)
{
    return log_language_index == SIZE_MAX ? language_index : log_language_index;
}

const char *log_language(void)
{
    size_t count;
    return tutorial_available_locales(&count)[active_log_language()].code;
}

const char *log_preferred_language(void)
{
    return log_language_index == SIZE_MAX ? "ui" : log_language();
}

void log_set_language(const char *code)
{
    size_t next = code && streq(code, "ui") ? SIZE_MAX : find_language_index(code);
    if (next == log_language_index) return;
    log_language_index = next;
#ifdef USE_SDL
    sdl_ui_language_changed();
#endif
}

/* Explicit fragments may share UI labels. Automatic message translation
 * stays restricted to the messages table to avoid translating user text. */
const char *log_text(const char *english)
{
    return catalogue_text(active_log_language(), english);
}

const char *log_count_text(int count, const char *one, const char *plural)
{
    return count_text(active_log_language(), count, one, plural);
}

const char *log_story_text(const char *english)
{
    return catalogue_story(active_log_language(), english);
}

const char *ui_message_text(const char *english)
{
    if (!english || !*english) return english;
    const ui_catalogue *catalogue = load_catalogue(active_log_language());
    if (!catalogue) return english;
    const char *text = find_text(&catalogue->messages, english);
    if (text != english && op_ptr && op_ptr->opt[OPT_generic]) {
        const char *variant = find_text(&catalogue->emberfall, english);
        if (variant != english) return variant;
    }
    return text;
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
        free(catalogues[i].characters.entries);
        cJSON_Delete(catalogues[i].characters.document);
        free(catalogues[i].abilities.entries);
        cJSON_Delete(catalogues[i].abilities.document);
    }
    free(catalogues);
    catalogues = NULL;
}
