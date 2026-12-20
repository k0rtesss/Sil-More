#!/usr/bin/env python3
"""Check every composed frame during Game Setup, including frames between inputs."""
import check_player_systems_gameplay as game


FIXTURE = r'''
#include "init/init-lifecycle.h"
static FILE* trace;
static bool in_setup;

bool __real_show_welcome_setup(void);
bool __wrap_show_welcome_setup(void)
{
    in_setup = true;
    bool ok = __real_show_welcome_setup();
    in_setup = false;
    return ok;
}

bool __real_sdl_control_poll(bool waiting);
bool __wrap_sdl_control_poll(bool waiting)
{
    return __real_sdl_control_poll(waiting);
}

void __real_sdl_menu_font_button_render(void);
void __wrap_sdl_menu_font_button_render(void)
{
    __real_sdl_menu_font_button_render();
    if (!in_setup) return;
    fprintf(trace, "%d %d %s\n", sdl_menu_scale_controls_active(),
        g_question_menu.active && g_question_menu.page_buttons, g_question_menu.title);
    fflush(trace);
}
'''

ENTRY = r'''
    char path[2048];
    strnfmt(path, sizeof(path), "%s/frames.txt", profile);
    trace = fopen(path, "w");
    assert(trace);
    strnfmt(path, sizeof(path), "%s/telemetry.json", profile);
    assert(SDL_SaveFile(path, "{}", 2));
    do_cmd_options();
    fclose(trace);
    sdl_control_shutdown();
    sdl_quit_hook(NULL);
    return 0;
}
'''


def main():
    game.OUT = game.ROOT / "scripts/output/first-start-frames"
    exe, env = game.build(fixture=FIXTURE, entry=ENTRY,
        wrappers=("show_welcome_setup", "sdl_menu_font_button_render"))
    profile = game.start("options", {}, exe, env)
    process = game._fixture_processes[profile]
    try:
        control = game.FixtureControl(profile)
        control.observe(capture=False)
        # Enter from Options, cycle tutorials, switch text six times, then
        # check Back and Finish as well as toggles on the last two pages.
        for key in "scc" + "oenc" + "lnlnln" + "bccseczbcf":
            assert control.key(key, capture=False)["ok"]
        control.key("o", capture=False)
        assert process.wait(timeout=15) == 0
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)
        game._fixture_processes.pop(profile)
    frames = (profile / "frames.txt").read_text(encoding="utf-8").splitlines()
    print(profile, len(frames), "frames,", sum(f.startswith("1 ") for f in frames),
          "frames with +/- controls")
    assert all(f.startswith("0 1 ") for f in frames), frames
    for page in range(1, 6):
        assert any(f.startswith(f"0 1 {page}/5  ") for f in frames), frames
    assert sum(f.startswith("0 1 3/5  ") for f in frames) >= 7, frames
    print("Every setup frame kept the native menu visible and the terminal scale controls hidden: PASS")


if __name__ == "__main__":
    main()
