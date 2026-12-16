"""Replay English clues in every Cyrillic language and both story settings."""

import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from check_new_monsters import BUILD, HARNESS, ROOT
from check_monster_scent_save import fixture_function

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
        "uk": dict(DIST="віддалік (від 14 до 28 клітинок)", DIR="на північний схід",
                   SITE="схованка", ART="пара чобіт", ART_CAP="меч", UNIQUE_TYPE="дракон",
                   SIZEWORD="величезний", PART="природні печери"),
        "bg": dict(DIST="по-нататък (от 14 до 28 клетки)", DIR="на североизток",
                   SITE="тайник", ART="чифт ботуши", ART_CAP="меч", UNIQUE_TYPE="дракон",
                   SIZEWORD="огромен", PART="естествени пещери"),
    }[code]
    translated["SITE_CAP"] = translated["SITE"]
    metals = {"ru": (" или мифрил", " или светлое серебро"),
              "uk": (" або мітрил", " або світле срібло"),
              "bg": (" или митрил", " или светлосребро")}[code]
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
                expected.append(pack["narrative"][key].format(**translated, MITHRIL=suffix if metal else ""))
            yield (canonical, *expected)


CHECK = r'''
#include "ui/ui-language.h"
static void check_clues(void)
{
    assert(init_skeleton_note_info() == 0 && lore_init());
    ui_set_language(language);
    log_set_language("en");
    for (int generic = 0; generic <= 1; ++generic)
    {
        op_ptr->opt[OPT_generic] = generic;
        for (size_t i = 0; i < N_ELEMENTS(clues); ++i)
        {
            char text[2048];
            hint_text_for_current_platform(clues[i][0], text, sizeof(text));
            if (!streq(text, clues[i][generic + 1]))
                fprintf(stderr, "clue %zu in world %d: %s vs %s\n", i, generic,
                    text, clues[i][generic + 1]);
            assert(streq(text, clues[i][generic + 1]));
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
    hint_text_for_current_platform(saved, text, sizeof(text));
    assert(streq(text, saved));
    printf("%s: %zu archived clue cases in both worlds and English roundtrip PASS\n",
        language, N_ELEMENTS(clues));
}
'''


def check_language(language):
    OUT.mkdir(parents=True, exist_ok=True)
    prefix = HARNESS[:HARNESS.index("static const char* guids[]")] + fixture_function("terminal_extra")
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
    for language in ("ru", "uk", "bg"):
        check_language(language)
