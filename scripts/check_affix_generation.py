#!/usr/bin/env python3
"""Exercise the actual drop builder and picker in a disposable Windows profile.

Run after a standard build. Pass --samples 100000 to repeat the two conditional
draws and six Roomy floor simulations used in the affix review.
"""
import argparse
import os
import shlex
import shutil
import subprocess
import tempfile
from pathlib import Path

from qa9_sdl_fixture import BUILD, HARNESS, ROOT


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--samples", type=int, default=0,
                        help="additional draws per case (default is deterministic checks only)")
    samples = parser.parse_args().samples
    if not 0 <= samples <= 10_000_000:
        parser.error("--samples must be between 0 and 10000000")

    output = ROOT / "scripts/output/affix-generation"
    output.mkdir(parents=True, exist_ok=True)
    obj = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((obj / "objects1.rsp").read_text())
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    env.update(SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software", SDL_AUDIO_DRIVER="dummy",
               CONTROL_TEST_ASSETS=str(ROOT / "lib"))

    with tempfile.TemporaryDirectory(dir=output) as temp:
        work = Path(temp)
        response = work / "objects.rsp"
        response.write_text("\n".join(f'"{p}"' for p in objects if not p.endswith(
            ("/src/main.c.obj", "/src/drop_system.c.obj"))), encoding="utf-8")
        driver = work / "driver.c"
        bootstrap = HARNESS.replace('make_path(assets, "edit", false)',
                                    'make_path(SDL_getenv("AFFIX_EDIT"), "", false)')
        driver.write_text(bootstrap.replace("    int last = 0;",
            f"    extern void check_affixes(int);\n    check_affixes({samples});\n    int last = 0;"),
            encoding="utf-8")
        exe = work / "affixes.exe"
        subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O2",
            "@" + str(obj / "includes_C.rsp"), str(driver),
            str(ROOT / "scripts/tests/affix-drop-test.c"), "@" + str(response),
            "@" + str(obj / "linkLibs.rsp"), "-o", str(exe)], cwd=BUILD, env=env, check=True)
        env["CONTROL_TEST_PROFILE"] = str(work / "profile")
        for run in ("fresh", "cached", "older", "restored"):
            print(f"Testing {run} catalog", flush=True)
            edit = ROOT / "lib/edit"
            if run == "older":
                # Simulate a same-version archive with backdated timestamps.
                # Use a valid zero minimum to make the alternate catalog
                # distinguishable even after the binary cache version check.
                edit = Path(shutil.copytree(edit, work / "older"))
                for filename, old, new in (("object.txt", "I:40:17:0", "I:40:18:0"),
                                           ("special.txt", "C:0:0:0:0:0:0:1:1", "C:0:0:0:0:0:0:1:0")):
                    path = edit / filename
                    content = path.read_text(encoding="utf-8")
                    assert old in content
                    path.write_text(content.replace(old, new, 1), encoding="utf-8")
                    os.utime(path, (1_500_000_000, 1_500_000_000))
            env["AFFIX_EDIT"] = str(edit)
            env["AFFIX_CACHE_CHECK"] = run
            subprocess.run([str(exe), "--windowed", "--tiles"], cwd=ROOT, env=env, check=True,
                           timeout=90 + samples // 250)


if __name__ == "__main__":
    main()
