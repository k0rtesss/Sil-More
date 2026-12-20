"""Replay archived English clues in the completed packs and both story settings."""

import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

from check_new_monsters import BUILD, HARNESS, ROOT
from check_monster_scent_save import fixture_function
from check_ui_translation import FULL_TRANSLATIONS

OUT = ROOT / "scripts/output/russian-hints"


def examples(code):
    edit = ROOT / "lib/edit"
    pack = json.loads((ROOT / f"lib/help/ui.{code}.json").read_bytes())
    variants = dict(json.loads((ROOT / "lib/pref/generic_lore_environment.json").read_bytes())
                    ["descriptions"])
    english = dict(DIST="some distance (14 to 28 squares)", DIR="to the north-east",
                   SITE="a hidden cache", SITE_CAP="A hidden cache", ART="a pair of boots",
                   ART_CAP="A sword", UNIQUE_TYPE="dragon", SIZEWORD="vast",
                   PART="natural caves", MITHRIL=" or mithril")
    translated = {
        "ru": dict(DIST="поодаль (от 14 до 28 клеток)", DIR="к северо-востоку",
                   SITE="тайник", ART="пара сапог", ART_CAP="меч", UNIQUE_TYPE="дракон",
                   SIZEWORD="огромный", PART="естественные пещеры"),
        "uk": dict(DIST="віддалік (14–28 кл.)", DIR="на північний схід",
                   SITE="схованка", ART="пара чобіт", ART_CAP="меч", UNIQUE_TYPE="дракон",
                   SIZEWORD="величезний", PART="природні печери"),
        "bg": dict(DIST="по-нататък (от 14 до 28 клетки)", DIR="на североизток",
                   SITE="тайник", ART="чифт ботуши", ART_CAP="меч", UNIQUE_TYPE="дракон",
                   SIZEWORD="огромен", PART="естествени пещери"),
    }.get(code)
    if translated is None:
        ui, story = pack["strings"], pack["narrative"]
        translated = dict(DIST=ui["some distance (%d to %d squares)"] % (14, 28),
            DIR=ui[english["DIR"]], SITE=ui[english["SITE"]],
            ART=story[english["ART"]], ART_CAP=story["a sword"],
            UNIQUE_TYPE=ui[english["UNIQUE_TYPE"]], SIZEWORD=ui[english["SIZEWORD"]],
            PART=ui[english["PART"]])
        if code == "ro":
            translated.update(DIST="la 14–28 de pătrate", UNIQUE_TYPE="un dragon")
    translated["SITE_CAP"] = translated["SITE"]
    metals = {"ru": (" или мифрил", " или светлое серебро"),
              "uk": (" або мітрил", " або світле срібло"),
              "bg": (" или митрил", " или светлосребро")}.get(code,
                  (pack["strings"][" or mithril"], pack["emberfall"][" or mithril"]))
    templates = []
    for path in ("skeleton_note.txt", "vault.txt"):
        for line in (edit / path).read_text(encoding="utf-8-sig").splitlines():
            if line.startswith(("M:", "O:", "C:") if path == "skeleton_note.txt" else "H:"):
                templates.extend(line.split(":", {"H": 1, "M": 4}.get(line[0], 3))[-1].split("||"))
    for source in templates:
        for metal in (True, False) if "{MITHRIL}" in source else (True,):
            canonical = source.format(**(english if metal else dict(english, MITHRIL="")))
            expected = []
            for key, suffix in zip((source, variants[source]), metals, strict=True):
                values = dict(translated, MITHRIL=suffix if metal else "")
                def expand(match):
                    value = values[match[2]]
                    if match[1] is not None:
                        value = value[:1].upper() + value[1:]
                    particle = match[3] or ""
                    if code == "ko" and particle:
                        # The fixture contains 장화 (open syllable), 보물 and
                        # 동굴 (final ㄹ), and 검, 용, 북동쪽 (other finals).
                        ending = {"화": 0, "물": 1, "굴": 1, "검": 2, "용": 2, "쪽": 2}
                        forms = {"이(가)": ("가", "이", "이"), "을(를)": ("를", "을", "을"),
                                 "은(는)": ("는", "은", "은"), "(으)로": ("로", "로", "으로")}
                        particle = forms[particle][ending[value[-1]]]
                    return (match[1] or "") + value + particle
                expected.append(re.sub(
                    r"(^|[.!?]\s+)?\{(\w+)\}(이\(가\)|을\(를\)|은\(는\)|\(으\)로)?",
                    expand, pack["narrative"][key]))
            yield (canonical, *expected)


CHECK = r'''
#include "ui/ui-language.h"
static void check_clues(void)
{
    assert(init_skeleton_note_info() == 0 && lore_init());
    ui_set_language(language);
    log_set_language("en");
    if (streq(language, "de")) {
        assert(streq(ui_text("a staff"), "einen Stab"));
        assert(streq(hint_message_value("A staff"), "ein Stab"));
    }
    for (int generic = 0; generic <= 1; ++generic)
    {
        op_ptr->opt[OPT_generic] = generic;
        if (streq(language, "ro")) {
            assert(streq(hint_message_value("A sword"), "o sabie"));
            assert(streq(hint_message_value("up staircase"), "o scară care urcă"));
            assert(streq(hint_message_value("down shaft"), "un puț care coboară"));
            assert(streq(hint_message_value("horror"), "o oroare"));
            assert(streq(hint_message_value("some distance (8 to 16 squares)"),
                "la 8–16 pătrate"));
            assert(streq(hint_message_value("a very long way (more than 100 squares)"),
                "la foarte mare distanță (peste 100 de pătrate)"));
        }
        for (size_t i = 0; i < N_ELEMENTS(clues); ++i)
        {
            char text[2048];
            hint_text_for_current_platform(clues[i][0], text, sizeof(text));
            if (!streq(text, clues[i][generic + 1]))
                fprintf(stderr, "clue %zu in world %d: %s vs %s\n", i, generic,
                    text, clues[i][generic + 1]);
            assert(streq(text, clues[i][generic + 1]));
            char framed[2048];
            strnfmt(framed, sizeof(framed),
                "If you find these bones, listen: %s May you see the sun again.",
                clues[i][0]);
            minimum_text_mode = true;
            hint_text_for_current_platform(framed, text, sizeof(text));
            assert(streq(text, clues[i][generic + 1]));
            minimum_text_mode = false;
        }
    }
    /* A multi-part note in an existing save must remain readable after
     * switching back to English, without changing its original bytes. */
    op_ptr->opt[OPT_generic] = false;
    char text[2048], saved[1024];
    strnfmt(saved, sizeof(saved), "%s\n\nAnother warning follows: %s", clues[0][0], clues[1][0]);
    hint_text_for_current_platform(saved, text, sizeof(text));
    assert(strstr(text, clues[0][1]) && strstr(text, clues[1][1]) && !strstr(text, "warning"));
    ui_set_language("en");
    minimum_text_mode = true;
    const char lines[][100] = {"Hint: Forge & Stairs", "Read fast. No time:",
        "First", "clue.", "More scratched below:", "Second clue.", "Run. Run."};
    hint_message_meta meta = {.source_y = 17, .source_x = 24}, after;
    int index = hint_messages_add_for_load(lines, N_ELEMENTS(lines), &meta);
    hint_message_body_text(index, text, sizeof(text));
    assert(streq(text, "First clue.\n\nSecond clue."));
    hint_messages_message_meta(index, &after);
    assert(after.source_y == 17 && after.source_x == 24);
    for (size_t i = 0; i < N_ELEMENTS(lines); ++i)
        assert(streq(hint_messages_message_line(index, i), lines[i]));
    hint_text_for_current_platform("Unknown old opening. Keep this clue. Old signoff.",
        text, sizeof(text));
    assert(streq(text, "Unknown old opening. Keep this clue. Old signoff."));
    minimum_text_mode = false;
    hint_message_body_text(index, text, sizeof(text));
    assert(streq(text, "Read fast. No time: First clue.\n\nMore scratched below: Second clue. Run. Run."));
    hint_text_for_current_platform(saved, text, sizeof(text));
    assert(streq(text, saved));
    printf("%s: %zu archived clue cases in both worlds and English roundtrip PASS\n",
        language, N_ELEMENTS(clues));
}
'''


def check_language(language):
    OUT.mkdir(parents=True, exist_ok=True)
    prefix = HARNESS[:HARNESS.index("static const char* guids[]")] + fixture_function("terminal_extra")
    menu = (ROOT / "src/cmd/ui/cmd-ui-main-menu.c").read_text(encoding="utf-8")
    prefix += menu[menu.index("static bool hint_message_is_skeleton_body_separator"):
                   menu.index("static int skeleton_tip_template_count(void)")]
    init = HARNESS[HARNESS.index("int main(int argc,char** argv)"):HARNESS.index("    check_templates();")]
    init = init.replace("assert(argc==3);", "assert(argc==5);")
    cases = ",\n".join("{" + ", ".join(json.dumps(t, ensure_ascii=False) for t in case) + "}"
                       for case in examples(language))
    code = (prefix + f'\nstatic cptr language = "{language}";' + "\nstatic cptr clues[][3] = {\n" + cases + "\n};\n" + CHECK + init
            + "    ANGBAND_DIR_HELP=argv[3]; ANGBAND_DIR_PREF=argv[4];\n"
            + "    check_clues(); ui_language_cleanup(); lore_cleanup(); SDL_Quit(); return 0;\n}\n")
    cmake = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake / "objects1.rsp").read_text())
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([*(str(BUILD / "_deps" / dep) for dep in
        ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")), "C:/msys64/mingw64/bin",
        "C:/msys64/usr/bin", env["PATH"]])
    with tempfile.TemporaryDirectory(dir=OUT) as directory:
        temp = Path(directory)
        (temp / "test.c").write_text(code, encoding="utf-8")
        (temp / "objects.rsp").write_text("\n".join(f'"{p}"' for p in objects
            if not p.endswith("/src/main.c.obj")))
        subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17",
                        f"@{cmake}/includes_C.rsp", temp / "test.c", f"@{temp}/objects.rsp",
                        f"@{cmake}/linkLibs.rsp", "-o", temp / "test.exe"],
                       cwd=BUILD, env=env, check=True)
        subprocess.run([temp / "test.exe", ROOT / "lib/edit", temp, ROOT / "lib/help", ROOT / "lib/pref"],
                       cwd=temp, env=env, check=True, timeout=30)


if __name__ == "__main__":
    for language in sorted(FULL_TRANSLATIONS):
        check_language(language)
