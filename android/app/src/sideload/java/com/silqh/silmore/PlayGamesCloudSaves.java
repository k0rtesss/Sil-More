package com.silqh.silmore;

import java.text.DateFormat;
import java.util.function.Supplier;
import java.util.function.UnaryOperator;

/** Sideload builds have no Google dependency or cloud mutations. */
final class PlayGamesCloudSaves {
    PlayGamesCloudSaves(SilMoreActivity activity, UnaryOperator<String> text,
                        Supplier<DateFormat> dateFormat) {}
    boolean isConfigured() { return false; }
    boolean prepare(String path) { return true; }
    void checkpoint(String path) {}
    void onResume() {}
    void onPause() {}
    void onDestroy() {}
}
