package com.silqh.silmore;

import java.util.function.UnaryOperator;

/** Sideload installations have local achievements without a Play SDK dependency. */
final class PlayGamesAchievements {
    PlayGamesAchievements(SilMoreActivity activity, UnaryOperator<String> text) { }
    boolean isConfigured() { return false; }
    long unlockedMask(int word) { return 0; }
    void onResume() { }
    void onPause() { }
    void sync(long[] unlockedMasks) { }
    void show() { }
}
