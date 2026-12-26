package io.github.mitch030504.sm64ds;

import android.Manifest;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.os.Build;
import android.os.Bundle;
import android.os.FileObserver;
import android.os.SystemClock;
import android.system.ErrnoException;
import android.system.Os;
import android.provider.OpenableColumns;
import android.view.Choreographer;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** Tango's launcher on the screen, and words with a bar as long as there is none. */
public final class Main extends Activity implements Choreographer.FrameCallback {
    private static final int ROM = 1, MOD = 2;
    private Desk desk;
    private LinearLayout words;
    private TextView say;
    private ProgressBar bar;
    private Button choose;
    private boolean shown;
    private String lastSaid = "";
    private int frames;

    private FileObserver downloads;                          // Android stops one that nobody holds
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if ("launcher".equals(getIntent().getAction())) try { Os.setenv("SM64DS_LAUNCHER", "1", true); } catch (ErrnoException e) { }        // res/xml/shortcuts.xml
        App.start(this, false);
        downloads = App.downloads(this, "reports", "application/zip");
        float d = getResources().getDisplayMetrics().density;
        FrameLayout all = new FrameLayout(this);
        all.setBackgroundColor(Color.rgb(0x1B, 0x23, 0x40));
        desk = new Desk(this);
        all.addView(desk);
        words = new LinearLayout(this);
        words.setOrientation(LinearLayout.VERTICAL);
        words.setGravity(Gravity.CENTER);
        say = new TextView(this);
        say.setTextColor(Color.WHITE); say.setTextSize(20); say.setGravity(Gravity.CENTER);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        choose = new Button(this);
        choose.setText("Choose the .nds file");
        choose.setOnClickListener(v -> pick(ROM));
        words.addView(say, new LinearLayout.LayoutParams((int) (520 * d), ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams l = new LinearLayout.LayoutParams((int) (400 * d), ViewGroup.LayoutParams.WRAP_CONTENT);
        l.topMargin = (int) (24 * d);
        words.addView(bar, l);
        LinearLayout.LayoutParams m = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        m.topMargin = (int) (24 * d);
        words.addView(choose, m);
        all.addView(words);
        setContentView(all);
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 0);        // for the note that the game is being built; it is built without, too
    }

    @Override protected void onResume() {
        super.onResume();
        App.whole(this);
        Stay.off(this, Stay.class);
        shown = true;
        Choreographer.getInstance().postFrameCallback(this);
    }
    @Override protected void onPause() {
        shown = false;
        if (busy()) Stay.on(this, Stay.class, "Getting the game ready");
        super.onPause();
    }
    @Override protected void onDestroy() { super.onDestroy(); if (isFinishing()) { Stay.off(this, Stay.class); System.exit(0); } }
    @Override public void onWindowFocusChanged(boolean has) { super.onWindowFocusChanged(has); if (has) App.whole(this); }
    private boolean busy() { return desk.getVisibility() != View.VISIBLE && App.far() > -2; }

    @Override public void doFrame(long t) {
        if (!shown) return;
        Choreographer.getInstance().postFrameCallback(this);
        for (String o; (o = App.order()) != null;) obey(o);
        int p = App.picture(desk.picture);
        if (p == 2) desk.invalidate();
        if (p != 0) desk.steer(t);
        show(desk, p != 0); show(words, p == 0);
        if (p == 0 && frames++ % 10 == 0) {
            int far = App.far();
            String now = App.said();
            if (!now.equals(lastSaid)) say.setText(lastSaid = now);
            show(bar, far >= -1); show(choose, far == -2);
            bar.setIndeterminate(far < 0);
            if (far >= 0) bar.setProgress(far);
        }
        desk.write(p == 0 ? 0 : App.writing());
    }
    private static void show(View v, boolean on) { int to = on ? View.VISIBLE : View.GONE; if (v.getVisibility() != to) v.setVisibility(to); }

    private void obey(String o) {
        if (o.equals("play")) startActivity(new Intent(this, Game.class));
        else if (o.equals("end")) finish();
        else if (o.startsWith("pick")) pick(MOD);
        else if (o.equals("open home")) moveTaskToBack(true);
        else if (o.startsWith("open /")) folder(o.substring(5));
        else if (o.startsWith("open ")) {
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(o.substring(5))));
                Stay.on(this, Stay.class, "Waiting for the browser");                      // the sign-in comes back to the launcher here
            } catch (ActivityNotFoundException e) { Toast.makeText(this, "There is no browser", Toast.LENGTH_LONG).show(); }
        }
    }

    /** A folder of the launcher's, in the Files app (Folder.java). */
    private void folder(String path) {
        int at = path.indexOf("/kit/");
        Uri u = DocumentsContract.buildDocumentUri(Folder.AT, at < 0 ? "." : path.substring(at + 5));
        try { startActivity(new Intent(Intent.ACTION_VIEW).setDataAndType(u, DocumentsContract.Document.MIME_TYPE_DIR).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION)); }
        catch (ActivityNotFoundException | SecurityException e) { Toast.makeText(this, "Android's Files app has these files: choose SM64 DS there", Toast.LENGTH_LONG).show(); }
    }

    // ---- files the player chooses
    private void pick(int what) {
        Uri at = DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Download");
        try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*").putExtra(DocumentsContract.EXTRA_INITIAL_URI, at), what); }
        catch (ActivityNotFoundException e) { Toast.makeText(this, "This Android has no file chooser", Toast.LENGTH_LONG).show(); if (what == MOD) picked(""); }
    }
    @Override protected void onActivityResult(int what, int result, Intent i) {
        super.onActivityResult(what, result, i);
        Uri u = result == RESULT_OK && i != null ? i.getData() : null;
        if (u == null) { if (what == MOD) picked(""); return; }
        choose.setEnabled(false);
        new Thread(() -> {
            String wrong = null;
            try { if (what == ROM) rom(u); else mod(u); } catch (IOException | RuntimeException e) { wrong = e.getMessage() == null ? e.toString() : e.getMessage(); if (what == MOD) picked(""); }
            final String w = wrong;
            runOnUiThread(() -> { choose.setEnabled(true); if (w != null) { lastSaid = ""; Toast.makeText(this, w, Toast.LENGTH_LONG).show(); } });
        }).start();
    }
    private static void copy(InputStream a, File to, int most) throws IOException {
        File part = new File(to.getPath() + ".part");
        try (OutputStream o = new FileOutputStream(part)) {
            byte[] b = new byte[1 << 16];
            long all = 0;
            for (int n; (n = a.read(b)) > 0; o.write(b, 0, n)) if ((all += n) > most) throw new IOException("That file is too large");
        } catch (IOException e) { part.delete(); throw e; }
        if (!part.renameTo(to)) throw new IOException("There is no room for the file");
    }
    /** The dump as it is, or the one in a .zip. */
    private void rom(Uri u) throws IOException {
        File to = new File(getExternalFilesDir(null), "rom.nds"), test = new File(getCacheDir(), "rom");
        try (InputStream raw = getContentResolver().openInputStream(u)) {
            if (raw == null) throw new IOException("The file can't be read");
            BufferedInputStream in = new BufferedInputStream(raw);
            in.mark(4);
            boolean zip = in.read() == 'P' && in.read() == 'K';
            in.reset();
            InputStream from = in;
            if (zip) {
                ZipInputStream z = new ZipInputStream(in);
                ZipEntry e;
                while ((e = z.getNextEntry()) != null && !e.getName().toLowerCase().endsWith(".nds")) { }
                if (e == null) throw new IOException("There is no .nds file in that .zip");
                from = z;
            }
            copy(from, test, 1 << 28);
        }
        byte[] head = new byte[16];
        try (InputStream i = new java.io.FileInputStream(test)) { if (i.read(head) != 16) throw new IOException("That is not a .nds file"); }
        String code = new String(head, 12, 4, StandardCharsets.ISO_8859_1);
        if (!code.equals("ASMP")) {
            test.delete();
            throw new IOException(code.startsWith("ASM") ? "This is the " + (code.equals("ASME") ? "American" : code.equals("ASMJ") ? "Japanese" : code) + " version. Only the European one works." : "That is not Super Mario 64 DS");
        }
        try (InputStream i = new java.io.FileInputStream(test)) { copy(i, to, 1 << 28); }
        test.delete();
    }
    private void mod(Uri u) throws IOException {
        String name = "mod.zip";
        try (android.database.Cursor c = getContentResolver().query(u, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) { if (c != null && c.moveToFirst() && c.getString(0) != null) name = c.getString(0); }
        name = name.replaceAll("[^A-Za-z0-9._ ()-]", "_");
        if (name.startsWith(".")) name = "_" + name;
        File dir = new File(getCacheDir(), "picked");
        File[] old = dir.listFiles();
        if (old != null) for (File f : old) f.delete();
        dir.mkdirs();
        File to = new File(dir, name);
        try (InputStream i = getContentResolver().openInputStream(u)) { if (i == null) throw new IOException("The file can't be read"); copy(i, to, Integer.MAX_VALUE); }
        picked(to.getPath());
    }
    /** For launcher/Screen.cs, which waits for it. */
    private void picked(String path) {
        File run = new File(getFilesDir(), "run"), part = new File(run, "picked.part");
        try (OutputStream o = new FileOutputStream(part)) { o.write(path.getBytes(StandardCharsets.UTF_8)); } catch (IOException e) { return; }
        part.renameTo(new File(run, "picked"));
    }

    // ---- keys and a gamepad
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (desk.getVisibility() == View.VISIBLE && Keys.pad(e)) return true;        // else Android moves between its own buttons with it
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) { if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) back(); return true; }
        int vk = Keys.vk(e.getKeyCode());
        if (vk == 0 || desk.getVisibility() != View.VISIBLE) return super.dispatchKeyEvent(e);
        if (vk >= 0xA0 && vk <= 0xA5) vk = 0x10 + (vk - 0xA0) / 2;
        if (e.getAction() != KeyEvent.ACTION_MULTIPLE) App.event(e.getAction() == KeyEvent.ACTION_DOWN ? 0x100 : 0x101, vk, 0);
        return true;
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) { return desk.getVisibility() == View.VISIBLE && Keys.pad(e) || super.dispatchGenericMotionEvent(e); }
    /** Out of a page or a question as Escape does it; from the first page the app goes to the background. */
    private void back() {
        if (desk.getVisibility() != View.VISIBLE || System.currentTimeMillis() - backed < 1500) { moveTaskToBack(true); return; }
        backed = System.currentTimeMillis();
        desk.key(0x1B);
        Toast.makeText(this, "Back once more leaves the app", Toast.LENGTH_SHORT).show();
    }
    private long backed;

    /** The launcher's picture: one finger is a finger for it, two make it larger and move it. */
    private static final class Desk extends View implements Keys.Typed {
        final Bitmap picture = Bitmap.createBitmap(App.WIDTH, App.HEIGHT, Bitmap.Config.ARGB_8888);
        private final Paint smooth = new Paint(Paint.FILTER_BITMAP_FLAG), ring = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Matrix place = new Matrix(), from = new Matrix();
        private final ScaleGestureDetector pinch;
        private float zoom = 1, x, y, lastX, lastY;          // zoom 1: all of it; x, y: what stands in the middle, in its own pixels
        private boolean two, down;
        private int writing, keyboard;                       // where the launcher's text cursor is (0: nowhere); how much of the screen the keyboard takes
        private long tapped;

        Desk(Context c) {
            super(c);
            ring.setStyle(Paint.Style.STROKE);
            setFocusable(true); setFocusableInTouchMode(true);
            x = App.WIDTH / 2f; y = App.HEIGHT / 2f;
            pinch = new ScaleGestureDetector(c, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
                @Override public boolean onScale(ScaleGestureDetector d) { zoom = Math.max(1, Math.min(4, zoom * d.getScaleFactor())); invalidate(); return true; }
            });
            pinch.setQuickScaleEnabled(false);
        }
        private void fit() {
            float s = Math.min((float) getWidth() / App.WIDTH, (float) getHeight() / App.HEIGHT) * zoom, halfW = getWidth() / 2f / s, halfH = getHeight() / 2f / s;
            float cx = halfW * 2 >= App.WIDTH ? App.WIDTH / 2f : Math.max(halfW, Math.min(App.WIDTH - halfW, x));
            float cy = halfH * 2 >= App.HEIGHT ? App.HEIGHT / 2f : Math.max(halfH, Math.min(App.HEIGHT - halfH, y));
            x = cx; y = cy;
            if (writing > 0 && keyboard > 0) cy = Math.max(cy, writing + keyboard / 2f / s);          // what is written stands in the middle of what the keyboard leaves
            place.setScale(s, s);
            place.postTranslate(getWidth() / 2f - cx * s, getHeight() / 2f - cy * s);
            place.invert(from);
        }
        @Override protected void onDraw(Canvas c) {
            fit(); c.drawBitmap(picture, place, smooth);
            if (!aims) return;
            float[] p = {aimX, aimY};
            place.mapPoints(p);
            float d = getResources().getDisplayMetrics().density, r = (held & Keys.A) != 0 ? 7 * d : 10 * d;
            ring.setColor(Color.BLACK); ring.setStrokeWidth(4 * d); c.drawCircle(p[0], p[1], r, ring);
            ring.setColor(Color.WHITE); ring.setStrokeWidth(2 * d); c.drawCircle(p[0], p[1], r, ring);
        }
        private static int at(float x, float y) { return Math.max(0, Math.min(App.WIDTH - 1, (int) x)) | Math.max(0, Math.min(App.HEIGHT - 1, (int) y)) << 16; }
        private void tell(int what, MotionEvent e) {
            float[] p = {e.getX(), e.getY()};
            from.mapPoints(p);
            App.event(0x240, what << 8, at(p[0], p[1]));
        }

        // ---- a gamepad: Tango's launcher wants a mouse, so it moves a pointer. A taps, B is Escape, the right stick rolls
        private float aimX = App.WIDTH / 2f, aimY = App.HEIGHT / 2f, roll;
        private boolean aims, pressed;
        private int held;
        private long before;
        void steer(long now) {
            float s = Math.min(.05f, (now - before) / 1e9f);
            before = now;
            int b = Keys.held(), fresh = b & ~held;
            boolean change = b != held;
            held = b;
            if (App.asked()) { if (pressed) App.event(0x240, 3 << 8, at(aimX, aimY)); pressed = false; return; }        // the launcher itself waits for a button
            float dx = Keys.lx * Math.abs(Keys.lx) * 1100, dy = -Keys.ly * Math.abs(Keys.ly) * 1100;
            if ((b & (Keys.LEFT | Keys.RIGHT)) != 0) dx = (b & Keys.LEFT) != 0 ? -500 : 500;
            if ((b & (Keys.UP | Keys.DOWN)) != 0) dy = (b & Keys.UP) != 0 ? -500 : 500;
            if (dx != 0 || dy != 0) {
                aims = change = true;
                x = aimX = Math.max(0, Math.min(App.WIDTH - 1, aimX + dx * s)); y = aimY = Math.max(0, Math.min(App.HEIGHT - 1, aimY + dy * s));
                if (pressed) App.event(0x240, 1 << 8, at(aimX, aimY)); else App.event(0x200, 0, at(aimX, aimY));
            }
            if ((fresh & Keys.A) != 0) { aims = pressed = true; App.event(0x240, 0, at(aimX, aimY)); }
            if (pressed && (b & Keys.A) == 0) { pressed = false; App.event(0x240, 2 << 8, at(aimX, aimY)); lifted(aimY, SystemClock.uptimeMillis()); }
            if ((fresh & Keys.B) != 0) key(0x1B);
            roll = Keys.ry == 0 ? 0 : roll + Keys.ry * 12 * s;
            for (; Math.abs(roll) >= 1; roll -= Math.signum(roll)) App.event(0x20A, roll > 0 ? 1 : -1, at(aimX, aimY));
            if (change && aims) invalidate();
        }
        /** The same field tapped once more, after the keyboard was put away. */
        private void lifted(float y, long t) { tapped = t; if (writing > 0 && Math.abs(y - writing) < 40) show(); }
        @Override public boolean onTouchEvent(MotionEvent e) {
            pinch.onTouchEvent(e);
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: two = aims = false; down = true; Keys.here(); tell(0, e); break;
                case MotionEvent.ACTION_POINTER_DOWN: case MotionEvent.ACTION_POINTER_UP:
                    if (down) { tell(3, e); down = false; }
                    two = true; lastX = Float.NaN;
                    break;
                case MotionEvent.ACTION_MOVE:
                    if (down) tell(1, e);
                    else if (two && e.getPointerCount() > 1) {
                        float mx = (e.getX(0) + e.getX(1)) / 2, my = (e.getY(0) + e.getY(1)) / 2, s = place.mapRadius(1);
                        if (!Float.isNaN(lastX)) { x -= (mx - lastX) / s; y -= (my - lastY) / s; invalidate(); }
                        lastX = mx; lastY = my;
                    }
                    break;
                case MotionEvent.ACTION_UP:
                    if (!down) break;
                    tell(2, e); down = false;
                    float[] p = {e.getX(), e.getY()}; from.mapPoints(p);
                    lifted(p[1], e.getEventTime());
                    break;
                case MotionEvent.ACTION_CANCEL: if (down) tell(3, e); down = false; break;
            }
            return true;
        }
        /** A mouse: its wheel. Its buttons come as touches. */
        @Override public boolean onGenericMotionEvent(MotionEvent e) {
            float[] p = {e.getX(), e.getY()};
            from.mapPoints(p);
            int l = Math.max(0, Math.min(App.WIDTH - 1, (int) p[0])) | Math.max(0, Math.min(App.HEIGHT - 1, (int) p[1])) << 16;
            if (e.getActionMasked() == MotionEvent.ACTION_HOVER_MOVE) App.event(0x200, 0, l);
            else if (e.getActionMasked() == MotionEvent.ACTION_SCROLL) App.event(0x20A, e.getAxisValue(MotionEvent.AXIS_VSCROLL) > 0 ? 1 : -1, l);
            else return super.onGenericMotionEvent(e);
            return true;
        }

        // ---- writing
        void write(int at) {
            if (at == writing) return;
            boolean was = writing > 0;
            writing = at;
            invalidate();
            if (was == at > 0) return;
            InputMethodManager m = getContext().getSystemService(InputMethodManager.class);
            m.restartInput(this);                                                                    // a keyboard with keys writes at once
            if (at == 0) m.hideSoftInputFromWindow(getWindowToken(), 0);
            else if (SystemClock.uptimeMillis() - tapped < 1500) show();                            // questions put their cursor somewhere by themselves: no keyboard for that
        }
        private void show() { requestFocus(); getContext().getSystemService(InputMethodManager.class).showSoftInput(this, 0); }
        @Override public WindowInsets onApplyWindowInsets(WindowInsets i) {
            keyboard = Build.VERSION.SDK_INT >= 30 ? i.getInsets(WindowInsets.Type.ime()).bottom : i.getSystemWindowInsetBottom();
            invalidate();
            return i;
        }
        @Override public boolean onCheckIsTextEditor() { return writing > 0; }
        @Override public InputConnection onCreateInputConnection(EditorInfo i) { return writing > 0 ? Keys.typing(this, i, this) : null; }
        @Override public void letter(int c) { App.event(0x102, c, 0); }
        @Override public void key(int vk) { App.event(0x100, vk, 0); App.event(0x101, vk, 0); }
    }
}
