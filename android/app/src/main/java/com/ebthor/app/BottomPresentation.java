package com.ebthor.app;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.os.Bundle;
import android.view.Display;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.WindowManager;

/** Shows the companion UI on the handheld's second display. */
final class BottomPresentation extends Presentation {
    private final Activity owner;

    BottomPresentation(Activity owner, Display display) {
        super(owner, display);
        this.owner = owner;
        // A Presentation is a dialog: Back (which Android also makes of an unused gamepad B)
        // would close it and leave the lower panel empty.
        setCancelable(false);
    }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        // It stays focusable: a window that cannot take focus leaves this display's system
        // bars to the launcher behind it, and its navigation handle shows over the companion.
        // Buttons that land here after a tap are passed to the game (below).
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        setContentView(new ScreenView(getContext(), 1, Native.bottomWidth(), Native.bottomHeight()));
    }

    // Should a button reach this window anyway, it goes to the game as if pressed up there.
    @Override public boolean dispatchKeyEvent(KeyEvent e) { return owner.dispatchKeyEvent(e); }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (e.isFromSource(android.view.InputDevice.SOURCE_JOYSTICK)) return owner.dispatchGenericMotionEvent(e);
        return super.dispatchGenericMotionEvent(e);
    }
}
