package com.ebthor.app;

import android.view.Surface;

final class Native {
    static { System.loadLibrary("ebthor"); }
    // SNES pad bit order, matching ebt::Button.
    static final int B = 0, Y = 1, SELECT = 2, START = 3, UP = 4, DOWN = 5, LEFT = 6, RIGHT = 7, A = 8, X = 9, L = 10, R = 11;
    // Matches ebt::UiAction.
    static final int UI_NEXT_TAB = 0, UI_PREV_TAB = 1, UI_SCROLL_UP = 2, UI_SCROLL_DOWN = 3, UI_PAGE_LEFT = 4, UI_PAGE_RIGHT = 5;

    static native boolean start(String romPath, String saveDir);
    static native void setSurface(int which, Surface surface);
    static native void button(int button, boolean down);
    static native void touch(int x, int y, int action);
    static native void uiAction(int action);
    static native void setPaused(boolean paused);
    static native void setBottomDim(boolean on);   // idle dimming for the lower panel
    static native boolean takeImportRequest();   // the player tapped Import a save file
    static native int importSave(byte[] data);   // null = could not be read; 0 = imported
    // Launcher art (MainActivity.makeLauncherArt, ArtProvider): made from the game
    static native boolean makeLauncherArt(String romPath, String outDir);   // blocks about a minute
    static native void cancelLauncherArt();
    static native boolean takeArtRequest();      // the player tapped Make them again
    static native void setArtState(int state);   // 0 not yet, 1 making, 2 ready, 3 failed, 4 not made (declined)
    // RetroAchievements (see MainActivity.pumpAchievements)
    static native String[] takeHttpRequest();   // {id, url, post, content type, user agent, "1" = picture}, or null
    static native void httpDone(int id, int status, byte[] body);   // status < 0: no connection
    static native void httpImage(int id, int w, int h, int[] argb);  // w = 0: failed
    static native boolean takeLoginRequest();    // the player tapped Sign in
    static native void raLogin(String user, String password);
    static native int takeHaptic();     // vibration the game asked for (MainActivity.playHaptic), 0 = none
    static native boolean beforePlay();   // no save loaded yet: title, its demo or file select
    static native int stillSeconds();   // how long the game picture has stayed nearly still
    static native int topWidth();
    static native int topHeight();
    static native int bottomWidth();
    static native int bottomHeight();
    // Development: snapshot / restore the whole emulator (used over adb, see MainActivity).
    static native void vsync(long frameTimeNanos);   // one call per display refresh
    static native boolean saveState(String path);
    static native boolean loadState(String path);
    static native void dumpFrames(String dir);
    static native void setDebug(boolean on);              // shows the test save-state tools
    static native void debugHold(int button, int frames);  // scripted testing over adb
    private Native() {}
}
