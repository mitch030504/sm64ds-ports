package io.github.mitch030504.sm64ds;

import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.text.InputType;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;

/** A real keyboard, a gamepad and the phone's own keyboard, as Windows would tell the game and the launcher. */
final class Keys {
    interface Typed { void letter(int c); void key(int vk); }

    /** Windows' number for a key, 0: it has none. */
    static int vk(int k) {
        if (k >= KeyEvent.KEYCODE_A && k <= KeyEvent.KEYCODE_Z) return 'A' + k - KeyEvent.KEYCODE_A;
        if (k >= KeyEvent.KEYCODE_0 && k <= KeyEvent.KEYCODE_9) return '0' + k - KeyEvent.KEYCODE_0;
        if (k >= KeyEvent.KEYCODE_F1 && k <= KeyEvent.KEYCODE_F12) return 0x70 + k - KeyEvent.KEYCODE_F1;
        if (k >= KeyEvent.KEYCODE_NUMPAD_0 && k <= KeyEvent.KEYCODE_NUMPAD_9) return 0x60 + k - KeyEvent.KEYCODE_NUMPAD_0;
        switch (k) {
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0x25;
            case KeyEvent.KEYCODE_DPAD_UP: return 0x26;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0x27;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0x28;
            case KeyEvent.KEYCODE_DPAD_CENTER: case KeyEvent.KEYCODE_ENTER: case KeyEvent.KEYCODE_NUMPAD_ENTER: return 0x0D;
            case KeyEvent.KEYCODE_SPACE: return 0x20;
            case KeyEvent.KEYCODE_ESCAPE: return 0x1B;
            case KeyEvent.KEYCODE_TAB: return 0x09;
            case KeyEvent.KEYCODE_DEL: return 0x08;
            case KeyEvent.KEYCODE_FORWARD_DEL: return 0x2E;
            case KeyEvent.KEYCODE_INSERT: return 0x2D;
            case KeyEvent.KEYCODE_MOVE_HOME: return 0x24;
            case KeyEvent.KEYCODE_MOVE_END: return 0x23;
            case KeyEvent.KEYCODE_PAGE_UP: return 0x21;
            case KeyEvent.KEYCODE_PAGE_DOWN: return 0x22;
            case KeyEvent.KEYCODE_SHIFT_LEFT: return 0xA0;
            case KeyEvent.KEYCODE_SHIFT_RIGHT: return 0xA1;
            case KeyEvent.KEYCODE_CTRL_LEFT: return 0xA2;
            case KeyEvent.KEYCODE_CTRL_RIGHT: return 0xA3;
            case KeyEvent.KEYCODE_ALT_LEFT: return 0xA4;
            case KeyEvent.KEYCODE_ALT_RIGHT: return 0xA5;
            case KeyEvent.KEYCODE_SEMICOLON: return 0xBA;
            case KeyEvent.KEYCODE_EQUALS: return 0xBB;
            case KeyEvent.KEYCODE_COMMA: return 0xBC;
            case KeyEvent.KEYCODE_MINUS: return 0xBD;
            case KeyEvent.KEYCODE_PERIOD: return 0xBE;
            case KeyEvent.KEYCODE_SLASH: return 0xBF;
            case KeyEvent.KEYCODE_GRAVE: return 0xC0;
            case KeyEvent.KEYCODE_LEFT_BRACKET: return 0xDB;
            case KeyEvent.KEYCODE_BACKSLASH: return 0xDC;
            case KeyEvent.KEYCODE_RIGHT_BRACKET: return 0xDD;
            case KeyEvent.KEYCODE_APOSTROPHE: return 0xDE;
            default: return 0;
        }
    }

    // ---- a gamepad
    static final int UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, START = 0x10, BACK = 0x20, L3 = 0x40, R3 = 0x80, LB = 0x100, RB = 0x200, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000;
    private static int buttons, hat;
    private static float lt, rt, rx;
    static float lx, ly, ry;
    static int held() { return buttons | hat; }

    static boolean fromPad(int source) { return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK; }
    private static int bit(int k) {
        switch (k) {
            case KeyEvent.KEYCODE_BUTTON_A: return A;
            case KeyEvent.KEYCODE_BUTTON_B: return B;
            case KeyEvent.KEYCODE_BUTTON_X: return X;
            case KeyEvent.KEYCODE_BUTTON_Y: return Y;
            case KeyEvent.KEYCODE_BUTTON_L1: return LB;
            case KeyEvent.KEYCODE_BUTTON_R1: return RB;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return L3;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return R3;
            case KeyEvent.KEYCODE_BUTTON_START: return START;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return BACK;
            case KeyEvent.KEYCODE_DPAD_UP: return UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return RIGHT;
            default: return 0;
        }
    }
    private static int triggers;                                  // of gamepads that have them as buttons
    /** While a menu of the app's own is open the game hears nothing; what is held when it closes counts only after it was let go. */
    static void menu(boolean on) { menu = on; mute = held(); if (seen) say(); }
    private static boolean menu, seen; private static int mute;
    /** Back (Select) held for half a second, or the button with the maker's sign. Let go before that, Back is the game's own. */
    static Runnable hold;
    private static final Handler later = new Handler(Looper.getMainLooper());
    private static boolean waits;
    private static final Runnable long_ = () -> { waits = false; if (hold != null) hold.run(); };
    private static void back(boolean down) {
        if (down) { waits = true; later.postDelayed(long_, 500); return; }
        later.removeCallbacks(long_);
        if (!waits) return;
        waits = false; buttons |= BACK; say();
        later.postDelayed(() -> { buttons &= ~BACK; say(); }, 90);
    }
    /** Which way the d-pad or the left stick points: one of UP, DOWN, LEFT, RIGHT, or 0. */
    static int way() {
        int b = held() & (UP | DOWN | LEFT | RIGHT);
        if (b != 0) return Integer.lowestOneBit(b);
        return Math.max(Math.abs(lx), Math.abs(ly)) < .6f ? 0 : Math.abs(lx) > Math.abs(ly) ? lx < 0 ? LEFT : RIGHT : ly < 0 ? DOWN : UP;
    }
    /** way() as a key that is held says it: at once, and after a while again and again. */
    static final class Steps {
        private int was; private long next;
        int step(int way, long ms) {
            if (way == was && (way == 0 || ms < next)) return 0;
            next = ms + (way == was ? 130 : 400); was = way;
            return way;
        }
    }
    @SuppressWarnings("deprecation")
    private static Vibrator shaker(InputDevice d) { return Build.VERSION.SDK_INT >= 31 ? d.getVibratorManager().getDefaultVibrator() : d.getVibrator(); }
    /** strength 1 to 255; false: no gamepad here can */
    static boolean shake(int strength, int ms) {
        boolean can = false;
        for (int i : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(i);
            if (d == null || d.isVirtual() || !fromPad(d.getSources())) continue;
            Vibrator v = shaker(d);
            if (!v.hasVibrator()) continue;
            can = true;
            if (ms > 0) v.vibrate(VibrationEffect.createOneShot(ms, v.hasAmplitudeControl() ? Math.max(1, Math.min(255, strength)) : VibrationEffect.DEFAULT_AMPLITUDE));
        }
        return can;
    }
    private static void say() {
        if (menu) { App.pad(1, true, 0, 0, 0, 0, 0, 0, 0); return; }
        mute &= held();
        App.pad(1, true, held() & ~mute, Math.max(lt, triggers & 1), Math.max(rt, triggers >> 1), lx, ly, rx, ry);
    }
    /** true: it was a gamepad's. */
    static boolean pad(KeyEvent e) {
        if (!fromPad(e.getSource())) return false;
        int k = e.getKeyCode(), b = bit(k), t = k == KeyEvent.KEYCODE_BUTTON_L2 ? 1 : k == KeyEvent.KEYCODE_BUTTON_R2 ? 2 : 0;
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        seen = true;
        if (k == KeyEvent.KEYCODE_BUTTON_MODE && hold != null) { if (down && e.getRepeatCount() == 0) hold.run(); return true; }
        if (b == 0 && t == 0) return false;
        if (b == BACK && hold != null) { if (!down || e.getRepeatCount() == 0) back(down); return true; }
        buttons = down ? buttons | b : buttons & ~b;
        triggers = down ? triggers | t : triggers & ~t;
        say();
        return true;
    }
    private static float axis(MotionEvent e, int which) {
        InputDevice.MotionRange r = e.getDevice() == null ? null : e.getDevice().getMotionRange(which, e.getSource());
        float v = e.getAxisValue(which);
        return r != null && Math.abs(v) <= r.getFlat() ? 0 : v;
    }
    static boolean pad(MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK || e.getActionMasked() != MotionEvent.ACTION_MOVE) return false;
        seen = true;
        lx = axis(e, MotionEvent.AXIS_X); ly = -axis(e, MotionEvent.AXIS_Y);
        rx = axis(e, MotionEvent.AXIS_Z); ry = -axis(e, MotionEvent.AXIS_RZ);
        lt = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE));
        rt = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS));
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        hat = (x < -.5f ? LEFT : x > .5f ? RIGHT : 0) | (y < -.5f ? UP : y > .5f ? DOWN : 0);
        say();
        return true;
    }
    /** What there is before its first button: the launcher asks whether there is a gamepad. */
    static void here() {
        for (int i : InputDevice.getDeviceIds()) { InputDevice d = InputDevice.getDevice(i); if (d != null && !d.isVirtual() && fromPad(d.getSources())) { say(); return; } }
        padGone();
    }
    static void padGone() { later.removeCallbacks(long_); waits = seen = false; buttons = hat = triggers = 0; lt = rt = lx = ly = rx = ry = 0; App.pad(1, false, 0, 0, 0, 0, 0, 0, 0); }

    // ---- the phone's keyboard: what it writes, letter by letter, also when it changes its mind about a word
    static InputConnection typing(View v, EditorInfo i, final Typed to) {
        i.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        i.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_ACTION_DONE;
        return new BaseInputConnection(v, false) {
            private String word = "";
            private void now(String s) {
                int same = 0;
                while (same < word.length() && same < s.length() && word.charAt(same) == s.charAt(same)) same++;
                for (int k = word.codePointCount(same, word.length()); k > 0; k--) to.key(0x08);
                s.substring(same).codePoints().forEach(c -> { if (c == '\n') to.key(0x0D); else to.letter(c); });
                word = s;
            }
            @Override public boolean commitText(CharSequence t, int at) { now(t.toString()); word = ""; return true; }
            @Override public boolean setComposingText(CharSequence t, int at) { now(t.toString()); return true; }
            @Override public boolean finishComposingText() { word = ""; return true; }
            @Override public boolean deleteSurroundingText(int before, int after) { for (int k = 0; k < before; k++) to.key(0x08); return true; }
            @Override public boolean performEditorAction(int action) { word = ""; to.key(0x0D); return true; }
            @Override public boolean sendKeyEvent(KeyEvent e) {
                int c = e.getUnicodeChar(), vk = vk(e.getKeyCode());
                if (e.getAction() == KeyEvent.ACTION_DOWN) { word = ""; if (c >= 32) to.letter(c); else if (vk != 0) to.key(vk); }
                return true;
            }
        };
    }
}
