package io.github.mitch030504.sm64ds;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.graphics.Color;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.view.Display;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowManager;
import android.widget.FrameLayout;
import java.io.File;
import java.io.IOException;

/** The DS's lower screen on a device's second one (AYN Thor), with touch: native/second.c. */
final class Second implements DisplayManager.DisplayListener {
    private final Activity on;
    private Window window;
    Second(Activity a) { on = a; }

    /** The screen beside the one this activity is on, or null. */
    static Display find(Activity a) {
        int mine = a.getWindowManager().getDefaultDisplay().getDisplayId();
        for (Display d : a.getSystemService(DisplayManager.class).getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
            if (d.getDisplayId() != mine && (d.getFlags() & Display.FLAG_PRIVATE) == 0 && d.getState() != Display.STATE_OFF) return d;
        return null;
    }
    /** Choices of the player: usual unless the file is there. */
    static final String OFF = "second.off", UP = "counters.up";              // one screen only; lives and stars on the first one
    static boolean usual(Context c, String not) { return !new File(c.getFilesDir(), not).exists(); }
    static boolean usual(Context c, String not, boolean on) {
        File f = new File(c.getFilesDir(), not);
        try { return on ? f.delete() || !f.exists() : f.createNewFile() || f.exists(); } catch (IOException e) { return false; }
    }

    void start() { on.getSystemService(DisplayManager.class).registerDisplayListener(this, null); look(); }
    void stop() { on.getSystemService(DisplayManager.class).unregisterDisplayListener(this); close(); }
    private void close() { if (window != null) { Window w = window; window = null; w.dismiss(); } }
    /** Android 16 and later only allow it to the app in use, and a new screen's own desktop may be that for a moment: Game asks again when it is its turn. */
    void look() {
        Display d = usual(on, OFF) ? find(on) : null;
        if (window != null && (d == null || d.getDisplayId() != window.getDisplay().getDisplayId())) close();
        if (d == null || window != null) return;
        Window w = new Window(on, d);
        try { w.show(); window = w; }
        catch (RuntimeException e) { android.util.Log.w("sm64ds", "the second screen can't be used", e); }          // gone meanwhile, or not allowed (now): the game goes on with one
    }
    @Override public void onDisplayAdded(int id) { look(); }
    @Override public void onDisplayRemoved(int id) { look(); }
    @Override public void onDisplayChanged(int id) { look(); }

    private static final class Window extends Presentation implements SurfaceHolder.Callback {
        private SurfaceView view;
        Window(Context c, Display d) { super(c, d); }
        @Override protected void onCreate(Bundle b) {
            super.onCreate(b);
            // without the focus, or the gamepad's buttons would come here
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON | WindowManager.LayoutParams.FLAG_FULLSCREEN);
            setCancelable(false);
            view = new SurfaceView(getContext()) {
                @Override protected void onMeasure(int w, int h) {
                    int W = MeasureSpec.getSize(w), H = MeasureSpec.getSize(h);
                    setMeasuredDimension(Math.min(W, H * 4 / 3), Math.min(H, W * 3 / 4));
                }
                @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
                    super.onSizeChanged(w, h, ow, oh);
                    if (getHolder().getSurface().isValid()) App.secondSurface(getHolder().getSurface(), w, h);
                }
            };
            view.getHolder().addCallback(this);
            view.setOnTouchListener((x, e) -> {
                int a = e.getActionMasked();
                if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_MOVE || a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL)
                    App.second(e.getX() / x.getWidth(), e.getY() / x.getHeight(), a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_MOVE);
                return true;
            });
            FrameLayout all = new FrameLayout(getContext());
            all.setBackgroundColor(Color.BLACK);
            all.addView(view, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
            setContentView(all);
        }
        @Override public void surfaceCreated(SurfaceHolder h) { App.secondSurface(h.getSurface(), view.getWidth(), view.getHeight()); }
        @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int he) { }       // buffer geometry is not a view resize; onSizeChanged reports that
        @Override public void surfaceDestroyed(SurfaceHolder h) { App.secondSurface(null, 0, 0); }
    }
}
