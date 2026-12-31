package io.github.mitch030504.sm64ds;

import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.Paint;
import android.graphics.Path;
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
    private static final int LT = 1 << 16, RT = 1 << 17, STICK = 1 << 18, MORE = 1 << 19, CHAT = 1 << 20, PARTY = 1 << 21, DPAD = Keys.UP | Keys.DOWN | Keys.LEFT | Keys.RIGHT;
    private final Knob[] knobs = {
        new Knob("stick", "", "", STICK, 0, 1, 120, 115, 62, true),
        new Knob("a", "A", "jump", Keys.A, 1, 1, 76, 92, 38, true),
        new Knob("b", "B", "punch", Keys.B, 1, 1, 162, 66, 33, true),
        new Knob("rt", "RT", "crouch", RT, 1, 1, 100, 184, 33, true),
        new Knob("y", "Y", "look", Keys.Y, 1, 1, 166, 146, 25, true),
        new Knob("lt", "LT", "camera", LT, 1, 1, 232, 50, 25, true),
        new Knob("start", "II", "", Keys.START, 1, 0, 150, 30, 20, true),
        new Knob("more", "\u2261", "", MORE, 0, 0, 170, 30, 20, true),
        new Knob("chat", "chat", "", CHAT, 0, 0, 225, 30, 22, true),
        new Knob("party", "party", "", PARTY, 0, 0, 280, 30, 22, true),
        new Knob("x", "X", "run", Keys.X, 1, 1, 222, 118, 27, false),
        new Knob("lb", "LB", "", Keys.LB, 0, 1, 60, 220, 24, false),
        new Knob("rb", "RB", "", Keys.RB, 0, 1, 130, 220, 24, false),
        new Knob("dpad", "", "", DPAD, 0, 1, 265, 90, 54, false),
        new Knob("r3", "R3", "view", Keys.R3, 1, 1, 290, 50, 22, false),
        new Knob("back", "back", "", Keys.BACK, 1, 0, 205, 30, 20, false),
    };
    private int way;                                         // the arm of the d-pad under the thumb
    private final Path cross = new Path();
    private final Game game;
    private final SharedPreferences kept;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float d;
    private float left, top, right, bottom;                  // where no camera's hole and no round corner is
    private int alpha, state;
    private float speed;                                    // of the camera under a finger, 1 as it always was
    private boolean fixed, shakes;                          // the stick stays in its place; a gamepad may shake
    private int three = 100;
    private boolean padUsed, shownInMenus, edit;
    private Knob chosen;
    private PopupWindow panel;

    // the stick
    private float stickX, stickY, thumbX, thumbY;
    // the finger that turns the camera, or taps
    private int look = -1; private float lookX, lookY; private long lookSince; private boolean drags;
    // the stylus
    private static final float ROLL = 36;                        // so many dp are one step of the PC's mouse wheel
    private int pen = -1; private float penX, penY; private boolean pressed, rolls;

    Controls(Game g) {
        super(g);
        game = g;
        d = getResources().getDisplayMetrics().density;
        kept = g.getSharedPreferences("controls", 0);
        line.setStyle(Paint.Style.STROKE); line.setStrokeWidth(1.5f * d);
        text.setTextAlign(Paint.Align.CENTER); text.setFakeBoldText(true); text.setShadowLayer(2 * d, 0, 0, Color.argb(200, 20, 24, 40));
        read();
        setContentDescription("The game");
        setFocusable(true); setFocusableInTouchMode(true); setDefaultFocusHighlightEnabled(false);       // a held mouse is only told to the view with the focus
    }
    private void read() { alpha = kept.getInt("alpha", 55); speed = kept.getFloat("speed", 1); fixed = kept.getBoolean("fixed", false); shakes = kept.getBoolean("shakes", true); App.three(three = resolution()); for (Knob k : knobs) read(k); }
    private void read(Knob k) {
        k.on = kept.getBoolean(k.id + ".on", k.usual || k.bit == DPAD && (kept.getBoolean("up.on", false) || kept.getBoolean("left.on", false)));       // it was four buttons before 0.6
        k.scale = kept.getFloat(k.id + ".scale", 1);
        k.ownX = kept.contains(k.id + ".x") ? (Float) kept.getFloat(k.id + ".x", 0) : null; k.ownY = kept.contains(k.id + ".y") ? (Float) kept.getFloat(k.id + ".y", 0) : null;
    }
    private void keep(Knob k) { kept.edit().putBoolean(k.id + ".on", k.on).putFloat(k.id + ".scale", k.scale).putFloat(k.id + ".x", k.x / getWidth()).putFloat(k.id + ".y", k.y / getHeight()).apply(); read(k); }

    @SuppressWarnings("deprecation")
    @Override public WindowInsets onApplyWindowInsets(WindowInsets i) {
        if (Build.VERSION.SDK_INT >= 30) { Insets c = i.getInsets(WindowInsets.Type.displayCutout()); left = c.left; top = c.top; right = c.right; bottom = c.bottom; }
        else if (i.getDisplayCutout() != null) { left = i.getDisplayCutout().getSafeInsetLeft(); top = i.getDisplayCutout().getSafeInsetTop(); right = i.getDisplayCutout().getSafeInsetRight(); bottom = i.getDisplayCutout().getSafeInsetBottom(); }
        int had = board;
        board = Build.VERSION.SDK_INT >= 30 ? i.getInsets(WindowInsets.Type.ime()).bottom : 0;
        if (had > 0 && board == 0) postDelayed(() -> { if (board == 0 && writing() && level()) Game.tap(0x1B); }, 200);          // the player closed the keyboard: the chat goes too. Later, for a chat just sent closes both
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
            if (k.ownX == null && k.sideY == 0) {                    // beside the game's counters in both corners, which grow with the height: on a tablet they reach further in
                float over = h * .25f + 24 * s - 150 * s;
                if (over > 0) k.x += k.sideX == 0 ? Math.max(0, over - 20 * s) : -over;
            }
            if (k.bit == MORE && k.ownX == null && !edit && !level()) k.x = w * .43f;        // where the game's pages have no button of their own
        }
        invalidate();
    }

    private int board;                                           // how much of the screen the phone's keyboard takes
    /** So far the picture goes up, for the keyboard not to hide what is written: where the finger last was, in a level the chat at the bottom. */
    float slide() {
        low = (state & 4) == 0 ? 0 : level() ? getHeight() : Math.max(low, android.os.SystemClock.uptimeMillis() - penSince < 1500 || low > 0 ? penY + 40 * d : getHeight());        // another field may be written in at once, and nobody says which
        return low == 0 ? 0 : Math.max(0, Math.min(board, low - (getHeight() - board)));
    }
    private float low;
    private long penSince, asked;                                // asked: when the d-pad or the party button was last pressed. The panel it opens is steered with the same buttons, so they stay

    // ---- what is there now
    private boolean level() { return (state & 3) == 1; }
    /** The choice of a star: it hears the stick and A only, not a tap. */
    private boolean page() { return (state & 33) == 32; }
    private boolean online() { return (state & 8) != 0; }
    private boolean writing() { return (state & 4) != 0; }
    private boolean there(Knob k) {
        if (edit) return true;
        if (k.bit == MORE) return !padUsed;                       // a gamepad opens it by holding Back
        if (padUsed) return false;
        if (page() && (k.bit == STICK || k.bit == Keys.A)) return true;
        if (!k.on && ((k.bit & 15) == 0 || (level() ? !online() || (k.bit & (Keys.UP | Keys.DOWN)) == 0 : !shownInMenus))) return false;        // the debug menu wants a d-pad, a party its up (invite, accept) and down (leave)
        if (k.bit == CHAT || k.bit == PARTY) return online() && level();
        return level() || shownInMenus;
    }
    void pad(boolean on) {
        if (padUsed == on) return;
        padUsed = on; letGo(); invalidate();
        if (on && !kept.getBoolean("told", false)) { kept.edit().putBoolean("told", true).apply(); game.say("Hold Back (Select) on the gamepad for the menu"); }
    }
    void shake(int strength, int ms) { if (padUsed && shakes) Keys.shake(strength, ms); }

    void step(int now) {
        steer();
        if (now != state) {
            boolean was = level(), wasPage = page();
            state = now;
            if (was != level() || wasPage != page()) { shownInMenus = was && !page() && android.os.SystemClock.uptimeMillis() - asked < 700; letGo(); place(); }
            invalidate();
        }
    }

    private void tell() {
        int bits = 0;
        for (Knob k : knobs) if (k.finger >= 0) bits |= k.bit == DPAD ? way : k.bit;
        float r = Math.max(1, knobs[0].r);
        App.pad(0, !padUsed, bits & 0xFFFF, (bits & LT) != 0 ? 1 : 0, (bits & RT) != 0 ? 1 : 0, thumbX / r, -thumbY / r, 0, 0);
    }
    void letGo() {
        for (Knob k : knobs) k.finger = -1;
        thumbX = thumbY = 0;
        if (drags) App.mouse(-1, -1, 2, false);
        look = -1; drags = false;
        for (int b : new int[]{1, 2, 4}) if ((held & b) != 0) App.mouse(-1, -1, b, false);
        held = 0;
        if (pen >= 0 && pressed) App.mouse(-1, -1, 1, false);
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
    private static int arm(float x, float y, float r) { return Math.hypot(x, y) < r * .2f ? 0 : Math.abs(x) > Math.abs(y) ? x < 0 ? Keys.LEFT : Keys.RIGHT : y < 0 ? Keys.UP : Keys.DOWN; }       // of the d-pad, under the thumb
    private void down(int id, float x, float y) {
        Knob hit = null; float best = 1.3f;
        for (Knob k : knobs) if (there(k) && k.bit != STICK) { float f = (float) Math.hypot(x - k.x, y - k.y) / k.r; if (f < best && (k.bit != DPAD || f < 1.1f)) { best = f; hit = k; } }
        if (hit != null) {
            if (hit.finger >= 0) return;
            hit.finger = id;
            if (hit.bit == DPAD) { way = arm(x - hit.x, y - hit.y, hit.r); asked = android.os.SystemClock.uptimeMillis(); }
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            if (hit.bit <= RT) tell();
            invalidate();
        } else if (there(knobs[0]) && knobs[0].finger < 0 && (level() && !fixed ? x < getWidth() * .4f && y > getHeight() * .3f : Math.hypot(x - knobs[0].x, y - knobs[0].y) < knobs[0].r * 1.4f)) {
            knobs[0].finger = id;                                 // the stick stands where the thumb comes down
            stickX = level() && !fixed ? x : knobs[0].x; stickY = level() && !fixed ? y : knobs[0].y;
            moved(id, x, y);
        } else if (level()) {
            if (look >= 0) return;
            look = id; lookX = x; lookY = y; lookSince = System.currentTimeMillis();
        } else if (pen < 0) {
            pen = id; penX = x; penY = y; rolls = false; penSince = android.os.SystemClock.uptimeMillis();
            App.mouse((int) x, (int) y, 0, false);
            if (pressed = (state & 2) == 0) App.mouse((int) x, (int) y, 1, true);        // a menu waits: a tap, a slider, or a list to roll
        }
    }
    private void moved(int id, float x, float y) {
        if (id == pen) {
            if (!pressed && !rolls && Math.hypot(x - penX, y - penY) > 10 * d) {
                if (rolls = Math.abs(y - penY) > Math.abs(x - penX)) penY = y;
                else { pressed = true; App.mouse((int) penX, (int) penY, 1, true); }
            }
            if (pressed) App.mouse((int) x, (int) y, 0, false);
            else if (rolls) { int n = (int) ((y - penY) / (ROLL * d)); if (n != 0) { penY += n * ROLL * d; App.wheel(n); } }
        } else if (id == look) {
            if (!drags && Math.hypot(x - lookX, y - lookY) > 8 * d) { drags = true; lookX = x; lookY = y; App.mouse(-1, -1, 2, true); }
            else if (drags) {                                             // the PC's right mouse button. The game puts the pointer back after every look, so it wants to know how far, not where
                float step = d / 2.5f / speed;                                    // half a phone's width turns round: a mouse's own scale is made for a desk
                int dx = Math.round((x - lookX) / step), dy = Math.round((y - lookY) / step);
                lookX += dx * step; lookY += dy * step;
                if (dx != 0 || dy != 0) App.mouseBy(dx, dy);
            }
        } else if (id == knobs[0].finger) {
            float r = knobs[0].r, n;
            thumbX = x - stickX; thumbY = y - stickY;
            if ((n = (float) Math.hypot(thumbX, thumbY)) > r) {      // the stick comes along, so that turning round is as short as it was
                if (!fixed) { stickX += thumbX * (1 - r / n) * .6f; stickY += thumbY * (1 - r / n) * .6f; }
                thumbX *= r / n; thumbY *= r / n;
            }
            tell();
            invalidate();
        } else for (Knob k : knobs) if (k.finger == id && k.bit <= RT) {       // a thumb slides from one button to the next; beside them all it keeps the last
            if (k.bit == DPAD) {
                int now = arm(x - k.x, y - k.y, k.r);
                if (now != way) { way = now; if (now != 0) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY); tell(); invalidate(); }
                return;
            }
            for (Knob o : knobs) if (o != k && o.bit <= RT && o.bit != DPAD && o.finger < 0 && there(o) && Math.hypot(x - o.x, y - o.y) < o.r) {
                k.finger = -1; o.finger = id;
                performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                tell();
                invalidate();
                return;
            }
            return;
        }
    }
    private void up(int id, float x, float y, long time) {
        if (id == pen) {
            pen = -1;
            if (!pressed && !rolls) App.mouse((int) penX, (int) penY, 1, true);
            if (!rolls) App.mouse(-1, -1, 1, false);
            if (!rolls && writing()) postDelayed(() -> { if (writing()) game.keyboard(); }, 400);       // still to be written after this tap: the keyboard comes back, if the player had closed it
        }
        else if (id == look) {
            look = -1;
            if (drags) { drags = false; App.mouse(-1, -1, 2, false); }
            else if (System.currentTimeMillis() - lookSince < 300) {      // a tap: the DS's touch screen
                App.mouse((int) x, (int) y, 0, false); App.mouse((int) x, (int) y, 1, true);
                postDelayed(() -> { if (pen < 0) App.mouse((int) x, (int) y, 1, false); }, 80);
                if (writing()) game.keyboard();
            }
        } else for (Knob k : knobs) if (k.finger == id) {
            k.finger = -1;
            if (k.bit == STICK) thumbX = thumbY = 0;
            else if (k.bit == MORE) more();
            else if (k.bit == CHAT) { if (writing()) game.keyboard(); else Game.tap('T'); }
            else if (k.bit == PARTY) { asked = android.os.SystemClock.uptimeMillis(); Game.tap('O'); }
            tell();
            invalidate();
        }
    }
    private int held;
    private boolean mouse(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_CANCEL && (state & 16) != 0) return true;         // only Android handing the pointer over: the button is still down, onCapturedPointerEvent goes on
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
        else if ((state & 4) != 0) Game.tap(0x1B);                 // the chat is open
        else { App.pad(0, true, level() ? Keys.START : Keys.B, 0, 0, 0, 0, 0, 0); postDelayed(this::tell, 90); }
    }

    // ---- the picture
    @Override protected void onDraw(Canvas c) {
        for (Knob k : knobs) {
            if (!there(k)) continue;
            boolean held = k.finger >= 0;
            float x = k.x, y = k.y, a = edit ? k.on ? 1 : .35f : k.bit == MORE && !level() ? .5f : 1;
            int full = (int) (255 * a * (edit ? .8f : alpha / 100f));
            if (k.bit == STICK && held) { x = stickX; y = stickY; }
            if (k.bit == DPAD) { dpad(c, k, full); continue; }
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

    private void dpad(Canvas c, Knob k, int full) {
        float r = k.r, w = r * .34f;
        cross.rewind(); cross.moveTo(-w, -r);
        for (float[] p : new float[][]{{w, -r}, {w, -w}, {r, -w}, {r, w}, {w, w}, {w, r}, {-w, r}, {-w, w}, {-r, w}, {-r, -w}, {-w, -w}}) cross.lineTo(p[0], p[1]);
        cross.close();
        c.save(); c.translate(k.x, k.y);
        fill.setColor(Color.argb(full / 3, 20, 24, 40)); c.drawPath(cross, fill);
        line.setStrokeWidth(4.5f * d); line.setColor(Color.argb(full / 2, 20, 24, 40)); c.drawPath(cross, line);        // the dark rim
        line.setStrokeWidth(1.5f * d); line.setColor(k == chosen ? Color.rgb(255, 200, 40) : Color.argb(full, 255, 255, 255)); c.drawPath(cross, line);
        for (int b : new int[]{Keys.UP, Keys.RIGHT, Keys.DOWN, Keys.LEFT}) {
            if (k.finger >= 0 && way == b) { fill.setColor(Color.argb(Math.min(255, full * 3 / 2), 20, 24, 40)); c.drawRect(-w, -r, w, -w, fill); }
            cross.rewind(); cross.moveTo(0, -r * .82f); cross.lineTo(r * .17f, -r * .55f); cross.lineTo(-r * .17f, -r * .55f); cross.close();
            fill.setColor(Color.argb(Math.min(255, full * 5 / 4), 255, 255, 255)); c.drawPath(cross, fill);
            c.rotate(90);
        }
        c.restore();
    }

    // ---- the panel behind the three lines
    /** Opens it, or closes it: Back held on a gamepad. */
    void menu() { if (panel != null) { if (edit) done(); else panel.dismiss(); } else more(); }
    private final java.util.ArrayList<Button> items = new java.util.ArrayList<>();
    private int at, columns, wasHeld; private final Keys.Steps steps = new Keys.Steps();
    /** A gamepad in the panel: d-pad or left stick, A, and B to leave. */
    private void steer() {
        int b = Keys.held(), fresh = b & ~wasHeld, way = steps.step(panel == null ? 0 : Keys.way(), android.os.SystemClock.uptimeMillis());
        wasHeld = b;
        if (panel == null || items.isEmpty()) return;
        if (way != 0) {
            int to = at < 0 ? 0 : at + (way == Keys.LEFT ? -1 : way == Keys.RIGHT ? 1 : way == Keys.UP ? -columns : columns);
            if (to >= 0 && to < items.size()) mark(to);
        } else if ((fresh & Keys.A) != 0 && at >= 0) items.get(at).performClick();
        else if ((fresh & Keys.B) != 0) menu();
    }
    private void mark(int to) {
        if (at >= 0 && at < items.size()) items.get(at).setForeground(null);
        at = to;
        if (at < 0) return;
        android.graphics.drawable.GradientDrawable ring = new android.graphics.drawable.GradientDrawable();
        ring.setStroke((int) (3 * d), Color.rgb(255, 200, 40)); ring.setCornerRadius(6 * d);
        Button b = items.get(at);
        b.setForeground(ring);
        b.post(() -> b.requestRectangleOnScreen(new android.graphics.Rect(0, 0, b.getWidth(), b.getHeight())));
    }
    private GridLayout grid(int wide) { GridLayout g = new GridLayout(getContext()); g.setColumnCount(columns = wide); items.clear(); at = -1; return g; }
    private java.io.File video() { return new java.io.File(getContext().getFilesDir(), "kit/port-video.json"); }
    private int resolution() {
        try {
            return new org.json.JSONObject(new String(java.nio.file.Files.readAllBytes(video().toPath()))).getInt("Resolution3D");
        } catch (Exception e) { return kept.getInt("three", 100); }
    }
    void three(int percent) {
        try {
            java.io.File part = new java.io.File(video().getPath() + ".part");
            org.json.JSONObject options = video().exists()
                ? new org.json.JSONObject(new String(java.nio.file.Files.readAllBytes(video().toPath()))) : new org.json.JSONObject();
            java.nio.file.Files.write(part.toPath(), options.put("Resolution3D", percent).toString(2).getBytes());
            if (!part.renameTo(video())) throw new java.io.IOException();
            App.three(three = percent);
        } catch (Exception e) { game.say("Could not save 3D resolution"); }
    }
    private void repeat(boolean rebuild) {
        java.io.File folder = new java.io.File(getContext().getFilesDir(), "game");
        try {
            if (rebuild) new java.io.File(folder, "benchmark-both").createNewFile();
            java.nio.file.Files.deleteIfExists(new java.io.File(folder, "benchmark.json").toPath());
            game.say(rebuild ? "Close and reopen the app to rebuild and test" : "Quit and press PLAY to test graphics");
        } catch (java.io.IOException e) { game.say("Could not schedule the benchmark"); }
    }
    private void more() {
        GridLayout g = grid(3);
        add(g, "Keyboard", () -> game.keyboard());
        if (!level()) add(g, shownInMenus ? "Hide the buttons" : "Show the buttons", () -> { shownInMenus = !shownInMenus; letGo(); });
        key(g, "Change the camera", 'V');
        key(g, "Photo mode", 'P');
        key(g, "Take a picture", 0x71);
        key(g, "Hide the display", 0x70);
        key(g, "Map", 'M');
        if (online()) key(g, "Players list", 0x09);
        if (!debug()) add(g, "Save states, cheats", () -> game.say("Turn on Debug menu first: pause, the wrench, Game. Then save states, changing character and the debug menu are here."));
        else {
            if (!online()) { key(g, "Save state", 0x77); key(g, "Load state", 0x78); key(g, "Change character", 0x73); }
            key(g, "Debug menu", 0x74);
        }
        key(g, "Speed and place", 0x72);
        add(g, "Report a problem", () -> { Game.tap(0x75); game.say("The report waits in the launcher. It stays on this phone."); });
        if (Keys.shake(0, 0)) add(g, shakes ? "Rumble off" : "Rumble on", () -> { kept.edit().putBoolean("shakes", shakes = !shakes).apply(); if (shakes) Keys.shake(180, 200); });
        add(g, "3D resolution: " + three + " %", () -> { three(three == 100 ? 125 : three == 125 ? 150 : three == 150 ? 200 : three == 200 ? 50 : three == 50 ? 75 : 100); game.say("3D resolution " + three + " %" + (three < 100 ? ": less work for the phone" : "")); });
        add(g, "Run benchmark again", () -> repeat(false));
        add(g, "Rebuild and run both tests", () -> repeat(true));
        add(g, "Buttons, stick, camera speed", () -> { letGo(); edit = true; chosen = null; place(); editor(); });
        add(g, "Quit", () -> game.leave());
        open(g, Gravity.CENTER);
    }
    /** The game's own setting; without it the game does not hear these keys. It keeps settings.json up to date itself. */
    private boolean debug() {
        try { return new org.json.JSONObject(new String(java.nio.file.Files.readAllBytes(new java.io.File(getContext().getFilesDir(), "kit/settings.json").toPath()), java.nio.charset.StandardCharsets.UTF_8)).optBoolean("DebugMenu"); }
        catch (java.io.IOException | org.json.JSONException e) { return false; }
    }
    private void key(GridLayout g, String name, int vk) { add(g, name, () -> Game.tap(vk)); }
    private void add(GridLayout g, String name, Runnable what) {
        Button b = new Button(getContext());
        b.setText(name); b.setAllCaps(false);
        b.setOnClickListener(v -> { if (!edit && panel != null) panel.dismiss(); what.run(); });
        GridLayout.LayoutParams l = new GridLayout.LayoutParams();
        l.width = (int) ((edit ? 92 : 170) * d); l.setGravity(Gravity.FILL);
        g.addView(b, l);
        items.add(b);
    }
    private void open(GridLayout g, int where) {
        ScrollView s = new ScrollView(getContext());
        s.setPadding((int) (8 * d), (int) (8 * d), (int) (8 * d), (int) (8 * d));
        s.setBackgroundColor(Color.argb(225, 27, 35, 64));
        s.addView(g);
        if (panel != null) panel.dismiss();
        PopupWindow p = panel = new PopupWindow(s, -2, -2, false);
        p.setOutsideTouchable(!edit);                              // a touch beside it closes it
        p.setOnDismissListener(() -> { if (panel == p) { panel = null; Keys.menu(false); } });
        Keys.menu(true);
        if (padUsed) mark(0);
        p.showAtLocation(this, where, 0, 0);
    }

    // ---- moving the buttons
    private void editor() {
        GridLayout g = grid(5);
        add(g, "Smaller", () -> size(.9f));
        add(g, "Larger", () -> size(1 / .9f));
        add(g, "On / off", () -> { if (chosen != null && chosen.bit != MORE) { chosen.on = !chosen.on; keep(chosen); invalidate(); } });
        add(g, "Fainter", () -> { kept.edit().putInt("alpha", alpha = Math.max(15, alpha - 10)).apply(); game.say(alpha + " %"); });
        add(g, "Clearer", () -> { kept.edit().putInt("alpha", alpha = Math.min(100, alpha + 10)).apply(); game.say(alpha + " %"); });
        add(g, "Camera slower", () -> speed(speed / 1.2f));
        add(g, "Camera faster", () -> speed(speed * 1.2f));
        add(g, fixed ? "Let the stick follow" : "Keep the stick still", () -> { kept.edit().putBoolean("fixed", fixed = !fixed).apply(); game.say(fixed ? "The stick stays where it is" : "The stick comes to your thumb"); editor(); });
        add(g, "As it was", () -> { kept.edit().clear().putBoolean("told", true).apply(); read(); chosen = null; place(); editor(); });
        add(g, "Done", this::done);
        open(g, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
    }
    private void speed(float to) { kept.edit().putFloat("speed", speed = Math.max(.25f, Math.min(3, to))).apply(); game.say("Camera " + Math.round(speed * 100) + " %"); }
    private void size(float by) { if (chosen != null) { chosen.scale = Math.max(.6f, Math.min(2.2f, chosen.scale * by)); keep(chosen); place(); } }
    private void done() { edit = false; chosen = null; if (panel != null) panel.dismiss(); place(); }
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
