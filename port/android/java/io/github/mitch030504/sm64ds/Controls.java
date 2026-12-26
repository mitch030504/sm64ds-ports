package io.github.mitch030504.sm64ds;

import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.Paint;
import android.os.Build;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.GridLayout;
import android.widget.PopupWindow;
import android.widget.ScrollView;

/** What lies over the game's picture. In a level: a stick on the left, buttons on the right, and between them a finger turns the camera and a tap is the DS's stylus. In menus and minigames the
 *  whole screen is the stylus. A gamepad makes all of it go away, a touch brings it back. The player can move, resize, hide and show every button. */
final class Controls extends View {
    /** side, x, y: the corner it belongs to (0 left, 1 right; 0 top, 1 bottom) and how far from there; sizes in dp. */
    private static final class Knob {
        final String id, name, say; final int bit; final int sideX, sideY; final float dx, dy, size; final boolean usual;
        float x, y, r, scale = 1; Float ownX, ownY; boolean on; int finger = -1;
        Knob(String id, String name, String say, int bit, int sideX, int sideY, float dx, float dy, float size, boolean usual) {
            this.id = id; this.name = name; this.say = say; this.bit = bit; this.sideX = sideX; this.sideY = sideY; this.dx = dx; this.dy = dy; this.size = size; this.usual = usual;
        }
    }
    private static final int LT = 1 << 16, RT = 1 << 17, STICK = 1 << 18, MORE = 1 << 19, CHAT = 1 << 20, PARTY = 1 << 21;
    private final Knob[] knobs = {
        new Knob("stick", "", "", STICK, 0, 1, 120, 115, 62, true),
        new Knob("a", "A", "jump", Keys.A, 1, 1, 76, 92, 38, true),
        new Knob("b", "B", "punch", Keys.B, 1, 1, 162, 66, 33, true),
        new Knob("rt", "RT", "crouch", RT, 1, 1, 66, 184, 33, true),
        new Knob("y", "Y", "look", Keys.Y, 1, 1, 150, 150, 25, true),
        new Knob("lt", "LT", "camera", LT, 1, 1, 232, 50, 25, true),
        new Knob("start", "II", "", Keys.START, 1, 0, 150, 30, 20, true),
        new Knob("more", "\u2261", "", MORE, 0, 0, 170, 30, 20, true),
        new Knob("chat", "chat", "", CHAT, 0, 0, 225, 30, 22, true),
        new Knob("party", "party", "", PARTY, 0, 0, 280, 30, 22, true),
        new Knob("x", "X", "run", Keys.X, 1, 1, 222, 118, 27, false),
        new Knob("lb", "LB", "", Keys.LB, 0, 1, 60, 220, 24, false),
        new Knob("rb", "RB", "", Keys.RB, 0, 1, 130, 220, 24, false),
        new Knob("up", "\u25B2", "", Keys.UP, 0, 1, 265, 135, 21, false),
        new Knob("down", "\u25BC", "", Keys.DOWN, 0, 1, 265, 45, 21, false),
        new Knob("left", "\u25C0", "", Keys.LEFT, 0, 1, 220, 90, 21, false),
        new Knob("right", "\u25B6", "", Keys.RIGHT, 0, 1, 310, 90, 21, false),
        new Knob("r3", "R3", "view", Keys.R3, 1, 1, 290, 50, 22, false),
        new Knob("back", "back", "", Keys.BACK, 1, 0, 205, 30, 20, false),
    };
    private final Game game;
    private final SharedPreferences kept;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float d;
    private float left, top, right, bottom;                  // where no camera's hole and no round corner is
    private int alpha, state;
    private boolean padUsed, shownInMenus, edit;
    private Knob chosen;
    private PopupWindow panel;

    // the stick
    private float stickX, stickY, thumbX, thumbY;
    // the finger that turns the camera, or taps
    private int look = -1; private float lookX, lookY, lookAtX, lookAtY, turnX, turnY; private long lookSince, before; private boolean looked;
    // the stylus
    private int pen = -1;

    Controls(Game g) {
        super(g);
        game = g;
        d = getResources().getDisplayMetrics().density;
        kept = g.getSharedPreferences("controls", 0);
        line.setStyle(Paint.Style.STROKE); line.setStrokeWidth(1.5f * d);
        text.setTextAlign(Paint.Align.CENTER); text.setFakeBoldText(true); text.setShadowLayer(2 * d, 0, 0, Color.argb(200, 20, 24, 40));
        alpha = kept.getInt("alpha", 55);
        for (Knob k : knobs) read(k);
        setContentDescription("The game");
    }
    private void read(Knob k) {
        k.on = kept.getBoolean(k.id + ".on", k.usual); k.scale = kept.getFloat(k.id + ".scale", 1);
        k.ownX = kept.contains(k.id + ".x") ? (Float) kept.getFloat(k.id + ".x", 0) : null; k.ownY = kept.contains(k.id + ".y") ? (Float) kept.getFloat(k.id + ".y", 0) : null;
    }
    private void keep(Knob k) { kept.edit().putBoolean(k.id + ".on", k.on).putFloat(k.id + ".scale", k.scale).putFloat(k.id + ".x", k.x / getWidth()).putFloat(k.id + ".y", k.y / getHeight()).apply(); read(k); }

    @SuppressWarnings("deprecation")
    @Override public WindowInsets onApplyWindowInsets(WindowInsets i) {
        if (Build.VERSION.SDK_INT >= 30) { Insets c = i.getInsets(WindowInsets.Type.displayCutout()); left = c.left; top = c.top; right = c.right; bottom = c.bottom; }
        else if (i.getDisplayCutout() != null) { left = i.getDisplayCutout().getSafeInsetLeft(); top = i.getDisplayCutout().getSafeInsetTop(); right = i.getDisplayCutout().getSafeInsetRight(); bottom = i.getDisplayCutout().getSafeInsetBottom(); }
        place();
        return super.onApplyWindowInsets(i);
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { place(); }
    /** The usual places are for a screen 360 dp high or more; on a lower one all of it shrinks. */
    private void place() {
        int w = getWidth(), h = getHeight();
        if (w == 0) return;
        float s = d * Math.min(1.35f, Math.min(h / d / 360, w / d / 640));
        for (Knob k : knobs) {
            k.r = k.size * s * k.scale;
            k.x = k.ownX != null ? k.ownX * w : k.sideX == 0 ? left + k.dx * s : w - right - k.dx * s;
            k.y = k.ownY != null ? k.ownY * h : k.sideY == 0 ? top + k.dy * s : h - bottom - k.dy * s;
        }
        invalidate();
    }

    // ---- what is there now
    private boolean level() { return (state & 3) == 1; }
    private boolean online() { return (state & 8) != 0; }
    private boolean there(Knob k) {
        if (edit) return true;
        if (k.bit == MORE) return true;
        if (padUsed || !k.on) return false;
        if (k.bit == CHAT || k.bit == PARTY) return online();
        return level() || shownInMenus;
    }
    void pad(boolean on) { if (padUsed != on) { padUsed = on; letGo(); invalidate(); } }

    void step(int now, long time) {
        if (now != state) {
            boolean was = level();
            state = now;
            if (was != level()) letGo();
            invalidate();
        }
        float dt = Math.min(.1f, Math.max(.001f, (time - before) * 1e-9f));
        before = time;
        if (look >= 0 || turnX != 0 || turnY != 0) {              // how fast the finger goes is how far the right stick is pushed
            float vx = look >= 0 ? (lookAtX - lookX) / d / dt : 0, vy = look >= 0 ? (lookAtY - lookY) / d / dt : 0;
            lookX = lookAtX; lookY = lookAtY;
            if (!looked) vx = vy = 0;
            turnX = near0(turnX * .5f + vx * .5f); turnY = near0(turnY * .5f + vy * .5f);
            tell();
        }
    }
    private static float near0(float v) { return Math.abs(v) < 4 ? 0 : v; }
    /** shortcut: the same for every screen and camera; 700 dp a second is all of the stick. A setting when somebody finds it too slow; the game has its own, Camera speed. */
    private static float push(float v) { return v == 0 ? 0 : Math.signum(v) * Math.min(1, .22f + Math.abs(v) / 700 * .78f); }

    private void tell() {
        int bits = 0;
        for (Knob k : knobs) if (k.finger >= 0) bits |= k.bit;
        float r = Math.max(1, knobs[0].r);
        App.pad(0, !padUsed, bits & 0xFFFF, (bits & LT) != 0 ? 1 : 0, (bits & RT) != 0 ? 1 : 0, thumbX / r, -thumbY / r, push(turnX), -push(turnY));
    }
    void letGo() {
        for (Knob k : knobs) k.finger = -1;
        thumbX = thumbY = turnX = turnY = 0;
        look = -1;
        if (pen >= 0) App.mouse(-1, -1, 1, false);
        pen = -1;
        tell();
        invalidate();
    }

    // ---- fingers
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (e.isFromSource(InputDevice.SOURCE_MOUSE)) return mouse(e);
        int a = e.getActionMasked(), i = e.getActionIndex(), id = e.getPointerId(i);
        if (edit) return editing(e, a);
        if (padUsed && a == MotionEvent.ACTION_DOWN) pad(false);
        switch (a) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN: down(id, e.getX(i), e.getY(i)); break;
            case MotionEvent.ACTION_MOVE: for (int k = 0; k < e.getPointerCount(); k++) moved(e.getPointerId(k), e.getX(k), e.getY(k)); break;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP: up(id, e.getX(i), e.getY(i), e.getEventTime()); break;
            case MotionEvent.ACTION_CANCEL: letGo(); break;
        }
        return true;
    }
    private void down(int id, float x, float y) {
        Knob hit = null; float best = 1.3f;
        for (Knob k : knobs) if (there(k) && k.bit != STICK) { float f = (float) Math.hypot(x - k.x, y - k.y) / k.r; if (f < best) { best = f; hit = k; } }
        if (hit != null) {
            if (hit.finger >= 0) return;
            hit.finger = id;
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            if (hit.bit <= RT) tell();
            invalidate();
        } else if (there(knobs[0]) && knobs[0].finger < 0 && (level() ? x < getWidth() * .4f && y > getHeight() * .3f : Math.hypot(x - knobs[0].x, y - knobs[0].y) < knobs[0].r * 1.4f)) {
            knobs[0].finger = id;                                 // the stick stands where the thumb comes down
            stickX = level() ? x : knobs[0].x; stickY = level() ? y : knobs[0].y;
            moved(id, x, y);
        } else if (level()) {
            if (look >= 0) return;
            look = id; lookX = lookAtX = x; lookY = lookAtY = y; turnX = turnY = 0; lookSince = System.currentTimeMillis(); looked = false;
        } else if (pen < 0) { pen = id; App.mouse((int) x, (int) y, 0, false); App.mouse((int) x, (int) y, 1, true); }
    }
    private void moved(int id, float x, float y) {
        if (id == pen) App.mouse((int) x, (int) y, 0, false);
        else if (id == look) {
            if (!looked && Math.hypot(x - lookX, y - lookY) > 8 * d) { looked = true; lookX = x; lookY = y; }
            lookAtX = x; lookAtY = y;
            if (!looked) { lookAtX = lookX; lookAtY = lookY; }
        } else if (id == knobs[0].finger) {
            float r = knobs[0].r, n;
            thumbX = x - stickX; thumbY = y - stickY;
            if ((n = (float) Math.hypot(thumbX, thumbY)) > r) {      // the stick comes along, so that turning round is as short as it was
                stickX += thumbX * (1 - r / n) * .6f; stickY += thumbY * (1 - r / n) * .6f;
                thumbX *= r / n; thumbY *= r / n;
            }
            tell();
            invalidate();
        }
    }
    private void up(int id, float x, float y, long time) {
        if (id == pen) { pen = -1; App.mouse((int) x, (int) y, 1, false); }
        else if (id == look) {
            look = -1;
            if (!looked && System.currentTimeMillis() - lookSince < 300) {      // a tap: the DS's touch screen
                App.mouse((int) x, (int) y, 0, false); App.mouse((int) x, (int) y, 1, true);
                postDelayed(() -> { if (pen < 0) App.mouse((int) x, (int) y, 1, false); }, 80);
            }
        } else for (Knob k : knobs) if (k.finger == id) {
            k.finger = -1;
            if (k.bit == STICK) thumbX = thumbY = 0;
            else if (k.bit == MORE) more();
            else if (k.bit == CHAT) Game.tap('T');
            else if (k.bit == PARTY) Game.tap('O');
            tell();
            invalidate();
        }
    }
    private int held;
    private boolean mouse(MotionEvent e) {
        int now = e.getButtonState(), x = (int) e.getX(), y = (int) e.getY();
        if (e.getActionMasked() == MotionEvent.ACTION_CANCEL || e.getActionMasked() == MotionEvent.ACTION_UP) now = 0;
        else if (now == 0) now = MotionEvent.BUTTON_PRIMARY;
        App.mouse(x, y, 0, false);
        for (int b : new int[]{1, 2, 4}) if (((now ^ held) & b) != 0) App.mouse(x, y, b, (now & b) != 0);
        held = now;
        return true;
    }
    @Override public boolean onCapturedPointerEvent(MotionEvent e) {          // the game holds the pointer: only how far it moved counts
        if (e.getActionMasked() == MotionEvent.ACTION_SCROLL) { App.wheel(e.getAxisValue(MotionEvent.AXIS_VSCROLL) > 0 ? 1 : -1); return true; }
        float x = 0, y = 0;
        for (int k = 0; k < e.getHistorySize(); k++) { x += e.getHistoricalX(k); y += e.getHistoricalY(k); }
        App.mouseBy(Math.round(x + e.getX()), Math.round(y + e.getY()));
        int now = e.getButtonState();
        for (int b : new int[]{1, 2, 4}) if (((now ^ held) & b) != 0) App.mouse(-1, -1, b, (now & b) != 0);
        held = now;
        return true;
    }
    /** Android's Back: the pause, or out of what is open. */
    void back() {
        if (edit) done();
        else if (panel != null) panel.dismiss();
        else if (level()) { App.pad(0, true, Keys.START, 0, 0, 0, 0, 0, 0); postDelayed(this::tell, 90); }
        else Game.tap(0x1B);
    }

    // ---- the picture
    @Override protected void onDraw(Canvas c) {
        for (Knob k : knobs) {
            if (!there(k)) continue;
            boolean held = k.finger >= 0;
            float x = k.x, y = k.y, a = edit ? k.on ? 1 : .35f : k.bit == MORE && !level() ? .5f : 1;
            int full = (int) (255 * a * (edit ? .8f : alpha / 100f));
            if (k.bit == STICK && held) { x = stickX; y = stickY; }
            fill.setColor(Color.argb(held && k.bit != STICK ? Math.min(255, full * 3 / 2) : full / 3, 20, 24, 40));
            c.drawCircle(x, y, k.r, fill);
            line.setColor(Color.argb(full * 2 / 3, 20, 24, 40));                    // a dark rim, or it is lost on snow and paper
            c.drawCircle(x, y, k.r + 1.5f * d, line);
            line.setColor(Color.argb(full, 255, 255, 255));
            if (k == chosen) line.setColor(Color.rgb(255, 200, 40));
            c.drawCircle(x, y, k.r, line);
            if (k.bit == STICK) {
                fill.setColor(Color.argb(full * 2 / 3, 255, 255, 255));
                c.drawCircle(x + (held ? thumbX : 0), y + (held ? thumbY : 0), k.r * .42f, fill);
                continue;
            }
            text.setColor(Color.argb(Math.min(255, full * 5 / 4), 255, 255, 255));
            float size = k.r * (k.name.length() > 2 ? .6f : .8f);
            text.setTextSize(size);
            c.drawText(k.name, x, y + size * (k.say.isEmpty() ? .35f : .12f), text);
            if (!k.say.isEmpty()) { text.setTextSize(k.r * .42f); c.drawText(k.say, x, y + k.r * .6f, text); }
        }
    }

    // ---- the panel behind the three lines
    private void more() {
        GridLayout g = new GridLayout(getContext());
        g.setColumnCount(3);
        add(g, "Keyboard", () -> game.keyboard());
        if (!level()) add(g, shownInMenus ? "Hide the buttons" : "Show the buttons", () -> { shownInMenus = !shownInMenus; letGo(); });
        key(g, "Change the camera", 'V');
        key(g, "Photo mode", 'P');
        key(g, "Hide the display", 0x70);
        key(g, "Bottom screen", 0x09);
        if (!online()) { key(g, "Save state", 0x77); key(g, "Load state", 0x78); key(g, "Change character", 0x73); }
        key(g, "Debug menu", 0x74);
        key(g, "Speed and place", 0x72);
        add(g, "Report a problem", () -> { Game.tap(0x75); game.say("The report waits in the launcher. It stays on this phone."); });
        add(g, "Move the buttons", () -> { letGo(); edit = true; chosen = null; editor(); invalidate(); });
        add(g, "Quit", () -> game.leave());
        open(g, Gravity.CENTER);
    }
    private void key(GridLayout g, String name, int vk) { add(g, name, () -> Game.tap(vk)); }
    private void add(GridLayout g, String name, Runnable what) {
        Button b = new Button(getContext());
        b.setText(name); b.setAllCaps(false);
        b.setOnClickListener(v -> { if (!edit && panel != null) panel.dismiss(); what.run(); });
        GridLayout.LayoutParams l = new GridLayout.LayoutParams();
        l.width = (int) ((edit ? 92 : 170) * d); l.setGravity(Gravity.FILL);
        g.addView(b, l);
    }
    private void open(GridLayout g, int where) {
        ScrollView s = new ScrollView(getContext());
        s.setPadding((int) (8 * d), (int) (8 * d), (int) (8 * d), (int) (8 * d));
        s.setBackgroundColor(Color.argb(225, 27, 35, 64));
        s.addView(g);
        if (panel != null) panel.dismiss();
        PopupWindow p = panel = new PopupWindow(s, -2, -2, false);
        p.setOutsideTouchable(!edit);                              // a touch beside it closes it
        p.setOnDismissListener(() -> { if (panel == p) panel = null; });
        p.showAtLocation(this, where, 0, 0);
    }

    // ---- moving the buttons
    private void editor() {
        GridLayout g = new GridLayout(getContext());
        g.setColumnCount(6);
        add(g, "Smaller", () -> size(.9f));
        add(g, "Larger", () -> size(1 / .9f));
        add(g, "On / off", () -> { if (chosen != null && chosen.bit != MORE) { chosen.on = !chosen.on; keep(chosen); invalidate(); } });
        add(g, "Fainter", () -> { kept.edit().putInt("alpha", alpha = Math.max(15, alpha - 10)).apply(); game.say(alpha + " %"); });
        add(g, "Clearer", () -> { kept.edit().putInt("alpha", alpha = Math.min(100, alpha + 10)).apply(); game.say(alpha + " %"); });
        add(g, "Done", this::done);
        add(g, "As it was", () -> { kept.edit().clear().apply(); alpha = 55; for (Knob k : knobs) read(k); chosen = null; place(); });
        open(g, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
    }
    private void size(float by) { if (chosen != null) { chosen.scale = Math.max(.6f, Math.min(2.2f, chosen.scale * by)); keep(chosen); place(); } }
    private void done() { edit = false; chosen = null; if (panel != null) panel.dismiss(); invalidate(); }
    private float offX, offY;
    private boolean editing(MotionEvent e, int a) {
        float x = e.getX(), y = e.getY();
        if (a == MotionEvent.ACTION_DOWN) {
            float best = 1.4f; chosen = null;
            for (Knob k : knobs) { float f = (float) Math.hypot(x - k.x, y - k.y) / k.r; if (f < best) { best = f; chosen = k; } }
            if (chosen != null) { offX = chosen.x - x; offY = chosen.y - y; }
        } else if (chosen != null && a == MotionEvent.ACTION_MOVE) {
            chosen.x = Math.max(chosen.r, Math.min(getWidth() - chosen.r, x + offX)); chosen.y = Math.max(chosen.r, Math.min(getHeight() - chosen.r, y + offY));
        } else if (chosen != null && a == MotionEvent.ACTION_UP) keep(chosen);
        invalidate();
        return true;
    }
}
