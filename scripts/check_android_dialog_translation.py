#!/usr/bin/env python3
"""Check game-owned Android dialogs. --runtime uses a JDK and a local Gson jar,
with disposable files and the existing Play provider doubles, never a device."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from check_cloud_sync import COMMON, PLAY, ROOT, SOURCES
from check_ui_translation import FULL_TRANSLATIONS, load

LANGUAGES = sorted(FULL_TRANSLATIONS & {"bg", "cs", "da", "fi", "hu", "it", "ja", "ko", "nb", "nl", "pl", "pt", "ro", "ru", "sv", "tr", "uk", "zh"})
LITERAL = r'"(?:\\.|[^"\\])*"'


def dialog_keys():
    controllers = "\n".join((PLAY / name).read_text(encoding="utf-8") for name in
                            ("PlayGamesAchievements.java", "PlayGamesCloudSaves.java"))
    assert not re.search(r'\.set(?:Title|Message|Description|\w+Button)\("', controllers)
    assert not re.search(r'Toast\.makeText\(activity,\s*"', controllers)
    keys = {"Cloud operation failed", " Recovery will be offered next time the game starts."}
    for call in re.findall(r'\btext(?:\.apply)?\(([^()]*)\)', controllers):
        keys.update(json.loads(s) for s in re.findall(LITERAL, call))
    for arg in re.findall(r'\b(?:fail|waiting|attention|problem)\(request, (' + LITERAL + ')', controllers):
        keys.add(json.loads(arg))
    # These two entry points may pass an IOException message to recovery().
    # Errors in applyPending() and remember() are logged, not displayed verbatim.
    for name, boundary in (("CloudSaveArchive.java", "static boolean applyPending("),
                           ("CloudSaveSyncState.java", "void remember(")):
        text = (COMMON / name).read_text(encoding="utf-8").split(boundary)[0]
        keys.update(json.loads(s) for s in re.findall(r'new IOException\((' + LITERAL + ')', text))
    return keys


def startup_keys():
    text = (ROOT / "src/sdl/core/sdl-layout.c").read_text(encoding="utf-8")
    text = text.split("bool sdl_prompt_mobile_startup_portrait_mode(void)")[1]
    text = text.split("#endif")[0]
    labels = {"Close", "Cancel"}
    for call in re.findall(r'ui_text\(\s*((?:' + LITERAL + r'\s*)+)\)', text):
        labels.add("".join(json.loads(s) for s in re.findall(LITERAL, call)))
    assert len(labels) >= 10 and {"Choose Orientation", "Choose Font Size"} <= labels
    return labels


def check():
    play, shared = dialog_keys(), startup_keys()
    for code in LANGUAGES:
        ui = load(ROOT / f"lib/help/ui.{code}.json")
        for section, keys in (("android", play - shared), ("strings", shared)):
            for key in keys:
                text = ui[section].get(key)
                assert isinstance(text, str) and text.strip() and text != key, (code, key)
                assert "\ufffd" not in text and "\0" not in text, (code, key)
                assert key.startswith("\n\n") == text.startswith("\n\n"), (code, key)
        assert not ui["android"].keys() & shared, code
        print(f"{code}: {len(play - shared)} Play messages and {len(shared)} shared labels PASS")


FIXTURE = r'''
package com.silqh.silmore;
import android.app.AlertDialog;
import android.content.res.AssetManager;
import com.google.gson.JsonParser;
import java.io.File;
import java.nio.file.Files;
import java.util.Locale;
import static com.silqh.silmore.CloudSyncFixture.*;

public class DialogFixture {
    public static void main(String[] args) throws Exception {
        home = new File(args[0]);
        var assets = new AssetManager();
        File profile = root(args[1]);
        File config = new File(profile, "sil_sdl.json");
        Locale.setDefault(Locale.forLanguageTag(args[1]));
        var expected = JsonParser.parseString(Files.readString(new File(home,"expected.json").toPath()))
                .getAsJsonObject();
        var en = GameDialogText.ENGLISH;
        var initial = GameDialogText.load(assets, config, en);
        for(var entry : expected.entrySet())
            check(initial.text(entry.getKey()).equals(entry.getValue().getAsString()), entry.getKey());
        check(initial.text("unmapped").equals("unmapped"), "Unknown key");
        for (String code : new String[]{"en", "xx", "../ja"}) {
            Files.writeString(config.toPath(), "{\"appOptions\":{\"uiLanguage\":\""+code+"\"}}");
            check(GameDialogText.load(assets, config, initial) == en, "Override "+code);
        }
        Files.writeString(config.toPath(), "{");
        check(GameDialogText.load(assets, config, initial) == en, "Bad configuration");
        Locale.setDefault(Locale.ENGLISH);
        Files.writeString(config.toPath(), "{\"appOptions\":{\"tutorialLanguage\":\"en\","
                + "\"uiLanguage\":\""+args[1]+"\"}}");
        var labels = GameDialogText.load(assets, config, en);
        check(GameDialogText.load(assets, config, labels)==labels, "Cache miss");
        check(labels.text("Saved ").equals(expected.get("Saved ").getAsString()), "Timestamp");
        // Feed a real damaged synchronization record through the startup controller.
        put(profile,"local");
        Files.writeString(new File(profile,".play-cloud-sync").toPath(),"invalid");
        var c = new PlayGamesCloudSaves(new SilMoreActivity(),labels::text,labels::dateFormat);
        var f = prepare(c,profile);
        String recovery = expected.get("Cloud sync needs attention").getAsString();
        until(() -> AlertDialog.last != null && recovery.equals(AlertDialog.last.title), "Recovery");
        check(!f.isDone() && read(profile).equals("local"), "Changed local data before confirmation");
        AlertDialog.last.choose(-1);
        until(f::isDone, "Continue locally");
        check(f.get() && read(profile).equals("local"), "Lost local data after cancellation");
        stop(c);
        System.out.println(args[1] + ": startup, overrides, cache, cloud recovery and cancellation PASS");
    }
}
'''


def runtime():
    # Android's streaming API has the same subset as Gson's JsonReader.
    cache = Path(os.environ.get("GRADLE_USER_HOME", Path.home() / ".gradle"))
    jars = sorted(cache.glob("caches/modules-2/files-2.1/com.google.code.gson/gson/*/*/gson-*.jar"))
    gson = os.environ.get("GSON_JAR") or (str(jars[-1]) if jars else None)
    assert gson and shutil.which("javac") and shutil.which("java"), "Set GSON_JAR and install a JDK"
    stubs = dict(SOURCES)
    stubs["android/content/res/AssetManager.java"] = """package android.content.res;
        public class AssetManager {
            public java.io.InputStream open(String path) throws java.io.IOException {
                return new java.io.FileInputStream(path);
            }
        }"""
    stubs["android/util/JsonReader.java"] = """package android.util;
        public class JsonReader extends com.google.gson.stream.JsonReader {
            public JsonReader(java.io.Reader input) { super(input); }
        }"""
    stubs["android/util/JsonToken.java"] = """package android.util;
        public class JsonToken {
            public static final com.google.gson.stream.JsonToken STRING = com.google.gson.stream.JsonToken.STRING;
        }"""
    stubs["com/silqh/silmore/DialogFixture.java"] = FIXTURE
    with tempfile.TemporaryDirectory(prefix="sil-dialogs-") as tmp:
        root = Path(tmp)
        sources = [COMMON / n for n in ("GameDialogText.java", "CloudSaveArchive.java", "CloudSaveSyncState.java")]
        sources.append(PLAY / "PlayGamesCloudSaves.java")
        for name, content in stubs.items():
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
            sources.append(path)
        subprocess.run(["javac", "-encoding", "UTF-8", "-cp", gson, "-d", root, *sources], check=True)
        for code in LANGUAGES:
            data = load(ROOT / f"lib/help/ui.{code}.json")
            expected = data["android"] | {k: data["strings"][k] for k in startup_keys()}
            (root / "expected.json").write_text(json.dumps(expected), encoding="utf-8")
            subprocess.run(["java", "-cp", os.pathsep.join([str(root), gson]),
                            "com.silqh.silmore.DialogFixture", root, code],
                           cwd=ROOT, timeout=30, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", action="store_true")
    check()
    if parser.parse_args().runtime:
        runtime()
