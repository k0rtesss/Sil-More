package com.silqh.silmore;

import android.content.res.AssetManager;
import android.util.JsonReader;
import android.util.JsonToken;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.text.DateFormat;
import java.util.Collections;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/** Immutable dialog strings, prepared on the SDL thread and read on the UI thread. */
final class GameDialogText {
    static final GameDialogText ENGLISH = new GameDialogText("en", Collections.emptyMap());
    private final String language;
    private final Map<String, String> strings;

    private GameDialogText(String language, Map<String, String> strings) {
        this.language = language;
        this.strings = strings;
    }

    String text(String english) {
        String translated = strings.get(english);
        return translated == null ? english : translated;
    }

    DateFormat dateFormat() {
        if (!strings.containsKey("Saved ")) return DateFormat.getDateTimeInstance();
        return DateFormat.getDateTimeInstance(DateFormat.DEFAULT, DateFormat.DEFAULT,
                Locale.forLanguageTag("pt".equals(language) ? "pt-BR" : language));
    }

    static GameDialogText load(AssetManager assets, File config, GameDialogText current) {
        try {
            String code = language(config);
            if (code.equals(current.language)) return current;
            if (!supported(code)) return ENGLISH;
            return read(assets, code);
        } catch (IOException | RuntimeException error) {
            // Missing or damaged settings/assets must never prevent recovery or startup.
            return ENGLISH;
        }
    }

    private static boolean supported(String code) {
        return "bg".equals(code) || "cs".equals(code) || "da".equals(code)
                || "fi".equals(code) || "hu".equals(code) || "it".equals(code)
                || "ja".equals(code) || "ko".equals(code) || "nb".equals(code)
                || "nl".equals(code) || "pl".equals(code)
                || "pt".equals(code) || "ro".equals(code) || "ru".equals(code) || "sv".equals(code)
                || "tr".equals(code) || "uk".equals(code) || "zh".equals(code);
    }

    private static String language(File config) throws IOException {
        if (config == null) return "en";
        if (!config.exists()) {
            // Match the native pre-setup device guide. A saved UI choice always wins.
            return Locale.getDefault().getLanguage();
        }
        try (JsonReader reader = new JsonReader(new InputStreamReader(
                new FileInputStream(config), StandardCharsets.UTF_8))) {
            String code = "en";
            reader.beginObject();
            while (reader.hasNext()) {
                if (!"appOptions".equals(reader.nextName())) {
                    reader.skipValue();
                    continue;
                }
                reader.beginObject();
                while (reader.hasNext()) {
                    if ("uiLanguage".equals(reader.nextName()) && reader.peek() == JsonToken.STRING)
                        code = reader.nextString();
                    else reader.skipValue();
                }
                reader.endObject();
            }
            reader.endObject();
            return code;
        }
    }

    private static boolean sharedLabel(String key) {
        return key.equals("Close") || key.equals("Cancel")
                || key.equals("Choose Orientation") || key.equals("Choose Font Size")
                || key.equals("Landscape") || key.equals("Portrait")
                || key.equals("Normal font (recommended)") || key.equals("Big font")
                || key.startsWith("Choose how Sil-More should use your screen.")
                || key.startsWith("Normal font is recommended for a more beautiful game.");
    }

    private static GameDialogText read(AssetManager assets, String code) throws IOException {
        Map<String, String> labels = new HashMap<>();
        try (JsonReader reader = new JsonReader(new InputStreamReader(
                assets.open("lib/help/ui." + code + ".json"), StandardCharsets.UTF_8))) {
            boolean version = false, language = false, hasDialogs = false;
            reader.beginObject();
            while (reader.hasNext()) {
                String section = reader.nextName();
                if ("version".equals(section)) version = reader.nextInt() == 1;
                else if ("language".equals(section)) language = code.equals(reader.nextString());
                else if ("strings".equals(section) || "android".equals(section)) {
                    boolean dialogs = "android".equals(section);
                    if (dialogs) hasDialogs = true;
                    reader.beginObject();
                    while (reader.hasNext()) {
                        String key = reader.nextName();
                        if ((dialogs || sharedLabel(key))
                                && reader.peek() == JsonToken.STRING) {
                            String value = reader.nextString();
                            if (!value.trim().isEmpty()) labels.put(key, value);
                        } else reader.skipValue();
                    }
                    reader.endObject();
                } else reader.skipValue();
            }
            reader.endObject();
            if (!version || !language) return ENGLISH;
            if (!hasDialogs) labels.clear();
        }
        return new GameDialogText(code, labels);
    }
}
