#include "angband.h"
#include "ui/ui-language.h"
#include "cJSON.h"
#include "externs.h"
#include "fs/path.h"
#include "log/log.h"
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

typedef struct ui_catalogue {
    cJSON *document;
    ui_catalogue_index strings;
    ui_catalogue_index messages;
    ui_catalogue_index effects;
    ui_catalogue_index narrative;
    ui_catalogue_index emberfall;
    ui_catalogue_index hint_terms;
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
    free(catalogue->effects.entries);
    free(catalogue->narrative.entries);
    free(catalogue->emberfall.entries);
    free(catalogue->hint_terms.entries);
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

bool language_is_east_slavic(const char *code)
{
    return streq(code, "ru") || streq(code, "uk");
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
    return language_is_cjk(ui_language()) || language_is_cyrillic(ui_language())
        ? ui_text(names[dir]) : short_names[dir];
}

const char *ui_sentence_end(void)
{
    return ui_uses_ideographic_punctuation() ? "。  " : ".  ";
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
            /* Match the item catalogue's parenthesized owner labels.
             * A Hungarian possessive suffix belongs to the item noun. */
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
        bool name_form = streq(field, "accusative") || streq(field, "definite")
            || streq(field, "indefinite");
        if (replacement || streq(field, "description")
            || (name_form && cJSON_GetObjectItemCaseSensitive(alternate, "name")))
            value = replacement;
    }
    return cJSON_IsString(value) && value->valuestring[0] ? value->valuestring : NULL;
}

const char *monster_display_name(int r_idx)
{
    const char *name = monster_field(r_idx, "name");
    return name ? name : lore_text(r_name + r_info[r_idx].name);
}

/* A direct object in interface prose follows the UI, even if the player
 * has selected a different language for the message log. */
const char *monster_ui_object_name(int r_idx)
{
    if (streq(monster_language(), ui_language())) {
        const char *target = monster_field(r_idx, "accusative");
        if (target) return target;
    }
    return monster_display_name(r_idx);
}

/* A label such as "Wolf" can have different forms in running text.
 * Only use these when the sentence and monster name share a language.
 * The ordinary display name is still used for lists and mixed settings. */
const char *monster_log_name(int r_idx, bool indefinite, bool objective)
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
        if (objective) {
            const char *target = monster_field(r_idx, "accusative");
            if (target) return target;
        }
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

/* In Bulgarian, an inventory heading becomes a common noun after a
 * verb. Keep names in another item language as displayed in the list. */
void item_sentence_case(char *name, size_t size, const char *language)
{
    if (streq(language, "bg") && streq(item_language(), "bg"))
        item_lowercase_initial(name, size);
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
