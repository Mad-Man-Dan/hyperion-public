// LowerScreen.java -- the second screen of a device that has one built in: a window of the app's own on
// it, which the game draws (port_lowscreen.cpp) and whose touches it reads. It never takes the keyboard's
// focus, so the controller stays the game's while the lower screen is touched.
package dev.hyperionhq.hyperion;

import android.app.Activity;
import android.app.Presentation;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.Point;
import android.hardware.display.DeviceProductInfo;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Display;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

final class LowerScreen extends Presentation implements SurfaceHolder.Callback, View.OnTouchListener {
    private static LowerScreen shown;

    private LowerScreen(Activity a, Display d) {
        super(a, d, android.R.style.Theme_Black_NoTitleBar_Fullscreen);
        setCancelable(false);
    }

    // The device's own second screen: not a television or a monitor plugged in, nor one cast to. Android
    // does not say which it is, so a screen that is not said to be plugged in is taken for one built in
    // when the device has a second touch panel or the screen's own shape stands upright.
    static Display find(Activity a) {
        int touch = 0;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice in = InputDevice.getDevice(id);
            if (in != null && !in.isVirtual() && in.supportsSource(InputDevice.SOURCE_TOUCHSCREEN))
                touch++;
        }
        DisplayManager m = a.getSystemService(DisplayManager.class);
        for (Display d : m.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
            if ((d.getFlags() & Display.FLAG_PRIVATE) != 0)
                continue;
            DeviceProductInfo info = Build.VERSION.SDK_INT >= 31 ? d.getDeviceProductInfo() : null;
            int sink = info != null ? info.getConnectionToSinkType() : DeviceProductInfo.CONNECTION_TO_SINK_UNKNOWN;
            if (sink == DeviceProductInfo.CONNECTION_TO_SINK_BUILT_IN)
                return d;
            Display.Mode mode = d.getMode();
            if (sink == DeviceProductInfo.CONNECTION_TO_SINK_UNKNOWN
                    && (touch >= 2 || mode.getPhysicalWidth() < mode.getPhysicalHeight()))
                return d;
        }
        return null;
    }

    static int[] size(Activity a) {
        Display d = find(a);
        if (d == null)
            return new int[] {0, 0};
        Point p = new Point();
        d.getRealSize(p);
        return new int[] {p.x, p.y};
    }

    // On the app's own thread: the window put there, or taken away.
    static void show(Activity a, boolean on) {
        if (on == (shown != null))
            return;
        if (!on) {
            shown.dismiss();
            shown = null;
            return;
        }
        Display d = find(a);
        if (d == null)
            return;
        LowerScreen s = new LowerScreen(a, d);
        try {
            s.show();
            shown = s;
        } catch (WindowManager.InvalidDisplayException e) {
            Log.w("Hyperion", "the lower screen went away", e);
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getDecorView().setBackgroundColor(Color.BLACK);
        SurfaceView v = new SurfaceView(getContext());
        v.getHolder().setFormat(PixelFormat.RGBA_8888);
        v.getHolder().addCallback(this);
        v.setOnTouchListener(this);
        setContentView(v);
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(WindowInsets.Type.systemBars());
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    @Override
    public void surfaceCreated(SurfaceHolder h) {
    }

    @Override
    public void surfaceChanged(SurfaceHolder h, int format, int w, int hgt) {
        nativeSurface(h.getSurface(), w, hgt);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder h) {
        nativeSurface(null, 0, 0);
    }

    // One finger: the first down, until it is up.
    @Override
    public boolean onTouch(View v, MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_MOVE || a == MotionEvent.ACTION_UP
                || a == MotionEvent.ACTION_CANCEL)
            nativeTouch(a, e.getX(), e.getY());
        return true;
    }

    private static native void nativeSurface(Surface s, int w, int h);

    private static native void nativeTouch(int action, float x, float y);
}
