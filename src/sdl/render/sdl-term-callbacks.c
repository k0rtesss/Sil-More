#include "angband.h"
#include "ui/ui-language.h"
#include "achievements.h"
#include "cave/cave-fixtures.h"
#include "cave/cave.h"
#include "sdl/main-sdl-private.h"
#include "tutorial/tutorial.h"
#include "log/perf.h"
#include "monster/monster-senses.h"
#include "steamworks.h"

errr callback_sdl_xtra(int n, int v)
{
    sdl_view* d = sdl_view_from_term(Term);
    switch (n) {
    case TERM_XTRA_EVENT: {
        SDL_Event ev;

        sil_steamworks_run_callbacks();
        sil_achievements_update();
        sil_popup_trace_stage("event-pump-enter");
        sdl_gameplay_tutorial_sync();
        sdl_present_if_needed(d);
        if (!tutorial_is_active())
            sdl_input_tutorial_maybe_show_deferred();
        sdl_mono_font_prewarm_process_idle();

        if (sdl_control_poll(v != 0))
            return 0;

        if (v) {
            /* The player has ended the session (quit to title / quit program /
             * death) and the command loop is now only waiting to observe
             * p_ptr->leaving.  The wake keypress posted when the quit was
             * chosen can be discarded before this blocking wait runs -- e.g.
             * do_cmd_save_game() -> disturb() -> flush() arms a deferred
             * Term_flush(), and request_command()/do_cmd_redraw() can flush the
             * key queue outright.  Without the wake key we would block here
             * indefinitely while sdl_quit_transition_consume_event() swallows
             * every real keypress, so the window looks frozen until an OS quit
             * event happens to arrive.  Re-arm the wake instead of blocking so
             * the loop unwinds promptly.  Scope this to !playing so ordinary
             * level transitions (leaving set, still playing) are unaffected. */
            if (sdl_quit_transition_active() && !p_ptr->playing) {
                Term_keypress(ESCAPE);
                return 0;
            }
            sdl_music_update(); /* Update music before waiting */
            Uint64 now_ns = SDL_GetTicksNS();
            int timeout_ms = sdl_gamepad_pending_timeout_ms(now_ns);
            int steam_timeout_ms = sil_steamworks_callback_timeout_ms();
            /* Retry durable local writes and receive asynchronous platform
             * unlocks even while the turn-based game is waiting for input. */
            if (timeout_ms < 0 || timeout_ms > 1000) timeout_ms = 1000;
            if (steam_timeout_ms >= 0
                && (timeout_ms < 0 || steam_timeout_ms < timeout_ms))
                timeout_ms = steam_timeout_ms;
            int touch_timeout_ms = sdl_touch_pane_pending_timeout_ms(now_ns);
            int menu_touch_timeout_ms = sdl_menu_touch_pending_timeout_ms(now_ns);
            int character_panel_touch_timeout_ms =
                sdl_character_panel_pending_timeout_ms(now_ns);
            int screen_back_timeout_ms =
                sdl_screen_back_gesture_pending_timeout_ms(now_ns);
            int player_action_timeout_ms =
                sdl_player_action_menu_pending_timeout_ms(now_ns);
            int pointer_attack_touch_timeout_ms =
                sdl_pointer_attack_pending_timeout_ms(now_ns);
            int map_touch_timeout_ms = sdl_map_touch_pending_timeout_ms(now_ns);
            int map_run_timeout_ms = sdl_main_map_run_pending_timeout_ms(now_ns);
            int object_tooltip_timeout_ms =
                sdl_object_tooltip_pending_timeout_ms(now_ns);
            int zone_touch_timeout_ms = sdl_touch_zone_pending_timeout_ms(now_ns);
            int top_panel_touch_timeout_ms =
                sdl_touch_top_panel_pending_timeout_ms(now_ns);
            int main_menu_button_timeout_ms =
                sdl_main_menu_button_pending_timeout_ms(now_ns);
            int log_pane_menu_timeout_ms =
                sdl_log_pane_menu_pending_timeout_ms(now_ns);
            int side_pane_menu_timeout_ms =
                sdl_side_pane_menu_pending_timeout_ms(now_ns);
            int select_page_turn_timeout_ms =
                sdl_select_page_turn_timeout_ms(now_ns);
            int hint_quest_turn_timeout_ms =
                sdl_hint_quest_menu_pending_timeout_ms(now_ns);
            int question_menu_timeout_ms =
                sdl_question_menu_pending_timeout_ms(now_ns);
            int popup_notification_timeout_ms =
                sdl_popup_notification_pending_timeout_ms(now_ns);
            int banner_timeout_ms = sdl_narrative_banner_timeout_ms(now_ns);
            int mouse_cursor_timeout_ms =
                sdl_mouse_cursor_animation_timeout_ms(now_ns);
            int idle_animation_timeout_ms =
                sdl_idle_animation_timeout_ms(now_ns);
            int round_wheel_timeout_ms =
                sdl_touch_round_pending_timeout_ms(now_ns);
            int thumb_touch_timeout_ms =
                sdl_touch_thumb_pending_timeout_ms(now_ns);
            bool old_blocking_key_wait = g_sdl_blocking_key_wait;
            if (timeout_ms < 0 || (touch_timeout_ms >= 0 && touch_timeout_ms < timeout_ms))
                timeout_ms = touch_timeout_ms;
            if (timeout_ms < 0 || (menu_touch_timeout_ms >= 0 && menu_touch_timeout_ms < timeout_ms))
                timeout_ms = menu_touch_timeout_ms;
            if (timeout_ms < 0 || (character_panel_touch_timeout_ms >= 0
                    && character_panel_touch_timeout_ms < timeout_ms))
            {
                timeout_ms = character_panel_touch_timeout_ms;
            }
            if (timeout_ms < 0 || (screen_back_timeout_ms >= 0
                    && screen_back_timeout_ms < timeout_ms))
            {
                timeout_ms = screen_back_timeout_ms;
            }
            if (timeout_ms < 0 || (player_action_timeout_ms >= 0
                    && player_action_timeout_ms < timeout_ms))
            {
                timeout_ms = player_action_timeout_ms;
            }
            if (timeout_ms < 0 || (pointer_attack_touch_timeout_ms >= 0
                    && pointer_attack_touch_timeout_ms < timeout_ms))
            {
                timeout_ms = pointer_attack_touch_timeout_ms;
            }
            if (timeout_ms < 0 || (map_touch_timeout_ms >= 0 && map_touch_timeout_ms < timeout_ms))
                timeout_ms = map_touch_timeout_ms;
            if (timeout_ms < 0 || (map_run_timeout_ms >= 0 && map_run_timeout_ms < timeout_ms))
                timeout_ms = map_run_timeout_ms;
            if (timeout_ms < 0 || (object_tooltip_timeout_ms >= 0
                    && object_tooltip_timeout_ms < timeout_ms))
            {
                timeout_ms = object_tooltip_timeout_ms;
            }
            if (timeout_ms < 0 || (zone_touch_timeout_ms >= 0 && zone_touch_timeout_ms < timeout_ms))
                timeout_ms = zone_touch_timeout_ms;
            if (timeout_ms < 0 || (top_panel_touch_timeout_ms >= 0
                    && top_panel_touch_timeout_ms < timeout_ms))
            {
                timeout_ms = top_panel_touch_timeout_ms;
            }
            if (timeout_ms < 0 || (main_menu_button_timeout_ms >= 0
                    && main_menu_button_timeout_ms < timeout_ms))
            {
                timeout_ms = main_menu_button_timeout_ms;
            }
            if (timeout_ms < 0 || (log_pane_menu_timeout_ms >= 0
                    && log_pane_menu_timeout_ms < timeout_ms))
            {
                timeout_ms = log_pane_menu_timeout_ms;
            }
            if (timeout_ms < 0 || (side_pane_menu_timeout_ms >= 0
                    && side_pane_menu_timeout_ms < timeout_ms))
            {
                timeout_ms = side_pane_menu_timeout_ms;
            }
            if (timeout_ms < 0 || (select_page_turn_timeout_ms >= 0
                    && select_page_turn_timeout_ms < timeout_ms))
            {
                timeout_ms = select_page_turn_timeout_ms;
            }
            if (timeout_ms < 0 || (hint_quest_turn_timeout_ms >= 0
                    && hint_quest_turn_timeout_ms < timeout_ms))
            {
                timeout_ms = hint_quest_turn_timeout_ms;
            }
            if (timeout_ms < 0 || (question_menu_timeout_ms >= 0
                    && question_menu_timeout_ms < timeout_ms))
            {
                timeout_ms = question_menu_timeout_ms;
            }
            if (timeout_ms < 0 || (popup_notification_timeout_ms >= 0
                    && popup_notification_timeout_ms < timeout_ms))
            {
                timeout_ms = popup_notification_timeout_ms;
            }
            if (timeout_ms < 0 || (mouse_cursor_timeout_ms >= 0
                    && mouse_cursor_timeout_ms < timeout_ms))
            {
                timeout_ms = mouse_cursor_timeout_ms;
            }
            if (timeout_ms < 0 || (round_wheel_timeout_ms >= 0
                    && round_wheel_timeout_ms < timeout_ms))
            {
                timeout_ms = round_wheel_timeout_ms;
            }
            if (idle_animation_timeout_ms >= 0
                && (timeout_ms < 0 || idle_animation_timeout_ms < timeout_ms))
                timeout_ms = idle_animation_timeout_ms;
            if (timeout_ms < 0 || (thumb_touch_timeout_ms >= 0
                    && thumb_touch_timeout_ms < timeout_ms))
            {
                timeout_ms = thumb_touch_timeout_ms;
            }
            timeout_ms = sdl_control_wait_timeout(timeout_ms);
            if (banner_timeout_ms >= 0 && (timeout_ms < 0 || banner_timeout_ms < timeout_ms))
                timeout_ms = banner_timeout_ms;
            g_sdl_blocking_key_wait = true;
            {
                sil_perf_flush();
                sil_popup_trace_stage("input-wait-begin");
                sil_perf_stamp input_wait = sil_perf_begin();
                bool got_event = (timeout_ms >= 0)
                    ? SDL_WaitEventTimeout(&ev, timeout_ms)
                    : SDL_WaitEvent(&ev);
                sil_perf_wait_end(input_wait);
                if (got_event) {
                    unsigned int tutorial_before_event = tutorial_revision();
                    unsigned int tutorial_before_input = sdl_gameplay_tutorial_input_epoch();
                    sdl_handle_event(&g_state, &ev);
                    /*
                     * SDL_WaitEvent() removes one event only. Returning to
                     * inkey() after every mouse-motion, timer, or window event
                     * made a queued movement key wait behind repeated frontend
                     * and presentation passes. Preserve event order and drain
                     * frontend-only events, but stop as soon as gameplay input
                     * is queued. Otherwise a rapid next touch-down can arm a
                     * new gesture while the previous command is still being
                     * resolved (and can age into a long press behind a banner).
                     */
                    while (tutorial_revision() == tutorial_before_event
                        && sdl_gameplay_tutorial_input_epoch() == tutorial_before_input
                        && Term->key_head == Term->key_tail
                        && SDL_PollEvent(&ev))
                    {
                        sdl_handle_event(&g_state, &ev);
                    }
                }
            }
            sdl_main_map_flush_pending_pan();
            sdl_minimap_flush_pending_redraw();
            g_sdl_blocking_key_wait = old_blocking_key_wait;
            Uint64 flush_ns = SDL_GetTicksNS();
            sdl_gamepad_flush_pending_dpad(flush_ns, false);
            sdl_gamepad_flush_pending_sticks(flush_ns, false);
            sdl_gamepad_flush_pending_shoulder(flush_ns, false);
            sdl_gamepad_flush_pending_confirm(flush_ns);
            sdl_screen_back_gesture_flush_pending_press(flush_ns);
            sdl_touch_pane_flush_pending_press(flush_ns);
            sdl_menu_touch_flush_pending_press(flush_ns);
            sdl_character_panel_flush_pending_press(flush_ns);
            sdl_player_action_menu_flush_pending_press(flush_ns);
            sdl_pointer_attack_flush_pending_press(flush_ns);
            sdl_map_touch_flush_pending_press(flush_ns);
            sdl_main_map_flush_pending_run(flush_ns);
            sdl_object_tooltip_flush_expired(flush_ns);
            sdl_question_menu_flush_expired(flush_ns);
            sdl_popup_notification_flush_expired(flush_ns);
            sdl_touch_zone_flush_pending_press(flush_ns);
            sdl_touch_top_panel_flush_pending_press(flush_ns);
            sdl_main_menu_button_flush_pending_press(flush_ns);
            sdl_touch_thumb_flush_pending_press(flush_ns);
            sdl_log_pane_menu_flush_pending_press(flush_ns);
            sdl_side_pane_menu_flush_pending_press(flush_ns);
            sdl_touch_round_flush_pending_highlight(flush_ns);
            sdl_mouse_cursor_animation_update(flush_ns);
            sdl_idle_animation_update(flush_ns);
            sdl_music_update(); /* Update music after handling event */
        } else {
            /* Non-blocking scan so animation loops (intro fades, etc.) keep running */
            bool handled = false;
            sdl_music_update(); /* Update music streams */
            while (SDL_PollEvent(&ev)) {
                handled = true;
                sdl_handle_event(&g_state, &ev);
            }
            sdl_main_map_flush_pending_pan();
            sdl_minimap_flush_pending_redraw();
            Uint64 flush_ns = SDL_GetTicksNS();
            sdl_gamepad_flush_pending_dpad(flush_ns, false);
            sdl_gamepad_flush_pending_sticks(flush_ns, false);
            sdl_gamepad_flush_pending_shoulder(flush_ns, false);
            sdl_gamepad_flush_pending_confirm(flush_ns);
            sdl_screen_back_gesture_flush_pending_press(flush_ns);
            sdl_touch_pane_flush_pending_press(flush_ns);
            sdl_menu_touch_flush_pending_press(flush_ns);
            sdl_character_panel_flush_pending_press(flush_ns);
            sdl_player_action_menu_flush_pending_press(flush_ns);
            sdl_pointer_attack_flush_pending_press(flush_ns);
            sdl_map_touch_flush_pending_press(flush_ns);
            sdl_main_map_flush_pending_run(flush_ns);
            sdl_object_tooltip_flush_expired(flush_ns);
            sdl_question_menu_flush_expired(flush_ns);
            sdl_popup_notification_flush_expired(flush_ns);
            sdl_touch_zone_flush_pending_press(flush_ns);
            sdl_touch_top_panel_flush_pending_press(flush_ns);
            sdl_main_menu_button_flush_pending_press(flush_ns);
            sdl_touch_thumb_flush_pending_press(flush_ns);
            sdl_log_pane_menu_flush_pending_press(flush_ns);
            sdl_side_pane_menu_flush_pending_press(flush_ns);
            sdl_touch_round_flush_pending_highlight(flush_ns);
            sdl_mouse_cursor_animation_update(flush_ns);

            sdl_idle_animation_update(flush_ns);

            /* Avoid pegging a CPU core when we're repeatedly asked to poll */
            if (!handled) {
                sdl_mono_font_prewarm_process_idle();
                SDL_Delay(1);
            }
        }
        sil_steamworks_run_callbacks();
        /* A semantic selection click wakes the owning menu, which will update
         * its highlight and description before waiting again.  Presenting here
         * redraws the old selection first and can make the click feel stalled
         * when laying out the screen is expensive.  Still present immediately
         * for pointer-only changes and for other kinds of input. */
        if (!(Term->key_head != Term->key_tail
                && ui_menu_click_has_pending()
                && sdl_character_sheet_screen_active()
                && g_sdl_character_sheet_screen.context
                    == SDL_CHARACTER_SHEET_BIRTH_SELECT))
        {
            sdl_present_if_needed(d);
        }
        return 0;
    }
    case TERM_XTRA_FLUSH:
        // Flush pending input events (drain queue)
        {
            SDL_Event ev;
            while (SDL_PollEvent(&ev))
                sdl_handle_event(&g_state, &ev);
        }
        sdl_main_map_flush_pending_pan();
        sdl_minimap_flush_pending_redraw();
        sdl_main_map_cancel_run_press();
        {
            Uint64 flush_ns = SDL_GetTicksNS();
            sdl_gamepad_flush_pending_confirm(flush_ns);
            sdl_screen_back_gesture_flush_pending_press(flush_ns);
            sdl_touch_pane_flush_pending_press(flush_ns);
            sdl_menu_touch_flush_pending_press(flush_ns);
            sdl_character_panel_flush_pending_press(flush_ns);
            sdl_player_action_menu_flush_pending_press(flush_ns);
            sdl_pointer_attack_flush_pending_press(flush_ns);
            sdl_map_touch_flush_pending_press(flush_ns);
            sdl_object_tooltip_flush_expired(flush_ns);
            sdl_question_menu_flush_expired(flush_ns);
            sdl_popup_notification_flush_expired(flush_ns);
            sdl_touch_zone_flush_pending_press(flush_ns);
            sdl_touch_top_panel_flush_pending_press(flush_ns);
            sdl_touch_thumb_flush_pending_press(flush_ns);
            sdl_log_pane_menu_flush_pending_press(flush_ns);
            sdl_side_pane_menu_flush_pending_press(flush_ns);
            sdl_mouse_cursor_animation_update(flush_ns);
        }
        sdl_present_if_needed(d);
        /* Term_flush() discards the terminal keys after this callback.
         * Events drained above can have queued semantic movement plus wake
         * keys, so discard both sides together.  Retire unfinished chords as
         * well, or their timeout can resurrect input after the flush. */
        movement_input_clear_commands();
        sdl_gamepad_clear_pending_dpad();
        sdl_gamepad_clear_pending_sticks();
        return 0;
    case TERM_XTRA_CLEAR:
        if (!d || !d->canvas)
            return 0;
        if (Term == term_screen)
            sdl_idle_animation_clear_cells();
        SDL_SetRenderTarget(g_state.renderer, d->canvas);
        SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0,
            sdl_view_background_alpha(d));
        SDL_RenderClear(g_state.renderer);
        SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
        g_state.need_present = true;
        return 0;
    case TERM_XTRA_FRESH:
        if (Term == term_screen && character_dungeon && graphics_are_ascii())
            sil_popup_trace_player_drawn(p_ptr->py, p_ptr->px);
        sdl_present_if_needed(d);
        return 0;
    case TERM_XTRA_DRAW_ROWS:
        if (Term == term_screen)
            sdl_material_edge_batch(v != 0);
        return 0;
    case TERM_XTRA_DELAY: {
        if (v <= 0)
            return 0;
        /* Time spent pumping events and drawing idle frames is part of the
         * animation interval, particularly on slower mobile renderers. */
        Uint64 now = SDL_GetTicksNS();
        Uint64 deadline = now + SDL_MS_TO_NS((Uint64)v);
        sdl_present_if_needed(d);
        now = SDL_GetTicksNS();
        while (now < deadline) {
            SDL_DelayNS(MIN(deadline - now, SDL_MS_TO_NS(20)));
            
            /* Update music streams */
            sdl_music_update();
            sil_steamworks_run_callbacks();
            
            (void)sdl_control_poll(false);

            /* Process pending events to prevent "Not Responding" status */
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                sdl_handle_event(&g_state, &ev);
            }
            sdl_main_map_flush_pending_pan();
            sdl_minimap_flush_pending_redraw();
            {
                Uint64 flush_ns = SDL_GetTicksNS();
                sdl_gamepad_flush_pending_confirm(flush_ns);
                sdl_screen_back_gesture_flush_pending_press(flush_ns);
                sdl_touch_pane_flush_pending_press(flush_ns);
                sdl_menu_touch_flush_pending_press(flush_ns);
                sdl_character_panel_flush_pending_press(flush_ns);
                sdl_player_action_menu_flush_pending_press(flush_ns);
                sdl_pointer_attack_flush_pending_press(flush_ns);
                sdl_map_touch_flush_pending_press(flush_ns);
                sdl_main_map_flush_pending_run(flush_ns);
                sdl_object_tooltip_flush_expired(flush_ns);
                sdl_question_menu_flush_expired(flush_ns);
                sdl_popup_notification_flush_expired(flush_ns);
                sdl_touch_zone_flush_pending_press(flush_ns);
                sdl_touch_top_panel_flush_pending_press(flush_ns);
                sdl_touch_thumb_flush_pending_press(flush_ns);
                sdl_log_pane_menu_flush_pending_press(flush_ns);
                sdl_side_pane_menu_flush_pending_press(flush_ns);
                sdl_mouse_cursor_animation_update(flush_ns);
                sdl_idle_animation_update(flush_ns);
                sdl_present_if_needed(d);
            }
            now = SDL_GetTicksNS();
        }
        return 0;
    }
    case TERM_XTRA_REACT:
        /* React to global setting changes (graphics mode, colors, etc.) */
        log_debug("TERM_XTRA_REACT received (tiles_mode=%d use_graphics=%d arg_graphics=%d)",
                  g_state.use_tiles, use_graphics, arg_graphics);
        /* Reload colors from the active palette in angband_color_table. */
        sdl_sync_palette();
        reset_visuals(true);
        return 0;
    default:
        return 0;
    }
}

void draw_cursor(int x, int y, bool big)
{
    sdl_view* d = sdl_view_from_term(Term);
    if (!d || !d->canvas)
        return;
    if (!Term)
        return;
    /* While a monster/item description overlay is up, the underlying term's
     * cursor would peek out on the first row.  Suppress it. */
    if (g_description_overlay.active)
        return;
    if (x < 0 || y < 0 || x >= Term->wid || y >= Term->hgt)
        return;
    SDL_SetRenderTarget(g_state.renderer, d->canvas);
    SDL_Rect clip = { x * d->cell_w, y * d->cell_h, d->cell_w * (big + 1), d->cell_h };
    SDL_FRect frame[4] = {
        { (float)clip.x, (float)clip.y, (float)clip.w, 1.0f },
        { (float)clip.x, (float)(clip.y + clip.h - 1),
            (float)clip.w, 1.0f },
        { (float)clip.x, (float)clip.y, 1.0f, (float)clip.h },
        { (float)(clip.x + clip.w - 1), (float)clip.y,
            1.0f, (float)clip.h },
    };
    SDL_SetRenderClipRect(g_state.renderer, &clip);
    SDL_SetRenderDrawColor(g_state.renderer, 0, 255, 255, 255);
    /* Draw each edge inside the cell.  A clipped SDL_RenderRect() can lose
     * its bottom or right line on some renderer/scale combinations, leaving
     * movement and targeting cursors looking like half a square. */
    SDL_RenderFillRects(g_state.renderer, frame, (int)N_ELEMENTS(frame));
    SDL_SetRenderClipRect(g_state.renderer, NULL);
    g_state.need_present = true;
}

errr callback_sdl_curs(int x, int y)
{
    draw_cursor(x, y, false);
    return 0;
}

errr callback_sdl_bigcurs(int x, int y)
{
    draw_cursor(x, y, true);
    return 0;
}

static void sdl_side_map_pane_invalidate_term_span(int x, int y, int n)
{
    if (!p_ptr || Term != term_screen || y < ROW_MAP || x + n <= COL_MAP)
        return;

    for (int i = 0; i < n; i++) {
        int term_x = x + i;
        int map_y;
        int map_x;

        if (term_x < COL_MAP)
            continue;
        map_y = p_ptr->wy + y - ROW_MAP;
        map_x = term_x - COL_MAP;
        if (use_bigtile)
            map_x /= 2;
        map_x += p_ptr->wx;
        sdl_side_map_pane_invalidate_cell(map_y, map_x);
    }
}

errr callback_sdl_wipe(int x, int y, int n)
{
    sdl_view* d = sdl_view_from_term(Term);
    if (!d || !d->canvas || !Term || n <= 0)
        return 0;
    if (x < 0 || y < 0 || x >= Term->wid || y >= Term->hgt)
        return 0;
    if (x + n > Term->wid)
        n = Term->wid - x;
    if (n <= 0)
        return 0;
    sdl_side_map_pane_invalidate_term_span(x, y, n);
    sdl_idle_animation_invalidate_span(x, y, n);
    SDL_SetRenderTarget(g_state.renderer, d->canvas);
    SDL_Rect clip = { x * d->cell_w, y * d->cell_h, n * d->cell_w, d->cell_h };
    SDL_SetRenderClipRect(g_state.renderer, &clip);
    SDL_FRect r = { x * d->cell_w, y * d->cell_h, n * d->cell_w, d->cell_h };
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0,
        sdl_view_background_alpha(d));
    SDL_RenderFillRect(g_state.renderer, &r);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
    g_state.need_present = true;
    return 0;
}

static bool sdl_render_term_health_bar(sdl_view* d, int x, int y)
{
    term_win* scr;
    byte level;
    byte fill_attr = TERM_L_GREEN;
    int start;
    int end;
    bool confused = false;
    bool stunned = false;
    SDL_FRect bar;

    if (!d || !Term || !styled_monster_health_bars || y < 0
        || y >= Term->hgt || x < 0 || x >= Term->wid)
    {
        return false;
    }

    scr = Term->scr;
    if (!scr || !scr->health || !scr->health[y])
        return false;

    level = scr->health[y][x];
    if (level == 0)
        return false;

    start = x;
    while (start > 0 && scr->health[y][start - 1] == level)
        start--;
    end = x + 1;
    while (end < Term->wid && scr->health[y][end] == level)
        end++;

    for (int col = start; col < end; col++)
    {
        char ch = scr->c[y][col];

        if (ch != '-' && ch != ' ')
            fill_attr = scr->a[y][col];
        if (ch == 'c')
            confused = true;
        else if (ch == 's')
            stunned = true;
    }

    sdl_fill_cell_span_with_attr(d, start, y, end - start, TERM_DARK);
    bar = (SDL_FRect){
        .x = (float)(start * d->cell_w) + MAX(1.0f,
            (float)d->cell_w * 0.12f),
        .y = (float)(y * d->cell_h) + MAX(1.0f,
            (float)d->cell_h * 0.24f),
        .w = (float)((end - start) * d->cell_w)
            - 2.0f * MAX(1.0f, (float)d->cell_w * 0.12f),
        .h = (float)d->cell_h
            - 2.0f * MAX(1.0f, (float)d->cell_h * 0.24f),
    };
    sdl_render_health_bar_rect(&bar, level, fill_attr);

    if (confused || stunned)
    {
        char status[3];
        int len = 0;
        int status_col;
        SDL_Color text = sdl_color_from_attr(TERM_WHITE);

        if (confused)
            status[len++] = 'c';
        if (stunned)
            status[len++] = 's';
        status[len] = '\0';
        status_col = start + MAX(0, ((end - start) - len) / 2);
        sdl_render_mono_text(d, status_col, y, len, status, text);
    }

    return true;
}

errr callback_sdl_text(int x, int y, int n, byte a, cptr s)
{
    sdl_view* d = sdl_view_from_term(Term);
    bool selected_attr = (a >= TERM_UI_SELECTED);
    byte selected_bg_attr = selected_attr ? (byte)(a - TERM_UI_SELECTED)
                                          : TERM_DARK;
    byte fg_attr = selected_attr ? TERM_DARK : a;
    SDL_Color bg_col = { 0, 0, 0, 255 };
    if (!d || !d->canvas || !Term || !s || n <= 0)
        return 0;
    if (x < 0 || y < 0 || x >= Term->wid || y >= Term->hgt)
        return 0;
    if (x + n > Term->wid)
        n = Term->wid - x;
    if (n <= 0)
        return 0;
    sdl_side_map_pane_invalidate_term_span(x, y, n);
    sdl_idle_animation_invalidate_span(x, y, n);
    SDL_SetRenderTarget(g_state.renderer, d->canvas);

    if (sdl_render_term_health_bar(d, x, y))
    {
        g_state.need_present = true;
        return 0;
    }

    bg_col.a = selected_attr ? 255 : sdl_view_background_alpha(d);

    if (selected_attr)
    {
        bg_col.r = angband_color_table[selected_bg_attr][1];
        bg_col.g = angband_color_table[selected_bg_attr][2];
        bg_col.b = angband_color_table[selected_bg_attr][3];
    }

    /* Determine whether the run needs a story face before touching the font
     * cache. ASCII map and combat runs normally use the view's mono atlas. */
    byte* story_row = Term->scr && Term->scr->story
        ? Term->scr->story[y] : NULL;
    bool chunk_story_font = Term->story_chunk_active;
    if (!chunk_story_font && story_row) {
        for (int i = 0; i < n; i++) {
            if (story_row[x + i]) {
                chunk_story_font = true;
                break;
            }
        }
    }

    TTF_Font* story_font = chunk_story_font ? sdl_story_font_for_view(d) : NULL;
    bool story_mode = (story_font != NULL);

    if (!story_mode) {
        // Clear destination cell span so shorter/narrower glyphs don't leave leftovers
        SDL_Rect clip = { x * d->cell_w, y * d->cell_h, n * d->cell_w, d->cell_h };
        SDL_SetRenderClipRect(g_state.renderer, &clip);
        SDL_FRect bg = {
            (float)(x * d->cell_w),
            (float)(y * d->cell_h),
            (float)(n * d->cell_w),
            (float)(d->cell_h)
        };
        SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(g_state.renderer, bg_col.r, bg_col.g,
            bg_col.b, bg_col.a);
        SDL_RenderFillRect(g_state.renderer, &bg);
        SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderClipRect(g_state.renderer, NULL);
    } else {
        SDL_SetRenderClipRect(g_state.renderer, NULL);
    }

    /* Use extended color table to support shaded colors (indices 0-255) */
    SDL_Color col;
    col.r = angband_color_table[fg_attr][1];
    col.g = angband_color_table[fg_attr][2];
    col.b = angband_color_table[fg_attr][3];
    col.a = 255;
    
    // Special logging for line 0 (top description line in unified look)
    if (y == 0) {
        log_trace("callback_sdl_text ROW 0: x=%d n=%d chunk_story=%d text='%.*s'",
                  x, n, chunk_story_font, n, s);
    }
    
    // Special logging for the shooting row (y=1 when 0-indexed, or the second row)
    if (y == 1 || y == 2) {
        log_trace("callback_sdl_text ROW %d: chunk_story=%d chunk_active=%d",
                  y, chunk_story_font,
                  (Term && Term->story_chunk_active) ? 1 : 0);
    }
    
    log_trace("callback_sdl_text: chunk_story_font=%s term=%p chunk_flag=%s depth=%d font=%p",
              chunk_story_font ? "true" : "false",
              (void*)Term,
              (Term && Term->story_chunk_active) ? "true" : "false",
              g_state.story_font_depth,
              (void*)story_font);

    char* row_chars = NULL;
    byte* row_attr = NULL;
    if (Term && Term->scr && y >= 0 && y < Term->hgt) {
        if (Term->scr->c)
            row_chars = Term->scr->c[y];
        if (Term->scr->a)
            row_attr = Term->scr->a[y];
    }

    if (story_mode) {
        if (story_row) {
            /* Story "free" text must be pixel-packed across color runs.
             * Rendering per-cell or per-run leaves large gaps with proportional fonts. */
            if (row_chars && row_attr)
            {
                sdl_render_story_row_packed(d, story_font, y, story_row, row_chars, row_attr);
                g_state.need_present = true;
                return 0;
            }

            int offset = 0;
            while (offset < n && (x + offset) < Term->wid) {
                int term_col = x + offset;
                byte flags = story_row[term_col];
                bool use_story = (flags & STORY_FLAG_USE) != 0;
                bool grid_align = (flags & STORY_FLAG_CELL_ALIGN) != 0;
                bool slot2 = (flags & STORY_FLAG_SLOT2) != 0;
                TTF_Font* chunk_font = slot2
                    ? sdl_story_font_for_view_slot(d, STORY_FONT_SLOT_SECONDARY)
                    : story_font;

                if (!chunk_font)
                    chunk_font = story_font;

                int chunk_remaining = n - offset;
                int chunk_run = 1;
                while ((chunk_run < chunk_remaining) && (term_col + chunk_run) < Term->wid) {
                    byte next_flags = story_row[term_col + chunk_run];
                    bool next_story = (next_flags & STORY_FLAG_USE) != 0;
                    bool next_grid = (next_flags & STORY_FLAG_CELL_ALIGN) != 0;
                    bool next_slot2 = (next_flags & STORY_FLAG_SLOT2) != 0;
                    if (next_story != use_story)
                        break;
                    if (next_grid != grid_align)
                        break;
                    if (next_slot2 != slot2)
                        break;
                    if (row_attr && row_attr[term_col + chunk_run] != a)
                        break;
                    chunk_run++;
                }

                bool can_extend_story = use_story && row_chars;
                int render_col = term_col;
                int render_end = term_col + chunk_run;

                if (can_extend_story) {
                    while (render_col > 0) {
                        byte prev_flags = story_row[render_col - 1];
                        bool prev_story = (prev_flags & STORY_FLAG_USE) != 0;
                        bool prev_grid = (prev_flags & STORY_FLAG_CELL_ALIGN) != 0;
                        bool prev_slot2 = (prev_flags & STORY_FLAG_SLOT2) != 0;
                        if (!prev_story || prev_grid != grid_align || prev_slot2 != slot2)
                            break;
                        if (row_attr && row_attr[render_col - 1] != a)
                            break;
                        render_col--;
                    }
                    while (render_end < Term->wid) {
                        byte next_flags = story_row[render_end];
                        bool next_story = (next_flags & STORY_FLAG_USE) != 0;
                        bool next_grid = (next_flags & STORY_FLAG_CELL_ALIGN) != 0;
                        bool next_slot2 = (next_flags & STORY_FLAG_SLOT2) != 0;
                        if (!next_story || next_grid != grid_align || next_slot2 != slot2)
                            break;
                        if (row_attr && row_attr[render_end] != a)
                            break;
                        render_end++;
                    }
                }

                int render_run = render_end - render_col;
                const char* render_text = (can_extend_story && row_chars) ? (row_chars + render_col) : (s + offset);

                SDL_FRect clear_rect = {
                    (float)(render_col * d->cell_w),
                    (float)(y * d->cell_h),
                    (float)(render_run * d->cell_w),
                    (float)d->cell_h
                };
                SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(g_state.renderer, bg_col.r,
                    bg_col.g, bg_col.b, bg_col.a);
                SDL_RenderFillRect(g_state.renderer, &clear_rect);
                SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);

                if (use_story) {
                    if (grid_align)
                        sdl_render_story_text_grid(d, chunk_font, render_col, y, render_run, render_text, col);
                    else
                        sdl_render_story_text_free(d, chunk_font, render_col, y, render_run, render_text, col);
                } else {
                    if (utf8_has_non_ascii_n(render_text, render_run)) {
                        const char* font_path = config.monospace_font[0] != '\0'
                            ? config.monospace_font
                            : "lib/xtra/font/VictorMono-Medium.ttf";
                        TTF_Font* mono_font = sdl_acquire_mono_font_cells(font_path,
                            d->cell_w, d->cell_h);

                        if (mono_font)
                            sdl_render_mono_utf8_text_cells(d->font_atlas,
                                (d->font_atlas_cell_w > 0) ? d->font_atlas_cell_w : d->cell_w,
                                (d->font_atlas_cell_h > 0) ? d->font_atlas_cell_h : d->cell_h,
                                mono_font,
                                (float)d->cell_w, (float)d->cell_h, 0.0f,
                                render_col, y, render_run, render_text, col);
                        else
                            sdl_render_mono_text(d, render_col, y, render_run,
                                render_text, col);
                    } else {
                        sdl_render_mono_text(d, render_col, y, render_run, render_text, col);
                    }
                }

                offset += chunk_run;
            }
        } else {
            SDL_FRect clear_rect = {
                (float)(x * d->cell_w),
                (float)(y * d->cell_h),
                (float)(n * d->cell_w),
                (float)d->cell_h
            };
            SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(g_state.renderer, bg_col.r, bg_col.g,
                bg_col.b, bg_col.a);
            SDL_RenderFillRect(g_state.renderer, &clear_rect);
            SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
            sdl_render_story_text_free(d, story_font, x, y, n, s, col);
        }
    } else {
        if (y == 1 || y == 2) {
            log_trace("callback_sdl_text: USING MONO FONT for row %d: '%.30s'", y, s);
        }
        if (utf8_has_non_ascii_n(s, n)) {
            const char* font_path = config.monospace_font[0] != '\0'
                ? config.monospace_font
                : "lib/xtra/font/VictorMono-Medium.ttf";
            TTF_Font* mono_font = sdl_acquire_mono_font_cells(font_path,
                d->cell_w, d->cell_h);

            if (mono_font)
                sdl_render_mono_utf8_text_cells(d->font_atlas,
                    (d->font_atlas_cell_w > 0) ? d->font_atlas_cell_w : d->cell_w,
                    (d->font_atlas_cell_h > 0) ? d->font_atlas_cell_h : d->cell_h,
                    mono_font, (float)d->cell_w,
                    (float)d->cell_h, 0.0f, x, y, n, s, col);
            else
                sdl_render_mono_text(d, x, y, n, s, col);
        } else {
            sdl_render_mono_text(d, x, y, n, s, col);
        }
    }

    g_state.need_present = true;
    return 0;
}

void sdl_draw_tileset_sprite_ex(byte a, char c, const SDL_FRect* dst,
    bool icon, SDL_FlipMode flip)
{
    int mask;
    SDL_FRect src;

    if (!g_state.tileset || !dst)
        return;

    mask = icon ? 0x7F : TILE_INDEX_MASK;
    src.x = (float)(((byte)c & mask) * TILE_SIZE);
    src.y = (float)((a & mask) * TILE_SIZE);
    src.w = TILE_SIZE;
    src.h = TILE_SIZE;
    if (flip == SDL_FLIP_NONE)
        SDL_RenderTexture(g_state.renderer, g_state.tileset, &src, dst);
    else
        SDL_RenderTextureRotated(g_state.renderer, g_state.tileset, &src,
            dst, 0.0, NULL, flip);
}

void sdl_draw_tileset_sprite(byte a, char c, const SDL_FRect* dst,
    bool icon)
{
    sdl_draw_tileset_sprite_ex(a, c, dst, icon, SDL_FLIP_NONE);
}

/* Illusory walls retain their styled wall artwork as the foreground, but the
 * floor beneath them must show through as light exposes the disguise.  The
 * tileset is shared by every map pass (and by a few overlays), so scope the
 * alpha modulation to this one sprite and restore the complete prior state.
 * Multiplying the existing alpha keeps callers' atlas modulation intact. */
static void sdl_draw_illusory_wall_sprite(byte a, char c,
    const SDL_FRect* dst, SDL_FlipMode flip, int opacity)
{
    SDL_BlendMode old_blend;
    Uint8 old_r, old_g, old_b, old_a;
    Uint8 draw_a;

    if (!g_state.tileset || !dst)
        return;

    SDL_GetTextureBlendMode(g_state.tileset, &old_blend);
    SDL_GetTextureColorMod(g_state.tileset, &old_r, &old_g, &old_b);
    SDL_GetTextureAlphaMod(g_state.tileset, &old_a);

    opacity = MAX(0, MIN(255, opacity));
    draw_a = (Uint8)(((unsigned)old_a * (unsigned)opacity + 127) / 255);

    /* Alpha only reveals the already-rendered floor; retain the atlas colour
     * modulation set by the surrounding render pass. */
    SDL_SetTextureBlendMode(g_state.tileset, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(g_state.tileset, draw_a);
    sdl_draw_tileset_sprite_ex(a, c, dst, false, flip);

    SDL_SetTextureBlendMode(g_state.tileset, old_blend);
    SDL_SetTextureColorMod(g_state.tileset, old_r, old_g, old_b);
    SDL_SetTextureAlphaMod(g_state.tileset, old_a);
}

bool sdl_map_grid_is_player(int y, int x)
{
    return p_ptr && (y >= 0) && (x >= 0) && (y < p_ptr->cur_map_hgt)
        && (x < p_ptr->cur_map_wid) && (cave_m_idx[y][x] < 0);
}

enum {
    SDL_PLAYER_TILE_LEFT_ROW_ELF = 13,
    SDL_PLAYER_TILE_LEFT_ROW_DWARF_MAN = 14,
    SDL_PLAYER_TILE_RIGHT_ROW_ELF = 24,
    SDL_PLAYER_TILE_RIGHT_ROW_DWARF_MAN = 25
};

bool sdl_player_tile_directional_enabled(void)
{
    return op_ptr && mirror_player_tile_facing;
}

bool sdl_player_tile_handcrafted_enabled(void)
{
    return op_ptr && mirror_player_tile_facing && handcrafted_player_tile_facing;
}

bool sdl_player_tile_apply_horizontal_facing(int dir)
{
    switch (dir) {
    case 1:
    case 4:
    case 7:
        g_player_tile_facing_right = false;
        return true;
    case 3:
    case 6:
    case 9:
        g_player_tile_facing_right = true;
        return true;
    default:
        return false;
    }
}

bool sdl_player_tile_facing_right(void)
{
    int dir;

    if (!p_ptr || !sdl_player_tile_directional_enabled()) {
        g_player_tile_facing_right = false;
        return false;
    }

    if (playerturn <= 1 && p_ptr->previous_action[0] == ACTION_NOTHING
        && p_ptr->previous_action[1] == ACTION_NOTHING)
    {
        g_player_tile_facing_right = false;
    }

    dir = p_ptr->visual_facing_dir;
    if (sdl_player_tile_apply_horizontal_facing(dir))
        return g_player_tile_facing_right;

    dir = p_ptr->previous_action[0];
    (void)sdl_player_tile_apply_horizontal_facing(dir);

    return g_player_tile_facing_right;
}

byte sdl_player_tile_handcrafted_right_attr(byte a)
{
    switch (TILE_GET_INDEX(a))
    {
    case SDL_PLAYER_TILE_LEFT_ROW_ELF:
        return TILE_SET_INDEX(a, SDL_PLAYER_TILE_RIGHT_ROW_ELF);
    case SDL_PLAYER_TILE_LEFT_ROW_DWARF_MAN:
        return TILE_SET_INDEX(a, SDL_PLAYER_TILE_RIGHT_ROW_DWARF_MAN);
    default: return a;
    }
}

static byte sdl_horizontal_facing_from_dir(int dir)
{
    switch (dir) {
    case 1:
    case 4:
    case 7:
        return MONSTER_TILE_FACING_LEFT;
    case 3:
    case 6:
    case 9:
        return MONSTER_TILE_FACING_RIGHT;
    default:
        return MONSTER_TILE_FACING_NONE;
    }
}

static bool sdl_monster_tile_should_flip(int y, int x, byte a, char c)
{
    int m_idx;
    int r_idx;
    monster_type* m_ptr;
    monster_race* r_ptr;
    byte current_facing;

    if (!op_ptr || !mirror_monster_tile_facing || !p_ptr || !mon_list
        || !r_info || !z_info)
        return false;

    if ((y < 0) || (x < 0) || (y >= p_ptr->cur_map_hgt)
        || (x >= p_ptr->cur_map_wid))
        return false;

    m_idx = cave_m_idx[y][x];
    if (m_idx <= 0)
        return false;

    m_ptr = &mon_list[m_idx];
    if (!m_ptr->ml)
        return false;

    r_idx = (p_ptr->image) ? m_ptr->image_r_idx : m_ptr->r_idx;
    if ((r_idx <= 0) || (r_idx >= z_info->r_max))
        return false;

    r_ptr = &r_info[r_idx];
    if (r_ptr->tile_facing == MONSTER_TILE_FACING_NONE)
        return false;
    if (!(r_ptr->x_attr & TILE_FLAG) || !(((byte)r_ptr->x_char) & TILE_FLAG)
        || (TILE_GET_INDEX(a) != TILE_GET_INDEX(r_ptr->x_attr))
        || (TILE_GET_INDEX((byte)c) != TILE_GET_INDEX((byte)r_ptr->x_char)))
    {
        return false;
    }

    if (r_ptr->tile_facing == MONSTER_TILE_FACING_RANDOM)
        return m_ptr->visual_random_facing == MONSTER_TILE_FACING_RIGHT;

    current_facing = sdl_horizontal_facing_from_dir(m_ptr->visual_facing_dir);
    if (current_facing == MONSTER_TILE_FACING_NONE)
        current_facing = sdl_horizontal_facing_from_dir(m_ptr->previous_action[0]);
    if (current_facing == MONSTER_TILE_FACING_NONE)
        return false;

    return current_facing != r_ptr->tile_facing;
}

void sdl_draw_ascii_minimap_cell(byte a, char c, byte ta, char tc,
    const SDL_FRect* dst)
{
    byte draw_a = a;
    char draw_c = c;

    if (!dst)
        return;

    if ((byte)draw_c == ' ' && (byte)tc != ' ') {
        draw_a = ta;
        draw_c = tc;
    }

    if ((byte)draw_c == ' ')
        return;

    SDL_SetRenderDrawColor(g_state.renderer, angband_color_table[draw_a][1],
        angband_color_table[draw_a][2], angband_color_table[draw_a][3], 255);
    SDL_RenderFillRect(g_state.renderer, dst);
}

bool sdl_rage_grid_filter_active(int y, int x)
{
    u16b info;

    if (!p_ptr || p_ptr->is_dead || !p_ptr->rage)
        return false;
    if ((y < 0) || (x < 0) || (y >= p_ptr->cur_map_hgt)
        || (x >= p_ptr->cur_map_wid))
    {
        return false;
    }
    info = cave_info[y][x];
    if (!(info & (CAVE_MARK | CAVE_SEEN)))
        return false;
    if ((p_ptr->rage || g_labyrinth_view_active) && !(info & CAVE_SEEN))
        return false;

    return true;
}

bool sdl_rage_wall_tint_active(int y, int x)
{
    byte feat;

    if (!sdl_rage_grid_filter_active(y, x))
        return false;

    feat = f_info[cave_feat[y][x]].mimic;
    return FEAT_IS_WALL(feat)
        && (feat != FEAT_RUBBLE);
}

bool sdl_rage_floor_tint_active(int y, int x)
{
    byte feat;

    if (!sdl_rage_grid_filter_active(y, x))
        return false;

    if (cave_floorlike_bold(y, x))
        return true;

    feat = f_info[cave_feat[y][x]].mimic;
    return FEAT_IS_TRAP(feat)
        || ((feat >= FEAT_STAIR_HEAD) && (feat <= FEAT_STAIR_TAIL))
        || ((feat >= FEAT_FORGE_HEAD) && (feat <= FEAT_FORGE_TAIL))
        || (feat == FEAT_SUNLIGHT)
        || (feat == FEAT_RUBBLE);
}

bool sdl_rage_visible_floor_object(int y, int x)
{
    object_type* o_ptr;
    byte feat;

    if (!sdl_rage_grid_filter_active(y, x))
        return false;

    feat = f_info[cave_feat[y][x]].mimic;
    if ((feat != FEAT_FLOOR) && (feat != FEAT_SUNLIGHT))
        return false;

    for (o_ptr = get_first_object(y, x); o_ptr;
         o_ptr = get_next_object(o_ptr))
    {
        if (object_is_visible(o_ptr))
            return true;
    }

    return false;
}

bool sdl_rage_base_floor_tint_active(int y, int x)
{
    if (!sdl_rage_floor_tint_active(y, x))
        return false;

    return cave_m_idx[y][x] == 0 && !sdl_rage_visible_floor_object(y, x)
        && cave_floorlike_bold(y, x);
}

bool sdl_rage_base_object_tint_active(int y, int x)
{
    if (!sdl_rage_visible_floor_object(y, x))
        return false;

    return cave_m_idx[y][x] == 0;
}

u32b sdl_rage_wall_filter_hash(int y, int x, u32b phase)
{
    u32b h = (u32b)x * 374761393u;

    h ^= (u32b)y * 668265263u;
    h ^= phase * 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return h;
}

void sdl_restore_tileset_mod(void)
{
    if (!g_state.tileset)
        return;

    SDL_SetTextureColorMod(g_state.tileset, 255, 255, 255);
    SDL_SetTextureAlphaMod(g_state.tileset, 255);
}

SDL_Rect sdl_frect_to_clip_rect(const SDL_FRect* rect)
{
    SDL_Rect clip = { 0, 0, 0, 0 };

    if (!rect)
        return clip;

    clip.x = (int)rect->x;
    clip.y = (int)rect->y;
    clip.w = (int)(rect->w + 0.5f);
    clip.h = (int)(rect->h + 0.5f);
    return clip;
}

void sdl_draw_rage_tile_filter(byte a, char c, int y, int x,
    const SDL_FRect* dst)
{
    SDL_Color tint = g_state.palette[TERM_RED];
    SDL_Rect old_clip;
    SDL_Rect base_clip;
    bool had_clip;
    u32b phase;
    u32b hash;

    if (!dst)
        return;

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, tint.r, tint.g, tint.b, 24);
    SDL_RenderFillRect(g_state.renderer, dst);

    if (!g_state.tileset || !(a & TILE_FLAG) || !(((byte)c) & TILE_FLAG))
        return;

    had_clip = SDL_RenderClipEnabled(g_state.renderer);
    if (had_clip)
        SDL_GetRenderClipRect(g_state.renderer, &old_clip);

    base_clip = sdl_frect_to_clip_rect(dst);
    if (base_clip.w <= 0 || base_clip.h <= 0)
        return;
    if (had_clip) {
        SDL_Rect clipped;

        if (!SDL_GetRectIntersection(&base_clip, &old_clip, &clipped))
            return;
        base_clip = clipped;
    }

    phase = (u32b)(SDL_GetTicks() / 120u);
    hash = sdl_rage_wall_filter_hash(y, x, phase);

    SDL_SetTextureColorMod(g_state.tileset, 255, 96, 80);
    SDL_SetTextureAlphaMod(g_state.tileset, 34);

    for (int band = 0; band < 4; band++) {
        SDL_Rect band_clip = base_clip;
        SDL_FRect shifted = *dst;
        SDL_Rect final_clip;
        int y0 = base_clip.y + (base_clip.h * band) / 4;
        int y1 = base_clip.y + (base_clip.h * (band + 1)) / 4;
        int offset_pick = (int)((hash >> (band * 5)) & 0x03);
        int offset = 0;

        if (offset_pick == 0)
            offset = -1;
        else if (offset_pick == 1)
            offset = 1;
        else if ((band == 1) || (band == 3))
            offset = ((hash >> (band + 17)) & 0x01) ? 1 : -1;

        band_clip.y = y0;
        band_clip.h = y1 - y0;
        if (band_clip.h <= 0)
            continue;

        if (had_clip) {
            if (!SDL_GetRectIntersection(&band_clip, &old_clip, &final_clip))
                continue;
        } else {
            final_clip = band_clip;
        }

        SDL_SetRenderClipRect(g_state.renderer, &final_clip);
        shifted.x += (float)offset;
        sdl_draw_tileset_sprite(a, c, &shifted, false);
    }

    SDL_SetRenderClipRect(g_state.renderer, had_clip ? &old_clip : NULL);
    sdl_restore_tileset_mod();
}

/* A trap the player has rewired (re-keyed to catch monsters). */
static bool sdl_rewired_trap_tint_active(int y, int x)
{
    if ((y < 0) || (x < 0) || !cave_rewired)
        return false;

    return cave_rewired[y][x] && cave_trap_bold(y, x);
}

/* A steady violet wash marks a rewired trap in graphical tile mode, the
 * counterpart of the ASCII glyph recolour done in map_info(). */
static void sdl_draw_rewired_trap_tint(const SDL_FRect* dst)
{
    SDL_Color tint = g_state.palette[TERM_VIOLET];

    if (!dst)
        return;

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, tint.r, tint.g, tint.b, 90);
    SDL_RenderFillRect(g_state.renderer, dst);
}

static float sdl_map_monster_overlay_scale(void)
{
#ifdef SIL_MOBILE
    return 1.3f;
#else
    return 1.0f;
#endif
}

/* Overview maps compress the dungeon into small retained-texture cells.  Keep
 * status indicators subordinate to the creature tile there; the ordinary map
 * still uses the full, mobile-readable overlay scale above. */
static const float sdl_overview_status_icon_scale = 0.70f;

static float sdl_map_monster_health_bar_height(const SDL_FRect* cell)
{
    float height;
    float scale = sdl_map_monster_overlay_scale();

    if (!cell)
        return 0.0f;

    height = cell->h * 0.16f * scale;
    if (height < 2.0f * scale)
        height = 2.0f * scale;
    if (height > 5.0f * scale)
        height = 5.0f * scale;

    return height;
}

static float sdl_map_monster_health_bar_y(const SDL_FRect* cell)
{
    if (!cell)
        return 0.0f;

    return cell->y + MAX(1.0f, cell->h * 0.05f);
}

static float sdl_map_monster_health_bar_bottom(const SDL_FRect* cell)
{
    if (!cell)
        return 0.0f;

    return sdl_map_monster_health_bar_y(cell)
        + sdl_map_monster_health_bar_height(cell);
}

static bool sdl_map_monster_health_bar_visible(int y, int x)
{
    int m_idx;
    monster_type* m_ptr;

    if (!styled_monster_tile_health_bars || !p_ptr || p_ptr->image)
        return false;
    if (y < 0 || x < 0 || y >= p_ptr->cur_map_hgt
        || x >= p_ptr->cur_map_wid)
    {
        return false;
    }
    if (!p_ptr->is_dead && (p_ptr->rage || g_labyrinth_view_active)
        && !(cave_info[y][x] & CAVE_SEEN))
    {
        return false;
    }

    m_idx = cave_m_idx[y][x];
    if (m_idx <= 0 || m_idx >= mon_max)
        return false;

    m_ptr = &mon_list[m_idx];
    if (!m_ptr->r_idx || !m_ptr->ml || m_ptr->hp <= 0 || m_ptr->maxhp <= 0)
        return false;
    if (!monster_health_bar_allowed(m_ptr))
        return false;
    if (m_ptr->alertness < ALERTNESS_UNWARY)
        return false;
    if (op_ptr->monster_tile_health_bar_mode
            == MONSTER_TILE_HEALTH_BARS_DAMAGED_ONLY
        && m_ptr->hp >= m_ptr->maxhp)
    {
        return false;
    }

    return true;
}

static bool sdl_map_player_health_bar_visible(int y, int x)
{
    return op_ptr && styled_player_tile_health_bar && p_ptr
        && !p_ptr->is_dead && p_ptr->mhp > 0
        && sdl_map_grid_is_player(y, x);
}

static void sdl_draw_map_health_bar(const SDL_FRect* cell, int hp, int maxhp)
{
    long scaled;
    float scale = sdl_map_monster_overlay_scale();
    float margin;
    float height;
    float width;
    SDL_FRect bar;

    if (!cell || maxhp <= 0)
        return;

    scaled = ((long)hp * 255L + (long)maxhp - 1L) / (long)maxhp;
    if (scaled < 1L)
        scaled = 1L;
    if (scaled > 255L)
        scaled = 255L;

    margin = MAX(1.0f, cell->w * 0.10f);
    width = cell->w - margin * 2.0f;
    if (scale > 1.0f)
    {
        float min_margin = MAX(1.0f, cell->w * 0.03f);
        float max_width = cell->w - min_margin * 2.0f;

        width *= scale;
        if (width > max_width)
            width = max_width;
        margin = (cell->w - width) * 0.5f;
    }
    height = sdl_map_monster_health_bar_height(cell);

    bar = (SDL_FRect){
        .x = cell->x + margin,
        .y = sdl_map_monster_health_bar_y(cell),
        .w = width,
        .h = height,
    };
    sdl_render_health_bar_rect(&bar, (byte)scaled,
        health_attr(hp, maxhp));
}

static void sdl_draw_map_tile_health_bar(int y, int x,
    const SDL_FRect* cell)
{
    if (sdl_map_player_health_bar_visible(y, x))
        sdl_draw_map_health_bar(cell, p_ptr->chp, p_ptr->mhp);
    else if (sdl_map_monster_health_bar_visible(y, x))
    {
        const monster_type* m_ptr = &mon_list[cave_m_idx[y][x]];

        sdl_draw_map_health_bar(cell, m_ptr->hp, m_ptr->maxhp);
    }
}

static float sdl_status_icon_clampf(float value, float min_value,
    float max_value)
{
    if (value < min_value)
        return min_value;
    if (value > max_value)
        return max_value;
    return value;
}

static void sdl_status_icon_set_color(SDL_Color color, Uint8 alpha)
{
    SDL_SetRenderDrawColor(g_state.renderer, color.r, color.g, color.b,
        alpha);
}

static void sdl_status_icon_fill_disc(float cx, float cy, float radius)
{
    float half_cross = MAX(1.0f, radius * 0.55f);
    SDL_FRect horizontal = {
        cx - radius, cy - half_cross, radius * 2.0f, half_cross * 2.0f
    };
    SDL_FRect vertical = {
        cx - half_cross, cy - radius, half_cross * 2.0f, radius * 2.0f
    };

    SDL_RenderFillRect(g_state.renderer, &horizontal);
    SDL_RenderFillRect(g_state.renderer, &vertical);
}

static void sdl_draw_pixel_sleep_marker(const SDL_FRect* cell,
    float icon_scale)
{
    float size;
    float scale = sdl_map_monster_overlay_scale() * icon_scale;
    float margin;
    float radius;
    float cx;
    float cy;
    SDL_Color shadow = { 0, 0, 0, 180 };
    SDL_Color dot = sdl_color_from_attr(TERM_L_BLUE);

    if (!cell)
        return;

    size = MIN(cell->w, cell->h);
    margin = sdl_status_icon_clampf(size * 0.08f * scale,
        1.0f * scale, 4.0f * scale);
    radius = sdl_status_icon_clampf(size * 0.08f * scale,
        1.5f * scale, 4.0f * scale);
    cx = cell->x + cell->w - margin - radius;
    cy = cell->y + margin + radius;

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    sdl_status_icon_set_color(shadow, shadow.a);
    sdl_status_icon_fill_disc(cx + 1.0f, cy + 1.0f, radius + 0.75f);
    sdl_status_icon_set_color(dot, 245);
    sdl_status_icon_fill_disc(cx, cy, radius);
}

static void sdl_draw_eye_outline(const SDL_FRect* eye, float offset,
    SDL_Color color, Uint8 alpha)
{
    float lx = eye->x + offset;
    float rx = eye->x + eye->w + offset;
    float tx = eye->x + eye->w * 0.5f + offset;
    float by = eye->y + eye->h + offset;
    float cy = eye->y + eye->h * 0.5f + offset;
    float ty = eye->y + offset;

    sdl_status_icon_set_color(color, alpha);
    SDL_RenderLine(g_state.renderer, lx, cy, tx, ty);
    SDL_RenderLine(g_state.renderer, tx, ty, rx, cy);
    SDL_RenderLine(g_state.renderer, rx, cy, tx, by);
    SDL_RenderLine(g_state.renderer, tx, by, lx, cy);
}

static void sdl_draw_pixel_los_marker(const SDL_FRect* cell,
    bool avoid_health_bar, float icon_scale)
{
    float size;
    float margin;
    float top;
    float right_limit;
    float bottom_limit;
    float scale;
    float pupil;
    bool stealth_eye;
    SDL_FRect eye;
    SDL_FRect backing;
    SDL_FRect pupil_rect;
    SDL_Color shadow = { 0, 0, 0, 190 };
    SDL_Color outline = sdl_color_from_attr(TERM_L_RED);
    SDL_Color iris = sdl_color_from_attr(TERM_WHITE);

    if (!cell)
        return;

    size = MIN(cell->w, cell->h);
    stealth_eye = p_ptr && p_ptr->stealth_mode;
    scale = (stealth_eye ? 1.5f : 1.0f)
        * sdl_map_monster_overlay_scale() * icon_scale;
    margin = sdl_status_icon_clampf(size * 0.08f * scale,
        1.0f * scale, 4.0f * scale);
    top = cell->y + margin;
    if (avoid_health_bar)
        top = MAX(top, sdl_map_monster_health_bar_bottom(cell) + 1.0f);
    eye = (SDL_FRect){
        .x = cell->x + margin,
        .y = top,
        .w = sdl_status_icon_clampf(size * 0.36f * scale,
            5.0f * scale, 12.0f * scale),
        .h = sdl_status_icon_clampf(size * 0.22f * scale,
            3.0f * scale, 8.0f * scale),
    };
    right_limit = cell->x + cell->w - margin;
    bottom_limit = cell->y + cell->h - margin;
    if (eye.x + eye.w > right_limit)
        eye.x = right_limit - eye.w;
    if (eye.x < cell->x + 1.0f)
        eye.x = cell->x + 1.0f;
    if (eye.y + eye.h > bottom_limit)
        eye.y = MAX(top, bottom_limit - eye.h);

    pupil = sdl_status_icon_clampf(size * 0.08f * scale,
        1.5f * scale, 3.0f * scale);
    backing = (SDL_FRect){
        .x = eye.x - 1.0f,
        .y = eye.y - 1.0f,
        .w = eye.w + 2.0f,
        .h = eye.h + 2.0f,
    };
    pupil_rect = (SDL_FRect){
        .x = eye.x + eye.w * 0.5f - pupil * 0.5f,
        .y = eye.y + eye.h * 0.5f - pupil * 0.5f,
        .w = pupil,
        .h = pupil,
    };

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    sdl_status_icon_set_color(shadow, 150);
    SDL_RenderFillRect(g_state.renderer, &backing);
    sdl_draw_eye_outline(&eye, 1.0f, shadow, shadow.a);
    sdl_draw_eye_outline(&eye, 0.0f, outline, 245);
    if (stealth_eye)
    {
        sdl_draw_eye_outline(&eye, -1.0f, outline, 220);
        sdl_draw_eye_outline(&eye, 1.0f, outline, 220);
    }
    pupil_rect.x += 1.0f;
    pupil_rect.y += 1.0f;
    pupil_rect.w += 1.0f;
    pupil_rect.h += 1.0f;
    sdl_status_icon_set_color(shadow, shadow.a);
    SDL_RenderFillRect(g_state.renderer, &pupil_rect);
    pupil_rect.x -= 1.0f;
    pupil_rect.y -= 1.0f;
    pupil_rect.w -= 1.0f;
    pupil_rect.h -= 1.0f;
    sdl_status_icon_set_color(iris, 245);
    SDL_RenderFillRect(g_state.renderer, &pupil_rect);
}

static void sdl_draw_pixel_alert_marker(const SDL_FRect* cell, bool fleeing,
    bool avoid_health_bar, float icon_scale)
{
    float size;
    float scale = sdl_map_monster_overlay_scale() * icon_scale;
    float margin;
    float top;
    float width;
    float stem_h;
    float dot_size;
    SDL_FRect stem;
    SDL_FRect dot;
    SDL_Color shadow = { 0, 0, 0, 190 };
    SDL_Color alert = sdl_color_from_attr(fleeing ? TERM_VIOLET : TERM_YELLOW);

    if (!cell)
        return;

    size = MIN(cell->w, cell->h);
    margin = sdl_status_icon_clampf(size * 0.08f * scale,
        1.0f * scale, 4.0f * scale);
    top = cell->y + margin;
    if (avoid_health_bar)
        top = MAX(top, sdl_map_monster_health_bar_bottom(cell) + 1.0f);
    width = sdl_status_icon_clampf(size * 0.075f * scale,
        1.5f * scale, 3.2f * scale);
    stem_h = sdl_status_icon_clampf(size * 0.27f * scale,
        4.0f * scale, 11.0f * scale);
    dot_size = sdl_status_icon_clampf(width * 1.25f,
        2.0f * scale, 4.0f * scale);

    stem = (SDL_FRect){
        .x = cell->x + cell->w - margin - width,
        .y = top,
        .w = width,
        .h = stem_h,
    };
    dot = (SDL_FRect){
        .x = stem.x + width * 0.5f - dot_size * 0.5f,
        .y = stem.y + stem_h + MAX(1.0f, width * 0.55f),
        .w = dot_size,
        .h = dot_size,
    };

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    sdl_status_icon_set_color(shadow, shadow.a);
    stem.x += 1.0f;
    stem.y += 1.0f;
    dot.x += 1.0f;
    dot.y += 1.0f;
    SDL_RenderFillRect(g_state.renderer, &stem);
    SDL_RenderFillRect(g_state.renderer, &dot);

    stem.x -= 1.0f;
    stem.y -= 1.0f;
    dot.x -= 1.0f;
    dot.y -= 1.0f;
    sdl_status_icon_set_color(alert, 245);
    SDL_RenderFillRect(g_state.renderer, &stem);
    SDL_RenderFillRect(g_state.renderer, &dot);
}

static bool sdl_monster_can_see_player_for_status_icon(monster_type* m_ptr)
{
    const monster_race* r_ptr;

    if (!m_ptr || !m_ptr->r_idx || !p_ptr)
        return false;
    if (monster_race_is_vala(m_ptr->r_idx))
        return false;
    if (m_ptr->alertness < ALERTNESS_UNWARY)
        return false;

    r_ptr = &r_info[m_ptr->r_idx];
    if (r_ptr->flags1 & (RF1_PEACEFUL))
        return false;
    /* Keep the stealth indicator on the same recognition rule as its roll. */
    return monster_has_visual_perception_bonus(m_ptr);
}

static void sdl_map_monster_status_icons_from_live_state(int y, int x,
    bool* sleep, bool* seen, bool* alert, bool* alert_fleeing)
{
    int m_idx;
    monster_type* m_ptr;

    if (!sleep || !seen || !alert || !alert_fleeing || !p_ptr)
        return;
    if (y < 0 || x < 0 || y >= p_ptr->cur_map_hgt
        || x >= p_ptr->cur_map_wid)
    {
        return;
    }
    if (!p_ptr->is_dead && (p_ptr->rage || g_labyrinth_view_active)
        && !(cave_info[y][x] & CAVE_SEEN))
    {
        return;
    }

    m_idx = cave_m_idx[y][x];
    if (m_idx <= 0 || m_idx >= mon_max)
        return;

    m_ptr = &mon_list[m_idx];
    if (!m_ptr->r_idx || !m_ptr->ml
        || monster_race_is_vala(m_ptr->r_idx))
    {
        return;
    }

    if (sleep_icon && m_ptr->alertness < ALERTNESS_UNWARY)
        *sleep = true;
    if (m_ptr->alertness >= ALERTNESS_ALERT)
    {
        *alert = true;
        *alert_fleeing = (m_ptr->stance == STANCE_FLEEING);
    }
    if (stealth_vision && sdl_monster_can_see_player_for_status_icon(m_ptr))
        *seen = true;
}

static void sdl_draw_map_monster_status_icons(bool sleep, bool seen,
    bool alert, bool alert_fleeing, bool avoid_health_bar,
    const SDL_FRect* dst, float icon_scale)
{
    SDL_FRect scaled_dst;
    const SDL_FRect* icon_dst = dst;

    if (!dst)
        return;

    if (icon_scale <= 0.0f)
        return;

    if (pixel_monster_status_icons)
    {
        if (seen)
            sdl_draw_pixel_los_marker(dst, avoid_health_bar, icon_scale);
        if (sleep)
            sdl_draw_pixel_sleep_marker(dst, icon_scale);
        if (alert)
            sdl_draw_pixel_alert_marker(dst, alert_fleeing,
                avoid_health_bar, icon_scale);
        return;
    }

    if (icon_scale != 1.0f)
    {
        scaled_dst = (SDL_FRect){
            .x = dst->x + dst->w * (1.0f - icon_scale) * 0.5f,
            .y = dst->y + dst->h * (1.0f - icon_scale) * 0.5f,
            .w = dst->w * icon_scale,
            .h = dst->h * icon_scale,
        };
        icon_dst = &scaled_dst;
    }

    if (sleep) {
        byte icon_a = misc_to_attr[ICON_SLEEPING];
        byte icon_c = (byte)misc_to_char[ICON_SLEEPING];
        if ((icon_a & TILE_FLAG) && (icon_c & TILE_FLAG))
            sdl_draw_tileset_sprite(icon_a, (char)icon_c, icon_dst, true);
    }

    if (seen) {
        byte icon_a = misc_to_attr[ICON_MONSTER_SEES_PLAYER];
        byte icon_c = (byte)misc_to_char[ICON_MONSTER_SEES_PLAYER];
        if ((icon_a & TILE_FLAG) && (icon_c & TILE_FLAG))
            sdl_draw_tileset_sprite(icon_a, (char)icon_c, icon_dst, true);
    }

    if (alert) {
        byte icon_a = misc_to_attr[ICON_ALERT];
        byte icon_c = (byte)misc_to_char[ICON_ALERT];
        if ((icon_a & TILE_FLAG) && (icon_c & TILE_FLAG))
            sdl_draw_tileset_sprite(icon_a, (char)icon_c, icon_dst, true);
    }
}

static void sdl_draw_illusion_debug_dot(int y, int x, const SDL_FRect* dst)
{
    if (!cave_illusion_debug_marked(y, x)) return;
    Uint8 r, g, b, a;
    SDL_GetRenderDrawColor(g_state.renderer, &r, &g, &b, &a);
    float size = MIN(MIN(dst->w, dst->h),
        MAX(1.0f, SDL_floorf(MIN(dst->w, dst->h) * 0.20f)));
    float rim = MIN(MIN(dst->w, dst->h), size + 2.0f);
    SDL_FRect border = {dst->x + (dst->w - rim) / 2,
        dst->y + (dst->h - rim) / 2, rim, rim};
    SDL_FRect dot = {dst->x + (dst->w - size) / 2,
        dst->y + (dst->h - size) / 2, size, size};
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(g_state.renderer, &border);
    SDL_SetRenderDrawColor(g_state.renderer, 255, 230, 40, 255);
    SDL_RenderFillRect(g_state.renderer, &dot);
    SDL_SetRenderDrawColor(g_state.renderer, r, g, b, a);
}

static void sdl_draw_map_tile_layers_at_status_scale(int dy, int dx, byte a,
    char c, byte ta, char tc, const SDL_FRect* dst, float status_icon_scale)
{
    bool terrain_tile = (ta & TILE_FLAG) && (((byte)tc) & TILE_FLAG);
    bool base_tile = (a & TILE_FLAG) && (((byte)c) & TILE_FLAG);
    bool ui_background = !terrain_tile && ta >= TERM_UI_SELECTED && tc == ' ';
    bool glow = (a & GRAPHICS_GLOW_MASK) != 0;
    bool alert = (((byte)c) & GRAPHICS_ALERT_MASK) != 0;
    bool alert_fleeing = false;
    bool seen = (((byte)tc) & GRAPHICS_SEEN_MASK) != 0;
    bool sleep = !ui_background && (ta & GRAPHICS_SLEEP_MASK) != 0;
    bool tile_mode = g_state.use_tiles && g_state.tileset;
    bool health_bar_visible;
    bool fixture_drawn = false;
    bool material_edge_drawn = false;
    bool fixture_cell = false;
    bool illusion_wall = dy >= 0 && dx >= 0 && p_ptr
        && dy < p_ptr->cur_map_hgt && dx < p_ptr->cur_map_wid
        && cave_feat[dy][dx] == FEAT_ILLUSORY_WALL
        && (cave_info[dy][dx] & CAVE_MARK)
        && (p_ptr->is_dead || !(p_ptr->rage || g_labyrinth_view_active)
            || (cave_info[dy][dx] & CAVE_SEEN));

    if (!dst)
        return;

    health_bar_visible = sdl_map_monster_health_bar_visible(dy, dx)
        || sdl_map_player_health_bar_visible(dy, dx);

    if (pixel_monster_status_icons)
        sdl_map_monster_status_icons_from_live_state(dy, dx, &sleep, &seen,
            &alert, &alert_fleeing);

    if (ui_background)
    {
        byte bg_attr = (byte)(ta - TERM_UI_SELECTED);

        SDL_SetRenderDrawColor(g_state.renderer,
            angband_color_table[bg_attr][1],
            angband_color_table[bg_attr][2],
            angband_color_table[bg_attr][3], 255);
    }
    else
    {
        SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    }
    SDL_RenderFillRect(g_state.renderer, dst);

    if (!tile_mode) {
        sdl_draw_ascii_minimap_cell(a, c, ta, tc, dst);
        sdl_draw_map_tile_health_bar(dy, dx, dst);
        return;
    }

    if (!terrain_tile && !base_tile)
    {
        sdl_draw_illusion_debug_dot(dy, dx, dst);
        return;
    }

    /* Terrain underlay. An illusory wall is authored as a wall tile so its
     * styled masonry remains the foreground, but its real surface is the
     * current cell's styled floor. Draw the wall exactly once over that floor. */
    if (terrain_tile) {
        if (illusion_wall) {
            byte floor_a = 0;
            char floor_c = 0;

            map_info_floor_terrain(dy, dx, &floor_a, &floor_c);
            if ((floor_a & TILE_FLAG) && (((byte)floor_c) & TILE_FLAG))
                sdl_draw_tileset_sprite(floor_a, floor_c, dst, false);
            sdl_draw_illusory_wall_sprite(ta, tc, dst, SDL_FLIP_NONE,
                cave_illusion_opacity(dy, dx));
        } else {
            sdl_draw_tileset_sprite(ta, tc, dst, false);
        }
    }
    if (terrain_tile && dy >= 0 && dx >= 0 && p_ptr
        && dy < p_ptr->cur_map_hgt && dx < p_ptr->cur_map_wid)
        fixture_cell = cave_fixture_at(dy, dx) != CAVE_FIXTURE_NONE;
    if (terrain_tile && !illusion_wall && fixture_cell) {
        /* Opaque wall fixtures must remain on top of the transition pixels. */
        material_edge_drawn = sdl_material_edge_draw(dy, dx, ta, tc, dst, false);
        fixture_drawn = sdl_idle_animation_draw(dy, dx, dst);
    } else if (terrain_tile && !illusion_wall) {
        /* Liquid and bridge layers own their surface pixels. Ordinary floor
         * materials use the same outline-free connection pass. */
        fixture_drawn = sdl_idle_animation_draw(dy, dx, dst);
        material_edge_drawn = sdl_material_edge_draw(dy, dx, ta, tc, dst, fixture_drawn);
    }
    if (sdl_rage_wall_tint_active(dy, dx) && (cave_m_idx[dy][dx] != 0))
        sdl_draw_rage_tile_filter(ta, tc, dy, dx, dst);
    else if (sdl_rage_floor_tint_active(dy, dx))
        sdl_draw_rage_tile_filter(ta, tc, dy, dx, dst);

    if ((dy >= 0) && (dx >= 0) && p_ptr && (dy < p_ptr->cur_map_hgt)
        && (dx < p_ptr->cur_map_wid))
    {
        u16b info = cave_info[dy][dx];
        bool hide_square = (!p_ptr->is_dead)
            && (p_ptr->rage || g_labyrinth_view_active)
            && !(info & (CAVE_SEEN));

        if (!hide_square) {
            s16b m_idx = cave_m_idx[dy][dx];
            bool creature_visible = (m_idx < 0)
                || ((m_idx > 0) && mon_list[m_idx].ml);

            if (creature_visible && (info & (CAVE_MARK))) {
                byte feat = cave_feat[dy][dx];
                feat = f_info[feat].mimic;

                if (FEAT_IS_TRAP(feat)
                    || ((feat >= FEAT_STAIR_HEAD) && (feat <= FEAT_STAIR_TAIL))
                    || ((feat >= FEAT_FORGE_HEAD) && (feat <= FEAT_FORGE_TAIL))
                    || (feat == FEAT_SUNLIGHT))
                {
                    feature_type* f_ptr = &f_info[feat];
                    byte feat_a = f_ptr->x_attr;
                    char feat_c = f_ptr->x_char;

                    if ((use_graphics == GRAPHICS_MICROCHASM)
                        && feat_supports_lighting(feat)) {
                        bool is_dark = p_ptr->blind
                            || ((cave_light[dy][dx] <= 0)
                                && !(info & (CAVE_GLOW)));
                        if (is_dark || !(info & (CAVE_SEEN)))
                            feat_c += 1;
                    }

                    sdl_draw_tileset_sprite(feat_a, feat_c, dst, false);
                }
            }

            /* Keep a floor item visible beneath the player tile. */
            if (m_idx < 0) {
                byte feat = cave_feat[dy][dx];

                if ((feat == FEAT_FLOOR) || (feat == FEAT_SUNLIGHT)
                    || (feat == FEAT_WATER) || (feat == FEAT_DEEP_WATER) || (feat == FEAT_LAVA)
                    || (FEAT_IS_ICE(feat)) || (feat == FEAT_POISON)
                    || FEAT_IS_BRIDGE(feat)) {
                    object_type* o_ptr;

                    for (o_ptr = get_first_object(dy, dx); o_ptr;
                         o_ptr = get_next_object(o_ptr)) {
                        if (object_is_visible(o_ptr)) {
                            byte obj_a = object_attr(o_ptr);
                            byte obj_c = (byte)object_char(o_ptr);

                            if ((obj_a & TILE_FLAG) && (obj_c & TILE_FLAG))
                            {
                                sdl_draw_tileset_sprite(obj_a, (char)obj_c,
                                    dst, false);
                                if (sdl_rage_visible_floor_object(dy, dx))
                                    sdl_draw_rage_tile_filter(obj_a,
                                        (char)obj_c, dy, dx, dst);
                            }

                            break;
                        }
                    }
                }
            }
        }
    }

    if (glow) {
        byte icon_a = misc_to_attr[ICON_GLOW];
        byte icon_c = (byte)misc_to_char[ICON_GLOW];
        if ((icon_a & TILE_FLAG) && (icon_c & TILE_FLAG))
            sdl_draw_tileset_sprite(icon_a, (char)icon_c, dst, true);
    }

    /* Base tile */
    if (base_tile && !((fixture_drawn || material_edge_drawn || illusion_wall)
            && (a & TILE_INDEX_MASK) == (ta & TILE_INDEX_MASK)
            && ((byte)c & TILE_INDEX_MASK) == ((byte)tc & TILE_INDEX_MASK))) {
        byte draw_a = a;
        SDL_FlipMode flip = SDL_FLIP_NONE;

        if (sdl_map_grid_is_player(dy, dx) && sdl_player_tile_facing_right())
        {
            if (sdl_player_tile_handcrafted_enabled())
                draw_a = sdl_player_tile_handcrafted_right_attr(a);
            else
                flip = SDL_FLIP_HORIZONTAL;
        }
        else if (sdl_monster_tile_should_flip(dy, dx, a, c))
        {
            flip = SDL_FLIP_HORIZONTAL;
        }

        sdl_draw_tileset_sprite_ex(draw_a, c, dst, false, flip);
    }

    if (sdl_rage_wall_tint_active(dy, dx) && (cave_m_idx[dy][dx] == 0))
        sdl_draw_rage_tile_filter(a, c, dy, dx, dst);
    else if (sdl_rage_base_object_tint_active(dy, dx))
        sdl_draw_rage_tile_filter(a, c, dy, dx, dst);
    else if (sdl_rage_base_floor_tint_active(dy, dx))
        sdl_draw_rage_tile_filter(a, c, dy, dx, dst);

    /* Mark a rewired trap with a steady violet wash (tile mode) */
    if (sdl_rewired_trap_tint_active(dy, dx))
        sdl_draw_rewired_trap_tint(dst);

    if (health_bar_visible)
        sdl_draw_map_tile_health_bar(dy, dx, dst);
    sdl_draw_map_monster_status_icons(sleep, seen, alert, alert_fleeing,
        health_bar_visible, dst, status_icon_scale);
    sdl_draw_illusion_debug_dot(dy, dx, dst);
}

void sdl_draw_map_tile_layers_at(int dy, int dx, byte a, char c, byte ta,
    char tc, const SDL_FRect* dst)
{
    sdl_draw_map_tile_layers_at_status_scale(dy, dx, a, c, ta, tc, dst,
        1.0f);
}

bool sdl_minimap_hint_source_valid(const hint_message_meta* meta)
{
    return sdl_minimap_hint_source_in_bounds(meta);
}

typedef enum sdl_hint_destination_display {
    SDL_HINT_DESTINATION_HIDDEN = 0,
    SDL_HINT_DESTINATION_AREA
} sdl_hint_destination_display;

static bool sdl_minimap_hint_destination_valid(
    const hint_message_meta* meta, const hint_message_destination* destination)
{
    return meta && destination
        && destination->kind > HINT_DESTINATION_NONE
        && destination->kind <= HINT_DESTINATION_FIXED_QUEST_SITE
        && sdl_minimap_focus_point_valid(meta->source_y, meta->source_x)
        && sdl_minimap_focus_point_valid(destination->y, destination->x)
        && destination->min_dist >= 0
        && destination->max_dist >= destination->min_dist;
}

static monster_type* sdl_minimap_hint_destination_monster(int r_idx)
{
    if (r_idx <= 0)
        return NULL;

    for (int i = 1; i < mon_max; ++i) {
        if (mon_list[i].r_idx == r_idx)
            return &mon_list[i];
    }
    return NULL;
}

static bool sdl_minimap_hint_destination_artefact_found(
    const hint_message_destination* destination)
{
    bool present = false;

    if (!destination)
        return true;
    if (destination->id > 0 && z_info && a_info
        && destination->id < z_info->art_max)
    {
        const artefact_type* a_ptr = &a_info[destination->id];

        if ((a_ptr->seen & ART_SEEN_PHYSICAL) || a_ptr->found_num > 0)
            return true;
    }

    for (int i = 1; i < o_max; ++i) {
        const object_type* o_ptr = &o_list[i];

        if (!o_ptr->k_idx || o_ptr->held_m_idx)
            continue;
        if (destination->id > 0) {
            if (o_ptr->name1 != destination->id)
                continue;
        } else if (o_ptr->iy != destination->y
            || o_ptr->ix != destination->x)
        {
            continue;
        }

        present = true;
        if (object_is_visible(o_ptr))
            return true;
    }

    /* Once the original floor object is gone, its possible-location clue is
     * resolved even if another effect destroyed or displaced it unseen. */
    return !present;
}

static bool sdl_minimap_hint_destination_partition_found(int partition_index)
{
    if (!p_ptr || partition_index < 0)
        return false;

    for (int y = 0; y < p_ptr->cur_map_hgt; ++y) {
        for (int x = 0; x < p_ptr->cur_map_wid; ++x) {
            if (level_partition_index_for_point(y, x) != partition_index)
                continue;
            if (cave_info[y][x] & (CAVE_MARK | CAVE_SEEN))
                return true;
        }
    }
    return false;
}

static bool sdl_minimap_hint_destination_vault_found(void)
{
    if (!p_ptr)
        return false;
    for (int y = 0; y < p_ptr->cur_map_hgt; ++y) {
        for (int x = 0; x < p_ptr->cur_map_wid; ++x) {
            if ((cave_info[y][x] & CAVE_G_VAULT)
                && (cave_info[y][x] & (CAVE_MARK | CAVE_SEEN)))
                return true;
        }
    }
    return false;
}

static sdl_hint_destination_display sdl_minimap_hint_destination_state(
    const hint_message_meta* meta, const hint_message_destination* destination)
{
    monster_type* m_ptr;

    if (!sdl_minimap_hint_destination_valid(meta, destination))
        return SDL_HINT_DESTINATION_HIDDEN;

    switch ((hint_message_destination_kind)destination->kind) {
    case HINT_DESTINATION_FIXED_FEATURE:
    case HINT_DESTINATION_FIXED_QUEST_SITE:
        return (cave_info[destination->y][destination->x]
                & (CAVE_MARK | CAVE_SEEN))
            ? SDL_HINT_DESTINATION_HIDDEN
            : SDL_HINT_DESTINATION_AREA;
    case HINT_DESTINATION_GREAT_VAULT:
        if (sdl_minimap_hint_destination_vault_found()) {
            return SDL_HINT_DESTINATION_HIDDEN;
        }
        return SDL_HINT_DESTINATION_AREA;
    case HINT_DESTINATION_ARTEFACT:
        return sdl_minimap_hint_destination_artefact_found(destination)
            ? SDL_HINT_DESTINATION_HIDDEN
            : SDL_HINT_DESTINATION_AREA;
    case HINT_DESTINATION_QUEST_GIVER:
        m_ptr = sdl_minimap_hint_destination_monster(destination->id);
        if (!m_ptr)
            return SDL_HINT_DESTINATION_HIDDEN;
        if (!m_ptr->encountered && !m_ptr->ml
            && !(m_ptr->mflag & MFLAG_MARK))
        {
            return SDL_HINT_DESTINATION_AREA;
        }
        return SDL_HINT_DESTINATION_HIDDEN;
    case HINT_DESTINATION_UNIQUE_MONSTER:
        /* The recorded position is only a snapshot of a moving monster.
         * Keep the note text and source marker, but never expose a stale
         * destination area or label on the map. */
        return SDL_HINT_DESTINATION_HIDDEN;
    case HINT_DESTINATION_PARTITION:
        return sdl_minimap_hint_destination_partition_found(destination->id)
            ? SDL_HINT_DESTINATION_HIDDEN
            : SDL_HINT_DESTINATION_AREA;
    default:
        return SDL_HINT_DESTINATION_HIDDEN;
    }
}

static int sdl_minimap_hint_direction_sign(int delta)
{
    return (delta > 0) ? 1 : ((delta < 0) ? -1 : 0);
}

static bool sdl_minimap_grid_in_hint_destination_area(
    const hint_message_meta* meta, const hint_message_destination* destination,
    int y, int x)
{
    int target_dy;
    int target_dx;
    int grid_dy;
    int grid_dx;
    int dist;

    if (!sdl_minimap_hint_destination_valid(meta, destination)
        || !sdl_minimap_focus_point_valid(y, x))
    {
        return false;
    }

    target_dy = sdl_minimap_hint_direction_sign(
        destination->y - meta->source_y);
    target_dx = sdl_minimap_hint_direction_sign(
        destination->x - meta->source_x);
    grid_dy = sdl_minimap_hint_direction_sign(y - meta->source_y);
    grid_dx = sdl_minimap_hint_direction_sign(x - meta->source_x);
    if (target_dy != grid_dy || target_dx != grid_dx)
        return false;

    dist = distance(meta->source_y, meta->source_x, y, x);
    return dist >= destination->min_dist
        && dist <= destination->max_dist;
}

/* The saved message count is a byte, with at most two clues per message. */
#define SDL_HINT_AREA_CLUE_MAX (256 * HINT_MESSAGE_DESTINATION_MAX)
typedef struct sdl_hint_area_clue {
    s16b source_y;
    s16b source_x;
    hint_message_destination destination;
    int next;
} sdl_hint_area_clue;

typedef struct sdl_hint_area_group {
    int first;
    int last;
    bool resolved;
} sdl_hint_area_group;

typedef struct sdl_hint_area_set {
    sdl_hint_area_clue clues[SDL_HINT_AREA_CLUE_MAX];
    sdl_hint_area_group groups[SDL_HINT_AREA_CLUE_MAX];
    int clue_count;
    int group_count;
} sdl_hint_area_set;

static bool sdl_minimap_hint_same_target(const hint_message_destination* a,
    const hint_message_destination* b)
{
    bool a_monster = a->kind == HINT_DESTINATION_QUEST_GIVER
        || a->kind == HINT_DESTINATION_UNIQUE_MONSTER;
    bool b_monster = b->kind == HINT_DESTINATION_QUEST_GIVER
        || b->kind == HINT_DESTINATION_UNIQUE_MONSTER;
    bool a_fixed = a->kind == HINT_DESTINATION_FIXED_FEATURE
        || a->kind == HINT_DESTINATION_FIXED_QUEST_SITE;
    bool b_fixed = b->kind == HINT_DESTINATION_FIXED_FEATURE
        || b->kind == HINT_DESTINATION_FIXED_QUEST_SITE;

    if (a_monster && b_monster)
        return a->id > 0 && a->id == b->id;
    if (a_fixed && b_fixed)
        return a->y == b->y && a->x == b->x;
    if (a->kind != b->kind)
        return false;
    switch ((hint_message_destination_kind)a->kind) {
    case HINT_DESTINATION_GREAT_VAULT:
        /* Generation allows only one greater vault on a level. */
        return true;
    case HINT_DESTINATION_PARTITION:
        return a->id >= 0 && a->id == b->id;
    case HINT_DESTINATION_ARTEFACT:
        if (a->id > 0 || b->id > 0)
            return a->id > 0 && a->id == b->id;
        return a->y == b->y && a->x == b->x;
    default:
        return false;
    }
}

static void sdl_minimap_collect_hint_areas(sdl_hint_area_set* areas)
{
    int count = hint_messages_count_for_save();

    areas->clue_count = 0;
    areas->group_count = 0;
    for (int i = 0; i < count; ++i) {
        hint_message_meta meta;

        hint_messages_message_meta(i, &meta);
        for (int d = 0; d < MIN(meta.destination_count,
                 HINT_MESSAGE_DESTINATION_MAX); ++d)
        {
            const hint_message_destination* destination = &meta.destinations[d];
            int group;
            int clue_index;
            sdl_hint_area_clue* clue;

            if (!sdl_minimap_hint_destination_valid(&meta, destination))
                continue;
            for (group = 0; group < areas->group_count; ++group) {
                if (sdl_minimap_hint_same_target(destination,
                        &areas->clues[areas->groups[group].first].destination))
                    break;
            }
            clue_index = areas->clue_count++;
            clue = &areas->clues[clue_index];
            clue->source_y = meta.source_y;
            clue->source_x = meta.source_x;
            clue->destination = *destination;
            clue->next = -1;
            if (group == areas->group_count) {
                areas->groups[group] = (sdl_hint_area_group){
                    clue_index, clue_index, false
                };
                ++areas->group_count;
            } else {
                areas->clues[areas->groups[group].last].next = clue_index;
                areas->groups[group].last = clue_index;
            }
            if (sdl_minimap_hint_destination_state(&meta, destination)
                == SDL_HINT_DESTINATION_HIDDEN)
                areas->groups[group].resolved = true;
        }
    }
}

static bool sdl_minimap_hint_group_mask(const sdl_hint_area_set* areas,
    int group_index, byte mask[MAX_DUNGEON_HGT][MAX_DUNGEON_WID])
{
    const sdl_hint_area_group* group = &areas->groups[group_index];
    bool first = true;
    bool any = false;
    int min_y = 0, min_x = 0, max_y, max_x;

    memset(mask, 0, MAX_DUNGEON_HGT * MAX_DUNGEON_WID * sizeof(byte));
    if (!p_ptr || group->resolved)
        return false;
    max_y = MIN(p_ptr->cur_map_hgt, MAX_DUNGEON_HGT) - 1;
    max_x = MIN(p_ptr->cur_map_wid, MAX_DUNGEON_WID) - 1;
    for (int c = group->first; c >= 0; c = areas->clues[c].next) {
        const sdl_hint_area_clue* clue = &areas->clues[c];
        hint_message_meta meta;
        bool overlap = false;

        meta.source_y = clue->source_y;
        meta.source_x = clue->source_x;
        if (first) {
            min_y = MAX(0, clue->source_y - clue->destination.max_dist);
            min_x = MAX(0, clue->source_x - clue->destination.max_dist);
            max_y = MIN(max_y, clue->source_y + clue->destination.max_dist);
            max_x = MIN(max_x, clue->source_x + clue->destination.max_dist);
        }
        for (int y = min_y; y <= max_y; ++y) {
            for (int x = min_x; x <= max_x; ++x) {
                if (!first && !mask[y][x])
                    continue;
                bool inside = sdl_minimap_grid_in_hint_destination_area(
                    &meta, &clue->destination, y, x);
                /* Bit 1 stages this intersection without losing the old area. */
                mask[y][x] = (mask[y][x] & 1) | (inside ? 2 : 0);
                overlap |= inside;
            }
        }
        /* Region clues can refer to different edges, and monsters can move.
         * An incompatible later clue must not erase an unfound target or
         * enlarge its previously inferred area. Keep the last nonempty area. */
        for (int y = min_y; y <= max_y; ++y) {
            for (int x = min_x; x <= max_x; ++x) {
                mask[y][x] = overlap ? ((mask[y][x] & 2) != 0)
                                     : (mask[y][x] & 1);
            }
        }
        any |= overlap;
        first = false;
    }
    return any;
}

static void sdl_minimap_include_hint_point(int y, int x, int* min_y,
    int* min_x, int* max_y, int* max_x, bool* any)
{
    if (y < *min_y) *min_y = y;
    if (y > *max_y) *max_y = y;
    if (x < *min_x) *min_x = x;
    if (x > *max_x) *max_x = x;
    *any = true;
}

void sdl_minimap_expand_bounds_for_hints(int* min_y, int* min_x,
    int* max_y, int* max_x, bool* any)
{
    sdl_hint_area_set areas;
    byte mask[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
    int count = hint_messages_count_for_save();

    if (!min_y || !min_x || !max_y || !max_x || !any || !p_ptr)
        return;
    for (int i = 0; i < count; ++i) {
        hint_message_meta meta;
        hint_messages_message_meta(i, &meta);
        if (sdl_minimap_hint_source_valid(&meta))
            sdl_minimap_include_hint_point(meta.source_y, meta.source_x,
                min_y, min_x, max_y, max_x, any);
    }
    sdl_minimap_collect_hint_areas(&areas);
    for (int group = 0; group < areas.group_count; ++group) {
        if (!sdl_minimap_hint_group_mask(&areas, group, mask))
            continue;
        for (int y = 0; y < p_ptr->cur_map_hgt; ++y) {
            for (int x = 0; x < p_ptr->cur_map_wid; ++x) {
                if (mask[y][x])
                    sdl_minimap_include_hint_point(y, x, min_y, min_x,
                        max_y, max_x, any);
            }
        }
    }
}

const object_type* sdl_minimap_skeleton_at(int y, int x)
{
    object_type* o_ptr;

    if (!p_ptr || y < 0 || x < 0 || y >= p_ptr->cur_map_hgt
        || x >= p_ptr->cur_map_wid)
    {
        return NULL;
    }

    for (o_ptr = get_first_object(y, x); o_ptr; o_ptr = get_next_object(o_ptr)) {
        if (o_ptr->k_idx && o_ptr->tval == TV_SKELETON)
            return o_ptr;
    }

    return NULL;
}

void sdl_minimap_draw_hint_source_symbol(const object_type* o_ptr,
    const SDL_FRect* dst)
{
    byte obj_a;
    byte obj_c;

    if (!o_ptr || !dst)
        return;

    obj_a = object_attr(o_ptr);
    obj_c = (byte)object_char(o_ptr);

    if (g_state.use_tiles && g_state.tileset
        && (obj_a & TILE_FLAG) && (obj_c & TILE_FLAG))
    {
        sdl_draw_tileset_sprite(obj_a, (char)obj_c, dst, false);
        return;
    }

    sdl_draw_ascii_minimap_cell(obj_a, (char)obj_c, obj_a, (char)obj_c, dst);
}

static SDL_Color sdl_minimap_hint_destination_color(
    const hint_message_destination* destination, byte alpha)
{
    SDL_Color color = { 95, 175, 255, alpha };

    if (!destination)
        return color;
    switch ((hint_message_destination_kind)destination->kind) {
    case HINT_DESTINATION_FIXED_FEATURE:
        color = (SDL_Color){ 245, 165, 65, alpha };
        break;
    case HINT_DESTINATION_GREAT_VAULT:
        color = (SDL_Color){ 185, 110, 245, alpha };
        break;
    case HINT_DESTINATION_ARTEFACT:
        color = (SDL_Color){ 245, 205, 75, alpha };
        break;
    case HINT_DESTINATION_QUEST_GIVER:
        color = (SDL_Color){ 75, 220, 130, alpha };
        break;
    case HINT_DESTINATION_UNIQUE_MONSTER:
        color = (SDL_Color){ 240, 90, 90, alpha };
        break;
    case HINT_DESTINATION_FIXED_QUEST_SITE:
        color = (SDL_Color){ 65, 215, 190, alpha };
        break;
    case HINT_DESTINATION_PARTITION:
        switch (level_partition_kind_for_point(destination->y,
            destination->x))
        {
        case LEVEL_PART_ROOMY:
            color = (SDL_Color){ 110, 165, 225, alpha };
            break;
        case LEVEL_PART_CAVEY:
            color = (SDL_Color){ 75, 195, 215, alpha };
            break;
        case LEVEL_PART_RUINED:
            color = (SDL_Color){ 195, 135, 80, alpha };
            break;
        case LEVEL_PART_LABYRINTH:
            color = (SDL_Color){ 175, 110, 240, alpha };
            break;
        case LEVEL_PART_CHASM:
            color = (SDL_Color){ 125, 140, 175, alpha };
            break;
        case LEVEL_PART_BIG_CAVE:
            switch (level_partition_big_cave_type_for_point(destination->y,
                destination->x))
            {
            case BIG_CAVE_ICE:
                color = (SDL_Color){ 90, 205, 255, alpha };
                break;
            case BIG_CAVE_FIRE:
                color = (SDL_Color){ 255, 105, 60, alpha };
                break;
            case BIG_CAVE_POIS:
                color = (SDL_Color){ 100, 220, 115, alpha };
                break;
            default:
                color = (SDL_Color){ 70, 185, 205, alpha };
                break;
            }
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
    return color;
}

/* Fill row runs and trace only exposed cell edges, so a combined clue has
 * one outline and no internal seams. Drawing and bounds use the same mask. */
static bool sdl_minimap_draw_hint_destination_area(
    const byte mask[MAX_DUNGEON_HGT][MAX_DUNGEON_WID],
    const SDL_FRect* map_dst, int min_y, int min_x, int max_y, int max_x,
    SDL_Color fill, float* out_label_x, float* out_label_y)
{
    float grid_w = map_dst->w / (float)(max_x - min_x + 1);
    float grid_h = map_dst->h / (float)(max_y - min_y + 1);
    int first_y = MAX(0, min_y), first_x = MAX(0, min_x);
    int last_y = MIN(MAX_DUNGEON_HGT - 1, max_y);
    int last_x = MIN(MAX_DUNGEON_WID - 1, max_x);
    float sum_y = 0, sum_x = 0;
    int cells = 0;
    int label_y = -1, label_x = -1;
    float best_distance = 0;

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, fill.r, fill.g, fill.b, fill.a);
    for (int y = first_y; y <= last_y; ++y) {
        for (int x = first_x; x <= last_x; ++x) {
            if (!mask[y][x])
                continue;
            int start = x;
            while (x <= last_x && mask[y][x]) {
                sum_y += y;
                sum_x += x;
                ++cells;
                ++x;
            }
            SDL_FRect run = {
                map_dst->x + (start - min_x) * grid_w,
                map_dst->y + (y - min_y) * grid_h,
                (x - start) * grid_w, grid_h
            };
            SDL_RenderFillRect(g_state.renderer, &run);
        }
    }
    if (!cells)
        return false;
    sum_y /= cells;
    sum_x /= cells;
    SDL_SetRenderDrawColor(g_state.renderer, fill.r, fill.g, fill.b, 155);
    for (int y = first_y; y <= last_y; ++y) {
        for (int x = first_x; x <= last_x; ++x) {
            if (!mask[y][x])
                continue;
            float left = map_dst->x + (x - min_x) * grid_w;
            float top = map_dst->y + (y - min_y) * grid_h;
            float dist = (y - sum_y) * (y - sum_y)
                + (x - sum_x) * (x - sum_x);
            if (label_y < 0 || dist < best_distance) {
                label_y = y;
                label_x = x;
                best_distance = dist;
            }
            if (y == 0 || !mask[y - 1][x])
                SDL_RenderLine(g_state.renderer, left, top, left + grid_w, top);
            if (y == MAX_DUNGEON_HGT - 1 || !mask[y + 1][x])
                SDL_RenderLine(g_state.renderer, left, top + grid_h,
                    left + grid_w, top + grid_h);
            if (x == 0 || !mask[y][x - 1])
                SDL_RenderLine(g_state.renderer, left, top, left, top + grid_h);
            if (x == MAX_DUNGEON_WID - 1 || !mask[y][x + 1])
                SDL_RenderLine(g_state.renderer, left + grid_w, top,
                    left + grid_w, top + grid_h);
        }
    }
    *out_label_x = map_dst->x + (label_x - min_x + 0.5f) * grid_w;
    *out_label_y = map_dst->y + (label_y - min_y + 0.5f) * grid_h;
    return true;
}

static const char* sdl_minimap_hint_destination_label(
    const hint_message_destination* destination)
{
    int feat;

    if (!destination)
        return "Destination";
    switch ((hint_message_destination_kind)destination->kind) {
    case HINT_DESTINATION_FIXED_FEATURE:
        feat = destination->id;
        if (feat == FEAT_MORE) return "Down Stair";
        if (feat == FEAT_MORE_SHAFT) return "Down Shaft";
        if (feat == FEAT_LESS) return "Up Stair";
        if (feat == FEAT_LESS_SHAFT) return "Up Shaft";
        if (feat >= FEAT_FORGE_UNIQUE_HEAD
            && feat <= FEAT_FORGE_UNIQUE_TAIL)
        {
            return "Unique Forge";
        }
        if (feat >= FEAT_FORGE_GOOD_HEAD && feat <= FEAT_FORGE_GOOD_TAIL)
            return "Enchanted Forge";
        return "Forge";
    case HINT_DESTINATION_GREAT_VAULT:
        return "Great Vault";
    case HINT_DESTINATION_ARTEFACT:
        return "Hidden Artefact";
    case HINT_DESTINATION_QUEST_GIVER:
        return "Quest Giver";
    case HINT_DESTINATION_UNIQUE_MONSTER:
        return "Unique Monster";
    case HINT_DESTINATION_PARTITION:
        switch (level_partition_kind_for_point(destination->y,
            destination->x))
        {
        case LEVEL_PART_ROOMY:
            return "Rooms";
        case LEVEL_PART_CAVEY:
            return "Caves";
        case LEVEL_PART_RUINED:
            return "Ruins";
        case LEVEL_PART_LABYRINTH:
            return "Labyrinth";
        case LEVEL_PART_CHASM:
            return "Chasm";
        case LEVEL_PART_BIG_CAVE:
            switch (level_partition_big_cave_type_for_point(destination->y,
                destination->x))
            {
            case BIG_CAVE_ICE:
                return "Ice Cave";
            case BIG_CAVE_FIRE:
                return "Fire Cave";
            case BIG_CAVE_POIS:
                return "Poison Cave";
            default:
                return "Great Cave";
            }
        default:
            return "Region";
        }
    case HINT_DESTINATION_FIXED_QUEST_SITE:
        return "Quest Site";
    default:
        return "Destination";
    }
}

/* Map text uses the same resolved sizes as other accessible menus. Keep it
 * inside the map viewport so wrapping cannot cover the controls or footer. */
static void sdl_minimap_draw_large_text_box(const char* text, float anchor_x,
    float anchor_y, bool above, SDL_Color accent, enum sdl_ui_font_role role)
{
    SDL_FRect viewport = g_minimap.viewport_rect;
    float pad = SDL_ceilf(sdl_ui_density_scale() * 6.0f);
    int wrap_w = (int)MIN(viewport.w - pad * 4.0f,
        360.0f * sdl_ui_density_scale());
    TTF_Font* font = sdl_main_menu_mono_font_for_height(
        sdl_ui_role_font_px(role));
    SDL_Color color = {(byte)MIN(255, accent.r + 70),
        (byte)MIN(255, accent.g + 70), (byte)MIN(255, accent.b + 70), 255};
    int text_w = 0;
    int text_h = 0;
    SDL_Texture* texture;
    SDL_FRect box;
    SDL_FRect dst;

    if (!font || !text || !text[0] || wrap_w <= 0)
        return;
    if (anchor_x < viewport.x || anchor_x > viewport.x + viewport.w
        || anchor_y < viewport.y || anchor_y > viewport.y + viewport.h)
        return;
    texture = sdl_ui_wrapped_text_texture(font, text, wrap_w, color,
        &text_w, &text_h);
    if (!texture)
        return;
    if ((float)text_h + pad * 4.0f > viewport.h) {
        texture = sdl_ui_wrapped_text_texture(font, text,
            (int)(viewport.w - pad * 4.0f), color, &text_w, &text_h);
        if (!texture)
            return;
    }
    box.w = (float)text_w + pad * 2.0f;
    box.h = (float)text_h + pad * 2.0f;
    box.x = sdl_minimap_clampf(anchor_x - box.w * 0.5f,
        viewport.x + pad, viewport.x + viewport.w - box.w - pad);
    box.y = above ? anchor_y - box.h - pad : anchor_y - box.h * 0.5f;
    box.y = sdl_minimap_clampf(box.y, viewport.y + pad,
        viewport.y + viewport.h - box.h - pad);
    dst = (SDL_FRect){box.x + pad, box.y + pad,
        (float)text_w, (float)text_h};
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, accent.r / 8, accent.g / 8,
        accent.b / 8, 240);
    SDL_RenderFillRect(g_state.renderer, &box);
    SDL_SetRenderDrawColor(g_state.renderer, accent.r, accent.g, accent.b, 255);
    SDL_RenderRect(g_state.renderer, &box);
    sdl_ui_render_text_texture(texture, NULL, &dst);
}

static void sdl_minimap_draw_hint_destination_label(const char* label,
    float anchor_x, float anchor_y, float grid_h, const SDL_FRect* map_dst,
    bool exact, SDL_Color accent)
{
    sdl_view* d = sdl_view_from_term(Term);
    SDL_FRect box;
    SDL_Color text_color = {
        (byte)MIN(255, (int)accent.r + 70),
        (byte)MIN(255, (int)accent.g + 70),
        (byte)MIN(255, (int)accent.b + 70),
        255
    };
    int len;
    int atlas_cell_w;
    int atlas_cell_h;
    float cell_h;
    float cell_w;
    float max_box_w;
    const float pad_x = 3.0f;
    const float pad_y = 2.0f;

    if ((get_sdl_bigger_font() || !streq(ui_language(), "en")) && g_minimap.active) {
        sdl_minimap_draw_large_text_box(label, anchor_x, anchor_y, exact,
            accent, SDL_UI_FONT_META);
        return;
    }

    if (!label || !label[0] || !map_dst || !d || !d->font_atlas)
        return;
    len = (int)strlen(label);
    if (len <= 0)
        return;

    atlas_cell_w = d->font_atlas_cell_w > 0
        ? d->font_atlas_cell_w : d->cell_w;
    atlas_cell_h = d->font_atlas_cell_h > 0
        ? d->font_atlas_cell_h : d->cell_h;
    cell_h = grid_h * 1.35f;
    if (cell_h < 8.0f) cell_h = 8.0f;
    if (cell_h > 13.0f) cell_h = 13.0f;
    cell_w = cell_h * 0.62f;
    max_box_w = MAX(12.0f, map_dst->w - 4.0f);
    if ((float)len * cell_w + 2.0f * pad_x > max_box_w) {
        cell_w = (max_box_w - 2.0f * pad_x) / (float)len;
        cell_h = cell_w / 0.62f;
    }
    if (cell_h + 2.0f * pad_y > map_dst->h - 2.0f) {
        cell_h = map_dst->h - 2.0f - 2.0f * pad_y;
        cell_w = cell_h * 0.62f;
    }
    if (cell_h < 6.0f)
        return;

    box.w = (float)len * cell_w + 2.0f * pad_x;
    box.h = cell_h + 2.0f * pad_y;
    box.x = anchor_x - box.w * 0.5f;
    box.y = exact ? anchor_y - box.h - 5.0f : anchor_y - box.h * 0.5f;
    if (box.x < map_dst->x + 1.0f)
        box.x = map_dst->x + 1.0f;
    if (box.x + box.w > map_dst->x + map_dst->w - 1.0f)
        box.x = map_dst->x + map_dst->w - box.w - 1.0f;
    if (box.y < map_dst->y + 1.0f)
        box.y = exact ? anchor_y + 5.0f : map_dst->y + 1.0f;
    if (box.y + box.h > map_dst->y + map_dst->h - 1.0f)
        box.y = map_dst->y + map_dst->h - box.h - 1.0f;

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer,
        (byte)((int)accent.r / 8), (byte)((int)accent.g / 8),
        (byte)((int)accent.b / 8), exact ? 230 : 218);
    SDL_RenderFillRect(g_state.renderer, &box);
    SDL_SetRenderDrawColor(g_state.renderer, accent.r, accent.g, accent.b,
        240);
    SDL_RenderRect(g_state.renderer, &box);
    sdl_render_mono_text_scaled(d->font_atlas, atlas_cell_w, atlas_cell_h,
        cell_w, cell_h, box.x + pad_x, box.y + pad_y, 0, 0, len, label,
        text_color);
}

void sdl_minimap_draw_hint_destinations(const SDL_FRect* map_dst, int min_y,
    int min_x, int max_y, int max_x)
{
#define SDL_HINT_DESTINATION_LABEL_MAX 64
    typedef struct sdl_hint_destination_pending_label {
        const char* text;
        float x;
        float y;
        bool exact;
        SDL_Color accent;
    } sdl_hint_destination_pending_label;
    sdl_hint_area_set areas;
    byte mask[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
    bool had_clip;
    SDL_Rect old_clip;
    SDL_Rect map_clip;
    float grid_h;
    sdl_hint_destination_pending_label labels[SDL_HINT_DESTINATION_LABEL_MAX];
    int label_count = 0;

    if (!g_minimap.skeleton_hints_visible || !map_dst
        || max_y < min_y || max_x < min_x)
        return;
    grid_h = map_dst->h / (float)(max_y - min_y + 1);
    had_clip = SDL_RenderClipEnabled(g_state.renderer);
    if (had_clip)
        SDL_GetRenderClipRect(g_state.renderer, &old_clip);
    map_clip = sdl_frect_to_clip_rect(map_dst);
    if (had_clip) {
        SDL_Rect intersection;

        if (!SDL_GetRectIntersection(&map_clip, &old_clip, &intersection))
            return;
        map_clip = intersection;
    }
    SDL_SetRenderClipRect(g_state.renderer, &map_clip);

    sdl_minimap_collect_hint_areas(&areas);
    for (int group = 0; group < areas.group_count; ++group) {
        const hint_message_destination* destination =
            &areas.clues[areas.groups[group].first].destination;
        SDL_Color accent = sdl_minimap_hint_destination_color(destination, 255);
        SDL_Color fill = accent;
        float label_x, label_y;

        if (!sdl_minimap_hint_group_mask(&areas, group, mask))
            continue;
        fill.a = 58;
        if (sdl_minimap_draw_hint_destination_area(mask, map_dst,
                min_y, min_x, max_y, max_x, fill, &label_x, &label_y)
            && label_count < SDL_HINT_DESTINATION_LABEL_MAX)
        {
            labels[label_count++] = (sdl_hint_destination_pending_label){
                ui_text(sdl_minimap_hint_destination_label(destination)),
                label_x, label_y, false, accent
            };
        }
    }
    if (get_sdl_bigger_font() && g_minimap.active) {
        SDL_Rect viewport_clip = sdl_frect_to_clip_rect(&g_minimap.viewport_rect);
        SDL_SetRenderClipRect(g_state.renderer,
            had_clip ? &old_clip : &viewport_clip);
    }
    for (int i = 0; i < label_count; ++i) {
        sdl_minimap_draw_hint_destination_label(labels[i].text, labels[i].x,
            labels[i].y, grid_h, map_dst, labels[i].exact,
            labels[i].accent);
    }

    SDL_SetRenderClipRect(g_state.renderer, had_clip ? &old_clip : NULL);
#undef SDL_HINT_DESTINATION_LABEL_MAX
}

void sdl_minimap_draw_hint_sources(const SDL_FRect* map_dst, int min_y,
    int min_x, int max_y, int max_x)
{
    byte count;
    int map_rows = max_y - min_y + 1;
    int map_cols = max_x - min_x + 1;
    float grid_w;
    float grid_h;

    if (!g_minimap.skeleton_hints_visible || !map_dst
        || map_rows <= 0 || map_cols <= 0)
        return;

    count = hint_messages_count_for_save();
    if (!count)
        return;

    grid_w = map_dst->w / (float)map_cols;
    grid_h = map_dst->h / (float)map_rows;

    for (int i = 0; i < count; i++) {
        hint_message_meta meta;
        SDL_FRect cell;
        SDL_FRect marker;
        float center_x;
        float center_y;
        float min_marker = 6.0f;
        bool focused;
        const object_type* skel;

        hint_messages_message_meta(i, &meta);
        if (!sdl_minimap_hint_source_valid(&meta))
            continue;
        if (meta.source_y < min_y || meta.source_y > max_y
            || meta.source_x < min_x || meta.source_x > max_x)
        {
            continue;
        }

        focused = g_minimap.focus_active
            && (meta.source_y == g_minimap.focus_y)
            && (meta.source_x == g_minimap.focus_x);
        if (focused)
            min_marker = 12.0f;

        cell.x = map_dst->x + (float)(meta.source_x - min_x) * grid_w;
        cell.y = map_dst->y + (float)(meta.source_y - min_y) * grid_h;
        cell.w = grid_w;
        cell.h = grid_h;

        center_x = cell.x + cell.w * 0.5f;
        center_y = cell.y + cell.h * 0.5f;
        marker = cell;
        if (marker.w < min_marker) {
            marker.w = min_marker;
            marker.x = center_x - marker.w * 0.5f;
        }
        if (marker.h < min_marker) {
            marker.h = min_marker;
            marker.y = center_y - marker.h * 0.5f;
        }

        if (focused)
            SDL_SetRenderDrawColor(g_state.renderer, 255, 230, 80, 104);
        else
            SDL_SetRenderDrawColor(g_state.renderer, 70, 220, 230, 64);
        SDL_RenderFillRect(g_state.renderer, &marker);

        skel = sdl_minimap_skeleton_at(meta.source_y, meta.source_x);
        sdl_minimap_draw_hint_source_symbol(skel, &marker);

        if (focused)
            SDL_SetRenderDrawColor(g_state.renderer, 255, 255, 255, 255);
        else
            SDL_SetRenderDrawColor(g_state.renderer, 255, 238, 120, 240);
        SDL_RenderRect(g_state.renderer, &marker);
        if (marker.w >= 8.0f && marker.h >= 8.0f) {
            SDL_FRect inner = {
                marker.x + 1.0f,
                marker.y + 1.0f,
                marker.w - 2.0f,
                marker.h - 2.0f
            };
            SDL_RenderRect(g_state.renderer, &inner);
        }
    }
}

/* Draw an explicit marker for focused locations which are not saved hints.
 * Hint sources already draw their own stronger marker. */
static void sdl_minimap_draw_focused_location(const SDL_FRect* map_dst,
    int min_y, int min_x, int max_y, int max_x)
{
    float grid_w;
    float grid_h;
    float center_x;
    float center_y;
    SDL_FRect marker;
    const float min_marker = 12.0f;

    if (!g_minimap.active || !g_minimap.focus_active || !map_dst)
        return;
    if (g_minimap.focus_y < min_y || g_minimap.focus_y > max_y
        || g_minimap.focus_x < min_x || g_minimap.focus_x > max_x)
    {
        return;
    }
    if (sdl_minimap_has_hint_source_at(g_minimap.focus_y,
            g_minimap.focus_x))
    {
        return;
    }

    grid_w = map_dst->w / (float)(max_x - min_x + 1);
    grid_h = map_dst->h / (float)(max_y - min_y + 1);
    marker = (SDL_FRect){
        map_dst->x + (float)(g_minimap.focus_x - min_x) * grid_w,
        map_dst->y + (float)(g_minimap.focus_y - min_y) * grid_h,
        grid_w,
        grid_h
    };
    center_x = marker.x + marker.w * 0.5f;
    center_y = marker.y + marker.h * 0.5f;
    if (marker.w < min_marker)
    {
        marker.w = min_marker;
        marker.x = center_x - marker.w * 0.5f;
    }
    if (marker.h < min_marker)
    {
        marker.h = min_marker;
        marker.y = center_y - marker.h * 0.5f;
    }

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, 255, 220, 70, 72);
    SDL_RenderFillRect(g_state.renderer, &marker);
    SDL_SetRenderDrawColor(g_state.renderer, 255, 245, 150, 255);
    SDL_RenderRect(g_state.renderer, &marker);
    if (marker.w >= 8.0f && marker.h >= 8.0f)
    {
        marker.x += 1.0f;
        marker.y += 1.0f;
        marker.w -= 2.0f;
        marker.h -= 2.0f;
        SDL_RenderRect(g_state.renderer, &marker);
    }
}

static bool sdl_minimap_stair_selection_color(byte feature,
    SDL_Color* color)
{
    if (!color)
        return false;

    switch (feature) {
    case FEAT_LESS:
        *color = (SDL_Color){70, 245, 135, 255};
        return true;
    case FEAT_MORE:
        *color = (SDL_Color){255, 185, 75, 255};
        return true;
    case FEAT_LESS_SHAFT:
        *color = (SDL_Color){70, 205, 255, 255};
        return true;
    case FEAT_MORE_SHAFT:
        *color = (SDL_Color){235, 125, 255, 255};
        return true;
    default:
        return false;
    }
}

static void sdl_minimap_draw_stair_selections(const SDL_FRect* map_dst,
    int min_y, int min_x, int max_y, int max_x)
{
    const float min_marker = 12.0f;
    bool had_clip;
    SDL_Rect old_clip;
    SDL_Rect map_clip;
    float grid_w;
    float grid_h;

    if (!map_dst || map_dst->w <= 0.0f || map_dst->h <= 0.0f
        || max_y < min_y || max_x < min_x)
    {
        return;
    }

    grid_w = map_dst->w / (float)(max_x - min_x + 1);
    grid_h = map_dst->h / (float)(max_y - min_y + 1);
    had_clip = SDL_RenderClipEnabled(g_state.renderer);
    if (had_clip)
        SDL_GetRenderClipRect(g_state.renderer, &old_clip);
    map_clip = sdl_frect_to_clip_rect(map_dst);
    if (had_clip) {
        SDL_Rect intersection;

        if (!SDL_GetRectIntersection(&map_clip, &old_clip, &intersection))
            return;
        map_clip = intersection;
    }
    SDL_SetRenderClipRect(g_state.renderer, &map_clip);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);

    for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
            SDL_Color color;
            SDL_FRect marker;
            float center_x;
            float center_y;

            if (!sdl_minimap_focus_point_valid(y, x)
                || !(cave_info[y][x] & (CAVE_MARK | CAVE_SEEN))
                || !sdl_minimap_stair_selection_color(cave_feat[y][x],
                    &color))
            {
                continue;
            }

            marker = (SDL_FRect){
                map_dst->x + (float)(x - min_x) * grid_w,
                map_dst->y + (float)(y - min_y) * grid_h,
                grid_w,
                grid_h
            };
            center_x = marker.x + marker.w * 0.5f;
            center_y = marker.y + marker.h * 0.5f;
            if (marker.w < min_marker) {
                marker.w = min_marker;
                marker.x = center_x - marker.w * 0.5f;
            }
            if (marker.h < min_marker) {
                marker.h = min_marker;
                marker.y = center_y - marker.h * 0.5f;
            }

            SDL_SetRenderDrawColor(g_state.renderer, color.r, color.g,
                color.b, 72);
            SDL_RenderFillRect(g_state.renderer, &marker);
            SDL_SetRenderDrawColor(g_state.renderer, color.r, color.g,
                color.b, color.a);
            SDL_RenderRect(g_state.renderer, &marker);
            if (marker.w >= 8.0f && marker.h >= 8.0f) {
                SDL_FRect inner = {
                    marker.x + 1.0f,
                    marker.y + 1.0f,
                    marker.w - 2.0f,
                    marker.h - 2.0f
                };
                SDL_RenderRect(g_state.renderer, &inner);
            }
        }
    }

    SDL_SetRenderClipRect(g_state.renderer, had_clip ? &old_clip : NULL);
}

void sdl_minimap_draw_focus_tip(sdl_view* d, int canvas_w, int canvas_h,
    const SDL_FRect* map_dst, int min_y, int min_x, int max_y, int max_x)
{
    char tip[1024];
    char display[160];
    int map_rows;
    int map_cols;
    int max_text_cols;
    int len;
    int box_cols;
    int col;
    int row;
    int max_row;
    float grid_w;
    float grid_h;
    float anchor_x;
    float anchor_y;
    SDL_FRect box;
    SDL_Color text = {235, 242, 236, 255};

    if (!g_minimap.skeleton_hints_visible || !g_minimap.active
        || !g_minimap.focus_active || !d || !map_dst)
        return;
    if (d->cell_w <= 0 || d->cell_h <= 0 || d->cols <= 0 || d->rows <= 0)
        return;
    if (canvas_w <= 0 || canvas_h <= 0)
        return;
    if (g_minimap.focus_y < min_y || g_minimap.focus_y > max_y
        || g_minimap.focus_x < min_x || g_minimap.focus_x > max_x)
    {
        return;
    }
    if (!hint_messages_short_tip_for_source(g_minimap.focus_y,
            g_minimap.focus_x, tip, sizeof(tip)))
    {
        return;
    }

    map_rows = max_y - min_y + 1;
    map_cols = max_x - min_x + 1;
    if (map_rows <= 0 || map_cols <= 0)
        return;

    grid_w = map_dst->w / (float)map_cols;
    grid_h = map_dst->h / (float)map_rows;
    anchor_x = map_dst->x + ((float)(g_minimap.focus_x - min_x) + 0.5f)
        * grid_w;
    anchor_y = map_dst->y + ((float)(g_minimap.focus_y - min_y) + 0.5f)
        * grid_h;

    if (get_sdl_bigger_font() || !streq(ui_language(), "en")) {
        sdl_minimap_draw_large_text_box(tip, anchor_x, anchor_y, true,
            (SDL_Color){80, 245, 130, 255}, SDL_UI_FONT_BODY);
        return;
    }

    max_text_cols = d->cols - 4;
    if (max_text_cols < 8)
        return;
    strnfmt(display, sizeof(display), "%s", tip);
    len = (int)strlen(display);
    if (len > max_text_cols) {
        int keep = MAX(1, max_text_cols - 3);
        strnfmt(display, sizeof(display), "%.*s...", keep, tip);
        len = (int)strlen(display);
    }
    if (len <= 0)
        return;

    box_cols = len + 2;
    if (box_cols > d->cols)
        box_cols = d->cols;

    col = (int)((anchor_x + 10.0f) / (float)d->cell_w);
    row = (int)((anchor_y - (float)d->cell_h * 2.0f) / (float)d->cell_h);
    if (col + box_cols > d->cols)
        col = d->cols - box_cols;
    if (col < 0)
        col = 0;

    max_row = (canvas_h / d->cell_h) - 1;
    if (max_row < 0)
        return;
    if (row > max_row)
        row = max_row;
    if (row < 0)
        row = 0;

    box.x = (float)(col * d->cell_w);
    box.y = (float)(row * d->cell_h);
    box.w = (float)(box_cols * d->cell_w);
    box.h = (float)d->cell_h;

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, 12, 18, 16, 232);
    SDL_RenderFillRect(g_state.renderer, &box);
    SDL_SetRenderDrawColor(g_state.renderer, 80, 245, 130, 235);
    SDL_RenderRect(g_state.renderer, &box);
    sdl_render_mono_text(d, col + 1, row, len, display, text);
}

bool sdl_minimap_known_bounds(int* min_y, int* min_x, int* max_y,
    int* max_x)
{
    bool any = false;

    if (!p_ptr || !min_y || !min_x || !max_y || !max_x)
        return false;
    if (p_ptr->cur_map_hgt <= 0 || p_ptr->cur_map_wid <= 0)
        return false;

    *min_y = p_ptr->cur_map_hgt;
    *min_x = p_ptr->cur_map_wid;
    *max_y = 0;
    *max_x = 0;

    for (int y = 0; y < p_ptr->cur_map_hgt; y++) {
        for (int x = 0; x < p_ptr->cur_map_wid; x++) {
            if (!(cave_info[y][x] & (CAVE_MARK | CAVE_SEEN))
                && !cave_illusion_debug_marked(y, x))
                continue;

            if (y < *min_y) *min_y = y;
            if (y > *max_y) *max_y = y;
            if (x < *min_x) *min_x = x;
            if (x > *max_x) *max_x = x;
            any = true;
        }
    }

    for (int i = 1; i < mon_max; i++) {
        monster_type* m_ptr = &mon_list[i];
        int y;
        int x;

        if (!m_ptr->r_idx)
            continue;
        if (!m_ptr->ml && !(m_ptr->mflag & MFLAG_MARK))
            continue;

        y = m_ptr->fy;
        x = m_ptr->fx;
        if (!sdl_minimap_focus_point_valid(y, x))
            continue;

        if (y < *min_y) *min_y = y;
        if (y > *max_y) *max_y = y;
        if (x < *min_x) *min_x = x;
        if (x > *max_x) *max_x = x;
        any = true;
    }

    if (g_minimap.skeleton_hints_visible) {
        sdl_minimap_expand_bounds_for_hints(min_y, min_x, max_y, max_x,
            &any);
    }

    if (g_minimap.focus_active
        && sdl_minimap_grid_opened(g_minimap.focus_y, g_minimap.focus_x))
    {
        if (g_minimap.focus_y < *min_y) *min_y = g_minimap.focus_y;
        if (g_minimap.focus_y > *max_y) *max_y = g_minimap.focus_y;
        if (g_minimap.focus_x < *min_x) *min_x = g_minimap.focus_x;
        if (g_minimap.focus_x > *max_x) *max_x = g_minimap.focus_x;
        any = true;
    }

    if (!any) {
        if (sdl_minimap_focus_point_valid(p_ptr->py, p_ptr->px)) {
            *min_y = p_ptr->py;
            *max_y = p_ptr->py;
            *min_x = p_ptr->px;
            *max_x = p_ptr->px;
            any = true;
        } else {
            return false;
        }
    }

    if (p_ptr->py >= 0 && p_ptr->py < p_ptr->cur_map_hgt
        && p_ptr->px >= 0 && p_ptr->px < p_ptr->cur_map_wid)
    {
        if (p_ptr->py < *min_y) *min_y = p_ptr->py;
        if (p_ptr->py > *max_y) *max_y = p_ptr->py;
        if (p_ptr->px < *min_x) *min_x = p_ptr->px;
        if (p_ptr->px > *max_x) *max_x = p_ptr->px;
    }

    return (*max_y >= *min_y) && (*max_x >= *min_x);
}

void sdl_side_map_pane_note_level(void)
{
    if (!p_ptr)
        return;

    if (g_side_map_pane.last_depth == p_ptr->depth
        && g_side_map_pane.last_map_hgt == p_ptr->cur_map_hgt
        && g_side_map_pane.last_map_wid == p_ptr->cur_map_wid)
    {
        return;
    }

    g_side_map_pane.last_depth = p_ptr->depth;
    g_side_map_pane.last_map_hgt = p_ptr->cur_map_hgt;
    g_side_map_pane.last_map_wid = p_ptr->cur_map_wid;
    g_side_map_pane.default_zoom_pending = true;
    g_side_map_pane.pan_x = 0.0f;
    g_side_map_pane.pan_y = 0.0f;
    g_side_map_pane.press_active = false;
    g_side_map_pane.drag_active = false;
    g_side_map_pane.pinch_active = false;
    memset(g_side_map_pane.fingers, 0, sizeof(g_side_map_pane.fingers));
    sdl_side_map_pane_texture_cache_clear();
}

void sdl_side_map_pane_forget_level(void)
{
    /* Depth and dimensions are not a unique level identity: a regenerated
     * level can reuse all three.  Force the next render through the normal
     * level-change path and discard pixels retained from the old cave. */
    g_side_map_pane.last_depth = -1;
    g_side_map_pane.last_map_hgt = 0;
    g_side_map_pane.last_map_wid = 0;
    g_side_map_pane.default_zoom_pending = true;
    g_side_map_pane.pan_x = 0.0f;
    g_side_map_pane.pan_y = 0.0f;
    g_side_map_pane.press_active = false;
    g_side_map_pane.drag_active = false;
    g_side_map_pane.pinch_active = false;
    memset(g_side_map_pane.fingers, 0, sizeof(g_side_map_pane.fingers));
    sdl_side_map_pane_texture_cache_clear();
}

void sdl_side_map_pane_redraw(void)
{
    g_state.need_present = true;
}

bool sdl_side_map_pane_content_rect(SDL_FRect* out_rect,
    SDL_Rect* out_clip)
{
    SDL_Rect pane_rect;
    float pad;

    if (!out_rect)
        return false;
    if (!sdl_side_map_pane_current_rect(&pane_rect))
        return false;

    if (out_clip)
        *out_clip = pane_rect;

    pad = g_state.system_scale * 2.0f;
    if (pad < 2.0f)
        pad = 2.0f;
    if ((float)pane_rect.w <= pad * 2.0f
        || (float)pane_rect.h <= pad * 2.0f)
    {
        return false;
    }

    *out_rect = (SDL_FRect){
        .x = (float)pane_rect.x + pad,
        .y = (float)pane_rect.y + pad,
        .w = (float)pane_rect.w - pad * 2.0f,
        .h = (float)pane_rect.h - pad * 2.0f,
    };
    return out_rect->w > 0.0f && out_rect->h > 0.0f;
}

void sdl_side_map_pane_draw_player_marker(const SDL_FRect* map_dst,
    int min_y, int min_x, int max_y, int max_x)
{
    int map_rows;
    int map_cols;
    float grid_w;
    float grid_h;
    SDL_FRect player_dst;

    if (!p_ptr || !map_dst)
        return;
    if (p_ptr->py < min_y || p_ptr->py > max_y
        || p_ptr->px < min_x || p_ptr->px > max_x)
    {
        return;
    }

    map_rows = max_y - min_y + 1;
    map_cols = max_x - min_x + 1;
    if (map_rows <= 0 || map_cols <= 0)
        return;

    grid_w = map_dst->w / (float)map_cols;
    grid_h = map_dst->h / (float)map_rows;
    player_dst = (SDL_FRect){
        .x = map_dst->x + (float)(p_ptr->px - min_x) * grid_w,
        .y = map_dst->y + (float)(p_ptr->py - min_y) * grid_h,
        .w = grid_w,
        .h = grid_h,
    };

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, 70, 240, 120, 72);
    SDL_RenderFillRect(g_state.renderer, &player_dst);
    SDL_SetRenderDrawColor(g_state.renderer, 80, 255, 130, 255);
    SDL_RenderRect(g_state.renderer, &player_dst);
    if (player_dst.w >= 4.0f && player_dst.h >= 4.0f) {
        player_dst.x += 1.0f;
        player_dst.y += 1.0f;
        player_dst.w -= 2.0f;
        player_dst.h -= 2.0f;
        SDL_RenderRect(g_state.renderer, &player_dst);
    }
}

void sdl_side_map_pane_render_empty(const SDL_FRect* content)
{
    if (!content)
        return;

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, 5, 7, 8, 255);
    SDL_RenderFillRect(g_state.renderer, content);
}

static SDL_Texture* g_side_map_render_texture;
static int g_side_map_render_texture_w;
static int g_side_map_render_texture_h;
static bool g_side_map_render_texture_valid;
static bool g_side_map_bounds_valid;
static bool g_side_map_bounds_dirty = true;
static int g_side_map_cached_min_y;
static int g_side_map_cached_min_x;
static int g_side_map_cached_max_y;
static int g_side_map_cached_max_x;
static Uint64 g_side_map_bounds_aux_hash;
static bool g_side_map_dirty_mark[MAX_DUNGEON_HGT][MAX_DUNGEON_WID];
static u16b g_side_map_dirty_y[MAX_DUNGEON_HGT * MAX_DUNGEON_WID];
static u16b g_side_map_dirty_x[MAX_DUNGEON_HGT * MAX_DUNGEON_WID];
static int g_side_map_dirty_count;

static void sdl_side_map_pane_clear_dirty_cells(void)
{
    for (int i = 0; i < g_side_map_dirty_count; i++) {
        int y = g_side_map_dirty_y[i];
        int x = g_side_map_dirty_x[i];

        if (y >= 0 && y < MAX_DUNGEON_HGT
            && x >= 0 && x < MAX_DUNGEON_WID)
        {
            g_side_map_dirty_mark[y][x] = false;
        }
    }
    g_side_map_dirty_count = 0;
}

void sdl_side_map_pane_texture_cache_clear(void)
{
    if (g_side_map_render_texture)
        SDL_DestroyTexture(g_side_map_render_texture);
    g_side_map_render_texture = NULL;
    g_side_map_render_texture_w = 0;
    g_side_map_render_texture_h = 0;
    g_side_map_render_texture_valid = false;
    g_side_map_bounds_valid = false;
    g_side_map_bounds_dirty = true;
    g_side_map_bounds_aux_hash = 0;
    sdl_side_map_pane_clear_dirty_cells();
}

static Uint64 sdl_side_map_pane_aux_bounds_hash(void)
{
    Uint64 hash = 1469598103934665603ULL;
    int count = hint_messages_count_for_save();

    hash ^= (Uint64)(unsigned int)count;
    hash *= 1099511628211ULL;
    for (int i = 0; i < count; i++) {
        hint_message_meta meta;

        hint_messages_message_meta(i, &meta);
        if (!sdl_minimap_hint_source_valid(&meta))
            continue;
        hash ^= (Uint64)(u16b)meta.source_y;
        hash *= 1099511628211ULL;
        hash ^= (Uint64)(u16b)meta.source_x;
        hash *= 1099511628211ULL;
        hash ^= (Uint64)meta.destination_count;
        hash *= 1099511628211ULL;
        for (int destination_index = 0;
            destination_index < meta.destination_count; ++destination_index)
        {
            const hint_message_destination* destination =
                &meta.destinations[destination_index];
            sdl_hint_destination_display display =
                sdl_minimap_hint_destination_state(&meta, destination);

            hash ^= (Uint64)destination->kind;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(u16b)destination->y;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(u16b)destination->x;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(u16b)destination->id;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(u16b)destination->min_dist;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(u16b)destination->max_dist;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)display;
            hash *= 1099511628211ULL;
        }
    }
    hash ^= (Uint64)(g_minimap.focus_active ? 1 : 0);
    hash *= 1099511628211ULL;
    if (g_minimap.focus_active) {
        hash ^= (Uint64)(u16b)g_minimap.focus_y;
        hash *= 1099511628211ULL;
        hash ^= (Uint64)(u16b)g_minimap.focus_x;
        hash *= 1099511628211ULL;
    }
    return hash;
}

static bool sdl_side_map_pane_cell_keeps_bounds(int y, int x)
{
    int m_idx;

    if (!p_ptr || y < 0 || y >= p_ptr->cur_map_hgt
        || x < 0 || x >= p_ptr->cur_map_wid)
    {
        return false;
    }
    if (cave_info[y][x] & (CAVE_MARK | CAVE_SEEN))
        return true;
    if (p_ptr->py == y && p_ptr->px == x)
        return true;
    m_idx = cave_m_idx[y][x];
    return m_idx > 0 && m_idx < mon_max && mon_list[m_idx].r_idx
        && (mon_list[m_idx].ml || (mon_list[m_idx].mflag & MFLAG_MARK));
}

void sdl_side_map_pane_invalidate_cell(int y, int x)
{
    int capacity = MAX_DUNGEON_HGT * MAX_DUNGEON_WID;

    if (y < 0 || y >= MAX_DUNGEON_HGT
        || x < 0 || x >= MAX_DUNGEON_WID)
    {
        return;
    }
    if (g_side_map_bounds_valid) {
        bool outside = y < g_side_map_cached_min_y
            || y > g_side_map_cached_max_y
            || x < g_side_map_cached_min_x
            || x > g_side_map_cached_max_x;
        bool on_edge = y == g_side_map_cached_min_y
            || y == g_side_map_cached_max_y
            || x == g_side_map_cached_min_x
            || x == g_side_map_cached_max_x;
        bool keeps_bounds = sdl_side_map_pane_cell_keeps_bounds(y, x);

        if ((outside && keeps_bounds) || (on_edge && !keeps_bounds))
            g_side_map_bounds_dirty = true;
    }
    if (!g_side_map_render_texture_valid || g_side_map_dirty_mark[y][x])
        return;
    if (g_side_map_dirty_count >= capacity) {
        g_side_map_render_texture_valid = false;
        g_side_map_bounds_dirty = true;
        sdl_side_map_pane_clear_dirty_cells();
        return;
    }
    g_side_map_dirty_mark[y][x] = true;
    g_side_map_dirty_y[g_side_map_dirty_count] = (u16b)y;
    g_side_map_dirty_x[g_side_map_dirty_count] = (u16b)x;
    g_side_map_dirty_count++;
    g_state.need_present = true;
}

static SDL_Texture* sdl_side_map_pane_acquire_texture(int width, int height)
{
    if (g_side_map_render_texture
        && g_side_map_render_texture_w == width
        && g_side_map_render_texture_h == height)
    {
        return g_side_map_render_texture;
    }

    if (g_side_map_render_texture)
        SDL_DestroyTexture(g_side_map_render_texture);

    g_side_map_render_texture = SDL_CreateTexture(g_state.renderer,
        SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, width, height);
    if (!g_side_map_render_texture) {
        g_side_map_render_texture_w = 0;
        g_side_map_render_texture_h = 0;
        return NULL;
    }

    SDL_SetTextureBlendMode(g_side_map_render_texture, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(g_side_map_render_texture,
        SDL_SCALEMODE_NEAREST);
    g_side_map_render_texture_w = width;
    g_side_map_render_texture_h = height;
    g_side_map_render_texture_valid = false;
    return g_side_map_render_texture;
}

void sdl_side_map_pane_render(void)
{
    SDL_FRect content;
    SDL_Rect clip;
    SDL_Texture* map_texture;
    SDL_Texture* restore_target;
    int min_y, min_x, max_y, max_x;
    int map_rows;
    int map_cols;
    int source_w;
    int source_h;
    float fit_scale;
    float scale;
    float base_x = 0.0f;
    float base_y = 0.0f;
    SDL_FRect map_dst;

    if (!g_state.renderer || !p_ptr)
        return;
    if (!sdl_side_map_pane_content_rect(&content, &clip))
        return;

    sdl_side_map_pane_note_level();
    sdl_side_map_pane_render_empty(&content);

    {
        Uint64 aux_hash = sdl_side_map_pane_aux_bounds_hash();

        if (aux_hash != g_side_map_bounds_aux_hash) {
            g_side_map_bounds_aux_hash = aux_hash;
            g_side_map_bounds_dirty = true;
        }
    }

    if (!g_side_map_bounds_valid || g_side_map_bounds_dirty) {
        bool bounds_changed;

        if (!sdl_minimap_known_bounds(&min_y, &min_x, &max_y, &max_x))
            return;
        bounds_changed = !g_side_map_bounds_valid
            || min_y != g_side_map_cached_min_y
            || min_x != g_side_map_cached_min_x
            || max_y != g_side_map_cached_max_y
            || max_x != g_side_map_cached_max_x;
        g_side_map_cached_min_y = min_y;
        g_side_map_cached_min_x = min_x;
        g_side_map_cached_max_y = max_y;
        g_side_map_cached_max_x = max_x;
        g_side_map_bounds_valid = true;
        g_side_map_bounds_dirty = false;
        if (bounds_changed)
            g_side_map_render_texture_valid = false;
    } else {
        min_y = g_side_map_cached_min_y;
        min_x = g_side_map_cached_min_x;
        max_y = g_side_map_cached_max_y;
        max_x = g_side_map_cached_max_x;
    }

    map_rows = max_y - min_y + 1;
    map_cols = max_x - min_x + 1;
    if (map_rows <= 0 || map_cols <= 0)
        return;

    source_w = map_cols * TILE_SIZE;
    source_h = map_rows * TILE_SIZE;
    if (source_w <= 0 || source_h <= 0)
        return;

    fit_scale = content.w / (float)source_w;
    if (content.h / (float)source_h < fit_scale)
        fit_scale = content.h / (float)source_h;
    if (fit_scale <= 0.0f)
        return;

    if (g_side_map_pane.default_zoom_pending) {
        g_side_map_pane.zoom_step = 0;
        g_side_map_pane.pan_x = 0.0f;
        g_side_map_pane.pan_y = 0.0f;
        g_side_map_pane.default_zoom_pending = false;
    }

    scale = fit_scale
        * sdl_minimap_zoom_factor_for_step(g_side_map_pane.zoom_step);
    if (scale <= 0.0f)
        return;

    map_dst.w = (float)source_w * scale;
    map_dst.h = (float)source_h * scale;

    if (p_ptr->py < min_y || p_ptr->py > max_y
        || p_ptr->px < min_x || p_ptr->px > max_x)
    {
        map_dst.x = content.x + (content.w - map_dst.w) * 0.5f;
        map_dst.y = content.y + (content.h - map_dst.h) * 0.5f;
        g_side_map_pane.pan_x = 0.0f;
        g_side_map_pane.pan_y = 0.0f;
    } else {
        float player_src_x = ((float)(p_ptr->px - min_x) + 0.5f)
            * (float)TILE_SIZE * scale;
        float player_src_y = ((float)(p_ptr->py - min_y) + 0.5f)
            * (float)TILE_SIZE * scale;

        base_x = content.x + content.w * 0.5f - player_src_x;
        base_y = content.y + content.h * 0.5f - player_src_y;
        map_dst.x = base_x + g_side_map_pane.pan_x;
        map_dst.y = base_y + g_side_map_pane.pan_y;

        if (map_dst.w <= content.w)
            map_dst.x = content.x + (content.w - map_dst.w) * 0.5f;
        else
            map_dst.x = sdl_minimap_clampf(map_dst.x,
                content.x + content.w - map_dst.w, content.x);

        if (map_dst.h <= content.h)
            map_dst.y = content.y + (content.h - map_dst.h) * 0.5f;
        else
            map_dst.y = sdl_minimap_clampf(map_dst.y,
                content.y + content.h - map_dst.h, content.y);

        g_side_map_pane.pan_x = map_dst.x - base_x;
        g_side_map_pane.pan_y = map_dst.y - base_y;
    }

    map_texture = sdl_side_map_pane_acquire_texture(source_w, source_h);
    if (!map_texture) {
        log_warn("sdl_side_map_pane_render: texture %dx%d failed: %s",
            source_w, source_h, SDL_GetError());
        return;
    }

    if (!g_side_map_render_texture_valid || g_side_map_dirty_count > 0) {
        bool full_redraw = !g_side_map_render_texture_valid;

        restore_target = SDL_GetRenderTarget(g_state.renderer);
        if (!SDL_SetRenderTarget(g_state.renderer, map_texture)) {
            g_side_map_render_texture_valid = false;
            return;
        }
        SDL_SetRenderClipRect(g_state.renderer, NULL);
        if (full_redraw) {
            SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
            SDL_RenderClear(g_state.renderer);
        }

        for (int i = 0; i < (full_redraw ? map_rows * map_cols
                                         : g_side_map_dirty_count); i++) {
            byte a = TERM_DARK;
            byte ta = TERM_DARK;
            char c = ' ';
            char tc = ' ';
            int y = full_redraw ? min_y + i / map_cols
                                : (int)g_side_map_dirty_y[i];
            int x = full_redraw ? min_x + i % map_cols
                                : (int)g_side_map_dirty_x[i];
            SDL_FRect cell_dst = {
                .x = (float)((x - min_x) * TILE_SIZE),
                .y = (float)((y - min_y) * TILE_SIZE),
                .w = TILE_SIZE,
                .h = TILE_SIZE,
            };

            if (y < min_y || y > max_y || x < min_x || x > max_x)
                continue;
            if (!full_redraw) {
                SDL_SetRenderDrawBlendMode(g_state.renderer,
                    SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
                SDL_RenderFillRect(g_state.renderer, &cell_dst);
                SDL_SetRenderDrawBlendMode(g_state.renderer,
                    SDL_BLENDMODE_BLEND);
            }
            map_info(y, x, &a, &c, &ta, &tc);
            sdl_draw_map_tile_layers_at_status_scale(y, x, a, c, ta, tc,
                &cell_dst, sdl_overview_status_icon_scale);
        }
        g_side_map_render_texture_valid = true;
        sdl_side_map_pane_clear_dirty_cells();
        if (!SDL_SetRenderTarget(g_state.renderer, restore_target)) {
            g_side_map_render_texture_valid = false;
            /* Never leave the retained minimap bound after a failed restore.
             * A device-reset event will rebuild the ordinary view targets. */
            (void)SDL_SetRenderTarget(g_state.renderer, NULL);
            SDL_SetRenderClipRect(g_state.renderer, NULL);
            g_state.need_present = true;
            return;
        }
    }
    SDL_SetRenderClipRect(g_state.renderer, &clip);
    SDL_RenderTexture(g_state.renderer, map_texture, NULL, &map_dst);

    sdl_minimap_draw_hint_destinations(&map_dst, min_y, min_x, max_y,
        max_x);
    sdl_minimap_draw_hint_sources(&map_dst, min_y, min_x, max_y, max_x);
    sdl_minimap_draw_stair_selections(&map_dst, min_y, min_x, max_y,
        max_x);
    sdl_side_map_pane_draw_player_marker(&map_dst, min_y, min_x, max_y,
        max_x);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
}

bool sdl_side_map_pane_adjust_zoom(int delta)
{
    int new_step;

    if (delta == 0)
        return false;

    new_step = sdl_minimap_clamp_zoom_step(g_side_map_pane.zoom_step + delta);
    if (new_step == g_side_map_pane.zoom_step)
        return false;

    g_side_map_pane.zoom_step = new_step;
    g_side_map_pane.default_zoom_pending = false;
    sdl_side_map_pane_redraw();
    return true;
}

bool sdl_side_map_pane_offset_by(float dx, float dy)
{
    if (dx == 0.0f && dy == 0.0f)
        return false;

    g_side_map_pane.pan_x += dx;
    g_side_map_pane.pan_y += dy;
    g_side_map_pane.default_zoom_pending = false;
    sdl_side_map_pane_redraw();
    return true;
}

void sdl_side_map_pane_begin_press(bool mouse, SDL_FingerID finger_id,
    float x, float y)
{
    g_side_map_pane.press_active = true;
    g_side_map_pane.press_mouse = mouse;
    g_side_map_pane.press_finger_id = finger_id;
    g_side_map_pane.press_dragged = false;
    g_side_map_pane.press_start_x = x;
    g_side_map_pane.press_start_y = y;
}

bool sdl_side_map_pane_press_matches(bool mouse,
    SDL_FingerID finger_id)
{
    if (!g_side_map_pane.press_active)
        return false;
    if (g_side_map_pane.press_mouse != mouse)
        return false;
    if (!mouse && g_side_map_pane.press_finger_id != finger_id)
        return false;

    return true;
}

void sdl_side_map_pane_update_press_drag(float x, float y)
{
    float dx;
    float dy;
    float threshold;

    if (!g_side_map_pane.press_active || g_side_map_pane.press_dragged)
        return;

    dx = x - g_side_map_pane.press_start_x;
    dy = y - g_side_map_pane.press_start_y;
    if (dx < 0.0f)
        dx = -dx;
    if (dy < 0.0f)
        dy = -dy;

    threshold = g_side_map_pane.press_mouse
        ? sdl_pane_layout_drag_threshold_px()
        : sdl_touch_swipe_threshold_px();

    if (dx > threshold || dy > threshold)
    {
        g_side_map_pane.press_dragged = true;
    }
}

void sdl_side_map_pane_clear_press(void)
{
    g_side_map_pane.press_active = false;
    g_side_map_pane.press_mouse = false;
    g_side_map_pane.press_finger_id = 0;
    g_side_map_pane.press_dragged = false;
    g_side_map_pane.press_start_x = 0.0f;
    g_side_map_pane.press_start_y = 0.0f;
}

void sdl_side_map_pane_send_click(void)
{
    if (sdl_pane_command_shortcuts_active())
        sdl_enqueue_bypassed_command('M');
}

void sdl_side_map_pane_begin_drag(bool mouse, SDL_FingerID finger_id,
    float x, float y)
{
    g_side_map_pane.drag_active = true;
    g_side_map_pane.drag_mouse = mouse;
    g_side_map_pane.drag_finger_id = finger_id;
    g_side_map_pane.drag_last_x = x;
    g_side_map_pane.drag_last_y = y;
}

bool sdl_side_map_pane_drag_to(bool mouse, SDL_FingerID finger_id,
    float x, float y)
{
    float dx;
    float dy;

    if (!g_side_map_pane.drag_active || g_side_map_pane.drag_mouse != mouse)
        return false;
    if (!mouse && g_side_map_pane.drag_finger_id != finger_id)
        return false;

    dx = x - g_side_map_pane.drag_last_x;
    dy = y - g_side_map_pane.drag_last_y;
    g_side_map_pane.drag_last_x = x;
    g_side_map_pane.drag_last_y = y;

    (void)sdl_side_map_pane_offset_by(dx, dy);
    return true;
}

void sdl_side_map_pane_cancel_drag(void)
{
    g_side_map_pane.drag_active = false;
    g_side_map_pane.drag_mouse = false;
    g_side_map_pane.drag_finger_id = 0;
    g_side_map_pane.drag_last_x = 0.0f;
    g_side_map_pane.drag_last_y = 0.0f;
}

int sdl_side_map_pane_find_finger(SDL_FingerID finger_id)
{
    for (int i = 0; i < MINIMAP_MAX_TOUCH_FINGERS; i++) {
        if (g_side_map_pane.fingers[i].active
            && g_side_map_pane.fingers[i].finger_id == finger_id)
        {
            return i;
        }
    }

    return -1;
}

int sdl_side_map_pane_active_finger_count(void)
{
    int count = 0;

    for (int i = 0; i < MINIMAP_MAX_TOUCH_FINGERS; i++) {
        if (g_side_map_pane.fingers[i].active)
            count++;
    }

    return count;
}

bool sdl_side_map_pane_first_two_fingers(int* out_a, int* out_b)
{
    int first = -1;

    for (int i = 0; i < MINIMAP_MAX_TOUCH_FINGERS; i++) {
        if (!g_side_map_pane.fingers[i].active)
            continue;
        if (first < 0) {
            first = i;
            continue;
        }
        if (out_a) *out_a = first;
        if (out_b) *out_b = i;
        return true;
    }

    return false;
}

float sdl_side_map_pane_finger_distance(int a, int b)
{
    float dx;
    float dy;

    if (a < 0 || a >= MINIMAP_MAX_TOUCH_FINGERS
        || b < 0 || b >= MINIMAP_MAX_TOUCH_FINGERS
        || !g_side_map_pane.fingers[a].active
        || !g_side_map_pane.fingers[b].active)
    {
        return 0.0f;
    }

    dx = g_side_map_pane.fingers[a].x - g_side_map_pane.fingers[b].x;
    dy = g_side_map_pane.fingers[a].y - g_side_map_pane.fingers[b].y;
    return SDL_sqrtf(dx * dx + dy * dy);
}

void sdl_side_map_pane_start_pinch_if_possible(void)
{
    int a = -1;
    int b = -1;
    float distance;

    if (!sdl_side_map_pane_first_two_fingers(&a, &b)) {
        g_side_map_pane.pinch_active = false;
        return;
    }

    distance = sdl_side_map_pane_finger_distance(a, b);
    if (distance < 8.0f) {
        g_side_map_pane.pinch_active = false;
        return;
    }

    g_side_map_pane.pinch_active = true;
    g_side_map_pane.press_dragged = true;
    g_side_map_pane.pinch_finger_a = a;
    g_side_map_pane.pinch_finger_b = b;
    g_side_map_pane.pinch_start_distance = distance;
    g_side_map_pane.pinch_start_zoom_step = g_side_map_pane.zoom_step;
}

void sdl_side_map_pane_start_drag_from_first_finger(void)
{
    for (int i = 0; i < MINIMAP_MAX_TOUCH_FINGERS; i++) {
        if (!g_side_map_pane.fingers[i].active)
            continue;

        sdl_side_map_pane_begin_drag(false,
            g_side_map_pane.fingers[i].finger_id,
            g_side_map_pane.fingers[i].x, g_side_map_pane.fingers[i].y);
        return;
    }

    sdl_side_map_pane_cancel_drag();
}

bool sdl_side_map_pane_update_pinch(void)
{
    float distance;
    float ratio;
    int delta;
    int target_step;
    int new_step;

    if (!g_side_map_pane.pinch_active)
        return false;
    if (g_side_map_pane.pinch_finger_a < 0
        || g_side_map_pane.pinch_finger_b < 0
        || g_side_map_pane.pinch_start_distance < 8.0f)
    {
        return false;
    }

    distance = sdl_side_map_pane_finger_distance(
        g_side_map_pane.pinch_finger_a, g_side_map_pane.pinch_finger_b);
    if (distance < 8.0f)
        return false;

    ratio = distance / g_side_map_pane.pinch_start_distance;
    delta = sdl_minimap_zoom_delta_for_pinch_ratio(ratio);
    target_step = g_side_map_pane.pinch_start_zoom_step + delta;
    new_step = sdl_minimap_clamp_zoom_step(target_step);
    if (new_step == g_side_map_pane.zoom_step)
        return false;

    g_side_map_pane.press_dragged = true;
    g_side_map_pane.zoom_step = new_step;
    g_side_map_pane.default_zoom_pending = false;
    sdl_side_map_pane_redraw();
    return true;
}

void sdl_side_map_pane_add_or_update_finger(SDL_FingerID finger_id,
    float x, float y)
{
    int index = sdl_side_map_pane_find_finger(finger_id);

    if (index < 0) {
        for (int i = 0; i < MINIMAP_MAX_TOUCH_FINGERS; i++) {
            if (!g_side_map_pane.fingers[i].active) {
                index = i;
                g_side_map_pane.fingers[i].active = true;
                g_side_map_pane.fingers[i].finger_id = finger_id;
                break;
            }
        }
    }

    if (index < 0)
        return;

    g_side_map_pane.fingers[index].x = x;
    g_side_map_pane.fingers[index].y = y;
}

bool sdl_side_map_pane_remove_finger(SDL_FingerID finger_id)
{
    int index = sdl_side_map_pane_find_finger(finger_id);

    if (index < 0)
        return false;

    memset(&g_side_map_pane.fingers[index], 0,
        sizeof(g_side_map_pane.fingers[index]));

    if (g_side_map_pane.drag_active && !g_side_map_pane.drag_mouse
        && g_side_map_pane.drag_finger_id == finger_id)
    {
        sdl_side_map_pane_cancel_drag();
    }

    if (sdl_side_map_pane_active_finger_count() >= 2)
        sdl_side_map_pane_start_pinch_if_possible();
    else {
        g_side_map_pane.pinch_active = false;
        if (sdl_side_map_pane_active_finger_count() == 1)
            sdl_side_map_pane_start_drag_from_first_finger();
    }

    return true;
}

bool sdl_side_map_pane_handle_mouse_wheel(
    const SDL_MouseWheelEvent* wheel)
{
    static sdl_wheel_step_state wheel_state;
    SDL_Rect pane_rect;
    int steps;

    if (!wheel)
        return false;
    if (wheel->which == SDL_TOUCH_MOUSEID)
        return false;
    if (!sdl_side_map_pane_current_rect(&pane_rect))
        return false;
    if (!sdl_point_in_rect(&pane_rect, wheel->mouse_x, wheel->mouse_y))
        return false;

    steps = sdl_wheel_step_state_consume_primary_axis(&wheel_state, wheel);
    if (steps != 0)
        (void)sdl_side_map_pane_adjust_zoom(steps);

    return true;
}

bool sdl_side_map_pane_handle_pointer_down(float x, float y,
    bool mouse, SDL_FingerID finger_id)
{
    SDL_Rect pane_rect;

    if (!sdl_side_map_pane_current_rect(&pane_rect))
        return false;
    if (!sdl_point_in_rect(&pane_rect, x, y))
        return false;

    if (mouse) {
        sdl_side_map_pane_begin_press(true, 0, x, y);
        sdl_side_map_pane_begin_drag(true, 0, x, y);
        return true;
    }

    if (sdl_side_map_pane_active_finger_count() == 0)
        sdl_side_map_pane_begin_press(false, finger_id, x, y);
    else
        g_side_map_pane.press_dragged = true;

    sdl_side_map_pane_add_or_update_finger(finger_id, x, y);
    if (sdl_side_map_pane_active_finger_count() >= 2) {
        g_side_map_pane.press_dragged = true;
        sdl_side_map_pane_cancel_drag();
        sdl_side_map_pane_start_pinch_if_possible();
    } else {
        sdl_side_map_pane_begin_drag(false, finger_id, x, y);
    }

    return true;
}

bool sdl_side_map_pane_handle_pointer_motion(float x, float y,
    bool mouse, SDL_FingerID finger_id)
{
    if (mouse) {
        if (!g_side_map_pane.drag_active || !g_side_map_pane.drag_mouse)
            return false;
        if (!sdl_side_map_pane_current_rect(NULL)) {
            sdl_side_map_pane_cancel_drag();
            sdl_side_map_pane_clear_press();
            return true;
        }
        if (sdl_side_map_pane_press_matches(true, 0))
            sdl_side_map_pane_update_press_drag(x, y);
        return sdl_side_map_pane_drag_to(true, 0, x, y);
    }

    if (sdl_side_map_pane_find_finger(finger_id) < 0)
        return false;
    if (!sdl_side_map_pane_current_rect(NULL)) {
        (void)sdl_side_map_pane_remove_finger(finger_id);
        if (sdl_side_map_pane_press_matches(false, finger_id))
            sdl_side_map_pane_clear_press();
        return true;
    }

    if (sdl_side_map_pane_press_matches(false, finger_id))
        sdl_side_map_pane_update_press_drag(x, y);
    sdl_side_map_pane_add_or_update_finger(finger_id, x, y);
    if (g_side_map_pane.pinch_active)
        (void)sdl_side_map_pane_update_pinch();
    else
        (void)sdl_side_map_pane_drag_to(false, finger_id, x, y);

    return true;
}

bool sdl_side_map_pane_handle_pointer_up(float x, float y,
    bool mouse, SDL_FingerID finger_id)
{
    SDL_Rect pane_rect;
    bool clicked = false;

    if (mouse) {
        if (!g_side_map_pane.drag_active || !g_side_map_pane.drag_mouse)
            return false;
        clicked = sdl_side_map_pane_press_matches(true, 0)
            && !g_side_map_pane.press_dragged
            && sdl_side_map_pane_current_rect(&pane_rect)
            && sdl_point_in_rect(&pane_rect, x, y);
        sdl_side_map_pane_cancel_drag();
        sdl_side_map_pane_clear_press();
        if (clicked)
            sdl_side_map_pane_send_click();
        return true;
    }

    clicked = sdl_side_map_pane_press_matches(false, finger_id)
        && !g_side_map_pane.press_dragged
        && sdl_side_map_pane_current_rect(&pane_rect)
        && sdl_point_in_rect(&pane_rect, x, y);

    if (!sdl_side_map_pane_remove_finger(finger_id))
        return false;

    if (sdl_side_map_pane_press_matches(false, finger_id))
        sdl_side_map_pane_clear_press();

    if (clicked)
        sdl_side_map_pane_send_click();

    return true;
}

void sdl_side_map_pane_cancel_pointer(SDL_FingerID finger_id,
    bool mouse)
{
    if (mouse) {
        if (g_side_map_pane.drag_active && g_side_map_pane.drag_mouse)
            sdl_side_map_pane_cancel_drag();
        if (sdl_side_map_pane_press_matches(true, 0))
            sdl_side_map_pane_clear_press();
        return;
    }

    (void)sdl_side_map_pane_remove_finger(finger_id);
    if (sdl_side_map_pane_press_matches(false, finger_id))
        sdl_side_map_pane_clear_press();
}

static SDL_Texture* g_minimap_map_texture;
static int g_minimap_map_texture_depth = -1;
static int g_minimap_map_texture_min_y;
static int g_minimap_map_texture_min_x;
static int g_minimap_map_texture_max_y;
static int g_minimap_map_texture_max_x;
static Uint64 g_minimap_map_texture_health_hash;

static Uint64 sdl_minimap_monster_health_hash(void)
{
    Uint64 hash = 1469598103934665603ULL;

    hash ^= (Uint64)op_ptr->monster_tile_health_bar_mode;
    hash *= 1099511628211ULL;
    hash ^= (Uint64)(pixel_monster_status_icons ? 1 : 0);
    hash *= 1099511628211ULL;
    hash ^= (Uint64)(p_ptr && p_ptr->stealth_mode ? 1 : 0);
    hash *= 1099511628211ULL;
    hash ^= (Uint64)(styled_player_tile_health_bar ? 1 : 0);
    hash *= 1099511628211ULL;
    if (styled_player_tile_health_bar && p_ptr)
    {
        hash ^= (Uint64)(u16b)p_ptr->chp;
        hash *= 1099511628211ULL;
        hash ^= (Uint64)(u16b)p_ptr->mhp;
        hash *= 1099511628211ULL;
        hash ^= (Uint64)(p_ptr->is_dead ? 1 : 0);
        hash *= 1099511628211ULL;
        hash ^= ((Uint64)(u16b)p_ptr->py << 16) | (Uint64)(u16b)p_ptr->px;
        hash *= 1099511628211ULL;
    }
    if (!styled_monster_tile_health_bars && !pixel_monster_status_icons)
        return hash;

    for (int i = 1; i < mon_max; i++)
    {
        const monster_type* m_ptr = &mon_list[i];

        if (!m_ptr->r_idx || !m_ptr->ml)
            continue;
        hash ^= (Uint64)i;
        hash *= 1099511628211ULL;
        hash ^= ((Uint64)(u16b)m_ptr->fy << 16)
            | (Uint64)(u16b)m_ptr->fx;
        hash *= 1099511628211ULL;
        if (styled_monster_tile_health_bars)
        {
            hash ^= (Uint64)(u16b)m_ptr->hp;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(u16b)m_ptr->maxhp;
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(m_ptr->alertness < ALERTNESS_UNWARY ? 1 : 0);
            hash *= 1099511628211ULL;
        }
        if (pixel_monster_status_icons)
        {
            hash ^= (Uint64)(m_ptr->alertness < ALERTNESS_UNWARY ? 1 : 0);
            hash *= 1099511628211ULL;
            hash ^= (Uint64)(m_ptr->alertness >= ALERTNESS_ALERT ? 1 : 0);
            hash *= 1099511628211ULL;
            hash ^= (Uint64)((m_ptr->alertness >= ALERTNESS_ALERT
                && m_ptr->stance == STANCE_FLEEING) ? 1 : 0);
            hash *= 1099511628211ULL;
        }
    }

    return hash;
}

void sdl_minimap_map_texture_cache_clear(void)
{
    if (g_minimap_map_texture)
        SDL_DestroyTexture(g_minimap_map_texture);

    g_minimap_map_texture = NULL;
    g_minimap_map_texture_depth = -1;
    g_minimap_map_texture_min_y = 0;
    g_minimap_map_texture_min_x = 0;
    g_minimap_map_texture_max_y = 0;
    g_minimap_map_texture_max_x = 0;
    g_minimap_map_texture_health_hash = 0;
    sdl_side_map_pane_texture_cache_clear();
}

static bool sdl_minimap_map_texture_cache_matches(int min_y, int min_x,
    int max_y, int max_x)
{
    return g_minimap_map_texture
        && g_minimap_map_texture_depth == p_ptr->depth
        && g_minimap_map_texture_min_y == min_y
        && g_minimap_map_texture_min_x == min_x
        && g_minimap_map_texture_max_y == max_y
        && g_minimap_map_texture_max_x == max_x
        && g_minimap_map_texture_health_hash
            == sdl_minimap_monster_health_hash();
}

bool sdl_display_pixel_map(int* cy, int* cx)
{
    sdl_view* d;
    SDL_Texture* map_texture;
    SDL_Texture* restore_target;
    int min_y, min_x, max_y, max_x;
    int map_rows, map_cols;
    int source_w, source_h;
    int canvas_w, canvas_h;
    float scale_x, scale_y, scale;
    float base_x = 0.0f;
    float base_y = 0.0f;
    SDL_FRect map_dst;
    SDL_FRect viewport;

    if (!Term || !p_ptr || !g_state.renderer)
        return false;

    d = sdl_view_from_term(Term);
    if (!d || !d->canvas || d->cell_w <= 0 || d->cell_h <= 0)
        return false;

    if (!sdl_minimap_known_bounds(&min_y, &min_x, &max_y, &max_x))
        return false;

    map_rows = max_y - min_y + 1;
    map_cols = max_x - min_x + 1;
    if (map_rows <= 0 || map_cols <= 0)
        return false;

    source_w = map_cols * TILE_SIZE;
    source_h = map_rows * TILE_SIZE;
    canvas_w = d->cols * d->cell_w;
    bool wrapped_prompt = g_minimap.active
        && (get_sdl_menu_bigger_font() || sdl_touch_only_device_active());
    canvas_h = (wrapped_prompt ? d->rows
        : (d->rows > 1 ? d->rows - 1 : d->rows)) * d->cell_h;
    if (source_w <= 0 || source_h <= 0 || canvas_w <= 0 || canvas_h <= 0)
        return false;
    sdl_minimap_layout_controls(d, canvas_w, canvas_h);
    viewport = g_minimap.viewport_rect;

    restore_target = SDL_GetRenderTarget(g_state.renderer);
    if (!sdl_minimap_map_texture_cache_matches(min_y, min_x, max_y, max_x))
    {
        sdl_minimap_map_texture_cache_clear();
        map_texture = SDL_CreateTexture(g_state.renderer,
            SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, source_w,
            source_h);
        if (!map_texture) {
            log_warn("sdl_display_pixel_map: texture %dx%d failed: %s",
                source_w, source_h, SDL_GetError());
            return false;
        }

        SDL_SetTextureBlendMode(map_texture, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(map_texture, SDL_SCALEMODE_NEAREST);

        SDL_SetRenderTarget(g_state.renderer, map_texture);
        SDL_SetRenderClipRect(g_state.renderer, NULL);
        SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
        SDL_RenderClear(g_state.renderer);

        for (int y = min_y; y <= max_y; y++) {
            for (int x = min_x; x <= max_x; x++) {
                byte a = TERM_DARK;
                byte ta = TERM_DARK;
                char c = ' ';
                char tc = ' ';
                SDL_FRect cell_dst = {
                    (float)((x - min_x) * TILE_SIZE),
                    (float)((y - min_y) * TILE_SIZE),
                    TILE_SIZE,
                    TILE_SIZE
                };

                map_info(y, x, &a, &c, &ta, &tc);
                sdl_draw_map_tile_layers_at_status_scale(y, x, a, c, ta, tc,
                    &cell_dst, sdl_overview_status_icon_scale);
            }
        }

        SDL_SetRenderTarget(g_state.renderer, restore_target);
        g_minimap_map_texture = map_texture;
        g_minimap_map_texture_depth = p_ptr->depth;
        g_minimap_map_texture_min_y = min_y;
        g_minimap_map_texture_min_x = min_x;
        g_minimap_map_texture_max_y = max_y;
        g_minimap_map_texture_max_x = max_x;
        g_minimap_map_texture_health_hash =
            sdl_minimap_monster_health_hash();
    } else {
        map_texture = g_minimap_map_texture;
    }

    SDL_SetRenderTarget(g_state.renderer, d->canvas);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_state.renderer);

    scale_x = viewport.w / (float)source_w;
    scale_y = viewport.h / (float)source_h;
    scale = (scale_x < scale_y) ? scale_x : scale_y;
    if (g_minimap.active && g_minimap.default_zoom_pending) {
        g_minimap.zoom_step = sdl_minimap_default_zoom_step(scale, d);
        g_minimap.default_zoom_pending = false;
    }
    if (g_minimap.active)
        scale *= sdl_minimap_zoom_factor();
    if (scale <= 0.0f) {
        SDL_SetRenderTarget(g_state.renderer, restore_target);
        return false;
    }

    map_dst.w = (float)source_w * scale;
    map_dst.h = (float)source_h * scale;
    if (g_minimap.active)
    {
        int center_y = p_ptr->py;
        int center_x = p_ptr->px;

        if (g_minimap.focus_active
            && g_minimap.focus_y >= min_y && g_minimap.focus_y <= max_y
            && g_minimap.focus_x >= min_x && g_minimap.focus_x <= max_x)
        {
            center_y = g_minimap.focus_y;
            center_x = g_minimap.focus_x;
        }

        if (center_y < min_y || center_y > max_y
            || center_x < min_x || center_x > max_x)
        {
            map_dst.x = viewport.x + (viewport.w - map_dst.w) * 0.5f;
            map_dst.y = viewport.y + (viewport.h - map_dst.h) * 0.5f;
            g_minimap.pan_x = 0.0f;
            g_minimap.pan_y = 0.0f;
        }
        else
        {
            float player_src_x = ((float)(center_x - min_x) + 0.5f)
                * (float)TILE_SIZE * scale;
            float player_src_y = ((float)(center_y - min_y) + 0.5f)
                * (float)TILE_SIZE * scale;

            base_x = viewport.x + viewport.w * 0.5f - player_src_x;
            base_y = viewport.y + viewport.h * 0.5f - player_src_y;
            map_dst.x = base_x + g_minimap.pan_x;
            map_dst.y = base_y + g_minimap.pan_y;
            if (map_dst.w <= viewport.w)
                map_dst.x = viewport.x + (viewport.w - map_dst.w) * 0.5f;
            else
                map_dst.x = sdl_minimap_clampf(map_dst.x,
                    viewport.x + viewport.w - map_dst.w, viewport.x);

            if (map_dst.h <= viewport.h)
                map_dst.y = viewport.y + (viewport.h - map_dst.h) * 0.5f;
            else
                map_dst.y = sdl_minimap_clampf(map_dst.y,
                    viewport.y + viewport.h - map_dst.h, viewport.y);

            g_minimap.pan_x = map_dst.x - base_x;
            g_minimap.pan_y = map_dst.y - base_y;
        }
    } else {
        map_dst.x = ((float)canvas_w - map_dst.w) * 0.5f;
        map_dst.y = ((float)canvas_h - map_dst.h) * 0.5f;
    }
    sdl_minimap_store_map_layout(&map_dst, min_y, min_x, max_y, max_x);
    if (wrapped_prompt) {
        SDL_Rect clip = {(int)viewport.x, (int)viewport.y,
            (int)viewport.w, (int)viewport.h};
        SDL_SetRenderClipRect(g_state.renderer, &clip);
    }
    SDL_RenderTexture(g_state.renderer, map_texture, NULL, &map_dst);

    SDL_SetRenderDrawColor(g_state.renderer, 255, 255, 255, 80);
    SDL_RenderRect(g_state.renderer, &map_dst);

    sdl_minimap_draw_hint_destinations(&map_dst, min_y, min_x, max_y,
        max_x);
    sdl_minimap_draw_hint_sources(&map_dst, min_y, min_x, max_y, max_x);
    sdl_minimap_draw_focused_location(&map_dst, min_y, min_x, max_y, max_x);
    sdl_minimap_draw_stair_selections(&map_dst, min_y, min_x, max_y,
        max_x);

    if (p_ptr->py >= min_y && p_ptr->py <= max_y
        && p_ptr->px >= min_x && p_ptr->px <= max_x)
    {
        float grid_w = map_dst.w / (float)map_cols;
        float grid_h = map_dst.h / (float)map_rows;
        SDL_FRect player_dst = {
            map_dst.x + (float)(p_ptr->px - min_x) * grid_w,
            map_dst.y + (float)(p_ptr->py - min_y) * grid_h,
            grid_w,
            grid_h
        };
        float center_x = player_dst.x + player_dst.w * 0.5f;
        float center_y = player_dst.y + player_dst.h * 0.5f;

        SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(g_state.renderer, 70, 240, 120, 72);
        SDL_RenderFillRect(g_state.renderer, &player_dst);
        SDL_SetRenderDrawColor(g_state.renderer, 80, 255, 130, 255);
        SDL_RenderRect(g_state.renderer, &player_dst);
        if (player_dst.w >= 4.0f && player_dst.h >= 4.0f) {
            player_dst.x += 1.0f;
            player_dst.y += 1.0f;
            player_dst.w -= 2.0f;
            player_dst.h -= 2.0f;
            SDL_RenderRect(g_state.renderer, &player_dst);
        }

        if (cx) {
            int term_x = (int)(center_x / (float)d->cell_w);
            if (term_x < 0) term_x = 0;
            if (term_x >= Term->wid) term_x = Term->wid - 1;
            *cx = term_x;
        }
        if (cy) {
            int term_y = (int)(center_y / (float)d->cell_h);
            if (term_y < 0) term_y = 0;
            if (term_y >= Term->hgt) term_y = Term->hgt - 1;
            *cy = term_y;
        }
    }

    sdl_minimap_draw_focus_tip(d, canvas_w, canvas_h, &map_dst, min_y, min_x,
        max_y, max_x);

    if (g_minimap.active) {
        SDL_SetRenderClipRect(g_state.renderer, NULL);
        sdl_minimap_draw_controls(d, canvas_w, canvas_h);
        sdl_minimap_draw_prompt(d, canvas_w, canvas_h);
    }

    SDL_SetRenderTarget(g_state.renderer, d->canvas);
    g_state.need_present = true;
    return true;
}

errr callback_sdl_pict(int x, int y, int n, const byte* ap, const char* cp,
                       const byte* tap, const char* tcp)
{
    sdl_view* d = sdl_view_from_term(Term);
    if (!d || !d->canvas || !Term || !ap || !cp || !tap || !tcp || n <= 0)
        return 0;
    if (x < 0 || y < 0 || x >= Term->wid || y >= Term->hgt)
        return 0;
    if (x + n > Term->wid)
        n = Term->wid - x;
    if (n <= 0)
        return 0;
    //log_trace("sdl3_pict stripe start: y=%d x=%d n=%d", y, x, n);
    sdl_idle_animation_invalidate_span(x, y, n * (use_bigtile + 1));

    SDL_SetRenderTarget(g_state.renderer, d->canvas);
    SDL_SetRenderClipRect(g_state.renderer, &(SDL_Rect){
        x * d->cell_w,
        y * d->cell_h,
        n * d->cell_w * (use_bigtile + 1),
        d->cell_h,
    });

    SDL_FRect dst = {
        x * d->cell_w,
        y * d->cell_h,
        d->cell_w * (use_bigtile + 1),
        d->cell_h,
    };

    const byte* pict_story_row = (Term->scr && Term->scr->story
        && y >= 0 && y < Term->hgt) ? Term->scr->story[y] : NULL;

    for (int i = 0; i < n; ++i, dst.x += dst.w) {
        byte a = ap[i];
        char c = cp[i];
        int dy = -1;
        int dx = -1;

        if (sdl_render_term_health_bar(d, x + i, y)) {
            sdl_side_map_pane_invalidate_term_span(
                x + i * (use_bigtile + 1), y, 1);
            continue;
        }

        /*
         * Combat-roll tiles are drawn inline by the pixel-packed row renderer
         * (see sdl_render_story_row_packed); skip them here so they are not
         * also stamped at their cell position.
         */
        if (pict_story_row && (x + i) < Term->wid
            && (pict_story_row[x + i] & STORY_FLAG_PIXEL_PACK))
            continue;

        /*
         * Only dungeon cells carry a graphical terrain underlay.  UI tiles
         * (inventory icons, menu icons, and the like) can occupy the same
         * terminal coordinates as the map while a saved-screen overlay is
         * open.  Treating those coordinates as dungeon coordinates would
         * composite live monster health/status overlays onto the UI icon.
         */
        if (Term == term_screen && (tap[i] & TILE_FLAG)
            && (((byte)tcp[i]) & TILE_FLAG)) {
            int term_x = x + (i * (use_bigtile + 1));
            if (y >= ROW_MAP && term_x >= COL_MAP) {
                int map_y = y - ROW_MAP;
                int map_x = term_x - COL_MAP;
                if (use_bigtile)
                    map_x /= 2;

                dy = p_ptr->wy + map_y;
                dx = p_ptr->wx + map_x;
            }
        }

        if (dy >= 0 && dx >= 0)
        {
            sdl_side_map_pane_invalidate_cell(dy, dx);
        }
        sdl_draw_map_tile_layers_at(dy, dx, a, c, tap[i], tcp[i], &dst);
        if (dy == p_ptr->py && dx == p_ptr->px)
            sil_popup_trace_player_drawn(dy, dx);
        if (dy >= 0 && dx >= 0)
            sdl_idle_animation_track(x + i * (use_bigtile + 1), y,
                dy, dx, a, c, tap[i], tcp[i]);
    }

    SDL_SetRenderClipRect(g_state.renderer, NULL);
    g_state.need_present = true;
    return 0;
}

/* Preserve the existing vein mask and alpha; remap its blue-green shading to
 * milky quartz. Store light/dark pairs in a reserved runtime atlas row so every
 * tile consumer (map, minimap and previews) receives the same mineral colour. */
SDL_Surface* sdl_quartz_tileset_surface(SDL_Surface* source)
{
    extern byte get_default_vein_row(void);
    extern byte get_default_vein_col(void);
    const int size = TILE_SIZE;
    int sx = get_default_vein_col() * size;
    int sy = get_default_vein_row() * size;
    if (!source || sx + size > source->w || sy + size > source->h) return NULL;
    SDL_Surface* result = SDL_CreateSurface(source->w,
        MAX(source->h, (GRAPHICS_QUARTZ_OVERLAY_ROW + 1) * size), SDL_PIXELFORMAT_RGBA32);
    if (!result) return NULL;
    SDL_FillSurfaceRect(result, NULL, SDL_MapSurfaceRGBA(result, 0, 0, 0, 0));
    SDL_BlendMode blend;
    SDL_GetSurfaceBlendMode(source, &blend);
    SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_NONE);
    bool copied = SDL_BlitSurface(source, NULL, result, NULL);
    SDL_SetSurfaceBlendMode(source, blend);
    if (!copied) { SDL_DestroySurface(result); return NULL; }
    for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
        Uint8 r, g, b, a;
        if (!SDL_ReadSurfacePixel(source, sx+x, sy+y, &r, &g, &b, &a)) {
            SDL_DestroySurface(result); return NULL;
        }
        for (int variant = 0; variant < 4; variant++) {
            int light = 140 + (r + g + b) / 4;
            if (variant >= 2) light -= 28; /* Fractured crystals remain pale. */
            if (variant & 1) light = light * 2 / 5;
            Uint32* row = (Uint32*)((byte*)result->pixels
                + (GRAPHICS_QUARTZ_OVERLAY_ROW * size + y) * result->pitch);
            row[variant * size + x] = SDL_MapSurfaceRGBA(result,
                MIN(255, light), MIN(255, light+5), MIN(255, light+9), a);
        }
    }
    return result;
}

bool sdl_load_tileset_texture(void)
{
    SDL_Surface* ts;
    SDL_Texture* texture;
    int tileset_width;

    if (g_state.tileset)
        return true;

    ts = IMG_Load("lib/xtra/graf/16x16.png");
    if (!ts) {
        log_error("Failed to load tileset PNG: %s", SDL_GetError());
        return false;
    }

    SDL_Surface* mineral_tiles = sdl_quartz_tileset_surface(ts);
    SDL_DestroySurface(ts);
    if (!mineral_tiles) {
        log_error("Failed to prepare quartz overlay: %s", SDL_GetError());
        return false;
    }
    ts = mineral_tiles;
    tileset_width = ts->w;
    texture = SDL_CreateTextureFromSurface(g_state.renderer, ts);
    SDL_DestroySurface(ts);
    if (!texture) {
        log_error("Failed to create tileset texture: %s", SDL_GetError());
        return false;
    }

    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    g_state.tileset = texture;
    g_state.tileset_cols = tileset_width / TILE_SIZE;
    return true;
}

void sdl_apply_tiles_to_terms(bool tiles)
{
    for (int i = 0; i < MAX_TERM_DATA; i++) {
        term* t = &g_views[i].t;

        if (!g_views[i].term_ready)
            continue;

        t->higher_pict = tiles;
        t->pict_hook = tiles ? callback_sdl_pict : NULL;
    }
}

void sdl_mark_tiles_mode_game_redraw(void)
{
    if (!p_ptr || !character_generated)
        return;

    p_ptr->notice |= (PN_COMBINE | PN_REORDER);
    /* Tiles occupy two terminal columns.  Recheck the dungeon panel before
     * the mode-change redraw so an idle player stays inside the new view. */
    p_ptr->update |= (PU_PANEL | PU_BONUS | PU_HP | PU_MANA
        | PU_FORGET_VIEW | PU_UPDATE_VIEW | PU_MONSTERS);
    p_ptr->redraw |= (PR_BASIC | PR_EXTRA | PR_MAP | PR_EQUIPPY | PR_RESIST);
    p_ptr->window |= (PW_INVEN | PW_EQUIP | PW_PLAYER_0
        | PW_MESSAGE | PW_OVERHEAD | PW_MONSTER | PW_OBJECT | PW_MONLIST
        | PW_SUPPLY);
}

bool sdl_set_tiles_runtime(bool value)
{
    if (value && !sdl_load_tileset_texture()) {
        log_warn("Tiles mode request ignored because the tileset could not be loaded");
        return false;
    }

    config.tiles = value;
    g_state.use_tiles = value;

    if (value) {
        ANGBAND_GRAF = "new";
        arg_graphics = GRAPHICS_MICROCHASM;
        use_graphics = GRAPHICS_MICROCHASM;
        use_bigtile = true;
    } else {
        ANGBAND_GRAF = "old";
        arg_graphics = GRAPHICS_PSEUDO;
        use_graphics = GRAPHICS_PSEUDO;
        use_bigtile = false;
    }

    sdl_apply_tiles_to_terms(value);
    log_info("Tiles mode %s", value ? "enabled" : "disabled");
    return true;
}

void sdl_finish_tiles_mode_change(void)
{
    sdl_minimap_map_texture_cache_clear();
    sdl_mark_tiles_mode_game_redraw();

    if (character_dungeon && p_ptr && p_ptr->playing && character_icky == 0) {
        Term_keypress(KTRL('R'));
        return;
    }

    if (Term)
        Term_xtra(TERM_XTRA_REACT, 0);

    if (Term)
        sdl_request_redraw();
}

void callback_sdl_nuke() {
    log_debug("sdl3_term_nuke");
    sdl_view* d = sdl_view_from_term(Term);
    if (!d)
        return;

    // if (d->font) {
    //     TTF_CloseFont(d->font);
    //     d->font = NULL;
    // }
    // for (int i = 0; i < 256; ++i) {
    //     if (d->glyph_cache[i]) {
    //         SDL_DestroyTexture(d->glyph_cache[i]);
    //         d->glyph_cache[i] = NULL;
    //     }
    // }
    if (d->font_atlas) {
        if (!d->font_atlas_cached)
            SDL_DestroyTexture(d->font_atlas);
    }
    d->font_atlas = NULL;
    // if (d->tileset)
    //     SDL_DestroyTexture(d->tileset);
    if (d->canvas)
        SDL_DestroyTexture(d->canvas);
    d->canvas = NULL;
    d->font_atlas_cached = false;
    d->font_atlas_exact = false;
    d->font_atlas_cell_w = 0;
    d->font_atlas_cell_h = 0;
    // if (d->renderer)
    //     SDL_DestroyRenderer(d->renderer);
    // if (d->window)
    //     SDL_DestroyWindow(d->window);
}

void callback_sdl_init(term* t)
{
    (void)t;
}

errr sdl_view_link_term(sdl_view* d, int term_index)
{
    Uint64 start_ns = SDL_GetTicksNS();
    term* t = &d->t;
    if (d->term_ready) {
        term* old = Term;
        Uint64 resize_ns;
        Uint64 redraw_ns;
        Term_activate(t);
        resize_ns = SDL_GetTicksNS();
        Term_resize(d->cols, d->rows);
        resize_ns = SDL_GetTicksNS() - resize_ns;
        redraw_ns = SDL_GetTicksNS();
        if (!(g_skip_main_redraw_on_layout_refresh && term_index == PANE_MAIN))
            Term_redraw();
        redraw_ns = SDL_GetTicksNS() - redraw_ns;
        Term_activate(old);
        log_debug("view %d term relink completed in %llu ms (Term_resize=%llu ms Term_redraw=%llu ms cols=%d rows=%d)",
            term_index,
            (unsigned long long)((SDL_GetTicksNS() - start_ns) / 1000000ULL),
            (unsigned long long)(resize_ns / 1000000ULL),
            (unsigned long long)(redraw_ns / 1000000ULL), d->cols, d->rows);
        return 0;
    }
    term_init(t, d->cols, d->rows, 256);
    t->soft_cursor = true;
    t->higher_pict = g_state.use_tiles;
    t->never_frosh = true;
    t->init_hook = callback_sdl_init;
    t->nuke_hook = callback_sdl_nuke;
    t->xtra_hook = callback_sdl_xtra;
    t->curs_hook = callback_sdl_curs;
    t->bigcurs_hook = callback_sdl_bigcurs;
    t->wipe_hook = callback_sdl_wipe;
    t->text_hook = callback_sdl_text;
    if (term_index == PANE_ROLLS)
        t->row_hook = sdl_render_overlay_log_row;
    if (g_state.use_tiles)
        t->pict_hook = callback_sdl_pict;
    t->data = (void*)(uintptr_t)term_index;
    angband_term[term_index] = t;
    d->term_ready = true;
    log_debug("view %d term init completed in %llu ms (cols=%d rows=%d)",
        term_index,
        (unsigned long long)((SDL_GetTicksNS() - start_ns) / 1000000ULL),
        d->cols, d->rows);
    return 0;
}

// Helper to apply font rendering settings to a TTF_Font
