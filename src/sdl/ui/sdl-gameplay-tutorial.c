#include "angband.h"
#include "sdl/main-sdl-private.h"
#include "tutorial/tutorial.h"
#include "tutorial/tutorial-game.h"
#include "support/input.h"
#include "ui/menu-click.h"
#include "ui/command-reference.h"
#include "ui/ui-language.h"

/* This owner lives in the normal SDL event/present loop: it never runs a
 * nested renderer or changes the cost of the command demonstrated by a card. */
static unsigned int tutorial_seen_revision;
static bool tutorial_was_active;
static Uint64 tutorial_input_barrier;
static bool tutorial_blocked_keys[SDL_SCANCODE_COUNT];
static bool tutorial_blocked_buttons[SDL_GAMEPAD_BUTTON_COUNT];
static bool tutorial_blocked_axes[SDL_GAMEPAD_AXIS_COUNT];
static SDL_MouseButtonFlags tutorial_blocked_mouse;
static SDL_FingerID tutorial_blocked_fingers[32];
static int tutorial_blocked_finger_count;
static int tutorial_focus;
static int tutorial_scroll;
static int tutorial_max_scroll;
static SDL_FRect tutorial_card;
static SDL_FRect tutorial_buttons[4];
static bool tutorial_pointer_gameplay;
static SDL_FingerID tutorial_pointer_finger;
static bool tutorial_pointer_mouse;
static int tutorial_pressed_button = -1;
static bool tutorial_scrolling;
static float tutorial_scroll_y;
static bool tutorial_reading;
static bool tutorial_force_sync;
static unsigned int tutorial_input_epoch;
static bool tutorial_selector_active;
static bool tutorial_menu_preview_available;
static bool tutorial_menu_preview_shown;
static char tutorial_menu_preview_control[64];
enum tutorial_input_kind { TUTORIAL_INPUT_UNKNOWN, TUTORIAL_INPUT_KEYBOARD,
    TUTORIAL_INPUT_MOUSE, TUTORIAL_INPUT_TOUCH, TUTORIAL_INPUT_CONTROLLER };
static enum tutorial_input_kind tutorial_last_input;

void sdl_gameplay_tutorial_set_menu_preview(bool available, bool shown)
{
    if (available!=tutorial_menu_preview_available || shown!=tutorial_menu_preview_shown)
        g_state.need_present=true;
    tutorial_menu_preview_available=available;
    tutorial_menu_preview_shown=shown;
    if (!available) tutorial_menu_preview_control[0]='\0';
}

void sdl_gameplay_tutorial_set_menu_preview_control(const char *label)
{
    const char *value=label?label:"";
    if (strcmp(value,tutorial_menu_preview_control)) g_state.need_present=true;
    SDL_strlcpy(tutorial_menu_preview_control,value,sizeof(tutorial_menu_preview_control));
}

static enum tutorial_input_kind tutorial_input_kind(void)
{
    if (config.input_ui_mode==SDL_INPUT_UI_MODE_CONTROLLER) return TUTORIAL_INPUT_CONTROLLER;
    if (tutorial_last_input!=TUTORIAL_INPUT_UNKNOWN
        && !(config.input_ui_mode==SDL_INPUT_UI_MODE_PLATFORM
            && tutorial_last_input==TUTORIAL_INPUT_CONTROLLER)) return tutorial_last_input;
    if (sdl_touch_only_device_active()) return TUTORIAL_INPUT_TOUCH;
    if (config.input_ui_mode!=SDL_INPUT_UI_MODE_PLATFORM && steamdeck_controls_active())
        return TUTORIAL_INPUT_CONTROLLER;
    return TUTORIAL_INPUT_KEYBOARD;
}

static void tutorial_note_input(const SDL_Event *event)
{
    enum tutorial_input_kind kind=tutorial_last_input;
    if (event->common.timestamp<tutorial_input_barrier) return;
    if (event->type==SDL_EVENT_KEY_DOWN && !event->key.repeat)
        kind=TUTORIAL_INPUT_KEYBOARD;
    else if (event->type==SDL_EVENT_FINGER_DOWN) kind=TUTORIAL_INPUT_TOUCH;
    else if ((event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.which!=SDL_TOUCH_MOUSEID)
        || (event->type==SDL_EVENT_MOUSE_WHEEL && event->wheel.which!=SDL_TOUCH_MOUSEID)
        || (event->type==SDL_EVENT_MOUSE_MOTION && event->motion.which!=SDL_TOUCH_MOUSEID
            && (event->motion.xrel || event->motion.yrel))) kind=TUTORIAL_INPUT_MOUSE;
    else if (event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN
        || (event->type==SDL_EVENT_GAMEPAD_AXIS_MOTION
            && abs(event->gaxis.value)>MAX(config.gamepad_deadzone,4000))) kind=TUTORIAL_INPUT_CONTROLLER;
    if (kind!=tutorial_last_input) { tutorial_last_input=kind; g_state.need_present=true; }
}

static bool tutorial_menu_owns_input(void)
{
    return character_icky || inkey_prompt_input_active()
        || g_pointer_aim.active
        || g_touch_pane_yes_no_prompt_active
        || g_touch_pane_reset_confirm_active
        || sdl_question_menu_captures_pointer()
        || sdl_hint_quest_menu_active() || g_main_menu_overlay_active
        || g_player_action_menu.active || g_player_exchange_target.active
        || g_minimap.active || g_unified_look_active;
}

static bool tutorial_map_selection_active(const tutorial_view *view)
{
    return !view->can_continue && !tutorial_reading && g_pointer_aim.active;
}

static void tutorial_hide_card(void)
{
    tutorial_card = (SDL_FRect){0};
    memset(tutorial_buttons, 0, sizeof(tutorial_buttons));
    tutorial_max_scroll = 0;
    tutorial_pressed_button = -1;
    tutorial_scrolling = false;
}

void sdl_gameplay_tutorial_sync(void)
{
    unsigned int revision = tutorial_revision();
    bool active = tutorial_is_active();
    int count = 0;
    const bool *keys;
    /* A banner can arrive while the same tutorial card is still active.
     * Close it before the revision shortcut so its highlighted map square
     * and input remain available without restarting the tutorial. */
    if (active && dismiss_active_narrative_banner())
        g_state.need_present = true;
    if (!tutorial_force_sync && revision == tutorial_seen_revision && active == tutorial_was_active)
        return;
    tutorial_force_sync=false;
    tutorial_seen_revision = revision;
    if (!active && !tutorial_was_active)
        return;
    tutorial_was_active = active;
    tutorial_input_barrier = SDL_GetTicksNS();
    ++tutorial_input_epoch;
    tutorial_focus = 0;
    tutorial_scroll = tutorial_max_scroll = 0;
    tutorial_pressed_button = -1;
    tutorial_pointer_gameplay = false;
    tutorial_scrolling = false;
    tutorial_reading = false;
    keys = SDL_GetKeyboardState(&count);
    for (int i = 0; i < SDL_SCANCODE_COUNT; ++i)
        tutorial_blocked_keys[i] = i < count && keys[i];
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
        tutorial_blocked_buttons[i] = false;
        for (int p = 0; p < g_gamepad_state.pad_count; ++p)
            if (SDL_GetGamepadButton(g_gamepad_state.pads[p].pad,
                    (SDL_GamepadButton)i))
                tutorial_blocked_buttons[i] = true;
    }
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
        tutorial_blocked_axes[i] = false;
        for (int p = 0; p < g_gamepad_state.pad_count; ++p)
            if (abs(SDL_GetGamepadAxis(g_gamepad_state.pads[p].pad,
                    (SDL_GamepadAxis)i)) > MAX(config.gamepad_deadzone, 4000))
                tutorial_blocked_axes[i] = true;
    }
    tutorial_blocked_mouse = SDL_GetMouseState(NULL, NULL);
    tutorial_blocked_finger_count = 0;
    {
        int device_count = 0;
        SDL_TouchID *devices = SDL_GetTouchDevices(&device_count);
        for (int d = 0; d < device_count; ++d) {
            int finger_count = 0;
            SDL_Finger **fingers = SDL_GetTouchFingers(devices[d], &finger_count);
            for (int f = 0; f < finger_count && tutorial_blocked_finger_count < 32; ++f)
                tutorial_blocked_fingers[tutorial_blocked_finger_count++] = fingers[f]->id;
            SDL_free(fingers);
        }
        SDL_free(devices);
    }
    /* Do not SDL_FlushEvents(): releases, quit, resize and lifecycle events
     * must still be handled. Discard old input by timestamp below instead. */
    /* Term_flush() also calls TERM_XTRA_FLUSH and recursively dispatches SDL
     * events. Clear only byte queues here: the outer event loop must retain
     * ownership of release/lifecycle events and present the new card first. */
    if (Term) Term->key_head=Term->key_tail=0;
    if (term_screen) term_screen->key_head=term_screen->key_tail=0;
    inkey_next_set(NULL);
    (void)ui_menu_click_take_action(NULL, NULL);
    sdl_gamepad_reset_movement_controls();
    sdl_gamepad_clear_pending_confirm();
    sdl_gamepad_clear_pending_shoulder();
    g_gamepad_state.left_shoulder_down = false;
    g_gamepad_state.right_shoulder_down = false;
    g_gamepad_state.left_trigger_down = false;
    g_gamepad_state.right_trigger_down = false;
    sdl_touch_cancel_all_inputs();
    sdl_touch_thumb_cancel_press();
    sdl_menu_touch_cancel();
    sdl_menu_scroll_cancel();
    sdl_screen_back_gesture_cancel_touch_inputs();
    sdl_screen_back_touch_cancel();
    g_screen_back_right_button_pending = false;
    sdl_main_menu_button_cancel_input();
    sdl_mouse_path_cancel();
    sdl_pointer_aim_cancel_touch_press();
    sdl_pointer_attack_clear_hover();
    sdl_player_action_menu_cancel_press();
    sdl_log_pane_menu_clear_long_press();
    sdl_side_pane_menu_clear_long_press();
    g_state.need_present = true;
}

unsigned int sdl_gameplay_tutorial_input_epoch(void)
{
    return tutorial_input_epoch;
}

static void tutorial_set_reading(bool reading)
{
    int scroll=tutorial_scroll;
    if (reading==tutorial_reading) return;
    tutorial_force_sync=true;
    sdl_gameplay_tutorial_sync();
    tutorial_reading=reading;
    tutorial_scroll=scroll;
}

static int tutorial_command(const tutorial_view *view)
{
    const char *a = view->action;
    if (!strcmp(a, "open-menu")) {
        const char *menu=view->action_subject;
        if (!strcmp(menu,"abilities")) return 'y';
        if (!strcmp(menu,"skills")) return 'H';
        if (!strcmp(menu,"equipment")) return 'e';
        if (!strcmp(menu,"inventory")) return 'i';
        if (!strcmp(menu,"character")) return 'h';
        if (!strcmp(menu,"songs")) return 's';
        if (!strcmp(menu,"supplies")) return 'j';
        if (!strcmp(menu,"smithing")) return '0';
        if (!strcmp(menu,"look")) return 'l';
        if (!strcmp(menu,"settings")) return 'O';
        return 'm';
    }
    if (strstr(a, "learn-ability")) return 'y';
    if (strstr(a, "song")) return 's';
    if (strstr(a, "examine")) return 'x';
    if (strstr(a, "stealth")) return 'S';
    if (strstr(a, "change-active")) return '\t';
    if (strstr(a, "ready") || strstr(a, "equip")) return 'i';
    if (strstr(a, "use-item"))
        return !strncmp(view->id,"status.",7) && strstr(view->id,".remedy") ? 'j' : 'u';
    if (strstr(a, "ranged") || strstr(a, "fire")) return 'f';
    /* Normal throws use the active ranged attack. The t command requires
     * Quick Throw/Power Throw eligibility and may reject a readied weapon. */
    if (strstr(a, "throw"))
        return !strcmp(view->id, "item.throwing.use") ? 'f' : 't';
    if (strstr(a, "pickup")) return 'g';
    if (strstr(a, "rest")) return 'Z';
    if (strstr(a, "open-menu")) return 'm';
    return 0; /* Movement/attacks need the player's chosen map direction. */
}

typedef struct tutorial_controls {
    int command;
    bool native_command;
    bool primary;
    char label[4][160];
    char shortcut[4][96];
    char action_hint[384];
    char controls_hint[384];
    char read_hint[96];
} tutorial_controls;

static const char *tutorial_command_label(int command)
{
    switch (command) {
    case 'i': return tutorial_translate("Open inventory");
    case 'e': return tutorial_translate("Open equipment");
    case 'j': return tutorial_translate("Open supplies");
    case 'y': return tutorial_translate("Open abilities");
    case 'H': return tutorial_translate("Open skills");
    case 'h': return tutorial_translate("Open character");
    case 'm': return tutorial_translate("Open main menu");
    case '0': return tutorial_translate("Open smithing");
    case 'O': return tutorial_translate("Open settings");
    default: break;
    }
    for (int i=0;i<COMMAND_PRIMARY_KEYBIND_COUNT;++i)
        if (command_primary_keybinds[i].key_code==command) return tutorial_translate(command_primary_keybinds[i].key_name);
    for (int i=0;i<COMMAND_SECONDARY_KEYBIND_COUNT;++i)
        if (command_secondary_keybinds[i].key_code==command) return tutorial_translate(command_secondary_keybinds[i].key_name);
    return tutorial_translate("Choose an action");
}

static void tutorial_build_controls(const tutorial_view *view, tutorial_controls *out,
    bool scrollable)
{
    enum tutorial_input_kind input=tutorial_input_kind();
    bool native=tutorial_menu_owns_input() && !view->can_continue && !tutorial_reading;
    const char *confirm=sdl_gamepad_button_short_label(SDL_GAMEPAD_BUTTON_SOUTH);
    const char *back=sdl_gamepad_button_short_label(SDL_GAMEPAD_BUTTON_EAST);
    const char *read=sdl_gamepad_button_short_label(SDL_GAMEPAD_BUTTON_BACK);
    const char *menu=sdl_gamepad_button_short_label(SDL_GAMEPAD_BUTTON_START);
    char binding[96]="";
    memset(out,0,sizeof(*out));
    SDL_strlcpy(out->label[3],tutorial_language(),sizeof(out->label[3]));
    SDL_strlcpy(out->label[1],tutorial_translate("Skip tutorial"),sizeof(out->label[1]));
    strnfmt(out->label[2],sizeof(out->label[2]),tutorial_translate("Mode: %s"),
        tutorial_translate(tutorial_mode_name(get_sdl_gameplay_tutorial_mode())));
    if (view->can_continue || tutorial_reading) {
        out->primary=true;
        SDL_strlcpy(out->label[0],view->can_continue?tutorial_translate("Continue"):tutorial_translate("Resume action"),sizeof(out->label[0]));
    } else if (native) {
        if (strstr(view->action,"examine") && tutorial_menu_preview_available) {
            if (!tutorial_menu_preview_shown) {
                out->primary=true; out->native_command=true; out->command='x';
                SDL_strlcpy(out->label[0],tutorial_translate("Preview item"),sizeof(out->label[0]));
                if (input==TUTORIAL_INPUT_KEYBOARD) SDL_strlcpy(binding,"x",sizeof(binding));
                else if (input==TUTORIAL_INPUT_CONTROLLER)
                    SDL_strlcpy(binding,tutorial_menu_preview_control,sizeof(binding));
                strnfmt(out->action_hint,sizeof(out->action_hint),tutorial_translate("Preview the selected item%s%s"),
                    binding[0]?": ":"",binding);
            } else SDL_strlcpy(out->action_hint,tutorial_translate("The selected item's preview is open."),sizeof(out->action_hint));
        } else if (strstr(view->action,"ready")) {
            /* The tutorial and the inventory can use different languages. */
            strnfmt(out->action_hint, sizeof(out->action_hint),
                tutorial_translate("Select the item, then choose %s."),
                ui_text("Move to Harness"));
        }
        else if (strstr(view->action,"equip"))
            SDL_strlcpy(out->action_hint,tutorial_translate("Select the equipment you want to wear or wield."),sizeof(out->action_hint));
        else if (strstr(view->action,"examine"))
            SDL_strlcpy(out->action_hint,tutorial_translate("Select an item to preview."),sizeof(out->action_hint));
        else if (strstr(view->action,"use-item"))
            strnfmt(out->action_hint, sizeof(out->action_hint),
                tutorial_translate("Select the required item and choose %s."),
                ui_text("Use"));
        else if (!strcmp(view->action,"change-active")
            && !strcmp(view->action_subject,"throwing"))
            strnfmt(out->action_hint, sizeof(out->action_hint),
                tutorial_translate("Choose a %s row, then confirm the change."),
                ui_text("Throwing"));
        else SDL_strlcpy(out->action_hint,tutorial_translate("Make the requested selection in the open menu."),sizeof(out->action_hint));
    } else {
        out->command=tutorial_command(view); out->primary=out->command!=0;
        if (out->primary) {
            const char *label = !strcmp(view->id,"item.throwing.use")
                ? tutorial_translate("Throw active weapon") : tutorial_command_label(out->command);
            SDL_strlcpy(out->label[0],label,sizeof(out->label[0]));
            if (input==TUTORIAL_INPUT_KEYBOARD)
                help_describe_command_bindings(out->command,binding,sizeof(binding));
            else if (input==TUTORIAL_INPUT_CONTROLLER)
                sdl_gamepad_action_binding_short_label(out->command,binding,sizeof(binding));
            strnfmt(out->action_hint,sizeof(out->action_hint),"%s%s%s",out->label[0],binding[0]?": ":"",binding);
        } else {
            const char *verb=strstr(view->action,"attack")?tutorial_translate("Attack"):tutorial_translate("Move");
            strnfmt(out->action_hint,sizeof(out->action_hint),"%s%s",verb,
                input==TUTORIAL_INPUT_CONTROLLER?tutorial_translate(" with your movement controls.")
                :input==TUTORIAL_INPUT_TOUCH?(sdl_touch_round_layer_controls_active()
                    ?tutorial_translate(" with the direction wheel or tap the target square.")
                    :tutorial_translate(" by tapping the target square."))
                :input==TUTORIAL_INPUT_MOUSE?tutorial_translate(" by clicking the target square.")
                :tutorial_translate(" with your movement keys."));
        }
    }
    if (input==TUTORIAL_INPUT_KEYBOARD) {
        if (out->native_command) SDL_strlcpy(out->shortcut[0],"x",sizeof(out->shortcut[0]));
        else if (!native && tutorial_focus>=0 && tutorial_focus<4)
            SDL_strlcpy(out->shortcut[tutorial_focus],"Space",sizeof(out->shortcut[0]));
        if (!native) SDL_strlcpy(out->shortcut[1],"Esc",sizeof(out->shortcut[1]));
        SDL_strlcpy(out->controls_hint,view->can_continue||tutorial_reading
            ?(scrollable?tutorial_translate("Tab: buttons | PgUp/PgDn: scroll"):tutorial_translate("Tab: buttons"))
            :(scrollable?tutorial_translate("Ctrl+Tab: tutorial | PgUp/PgDn: read"):tutorial_translate("Ctrl+Tab: tutorial")),sizeof(out->controls_hint));
        SDL_strlcpy(out->read_hint,tutorial_translate("PgUp/Dn: read"),sizeof(out->read_hint));
    } else if (input==TUTORIAL_INPUT_CONTROLLER) {
        /* The buttons already show their actions and controller shortcuts. */
        if (out->primary) out->action_hint[0]='\0';
        if (out->native_command) SDL_strlcpy(out->shortcut[0],binding,sizeof(out->shortcut[0]));
        if (!native) {
            if (tutorial_focus>=0 && tutorial_focus<4)
                SDL_strlcpy(out->shortcut[tutorial_focus],confirm,sizeof(out->shortcut[0]));
            SDL_strlcpy(out->shortcut[1],back,sizeof(out->shortcut[1]));
        }
        if (native) strnfmt(out->controls_hint,sizeof(out->controls_hint),tutorial_translate("%s: tutorial buttons | %s: back"),menu,back);
        else if (view->can_continue || tutorial_reading)
            SDL_strlcpy(out->controls_hint,
                scrollable ? tutorial_translate("D-pad: buttons | RS: scroll") : tutorial_translate("D-pad: buttons"),
                sizeof(out->controls_hint));
        else if (scrollable) strnfmt(out->controls_hint,sizeof(out->controls_hint),
            tutorial_translate("%s: read card | RS: scroll"),read);
        strnfmt(out->read_hint,sizeof(out->read_hint),tutorial_translate("%s: read"),native?menu:read);
    } else if (input==TUTORIAL_INPUT_TOUCH) {
        SDL_strlcpy(out->controls_hint,scrollable?tutorial_translate("Swipe this card to read"):"",sizeof(out->controls_hint));
        SDL_strlcpy(out->read_hint,tutorial_translate("Swipe: read"),sizeof(out->read_hint));
    } else {
        SDL_strlcpy(out->controls_hint,scrollable?tutorial_translate("Wheel or drag to read"):"",sizeof(out->controls_hint));
        SDL_strlcpy(out->read_hint,tutorial_translate("Wheel: read"),sizeof(out->read_hint));
    }
    if (!scrollable) out->read_hint[0]='\0';
    if (out->shortcut[2][0]) SDL_strlcat(out->shortcut[2],tutorial_translate(": select"),sizeof(out->shortcut[2]));
    else SDL_strlcpy(out->shortcut[2],tutorial_translate("Select mode"),sizeof(out->shortcut[2]));
}

static bool tutorial_has_primary(const tutorial_view *view)
{
    return view->can_continue || tutorial_reading
        || (!tutorial_menu_owns_input() && tutorial_command(view))
        || (tutorial_menu_owns_input() && strstr(view->action,"examine")
            && tutorial_menu_preview_available && !tutorial_menu_preview_shown);
}

static void tutorial_move_focus(int delta,const tutorial_view *view)
{
    tutorial_focus=(tutorial_focus+delta+4)%4;
    if (tutorial_focus==0 && !tutorial_has_primary(view))
        tutorial_focus=delta<0?3:1;
}

static bool tutorial_pane_rect(enum pane_type pane, SDL_FRect *rect)
{
    const sdl_view *v = &g_views[pane];
    if (pane!=PANE_MAIN && !sdl_should_show_supporting_panes()) return false;
    if (!v->term_ready || !v->canvas || v->rect.w <= 0 || v->rect.h <= 0) return false;
    *rect = (SDL_FRect){v->rect.x, v->rect.y, v->rect.w, v->rect.h};
    return true;
}

static bool tutorial_menu_rect(SDL_FRect *rect)
{
    bool found=false;
    const term *main_term=term_screen;
    /* Native question rows can wrap well beyond their legacy terminal cells. */
    if (sdl_question_menu_current_rect(rect)) return true;
    if (!main_term || !ui_menu_click_is_active()) return false;
    for (int row=0;row<main_term->hgt;++row) {
        int first=-1,last=-1;
        SDL_FRect line;
        for (int col=0;col<main_term->wid;++col) {
            if (!ui_menu_click_has_cell(col,row)) continue;
            if (first<0) first=col;
            last=col;
        }
        if (first<0 || !sdl_main_cell_rect(first,row,last-first+1,1,&line)) continue;
        if (!found) *rect=line;
        else SDL_GetRectUnionFloat(rect,&line,rect);
        found=true;
    }
    return found;
}

static bool tutorial_anchor_rect(const tutorial_view *view, SDL_FRect *rect)
{
    const char *a = view->anchor;
    SDL_Rect r;
    if (!strcmp(a, "none")) return false;
    /* During a guided selection the open menu is the action target. A weapon
     * panel behind it must not darken the choices or highlight the title. */
    if (!view->can_continue && !tutorial_reading && tutorial_menu_owns_input()
        && tutorial_menu_rect(rect)) return true;
    if (!strcmp(a, "health"))
        return sdl_left_panel_source_cell_rect(COL_HP, ROW_HP, LEFT_PANEL_CONTENT_WID, 1, rect);
    if (!strcmp(a, "voice"))
        return sdl_left_panel_source_cell_rect(COL_SP, ROW_SP, LEFT_PANEL_CONTENT_WID, 1, rect);
    if (!strcmp(a,"light"))
        return sdl_left_panel_source_cell_rect(COL_LIGHT,ROW_LIGHT,LEFT_PANEL_CONTENT_WID,1,rect);
    if (!strcmp(a, "weapon"))
        return sdl_combat_overlay_cell_rect(COL_MEL, ROW_MEL, LEFT_PANEL_CONTENT_WID, 1, rect)
            || sdl_left_panel_source_cell_rect(COL_MEL, ROW_MEL, LEFT_PANEL_CONTENT_WID, 1, rect);
    if (!strcmp(a, "quiver"))
        return sdl_combat_overlay_cell_rect(COL_QUIVER, ROW_QUIVER, LEFT_PANEL_CONTENT_WID, 1, rect)
            || sdl_left_panel_source_cell_rect(COL_QUIVER, ROW_QUIVER, LEFT_PANEL_CONTENT_WID, 1, rect);
    if (!strcmp(a, "status") && sdl_status_pane_current_rect(&r, NULL)) {
        *rect = (SDL_FRect){r.x,r.y,r.w,r.h}; return true;
    }
    if (!strcmp(a, "menu") && sdl_main_menu_pane_current_rect(rect)) return true;
    if ((!strcmp(a, "item") || !strcmp(a, "inventory"))
        && tutorial_pane_rect(PANE_INVENTORY, rect)) return true;
    if (!strcmp(a, "equipment") && tutorial_pane_rect(PANE_WORN, rect)) return true;
    if (!strcmp(a,"supplies") && tutorial_pane_rect(PANE_SUPPLY,rect)) return true;
    if (!strcmp(a,"nearby-monsters") && tutorial_pane_rect(PANE_MONSTERS,rect)) return true;
    if (!strcmp(a,"combat-rolls") && sdl_touch_tutorial_view_rect(PANE_ROLLS,rect)) return true;
    if (!strcmp(a, "quick-access")) {
        sdl_controller_focus_target targets[SDL_TOUCH_TOP_PANEL_BUTTON_COUNT+1];
        int count = sdl_touch_top_panel_collect_controller_focus_targets(targets,N_ELEMENTS(targets));
        if (count > 0) {
            *rect=targets[0].rect;
            for (int i=1;i<count;++i) SDL_GetRectUnionFloat(rect,&targets[i].rect,rect);
            return true;
        }
        if (sdl_touch_pane_current_rect(&r)) {
            *rect = (SDL_FRect){r.x,r.y,r.w,r.h}; return true;
        }
    }
    if (!strcmp(a, "message") && tutorial_pane_rect(PANE_LOG, rect)) return true;
    if (tutorial_menu_owns_input()) {
        if (tutorial_menu_rect(rect)) return true;
        return tutorial_pane_rect(PANE_MAIN, rect);
    }
    /* Live nearby observations carry the known feature/creature square.
     * Replays and generic map lessons continue to use their fallback below. */
    if ((!strcmp(a, "map") || !strcmp(a, "monster"))
        && view->context.has_map_square
        && sdl_map_grid_cell_rect(view->context.map_y, view->context.map_x, rect))
        return true;
    if (!strcmp(a, "monster")) {
        int nearest = 0, nearest_distance = 100000;
        for (int i = 1; i < mon_max; ++i) {
            monster_type *m = &mon_list[i];
            int distance;
            char name[160];
            if (!m->r_idx || !m->ml) continue;
            monster_ui_desc(name,sizeof(name),m,0);
            if (view->context.subject[0] && strcmp(name,view->context.subject)) continue;
            distance = abs(m->fy-p_ptr->py) + abs(m->fx-p_ptr->px);
            if (distance < nearest_distance && sdl_map_grid_cell_rect(m->fy,m->fx,rect)) {
                nearest = i; nearest_distance = distance;
            }
        }
        if (nearest) return sdl_map_grid_cell_rect(mon_list[nearest].fy,mon_list[nearest].fx,rect);
        return false;
    }
    if (!strcmp(a,"player") || !strcmp(a,"map"))
        return sdl_map_grid_cell_rect(p_ptr->py, p_ptr->px, rect);
    return false;
}

static bool tutorial_movement_neighborhood_rect(SDL_FRect *rect)
{
    bool found = false;
    int top = MAX(0, p_ptr->py - 1);
    int bottom = MIN(p_ptr->cur_map_hgt - 1, p_ptr->py + 1);
    int left = MAX(0, p_ptr->px - 1);
    int right = MIN(p_ptr->cur_map_wid - 1, p_ptr->px + 1);

    for (int y = top; y <= bottom; ++y)
        for (int x = left; x <= right; ++x) {
            SDL_FRect cell;
            if (!sdl_map_grid_cell_rect(y, x, &cell)) continue;
            if (!found) {
                *rect = cell;
                found = true;
            } else SDL_GetRectUnionFloat(rect, &cell, rect);
        }
    return found;
}

/* Use the same live geometry as the controls, including wheels placed outside
 * the map. These regions must remain both visible and reachable during an
 * action step. The ordinary input owners still validate each actual command. */
static int tutorial_touch_control_rects(SDL_FRect rects[4])
{
    int count = 0;
    float cx, cy, radius;
    SDL_Rect pane, clip;
    SDL_FRect wheel, bounds;
    if (sdl_touch_round_layer_controls_active()
        && sdl_touch_round_compute_layout(&cx, &cy, &radius, NULL, &clip)) {
        wheel = (SDL_FRect){cx-radius, cy-radius, 2*radius, 2*radius};
        bounds = (SDL_FRect){clip.x, clip.y, clip.w, clip.h};
        if (SDL_GetRectIntersectionFloat(&wheel, &bounds, &rects[count])) ++count;
    }
    if (sdl_touch_pane_current_rect(&pane))
        rects[count++] = (SDL_FRect){pane.x, pane.y, pane.w, pane.h};
    if (sdl_touch_thumb_current_bounds(&rects[count])) ++count;
    if (sdl_touch_top_panel_layout_visible()
        && sdl_touch_top_panel_compute_layout(NULL, &rects[count])) ++count;
    return count;
}

/* Find the largest vertical gap across the card's horizontal span. Reflowing
 * into that gap keeps controls clear even when a full-height card fits neither
 * above nor below the player. Prefer the bottom gap when sizes are equal. */
static SDL_FRect tutorial_action_card_space(SDL_FRect bounds,
    const SDL_FRect *obstacles, int count, float margin)
{
    SDL_FRect best = {bounds.x, bounds.y, bounds.w, 0};
    for (int start = -1; start < count; ++start) {
        float top = start < 0 ? bounds.y
            : MAX(bounds.y, obstacles[start].y+obstacles[start].h+margin);
        float bottom = bounds.y+bounds.h;
        for (int i = 0; i < count; ++i) {
            const SDL_FRect *r = &obstacles[i];
            if (r->x >= bounds.x+bounds.w || r->x+r->w <= bounds.x
                || r->y+r->h+margin <= top) continue;
            bottom = MIN(bottom, r->y-margin);
        }
        if (bottom-top >= best.h)
            best = (SDL_FRect){bounds.x, top, bounds.w, bottom-top};
    }
    return best;
}

static SDL_FRect tutorial_action_card_side_space(SDL_FRect bounds,
    const SDL_FRect *obstacles, int count, float margin, float minimum)
{
    SDL_FRect best = {0};
    for (int i = 0; i < count; ++i)
        for (int side = 0; side < 2; ++side) {
            SDL_FRect area = bounds;
            if (side) {
                area.x = MAX(bounds.x, obstacles[i].x+obstacles[i].w+margin);
                area.w = bounds.x+bounds.w-area.x;
            } else area.w = MIN(bounds.w, obstacles[i].x-margin-bounds.x);
            if (area.w < MIN(240.0f,bounds.w)) continue;
            area = tutorial_action_card_space(area,obstacles,count,margin);
            if (area.h >= minimum && area.w*area.h > best.w*best.h) best = area;
        }
    return best;
}

static bool tutorial_hit(float x, float y, const SDL_FRect *r)
{
    return x >= r->x && y >= r->y && x < r->x+r->w && y < r->y+r->h;
}

static void tutorial_update_mouse_hover(float x, float y)
{
    for (int i=0; i<4; ++i) {
        if (!tutorial_hit(x,y,&tutorial_buttons[i])) continue;
        if (tutorial_focus != i) {
            tutorial_focus=i;
            g_state.need_present=true;
        }
        return;
    }
}

static void tutorial_activate(int button, const tutorial_view *view)
{
    if (button==0 && !view->can_continue && tutorial_reading) {
        tutorial_set_reading(false);
        tutorial_focus=0;
        g_state.need_present=true;
        return;
    }
    if (button == 2 || button == 3) {
        tutorial_view next;
        int saved_focus=tutorial_focus, saved_scroll=tutorial_scroll;
        bool saved_reading=tutorial_reading;
        bool restore_command_wait=inkey_flag;
        tutorial_selector_active = true;
        bool selected = button == 3 ? tutorial_game_select_language() : tutorial_game_select_mode();
        tutorial_selector_active = false;
        if (restore_command_wait && character_icky == 0)
            inkey_flag = true;
        if (!selected) {
            g_state.need_present=true;
            return;
        }
        if (button == 3) {
            sdl_gameplay_tutorial_sync();
            tutorial_reading = saved_reading;
            tutorial_focus = 3;
            g_state.need_present = true;
            return;
        }
        /* Choosing Disabled also closes a manual archive replay. Eligible
         * lessons keep their step, focus and scroll when changing other modes. */
        if (get_sdl_gameplay_tutorial_mode()==TUTORIAL_MODE_DISABLED)
            tutorial_invalidate_context();
        tutorial_checkpoint(true);
        sdl_gameplay_tutorial_sync();
        if (get_sdl_gameplay_tutorial_mode()!=TUTORIAL_MODE_DISABLED
            && tutorial_get_view(&next) && !strcmp(view->id,next.id) && view->step==next.step) {
            tutorial_focus=saved_focus;
            tutorial_scroll=saved_scroll;
            tutorial_reading=saved_reading;
        }
        g_state.need_present=true;
        return;
    }
    else if (button == 1) tutorial_skip();
    else if (view->can_continue) tutorial_continue();
    else {
        tutorial_controls controls;
        tutorial_build_controls(view,&controls,false);
        if (controls.primary && controls.command) {
            /* The button names a semantic command, not a physical keymap
             * trigger. The legacy backslash prefix bypasses user keymaps. */
            if (!controls.native_command) Term_keypress('\\');
            Term_keypress(controls.command);
        }
        return;
    }
    tutorial_checkpoint(true);
    sdl_gameplay_tutorial_sync();
}

/* The shared text drawer wraps at this width in every font mode. */
static float tutorial_text_height(const char *text, int font_px, int slot, float width)
{
    TTF_Font *font;
    int w=0,h=0;
    if (!text[0]) return 0;
    font=sdl_story_font_for_height_slot(font_px,slot);
    if (font && width > 0
        && TTF_GetStringSizeWrapped(font,text,0,MAX(1,(int)width),&w,&h))
        return h;
    if (!font || !TTF_GetStringSize(font,text,0,&w,&h)) return font_px;
    return h;
}

enum { TUTORIAL_BUTTON_TEXT_PADDING = 8 };

/* On narrow cards, give long button words space that shorter labels can spare. */
static bool tutorial_button_widths(const tutorial_controls *controls, int first,
    float inner_width, TTF_Font *font, float widths[4])
{
    int count = 3 - first;
    float available = inner_width - 50 - 6 * count;
    float equal = available / count, total = 0, widest = 0;
    float needed[3] = {0};
    widths[3] = 50;
    for (int i = first; i < 3; ++i) {
        widths[i] = equal;
        needed[i] = 44;
        const char *word = controls->label[i];
        while (font && *word) {
            word += strspn(word, " ");
            size_t len = strcspn(word, " ");
            int w, h;
            if (!len) break;
            if (TTF_GetStringSize(font, word, len, &w, &h))
                needed[i] = MAX(needed[i], w + TUTORIAL_BUTTON_TEXT_PADDING);
            word += len;
        }
        widest = MAX(widest, needed[i]);
        total += needed[i];
    }
    if (widest > equal && total <= available) {
        for (int i = first; i < 3; ++i)
            widths[i] = needed[i] + (available - total) / count;
    }
    return total <= available;
}

void sdl_gameplay_tutorial_render(void)
{
    tutorial_view view;
    tutorial_controls controls;
    SDL_Rect screen = sdl_get_layout_screen_rect();
    SDL_FRect anchor;
    bool has_anchor;
    bool compact_action;
    bool action_step;
    bool show_shortcuts;
    SDL_FRect card_space;
    float margin, width, height, pad, line_h, body_y, body_h, heading_h;
    float button_h=44, button_pad, gap, footer_h, footer_y, hint_h[2];
    float label_h[4]={0}, shortcut_h[4]={0}, button_w[4]={0};
    int label_px, shortcut_px, hint_px[2], first_button;
    int font_px, title_px, line_count, visible_lines;
    int scrolling_title_lines = 0;
    char heading[384];
    static char large_lines[512][SDL_TOUCH_TUTORIAL_LINE_LEN];
    char (*lines)[SDL_TOUCH_TUTORIAL_LINE_LEN] = large_lines;
    int line_capacity = 512;
    char large_body[8192];
    TTF_Font *font;
    const SDL_Color white = {240,239,231,255}, gold = {244,202,111,255};
    const SDL_Color muted = {182,191,204,255};
    sdl_gameplay_tutorial_sync();
    if (tutorial_selector_active) return;
    if (!tutorial_get_view(&view) || screen.w <= 0 || screen.h <= 0) return;
    /* Aiming needs the whole map: the target, other creatures and the path
     * can all lie under the card or its shade. Keep the lesson pending and
     * restore it when aiming ends; explicit reading still opens the card. */
    if (tutorial_map_selection_active(&view)) {
        tutorial_hide_card();
        return;
    }
    if (streq(tutorial_language(), "en")) {
        lore_copy(view.title, sizeof(view.title), view.title);
        lore_copy(view.body, sizeof(view.body), view.body);
    }
    bool localized_title = tutorial_uses_localized_title();
    int body_slot = sdl_tutorial_font_slot(SDL_STORY_FONT_SLOT_TUTORIAL);
    int title_slot = localized_title
        ? sdl_tutorial_font_slot(SDL_STORY_FONT_SLOT_TUTORIAL_LOCALIZED_TITLE) : body_slot;
    tutorial_build_controls(&view,&controls,false);
    action_step=!view.can_continue && !tutorial_reading;
    compact_action=action_step && screen.h<360;
    margin = MAX(8.0f, MIN(screen.w, screen.h)*0.018f);
    pad = margin;
    font_px = sdl_main_menu_pane_font_px();
    if (sdl_handheld_ui_active() && get_sdl_bigger_font())
    {
        margin = pad = 8.0f * sdl_ui_density_scale();
        font_px = sdl_ui_role_font_px(SDL_UI_FONT_BODY);
        button_h = sdl_ui_min_tap_px();
    }
    /* Keep a readable body row beside the footer on very short displays. */
    if (!config.bigger_font)
        font_px = MIN(font_px,MAX(8,(int)((screen.h-2*margin)/10)));
    title_px = sdl_handheld_ui_active() && config.bigger_font
        ? sdl_ui_role_font_px(SDL_UI_FONT_TITLE)
                                  : font_px + 2;
    if (compact_action) pad=4;
    font = sdl_story_font_for_height_slot(font_px, body_slot);
    if (!font) return;
    line_h = MAX(font_px*1.35f,tutorial_text_height("Ag",font_px,body_slot,0)+1);
    width = MIN(screen.w-2*margin, MAX(690.0f,font_px*24.0f));
    if (sdl_handheld_ui_active() && get_sdl_bigger_font())
    {
        width = MIN(screen.w-2*margin, 760.0f*sdl_ui_density_scale());
    }
    card_space = (SDL_FRect){screen.x+(screen.w-width)/2, screen.y+margin,
        width, screen.h-2*margin};
    if (action_step) {
        SDL_FRect obstacles[5];
        int count = tutorial_touch_control_rects(obstacles);
        int control_count = count;
        SDL_FRect controls_space = tutorial_action_card_space(card_space,
            obstacles, count, margin);
        if (tutorial_menu_owns_input()) {
            if (tutorial_menu_rect(&obstacles[count])) ++count;
        } else if ((strstr(view.action,"move") || strstr(view.action,"attack"))
            && tutorial_movement_neighborhood_rect(&obstacles[count])) ++count;
        SDL_FRect action_space = tutorial_action_card_space(card_space,
            obstacles, count, margin);
        /* If there is no room for even the compact card beside the map
         * neighborhood, keep the touch controls usable as the movement route. */
        float minimum = 8+line_h*2.5f+MAX(44.0f,line_h*2)+5;
        if (action_space.h < minimum)
            action_space = tutorial_action_card_side_space(card_space,
                obstacles,count,margin,minimum);
        if (controls_space.h < minimum)
            controls_space = tutorial_action_card_side_space(card_space,
                obstacles,control_count,margin,minimum);
        if (tutorial_menu_owns_input() && count > control_count
            && action_space.h < minimum) {
            /* A small selector may leave no room for a readable card. Let
             * the selection use the whole menu; the tutorial remains active
             * and returns when the menu closes (or the controller opens the
             * card for reading). Never cover the rows needed to finish it. */
            tutorial_hide_card();
            return;
        }
        if (action_space.h >= minimum) card_space = action_space;
        else if (controls_space.h >= minimum) card_space = controls_space;
        width = card_space.w;
        compact_action = card_space.h < 360;
        if (compact_action) pad = 4;
    }
    first_button=controls.primary?0:1;
    /* Try to include shortcuts on desktop. Their actual wrapped height and
     * the remaining card space decide whether they fit below the labels. */
    show_shortcuts = !config.bigger_font || !sdl_handheld_ui_active();
    label_px=MAX(13,(int)(font_px*0.85f));
    shortcut_px=MAX(11,(int)(font_px*0.65f));
    if (tutorial_input_kind()==TUTORIAL_INPUT_CONTROLLER)
        shortcut_px=label_px;
    hint_px[0]=MAX(12,font_px-3);
    hint_px[1]=MAX(11,font_px-4);
    if (sdl_handheld_ui_active() && get_sdl_bigger_font())
    {
        label_px = sdl_ui_role_font_px(SDL_UI_FONT_CONTROL);
        shortcut_px = hint_px[0] = hint_px[1] = sdl_ui_role_font_px(SDL_UI_FONT_META);
    }
    button_pad=MAX(4.0f,font_px*0.15f);
    gap=MAX(4.0f,font_px*0.15f);
    if (config.bigger_font) {
        pad = 4.0f;
        button_pad = MAX(2.0f, font_px * 0.08f);
        gap = MAX(2.0f, font_px * 0.08f);
    }
    if (sdl_handheld_ui_active() && get_sdl_bigger_font())
    {
        pad = button_pad = gap = 4.0f * sdl_ui_density_scale();
    }
    float minimum_button_h=button_h;
    tutorial_controls scrolling_controls;
    tutorial_build_controls(&view,&scrolling_controls,true);
    SDL_strlcat(scrolling_controls.controls_hint," | 512-512/512",
        sizeof(scrolling_controls.controls_hint));
    strnfmt(heading,sizeof(heading),"%s  %d/%d",view.title,view.step,view.step_count);
    for (;;) {
        button_h=minimum_button_h;
        if (!tutorial_button_widths(&controls,first_button,width-2*pad,
                sdl_story_font_for_height_slot(label_px,body_slot),button_w)
            && !config.bigger_font && label_px>13) {
            --label_px;
            continue;
        }
        for (int i=first_button;i<4;++i) {
            float text_w=button_w[i]-TUTORIAL_BUTTON_TEXT_PADDING;
            label_h[i]=tutorial_text_height(controls.label[i],label_px,body_slot,text_w);
            shortcut_h[i]=show_shortcuts
                ? tutorial_text_height(controls.shortcut[i],shortcut_px,body_slot,text_w) : 0;
            button_h=MAX(button_h,2*button_pad+label_h[i]
                +(shortcut_h[i]>0?gap+shortcut_h[i]:0));
        }
        float reading_h=tutorial_text_height(scrolling_controls.controls_hint,
            hint_px[1],body_slot,width-2*pad);
        float action_h=tutorial_text_height(controls.action_hint,hint_px[0],body_slot,width-2*pad);
        float controls_h=button_h+gap;
        if (!compact_action && !config.bigger_font)
            controls_h+=action_h+reading_h+gap*(action_h>0?2:1);
        if (config.bigger_font && show_shortcuts
            && controls_h + 2*pad + line_h
                + tutorial_text_height(heading,title_px,title_slot,width-2*pad) + gap
                > card_space.h) {
            /* Preserve the named actions and prose before squeezing their
             * font: shortcuts are supplementary and can be hidden. */
            show_shortcuts=false;
            continue;
        }
        if (config.bigger_font || controls_h+2*pad+line_h<=card_space.h
            || (label_px<=13
                && shortcut_px<=(tutorial_input_kind()==TUTORIAL_INPUT_CONTROLLER?13:11)
                && hint_px[0]<=12 && hint_px[1]<=11))
            break;
        /* Keep at least one readable prose row at large popup scales. Fit the
         * footer to the available space using the same wrapped measurements. */
        label_px=MAX(13,label_px-1);
        shortcut_px=MAX(11,shortcut_px-1);
        if (tutorial_input_kind()==TUTORIAL_INPUT_CONTROLLER) shortcut_px=label_px;
        hint_px[0]=MAX(12,hint_px[0]-1);
        hint_px[1]=MAX(11,hint_px[1]-1);
    }
    hint_h[0]=tutorial_text_height(controls.action_hint,hint_px[0],body_slot,width-2*pad);
    hint_h[1]=tutorial_text_height(controls.controls_hint,hint_px[1],body_slot,width-2*pad);
    footer_h=button_h+gap;
    if (!compact_action && !config.bigger_font)
        footer_h+=hint_h[0]+hint_h[1]+gap*(hint_h[0]>0?2:1);
    /* The catalogue places live context with {detail}/{subject}. Appending
     * lesson-wide context here repeats it on every page, even unrelated ones. */
    float wrap_width = width-2*pad-(config.bigger_font ? 2 : 0);
    heading_h = tutorial_text_height(heading,title_px,title_slot,
        width-2*pad-(!config.bigger_font && compact_action?100:0)) + gap;
    if (!config.bigger_font) heading_h=MAX(heading_h,line_h*1.5f);
    SDL_strlcpy(large_body, view.body, sizeof(large_body));
    if (heading_h + footer_h + line_h + 2 * pad > card_space.h) {
        /* Very short screens put the title into the scrolling prose. */
        if (localized_title) {
            TTF_Font *title_font = sdl_story_font_for_height_slot(title_px, title_slot);
            scrolling_title_lines = sdl_touch_tutorial_wrap_lines(heading,
                title_font, wrap_width, lines, line_capacity);
        } else
            strnfmt(large_body, sizeof(large_body), "%s\n%s", heading, view.body);
        heading_h = 0;
    }
    font = sdl_story_font_for_height_slot(font_px, body_slot);
    if (!font) return;
    line_count = scrolling_title_lines + sdl_touch_tutorial_wrap_lines(large_body,
        font,wrap_width,lines+scrolling_title_lines,line_capacity-scrolling_title_lines);
    /* Include extra wrapping of a long word or truncation ellipsis too. */
    for (int i = 0; i < line_count; i++) {
        bool title_line = i < scrolling_title_lines;
        line_h = MAX(line_h, tutorial_text_height(lines[i], title_line ? title_px : font_px,
            title_line ? title_slot : body_slot, width - 2 * pad) + 1.0f);
    }
    /* Fit the complete lesson before resorting to scrolling. Only the small
     * live-action strip deliberately limits how much body text is shown. */
    int requested_scroll=tutorial_scroll;
    for (int pass=0;pass<3;++pass) {
        /* Scroll guidance and its counter can wrap as well as action labels.
         * Reflow after discovering overflow so both hint rows stay separate. */
        hint_h[0]=tutorial_text_height(controls.action_hint,hint_px[0],body_slot,width-2*pad);
        hint_h[1]=tutorial_text_height(controls.controls_hint,hint_px[1],body_slot,width-2*pad);
        footer_h=button_h+gap;
        if (!compact_action && !config.bigger_font)
            footer_h+=hint_h[0]+hint_h[1]+gap*(hint_h[0]>0?2:1);
        height=2*pad+heading_h+line_h*(compact_action?1:MAX(1,line_count))+footer_h+1;
        height=MIN(card_space.h,MAX(compact_action?100.0f:210.0f,height));
        body_h = height-2*pad-heading_h-footer_h;
        visible_lines = MAX(0,(int)(body_h/line_h));
        tutorial_max_scroll = MAX(0,line_count-visible_lines);
        tutorial_scroll = MIN(requested_scroll,tutorial_max_scroll);
        tutorial_build_controls(&view,&controls,tutorial_max_scroll>0);
        if (tutorial_max_scroll) {
            char progress[48];
            strnfmt(progress,sizeof(progress)," | %d-%d/%d",tutorial_scroll+1,
                MIN(line_count,tutorial_scroll+visible_lines),line_count);
            SDL_strlcat(controls.controls_hint,progress,sizeof(controls.controls_hint));
        }
    }
    has_anchor = tutorial_anchor_rect(&view, &anchor);
    float card_x = card_space.x;
    float card_top = card_space.y;
    float card_bottom = card_space.y+card_space.h-height;
    tutorial_card = (SDL_FRect){card_x,card_bottom,width,height};
    if (has_anchor && anchor.y+anchor.h/2 > screen.y+screen.h/2)
        tutorial_card.y = card_top;
    /* This is a window overlay, even when the owning menu last drew into a
     * terminal canvas or left a clip for one row/button. Inheriting either
     * state can hide the card while its input owner still blocks the menu. */
    SDL_SetRenderTarget(g_state.renderer, NULL);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, 0,0,0,145);
    if (has_anchor) {
        SDL_FRect bounds = {screen.x,screen.y,screen.w,screen.h};
        SDL_FRect clipped;
        if (SDL_GetRectIntersectionFloat(&anchor,&bounds,&clipped)) {
            SDL_FRect shades[4] = {
                {bounds.x,bounds.y,bounds.w,clipped.y-bounds.y},
                {bounds.x,clipped.y+clipped.h,bounds.w,bounds.y+bounds.h-clipped.y-clipped.h},
                {bounds.x,clipped.y,clipped.x-bounds.x,clipped.h},
                {clipped.x+clipped.w,clipped.y,bounds.x+bounds.w-clipped.x-clipped.w,clipped.h}};
            SDL_RenderFillRects(g_state.renderer,shades,4);
        } else SDL_RenderFillRect(g_state.renderer,&bounds);
        SDL_SetRenderDrawColor(g_state.renderer,gold.r,gold.g,gold.b,255);
        for (int i=1;i<=3;++i) {
            SDL_FRect border = {anchor.x-i,anchor.y-i,anchor.w+2*i,anchor.h+2*i};
            SDL_RenderRect(g_state.renderer,&border);
        }
    } else {
        SDL_FRect bounds = {screen.x,screen.y,screen.w,screen.h};
        SDL_RenderFillRect(g_state.renderer,&bounds);
    }
    SDL_SetRenderDrawColor(g_state.renderer,18,24,34,250);
    SDL_RenderFillRect(g_state.renderer,&tutorial_card);
    SDL_SetRenderDrawColor(g_state.renderer,gold.r,gold.g,gold.b,255);
    SDL_RenderRect(g_state.renderer,&tutorial_card);
    if (heading_h > 0)
        sdl_tutorial_draw_text_line_for_slot(heading,tutorial_card.x+pad,tutorial_card.y+pad,
            width-2*pad-(!config.bigger_font && compact_action && tutorial_max_scroll?100:0),title_px,title_slot,gold,false);
    if (heading_h > 0 && !config.bigger_font && compact_action && tutorial_max_scroll)
        sdl_tutorial_draw_text_line_for_slot(controls.read_hint,
            tutorial_card.x+width-pad-94,tutorial_card.y+pad+2,94,12,body_slot,muted,false);
    body_y = tutorial_card.y+pad+heading_h;
    for (int i=0;i<visible_lines && i+tutorial_scroll<line_count;++i) {
        int row = i+tutorial_scroll;
        bool title_line = row < scrolling_title_lines;
        sdl_tutorial_draw_text_line_for_slot(lines[row],tutorial_card.x+pad,
            body_y+i*line_h,width-2*pad,title_line ? title_px : font_px,
            title_line ? title_slot : body_slot,title_line ? gold : white,false);
    }
    if (tutorial_max_scroll) {
        SDL_FRect viewport = { tutorial_card.x + pad, body_y,
            width - pad - 3.0f * sdl_ui_density_scale(), visible_lines * line_h };
        sdl_ui_render_scroll_indicator(viewport, tutorial_scroll,
            tutorial_max_scroll, visible_lines);
    }
    if (!compact_action && !config.bigger_font) {
        footer_y=tutorial_card.y+height-pad-footer_h+gap;
        sdl_tutorial_draw_text_line_for_slot(controls.action_hint,tutorial_card.x+pad,
            footer_y,width-2*pad,hint_px[0],body_slot,muted,false);
        if (hint_h[0]>0) footer_y+=hint_h[0]+gap;
        sdl_tutorial_draw_text_line_for_slot(controls.controls_hint,tutorial_card.x+pad,
            footer_y,width-2*pad,hint_px[1],body_slot,muted,false);
    }
    tutorial_buttons[0]=(SDL_FRect){0};
    float button_x = tutorial_card.x + pad;
    for (int i=first_button;i<4;++i) {
        tutorial_buttons[i] = (SDL_FRect){button_x,tutorial_card.y+height-pad-button_h,
            button_w[i],button_h};
        button_x += button_w[i] + 6;
        SDL_SetRenderDrawColor(g_state.renderer,i==tutorial_focus?66:34,i==tutorial_focus?58:43,47,255);
        SDL_RenderFillRect(g_state.renderer,&tutorial_buttons[i]);
        SDL_SetRenderDrawColor(g_state.renderer,i==tutorial_focus?244:90,i==tutorial_focus?202:103,111,255);
        SDL_RenderRect(g_state.renderer,&tutorial_buttons[i]);
        float text_y=tutorial_buttons[i].y+(button_h-label_h[i]
            -(shortcut_h[i]>0?gap+shortcut_h[i]:0))/2;
        sdl_tutorial_draw_text_line_for_slot(controls.label[i],tutorial_buttons[i].x+tutorial_buttons[i].w/2,
            text_y,tutorial_buttons[i].w-TUTORIAL_BUTTON_TEXT_PADDING,label_px,body_slot,white,true);
        if (show_shortcuts && controls.shortcut[i][0]) sdl_tutorial_draw_text_line_for_slot(controls.shortcut[i],
            tutorial_buttons[i].x+tutorial_buttons[i].w/2,text_y+label_h[i]+gap,
            tutorial_buttons[i].w-TUTORIAL_BUTTON_TEXT_PADDING,shortcut_px,body_slot,gold,true);
    }
}

/* True means input belongs to this owner. Non-input events always continue. */
bool sdl_gameplay_tutorial_handle_event(const SDL_Event *ev)
{
    tutorial_view view;
    bool active, down=false, up=false, pointer=false, mouse=false;
    float x=0,y=0;
    SDL_FingerID finger=0;
    sdl_gameplay_tutorial_sync();
    if (tutorial_selector_active) return false;
    active = tutorial_get_view(&view);
    /* The selector can open before the next present. Discard stale card
     * hitboxes immediately so the first tap on its former area can aim. */
    if (active && tutorial_map_selection_active(&view)) tutorial_hide_card();
    tutorial_note_input(ev);
    switch (ev->type) {
    case SDL_EVENT_QUIT:
        if (active) {
            tutorial_invalidate_context();
            sdl_gameplay_tutorial_sync();
        }
        return false;
    case SDL_EVENT_KEY_UP:
        if (ev->key.scancode < SDL_SCANCODE_COUNT) {
            bool blocked = tutorial_blocked_keys[ev->key.scancode];
            tutorial_blocked_keys[ev->key.scancode] = false;
            if (blocked) return true;
        }
        return active && view.can_continue;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (ev->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            bool blocked = tutorial_blocked_buttons[ev->gbutton.button];
            tutorial_blocked_buttons[ev->gbutton.button] = false;
            if (blocked) return true;
        }
        return active && view.can_continue;
    case SDL_EVENT_KEY_DOWN:
        if (ev->common.timestamp < tutorial_input_barrier
            || (ev->key.scancode < SDL_SCANCODE_COUNT && tutorial_blocked_keys[ev->key.scancode])) return true;
        if (!active) return false;
        if (ev->key.repeat) return true;
        if (ev->key.key==SDLK_TAB && (view.can_continue || tutorial_reading || (ev->key.mod&SDL_KMOD_CTRL))) {
            if (!view.can_continue) tutorial_set_reading(true);
            tutorial_move_focus(1,&view); break;
        }
        if (ev->key.key==SDLK_PAGEUP || ev->key.key==SDLK_PAGEDOWN) {
            /* A page key is still owned by the card when the body fits, but
             * it must not turn a short action card into a different mode with
             * no text to reveal. */
            if (!view.can_continue && tutorial_max_scroll > 0) tutorial_set_reading(true);
            tutorial_scroll=MAX(0,MIN(tutorial_max_scroll,tutorial_scroll+(ev->key.key==SDLK_PAGEUP?-1:1))); break;
        }
        if (view.can_continue || tutorial_reading) {
            if (ev->key.key==SDLK_LEFT || ev->key.key==SDLK_UP) tutorial_move_focus(-1,&view);
            else if (ev->key.key==SDLK_RIGHT || ev->key.key==SDLK_DOWN) tutorial_move_focus(1,&view);
            else if (ev->key.key==SDLK_RETURN || ev->key.key==SDLK_KP_ENTER || ev->key.key==SDLK_SPACE)
                tutorial_activate(tutorial_focus,&view);
            else if (sdl_key_is_escape_or_back(ev->key.key)) tutorial_activate(1,&view);
            break;
        }
        if (!tutorial_menu_owns_input()) {
            if (sdl_key_is_escape_or_back(ev->key.key)) { tutorial_activate(1,&view); break; }
            if (ev->key.key==SDLK_RETURN || ev->key.key==SDLK_KP_ENTER || ev->key.key==SDLK_SPACE) { tutorial_activate(tutorial_focus,&view); break; }
        }
        return false; /* Existing keyboard translation -> semantic engine gate. */
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        int button = ev->gbutton.button;
        if (ev->common.timestamp < tutorial_input_barrier
            || (button < SDL_GAMEPAD_BUTTON_COUNT && tutorial_blocked_buttons[button])) return true;
        if (!active) return false;
        if (!config.gamepad_enabled) return true;
        sdl_gamepad_mark_auto_ui();
        if (!view.can_continue && tutorial_menu_owns_input() && button==SDL_GAMEPAD_BUTTON_START) {
            tutorial_set_reading(!tutorial_reading); tutorial_focus=0; break;
        }
        if (!view.can_continue && !tutorial_reading && tutorial_menu_owns_input()) return false;
        if (!view.can_continue && button==SDL_GAMEPAD_BUTTON_BACK) {
            tutorial_set_reading(!tutorial_reading); tutorial_focus=0; break;
        }
        if (sdl_gamepad_button_is_ui_back((SDL_GamepadButton)button)) tutorial_activate(1,&view);
        else if (sdl_gamepad_button_is_ui_confirm((SDL_GamepadButton)button)) tutorial_activate(tutorial_focus,&view);
        else if (button==SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || button==SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) {
            if (!view.can_continue) tutorial_set_reading(true);
            tutorial_move_focus(button==SDL_GAMEPAD_BUTTON_LEFT_SHOULDER?-1:1,&view);
        }
        else if (button>=SDL_GAMEPAD_BUTTON_DPAD_UP && button<=SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            if (!view.can_continue && !tutorial_reading) return false;
            if (button==SDL_GAMEPAD_BUTTON_DPAD_UP || button==SDL_GAMEPAD_BUTTON_DPAD_DOWN)
                tutorial_scroll=MAX(0,MIN(tutorial_max_scroll,tutorial_scroll+(button==SDL_GAMEPAD_BUTTON_DPAD_UP?-1:1)));
            else tutorial_move_focus(button==SDL_GAMEPAD_BUTTON_DPAD_LEFT?-1:1,&view);
        } else if (!view.can_continue && !tutorial_reading && button<SDL_GAMEPAD_BUTTON_COUNT) {
            int binding=config.gamepad_button_bindings[button];
            if (binding==GAMEPAD_BIND_SHIFT || binding==GAMEPAD_BIND_CTRL || binding==GAMEPAD_BIND_ALT)
                return false;
            if (binding>0 && binding<256) sdl_gamepad_send_key(binding,false);
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (ev->gaxis.axis < SDL_GAMEPAD_AXIS_COUNT && tutorial_blocked_axes[ev->gaxis.axis]) {
            if (abs(ev->gaxis.value)<=MAX(config.gamepad_deadzone,4000)) tutorial_blocked_axes[ev->gaxis.axis]=false;
            return true;
        }
        if (active && (ev->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX
                || ev->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTY)) {
            int deadzone = MAX(config.gamepad_deadzone,0);
            int dir;

            if (ev->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX)
                g_gamepad_state.right_x = ev->gaxis.value;
            else
                g_gamepad_state.right_y = ev->gaxis.value;
            dir = sdl_gamepad_axis_to_cardinal_dir(g_gamepad_state.right_x,
                g_gamepad_state.right_y,deadzone);
            if (dir != g_gamepad_state.right_ui_dir) {
                g_gamepad_state.right_ui_dir = dir;
                if (dir == GAMEPAD_STICK_DIR_UP
                    || dir == GAMEPAD_STICK_DIR_DOWN) {
                    if (!view.can_continue && tutorial_max_scroll > 0)
                        tutorial_set_reading(true);
                    tutorial_scroll=MAX(0,MIN(tutorial_max_scroll,
                        tutorial_scroll+(dir==GAMEPAD_STICK_DIR_UP?-3:3)));
                    g_state.need_present=true;
                }
            }
            return view.can_continue || tutorial_reading
                || tutorial_max_scroll > 0;
        }
        return ev->common.timestamp < tutorial_input_barrier
            || (active && (view.can_continue || tutorial_reading));
    case SDL_EVENT_TEXT_INPUT:
        return ev->common.timestamp < tutorial_input_barrier
            || (active && (view.can_continue || tutorial_reading));
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (active && ev->button.which==SDL_TOUCH_MOUSEID) return true;
        mouse=pointer=true; down=ev->type==SDL_EVENT_MOUSE_BUTTON_DOWN; up=!down;
        x=ev->button.x; y=ev->button.y;
        if (tutorial_blocked_mouse & SDL_BUTTON_MASK(ev->button.button)) {
            if (up) tutorial_blocked_mouse &= ~SDL_BUTTON_MASK(ev->button.button);
            return true;
        }
        if (active && ev->button.button!=SDL_BUTTON_LEFT) return true;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (active && ev->motion.which==SDL_TOUCH_MOUSEID) return true;
        mouse=pointer=true; x=ev->motion.x; y=ev->motion.y; break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (!active) return ev->common.timestamp < tutorial_input_barrier;
        if (!view.can_continue && tutorial_menu_owns_input()
            && !tutorial_card.w && !tutorial_reading) return false;
        if (!view.can_continue && tutorial_max_scroll > 0) tutorial_set_reading(true);
        tutorial_scroll=MAX(0,MIN(tutorial_max_scroll,tutorial_scroll-(int)ev->wheel.y));
        g_state.need_present=true; return true;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        pointer=true; down=ev->type==SDL_EVENT_FINGER_DOWN;
        up=ev->type==SDL_EVENT_FINGER_UP || ev->type==SDL_EVENT_FINGER_CANCELED;
        finger=ev->tfinger.fingerID;
        for (int i=0;i<tutorial_blocked_finger_count;++i) {
            if (tutorial_blocked_fingers[i] != finger) continue;
            if (up) tutorial_blocked_fingers[i] = tutorial_blocked_fingers[--tutorial_blocked_finger_count];
            return true;
        }
        if (!sdl_finger_event_to_render_coords(&ev->tfinger,&x,&y)) return active;
        break;
    default: return false;
    }
    if (!pointer) { g_state.need_present=true; return true; }
    if (ev->common.timestamp < tutorial_input_barrier) return true;
    if (!active) return false;
    if (mouse && ev->type==SDL_EVENT_MOUSE_MOTION) {
        tutorial_update_mouse_hover(x,y);
        if (view.can_continue || tutorial_reading) return true;
        /* Keep a drag with its owner. Between presses, map and menu hover
         * work anywhere the action card leaves uncovered. */
        if (ev->motion.state & SDL_BUTTON_LMASK) return !tutorial_pointer_gameplay;
        return tutorial_hit(x,y,&tutorial_card);
    }
    if (down) {
        tutorial_pointer_mouse=mouse; tutorial_pointer_finger=finger;
        tutorial_pressed_button=-1; tutorial_pointer_gameplay=false;
        tutorial_scrolling=false;
        for (int i=0;i<4;++i) if (tutorial_hit(x,y,&tutorial_buttons[i])) {
            tutorial_focus=i; tutorial_pressed_button=i; g_state.need_present=true; return true;
        }
        if (tutorial_hit(x,y,&tutorial_card)) {
            if (!view.can_continue && tutorial_max_scroll > 0) {
                tutorial_set_reading(true);
                /* This accepted fresh down starts the reading drag itself. */
                if (mouse) tutorial_blocked_mouse&=~SDL_BUTTON_LMASK;
                else for (int i=0;i<tutorial_blocked_finger_count;++i) {
                    if (tutorial_blocked_fingers[i]!=finger) continue;
                    tutorial_blocked_fingers[i]=tutorial_blocked_fingers[--tutorial_blocked_finger_count];
                    break;
                }
            }
            tutorial_scrolling=true; tutorial_scroll_y=y;
            g_state.need_present=true;
            return true;
        }
        if (!view.can_continue && !tutorial_reading && !tutorial_hit(x,y,&tutorial_card)) {
            int map_y,map_x;
            if (tutorial_menu_owns_input()) {
                /* A modal opened behind the card owns every point outside the
                 * card.  In particular, minimap and look overlays are not
                 * part of the main map rect. */
                tutorial_pointer_gameplay = true;
            } else {
                SDL_FRect controls[4];
                int count = tutorial_touch_control_rects(controls);
                tutorial_pointer_gameplay = sdl_main_view_point_to_map(x,y,&map_y,&map_x);
                for (int i=0; i<count; ++i)
                    if (tutorial_hit(x,y,&controls[i])) tutorial_pointer_gameplay = true;
            }
        }
        return !tutorial_pointer_gameplay;
    }
    if (mouse==tutorial_pointer_mouse && (mouse || finger==tutorial_pointer_finger)) {
        if (tutorial_scrolling) {
            int rows=(int)((tutorial_scroll_y-y)/24.0f);
            if (rows) {
                tutorial_scroll=MAX(0,MIN(tutorial_max_scroll,tutorial_scroll+rows));
                tutorial_scroll_y=y;
                g_state.need_present=true;
            }
            if (up) tutorial_scrolling=false;
            return true;
        }
        if (up && tutorial_pressed_button>=0) {
            int button=tutorial_pressed_button;
            tutorial_pressed_button=-1;
            if (ev->type!=SDL_EVENT_FINGER_CANCELED && tutorial_hit(x,y,&tutorial_buttons[button])) tutorial_activate(button,&view);
            return true;
        }
        if (tutorial_pointer_gameplay) {
            if (up) tutorial_pointer_gameplay=false;
            return false;
        }
    }
    return true;
}
