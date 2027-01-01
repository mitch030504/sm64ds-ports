package io.github.mitch030504.sm64ds;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ComponentName;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.FileObserver;
import android.os.IBinder;
import android.system.ErrnoException;
import android.system.Os;
import android.view.Choreographer;
import android.view.Display;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import android.widget.TextView;
import android.widget.Toast;

/** The game, in a process of its own that ends with it. */
public final class Game extends Activity implements Choreographer.FrameCallback, SurfaceHolder.Callback2, InputManager.InputDeviceListener, Keys.Typed {
    private Controls controls;
    private Typing typing;
    private Second second;
    private TextView line;                                   // while the game makes the player wait
    private boolean shown, wrote, held, quit;
    private final ServiceConnection launcher = new ServiceConnection() {
        @Override public void onServiceConnected(ComponentName n, IBinder b) { }
        @Override public void onServiceDisconnected(ComponentName n) { }
    };

    private FileObserver downloads;                          // Android stops one that nobody holds
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        second = new Second(this);
        if (Second.usual(this, Second.OFF) && Second.find(this) != null) try {          // as on the DS: its own menus on both screens, the one after a star and the counters of lives and stars on the lower one
            Os.setenv("SM64DS_ONE_SCREEN_MENUS", "0", true);
            Os.setenv("SM64DS_SAVE_MENU_ON_TOP", "0", true);
            if (Second.usual(this, Second.UP)) Os.setenv("SM64DS_ADV_HUD_TOP", "0", true);
        } catch (ErrnoException e) { }
        App.start(this, true);
        downloads = App.downloads(this, "screenshots", "image/png");
        bindService(new Intent(this, Stay.class), launcher, BIND_AUTO_CREATE | BIND_IMPORTANT);            // the launcher waits below: without it the game ends
        SurfaceView screen = new SurfaceView(this);
        screen.getHolder().addCallback(this);
        controls = new Controls(this);
        typing = new Typing(this);
        FrameLayout all = new FrameLayout(this);
        all.addView(screen);
        all.addView(typing, new FrameLayout.LayoutParams(1, 1));
        all.addView(line = new TextView(this), new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
        line.setTextColor(0xFFFFFFFF); line.setShadowLayer(8, 0, 0, 0xFF000000);                  // also over a bright level
        all.addView(controls);
        setContentView(all);
        getSystemService(InputManager.class).registerInputDeviceListener(this, null);
        Keys.hold = controls::menu;
    }
    @Override public void onTopResumedActivityChanged(boolean top) { if (top) second.look(); }
    @Override protected void onResume() {
        super.onResume();
        App.whole(this);
        shown = true;
        App.away(false);
        second.start();
        Stay.off(this, Stay.InGame.class);
        Choreographer.getInstance().postFrameCallback(this);
    }
    @Override protected void onPause() {
        shown = false;
        Choreographer.getInstance().removeFrameCallback(this);
        second.stop();
        controls.letGo();
        Keys.padGone();
        if (!isFinishing() && (App.state() & 8) != 0) Stay.on(this, Stay.InGame.class, "You are still in the game with others");
        if (!isInMultiWindowMode()) App.away(true);         // onStop may come seconds later, when the home screen has settled: until then the music would go on in scraps
        super.onPause();
    }
    @Override protected void onStop() { App.away(true); super.onStop(); }
    @Override protected void onDestroy() { super.onDestroy(); unbindService(launcher); stopService(new Intent(this, Stay.InGame.class)); System.exit(0); }
    @Override public void onWindowFocusChanged(boolean has) { super.onWindowFocusChanged(has); if (has) App.whole(this); }

    @Override public void surfaceCreated(SurfaceHolder h) { }
    @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int he) { App.surface(h.getSurface(), w, he); }
    @Override public void surfaceDestroyed(SurfaceHolder h) { App.surface(null, 0, 0); }
    @Override public void surfaceRedrawNeeded(SurfaceHolder h) { }

    @Override public void doFrame(long t) {
        if (!shown) return;
        Choreographer.getInstance().postFrameCallback(this);
        for (String o; (o = App.order()) != null;) {
            if (o.equals("end")) { finish(); return; }
            ClipboardManager c = getSystemService(ClipboardManager.class);
            if (o.startsWith("copy ")) c.setPrimaryClip(ClipData.newPlainText("SM64DS", o.substring(5)));
            if (o.startsWith("shake ")) { String[] n = o.substring(6).split(" "); controls.shake(Integer.parseInt(n[0]), Integer.parseInt(n[1])); }
            if (o.startsWith("rate ")) rate(Integer.parseInt(o.substring(5)));
            if (o.startsWith("tell ")) new AlertDialog.Builder(this).setMessage(o.substring(5)).setPositiveButton("OK", null).show();
            if (o.startsWith("say ")) line.setText(o.substring(4));
            if (o.startsWith("benchmark ")) benchmark(new java.io.File(o.substring(10)));
            if (o.equals("paste")) { ClipData d = c.getPrimaryClip(); App.pasted(d == null || d.getItemCount() == 0 ? "" : d.getItemAt(0).coerceToText(this).toString()); }
        }
        int s = App.state();
        controls.step(s);
        write((s & 4) != 0);
        ((View) controls.getParent()).setTranslationY(-controls.slide());
        boolean hold = (s & 16) != 0;
        if (hold != held) { held = hold; if (hold && mouse()) { controls.requestFocus(); controls.requestPointerCapture(); } else if (!hold) controls.releasePointerCapture(); }
    }
    private void answer(java.io.File dir, String value) {
        try {
            java.nio.file.Files.write(new java.io.File(dir, value.equals("skip") ? "skip" : "choice").toPath(),
                    value.getBytes(java.nio.charset.StandardCharsets.UTF_8));
        } catch (java.io.IOException e) { App.quit(); }
    }
    private void benchmark(java.io.File dir) {
        controls.setVisibility(android.view.View.GONE);
        line.bringToFront();
        line.setBackgroundColor(0xFF101722);
        line.setGravity(Gravity.CENTER);
        line.setLayoutParams(new FrameLayout.LayoutParams(-1, -1));
        line.setTextSize(20);
        line.setClickable(true);
        java.io.File report = new java.io.File(dir, "report");
        try {
            String text = new String(java.nio.file.Files.readAllBytes((report.exists() ? report :
                    new java.io.File(dir, "progress")).toPath()), java.nio.charset.StandardCharsets.UTF_8);
            if (!report.exists()) {
                line.setText(text + "\n\nTap to skip");
                // On an upgrade the old independent 3D setting still lives in SharedPreferences.
                java.io.File legacy = new java.io.File(dir, "legacy-3d");
                if (!legacy.exists()) java.nio.file.Files.write(legacy.toPath(),
                    Integer.toString(getSharedPreferences("controls", 0).getInt("three", 100)).getBytes());
                line.setOnClickListener(v -> answer(dir, "skip"));
                if (android.os.Build.VERSION.SDK_INT >= 29) {
                    int thermal = getSystemService(android.os.PowerManager.class).getCurrentThermalStatus();
                    java.nio.file.Files.write(new java.io.File(dir, "thermal").toPath(), Integer.toString(thermal).getBytes());
                }
                return;
            }
            AlertDialog.Builder b = new AlertDialog.Builder(this).setTitle("Performance results").setCancelable(false)
                .setMessage(text).setNegativeButton("Keep mine", (d, w) -> answer(dir, "keep"))
                .setNeutralButton("Run benchmark again", (d, w) -> answer(dir, "again"));
            if (text.contains("Validated at")) b.setPositiveButton("Apply recommended settings", (d, w) -> answer(dir, "apply"));
            b.show();
        } catch (java.io.IOException e) { answer(dir, "skip"); }
    }
    /** The screen at least this fast. Oppo's "automatic" holds a game at 60 whatever its surface asks for (picture.c, rate_ask), until the window names a mode. */
    private void rate(int hz) {
        Display.Mode now = getWindowManager().getDefaultDisplay().getMode(), to = null;
        for (Display.Mode m : getWindowManager().getDefaultDisplay().getSupportedModes()) {
            if (m.getPhysicalWidth() != now.getPhysicalWidth() || m.getPhysicalHeight() != now.getPhysicalHeight()) continue;
            boolean enough = m.getRefreshRate() > hz - 1;
            if (to == null || (enough ? to.getRefreshRate() <= hz - 1 || m.getRefreshRate() < to.getRefreshRate() : m.getRefreshRate() > to.getRefreshRate())) to = m;
        }
        WindowManager.LayoutParams l = getWindow().getAttributes();
        if (to == null || l.preferredDisplayModeId == to.getModeId()) return;
        l.preferredDisplayModeId = to.getModeId();
        getWindow().setAttributes(l);
    }
    private static boolean mouse() { for (int i : InputDevice.getDeviceIds()) { InputDevice d = InputDevice.getDevice(i); if (d != null && !d.isVirtual() && (d.getSources() & InputDevice.SOURCE_MOUSE) == InputDevice.SOURCE_MOUSE) return true; } return false; }

    // ---- writing: the phone's keyboard, when the game waits for it (chat, a room's code) or the player asks
    void write(boolean on) {
        if (on == wrote) return;
        wrote = on;
        InputMethodManager m = getSystemService(InputMethodManager.class);
        if (on) keyboard(); else m.hideSoftInputFromWindow(typing.getWindowToken(), 0);
    }
    void keyboard() { typing.requestFocus(); typing.post(() -> getSystemService(InputMethodManager.class).showSoftInput(typing, 0)); }          // after the focus has moved, or Android ignores it
    @Override public void letter(int c) { App.letter(c); }
    @Override public void key(int vk) { tap(vk); }
    static void tap(int vk) { App.press(vk, true); App.press(vk, false); }
    private static final class Typing extends View {
        Typing(Context c) { super(c); setFocusable(true); setFocusableInTouchMode(true); }
        @Override public boolean onCheckIsTextEditor() { return true; }
        @Override public InputConnection onCreateInputConnection(EditorInfo i) { return Keys.typing(this, i, (Game) getContext()); }
    }

    // ---- keys, a gamepad, a mouse
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (Keys.pad(e)) { controls.pad(true); return true; }
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) { if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) controls.back(); return true; }
        int vk = Keys.vk(e.getKeyCode());
        if (vk == 0) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_DOWN || e.getAction() == KeyEvent.ACTION_UP) App.press(vk, e.getAction() == KeyEvent.ACTION_DOWN);
        return true;
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (Keys.pad(e)) { controls.pad(true); return true; }
        if (!e.isFromSource(InputDevice.SOURCE_MOUSE)) return super.dispatchGenericMotionEvent(e);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_HOVER_MOVE: App.mouse((int) e.getX(), (int) e.getY(), 0, false); return true;
            case MotionEvent.ACTION_SCROLL: App.wheel(e.getAxisValue(MotionEvent.AXIS_VSCROLL) > 0 ? 1 : -1); return true;
            default: return super.dispatchGenericMotionEvent(e);
        }
    }
    @Override public void onInputDeviceAdded(int i) { }
    @Override public void onInputDeviceChanged(int i) { }
    @Override public void onInputDeviceRemoved(int i) {
        for (int k : InputDevice.getDeviceIds()) { InputDevice d = InputDevice.getDevice(k); if (d != null && Keys.fromPad(d.getSources())) return; }
        Keys.padGone();
        controls.pad(false);
    }

    void leave() {
        new AlertDialog.Builder(this).setMessage("Quit to the launcher?").setNegativeButton("Go on", null).setPositiveButton("Quit", (d, w) -> {
            if (quit) return;
            quit = true;
            App.quit();
            controls.postDelayed(this::finish, 4000);                    // a game that does not answer
        }).show();
    }
    void say(String s) { Toast.makeText(this, s, Toast.LENGTH_SHORT).show(); }
}
