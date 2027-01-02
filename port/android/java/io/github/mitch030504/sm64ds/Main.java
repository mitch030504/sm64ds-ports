package io.github.mitch030504.sm64ds;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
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
import android.provider.Settings;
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
    private static final int ROM = 1, MOD = 2, KEEP = 3, BACK = 4, DRIVER = 5, ALLOW = 6;
    private Desk desk;
    private LinearLayout words;
    private TextView say;
    private ProgressBar bar;
    private Button choose, menu, build;
    private LinearLayout failed;
    private boolean shown;
    private String lastSaid = "";
    private final int[] progress = new int[1];
    private int frames;

    private FileObserver downloads;                          // Android stops one that nobody holds
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if ("launcher".equals(getIntent().getAction())) try { Os.setenv("SM64DS_LAUNCHER", "1", true); } catch (ErrnoException e) { }        // res/xml/shortcuts.xml
        if (!saves().recover()) {
            new AlertDialog.Builder(this).setMessage("Save recovery could not finish. Check free space and reopen the app. Your saves have been kept.").setPositiveButton("Close", (x, k) -> finish()).setCancelable(false).show();
            return;
        }
        drives = new Drives(this);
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
        failed = new LinearLayout(this);
        failed.setGravity(Gravity.CENTER);
        for (int k = 0; k < 2; k++) {
            Button b2 = new Button(this);
            b2.setText(k == 0 ? "Try again" : "What went wrong");
            b2.setOnClickListener(k == 0 ? v -> App.retry() : v -> log());
            failed.addView(b2);
        }
        words.addView(failed, m);
        build = new Button(this);
        build.setOnClickListener(v -> where(() -> { }));
        words.addView(build, m);
        all.addView(words);
        menu = new Button(this, null, android.R.attr.borderlessButtonStyle);
        menu.setText("\u2261"); menu.setTextSize(26); menu.setTextColor(Color.WHITE); menu.setContentDescription("Saves, graphics driver and log");
        menu.setOnClickListener(v -> menu());
        all.addView(menu, new FrameLayout.LayoutParams((int) (56 * d), (int) (56 * d)));
        setContentView(all);
        if (drives.news(drives.find())) where(() -> App.start(this, false)); else App.start(this, false);        // the download begins there
        Keys.hold = () -> { if (desk.getVisibility() == View.VISIBLE) { menu(); View list = open.getListView(); list.post(list::requestFocusFromTouch); } };       // else the first press only wakes the list
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 0);        // for the note that the game is being built; it is built without, too
    }

    @Override protected void onResume() {
        super.onResume();
        if (desk == null) return;
        App.whole(this);
        Stay.off(this, Stay.class);
        shown = true;
        Choreographer.getInstance().postFrameCallback(this);
    }
    @Override protected void onPause() {
        shown = false;
        Choreographer.getInstance().removeFrameCallback(this);
        if (desk != null && busy()) Stay.on(this, Stay.class, "Getting the game ready");
        super.onPause();
    }
    @Override protected void onDestroy() { super.onDestroy(); if (isFinishing()) { stopService(new Intent(this, Stay.class)); System.exit(0); } }
    @Override public void onWindowFocusChanged(boolean has) { super.onWindowFocusChanged(has); if (has) App.whole(this); }
    private boolean busy() {
        if (desk.getVisibility() == View.VISIBLE || then != null) return false;
        App.said(progress);
        return progress[0] > -2;
    }

    @Override public void doFrame(long t) {
        if (!shown) return;
        Choreographer.getInstance().postFrameCallback(this);
        for (String o; (o = App.order()) != null;) obey(o);
        int p = App.picture(desk.picture);
        if (p == 2) desk.invalidate();
        if (p != 0) desk.steer(t);
        show(desk, p != 0); show(words, p == 0); place();
        if (p == 0 && frames++ % 10 == 0) {
            String now = App.said(progress);
            int far = progress[0];
            if (!now.equals(lastSaid)) say.setText(lastSaid = now);
            show(bar, far >= -1); show(choose, far == -2); show(failed, far == -3);
            if (far > -2) show(build, false);
            else if (frames % 120 == 1 || build.getVisibility() != View.VISIBLE) {                // a drive may come and go
                java.util.List<Drives.Drive> found = drives.find();
                show(build, !found.isEmpty()); build.setText(buildOn(found));
                if (then == null && drives.news(found)) where(() -> { });
            }
            bar.setIndeterminate(far < 0);
            if (far >= 0) bar.setProgress(far);
        }
        desk.write(p == 0 ? 0 : App.writing());
    }
    private static void show(View v, boolean on) { int to = on ? View.VISIBLE : View.GONE; if (v.getVisibility() != to) v.setVisibility(to); }

    private void obey(String o) {
        if (o.equals("play")) startActivity(new Intent(this, Game.class));
        else if (o.equals("end")) finish();
        else if (o.startsWith("pick ")) { picker = o.substring(5); pick(MOD); }
        else if (o.equals("open update")) startActivity(new Intent(this, Install.class));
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

    // ---- the app's own menu: beside the launcher's picture where there is room, else at the bottom of its first page
    private void place() {
        int w = desk.getWidth(), h = desk.getHeight(), s = menu.getWidth();
        boolean beside = (w - h * App.WIDTH / App.HEIGHT) / 2 >= s;
        menu.setX(beside ? Math.max(0, (w - h * App.WIDTH / App.HEIGHT) / 2 - s) : (w - s) / 2f); menu.setY(beside ? 0 : h - s);
        show(menu, desk.getVisibility() == View.VISIBLE && s >= 0 && (beside || App.home()));
    }
    private AlertDialog open;
    private void menu() {
        if (open != null && open.isShowing()) return;
        boolean undo = saves().undo();
        java.util.List<String> all = new java.util.ArrayList<>(java.util.Arrays.asList("Back up the saves", "Restore saves", "Undo the last restore", "Second screen: " + (Second.usual(this, Second.OFF) ? "on" : "off"), "Lives and stars: " + (Second.usual(this, Second.UP) ? "lower" : "upper") + " screen", buildOn(drives.find()), "Graphics driver", "Log"));
        if (drives.find().isEmpty()) all.removeIf(s -> s.startsWith("Build on"));
        if (!undo) all.remove(2);
        if (Second.find(this) == null) all.removeIf(s -> s.startsWith("Second"));
        if (Second.find(this) == null || !Second.usual(this, Second.OFF)) all.removeIf(s -> s.startsWith("Lives"));
        String[] names = all.toArray(new String[0]);
        open = new AlertDialog.Builder(this).setItems(names, (x, k) -> {
            if (k == names.length - 1) log();
            else if (k > 0 && new File(getFilesDir(), "run/out").exists()) toast("Quit the game first");
            else if (k == names.length - 2) driver();
            else if (names[k].startsWith("Build on")) where(() -> { });
            else if (names[k].startsWith("Second")) toast(!Second.usual(this, Second.OFF, !Second.usual(this, Second.OFF)) ? "That did not work; nothing was changed" : Second.usual(this, Second.OFF) ? "The DS's lower screen is on the second one" : "The game uses this screen only");
            else if (names[k].startsWith("Lives")) toast(!Second.usual(this, Second.UP, !Second.usual(this, Second.UP)) ? "That did not work; nothing was changed" : Second.usual(this, Second.UP) ? "Lives and stars are on the lower screen, as on the DS" : "Lives and stars are on the upper screen");
            else if (k == 0) {
                if (saves().empty()) { toast("There are no saves yet"); return; }
                ask(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("application/zip").putExtra(Intent.EXTRA_TITLE, "SM64DS-saves-" + java.time.LocalDate.now() + ".zip"), KEEP);
            } else if (k == 1) zip(BACK);
            else toast(saves().swap() ? "The saves from before are back" : "The swap did not finish. Both save generations are kept; choose Undo again to finish it");
        }).show();
    }
    // ---- where the game is built: Drives.java
    private Drives drives;
    private Runnable then;                                   // what waits for the answer
    private String wanted;                                   // the USB drive that waits for the permission
    private String buildOn(java.util.List<Drives.Drive> found) { Drives.Drive d = drives.chosen(found); return "Build on: " + (d == null ? "this phone" : d.name); }
    private void where(Runnable next) {
        then = next;
        java.util.List<Drives.Drive> found = drives.find();
        String[] names = new String[found.size() + 1];
        names[0] = drives.phone();
        for (int k = 1; k < names.length; k++) names[k] = drives.line(found.get(k - 1));
        new AlertDialog.Builder(this).setTitle("Where should the game be built?").setSingleChoiceItems(names, found.indexOf(drives.chosen(found)) + 1, (x, k) -> { x.dismiss(); build(k == 0 ? null : found.get(k - 1), found); })
            .setOnCancelListener(x -> { try { drives.asked(found); } catch (IOException e) { toast(e.getMessage()); } answered(); }).show();
    }
    private void answered() { Runnable now = then; then = null; if (now != null) now.run(); }
    private void build(Drives.Drive d, java.util.List<Drives.Drive> found) {
        if (d != null && !d.allowed()) {
            wanted = d.id;
            toast("Android asks for this permission before an app may use a USB drive");
            try { startActivityForResult(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())), ALLOW); }
            catch (ActivityNotFoundException e) { toast("This Android has no page for that permission"); where(then); }
            return;
        }
        try { drives.use(d, found); } catch (IOException e) { toast(e.getMessage()); where(then); return; }
        if (d != null && d.late()) {                         // the choice is kept: on with it in a new process
            startActivity(new Intent(this, Main.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
            System.exit(0);
        }
        if (d != null) toast("Leave the drive in until the game is built. The finished game and your saves stay on this phone.");
        answered();
    }
    private void allowed() {
        java.util.List<Drives.Drive> found = drives.find();
        for (Drives.Drive d : found) if (d.id.equals(wanted) && d.allowed()) { build(d, found); return; }
        toast("Without that permission the app can't use the USB drive");
        where(then);
    }
    private void zip(int what) { ask(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*").putExtra(Intent.EXTRA_MIME_TYPES, new String[]{"application/zip", "application/x-zip-compressed", "application/octet-stream"}), what); }
    private void ask(Intent i, int what) { try { startActivityForResult(i, what); } catch (ActivityNotFoundException e) { toast("This Android has no file chooser"); } }
    private Saves saves() { return new Saves(new File(getFilesDir(), "kit")); }
    private void toast(String s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); }
    /** The end of what the build, the launcher and the game wrote. */
    private void log() {
        StringBuilder s = new StringBuilder();
        for (String n : new String[]{"translate.log", "launcher.log", "run.log"}) {
            try (java.io.RandomAccessFile f = new java.io.RandomAccessFile(new File(getExternalFilesDir(null), n), "r")) {
                byte[] b = new byte[(int) Math.min(f.length(), 12000)];
                f.seek(f.length() - b.length); f.readFully(b);
                s.append("==== ").append(n).append('\n').append(new String(b, StandardCharsets.UTF_8)).append('\n');
            } catch (IOException e) { /* not written yet */ }
        }
        TextView t = new TextView(this);
        t.setText(s); t.setTextSize(11); t.setTypeface(android.graphics.Typeface.MONOSPACE); t.setTextIsSelectable(true);
        int p = (int) (12 * getResources().getDisplayMetrics().density); t.setPadding(p, p, p, p);
        android.widget.ScrollView v = new android.widget.ScrollView(this);
        v.addView(t);
        new AlertDialog.Builder(this).setView(v).setPositiveButton("Close", null).setNeutralButton("Save to Downloads", (x, k) -> {
            File f = new File(getCacheDir(), "log.txt");
            try (OutputStream o = new FileOutputStream(f)) { o.write(s.toString().getBytes(StandardCharsets.UTF_8)); } catch (IOException e) { toast("There is no room for the file"); return; }
            toast(App.give(this, f, "SM64DS-log.txt", "text/plain") ? "SM64DS-log.txt is in Downloads" : "The log could not be saved");
            f.delete();
        }).show();
    }
    private void keep(Uri u) throws IOException {
        try (OutputStream o = getContentResolver().openOutputStream(u, "wt")) { if (o == null) throw new IOException("The file can't be written"); saves().write(o); }
        catch (IOException e) { try { DocumentsContract.deleteDocument(getContentResolver(), u); } catch (IOException | RuntimeException no) { /* half a file stays */ } throw e; }
        runOnUiThread(() -> toast("The saves are backed up"));
    }
    private void restore(Uri u) throws IOException {
        int n;
        try (InputStream i = getContentResolver().openInputStream(u)) { if (i == null) throw new IOException("The file can't be read"); n = saves().read(i); }
        runOnUiThread(() -> new AlertDialog.Builder(this).setMessage("Replace the saves on this phone by the " + n + " files of the backup? You can undo it in this menu.").setNegativeButton("Cancel", null)
            .setPositiveButton("Replace", (x, k) -> toast(saves().put() ? "The saves are restored" : "That did not work; nothing was changed")).show());
    }

    /** Another Vulkan driver than the phone's own: Driver.java, native/driver.c. */
    private void driver() {
        Driver d = new Driver(getFilesDir());
        String name = d.name();
        String not = !new File(getApplicationInfo().nativeLibraryDir, "libadrenotools.so").exists() ? "The phone's own is used: others only work on a 64-bit ARM processor." : null;
        AlertDialog.Builder b = new AlertDialog.Builder(this).setTitle("Graphics driver").setNeutralButton("Close", null);
        if (not != null) b.setMessage(not);
        else {
            b.setPositiveButton("Choose a .zip", (x, k) -> zip(DRIVER));
            if (name == null) b.setMessage("The phone's own is used, and that is best on most phones. If the picture is wrong with it, you can choose another one made for this phone's graphics chip: a .zip as other emulators take it (Mesa Turnip for Adreno, PanVK for Mali). If it shows no picture, the phone's own comes back at the next start.");
            else b.setSingleChoiceItems(new String[]{"The phone's own", name}, d.on() ? 1 : 0, (x, k) -> {
                try { d.use(k == 1); toast("From the game's next start on: " + (k == 1 ? name : "the phone's own")); } catch (IOException e) { toast(e.getMessage()); }
                x.dismiss();
            });
        }
        if (name != null) b.setNegativeButton("Remove", (x, k) -> { try { d.remove(); toast("The phone's own driver is used"); } catch (IOException e) { toast(e.getMessage()); } });
        b.show();
    }
    private void driver(Uri u) throws IOException {
        Driver d = new Driver(getFilesDir());
        try (InputStream i = getContentResolver().openInputStream(u)) { if (i == null) throw new IOException("The file can't be read"); d.read(i, Build.VERSION.SDK_INT); }
        String name = d.name();
        runOnUiThread(() -> toast("From the game's next start on: " + name));
    }

    // ---- files the player chooses
    private String picker = "";
    private void pick(int what) {
        Uri at = DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Download");
        try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*").putExtra(DocumentsContract.EXTRA_INITIAL_URI, at), what); }
        catch (ActivityNotFoundException e) { Toast.makeText(this, "This Android has no file chooser", Toast.LENGTH_LONG).show(); if (what == MOD) picked(""); }
    }
    @Override protected void onActivityResult(int what, int result, Intent i) {
        super.onActivityResult(what, result, i);
        if (what == ALLOW) { if (then != null) allowed(); return; }            // null: Android started the app anew, and it asks again
        Uri u = result == RESULT_OK && i != null ? i.getData() : null;
        if (u == null) { if (what == MOD) picked(""); return; }
        choose.setEnabled(false);
        new Thread(() -> {
            String wrong = null;
            try { if (what == ROM) rom(u); else if (what == KEEP) keep(u); else if (what == BACK) restore(u); else if (what == DRIVER) driver(u); else mod(u); } catch (IOException | RuntimeException e) { wrong = e.getMessage() == null ? e.toString() : e.getMessage(); if (what == MOD) picked(""); }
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
        try (OutputStream o = new FileOutputStream(part)) { o.write((picker + "\n" + path).getBytes(StandardCharsets.UTF_8)); } catch (IOException e) { return; }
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
        if (desk.getVisibility() != View.VISIBLE || App.home()) moveTaskToBack(true); else desk.key(0x1B);
    }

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
            setFocusable(true); setFocusableInTouchMode(true); setDefaultFocusHighlightEnabled(false);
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
            float d = getResources().getDisplayMetrics().density;
            if (boxed) {
                float w = place.mapRadius(box[2] / 2f) + 3 * d, h = place.mapRadius(box[3] / 2f) + 3 * d;
                ring.setColor(Color.BLACK); ring.setStrokeWidth(5 * d); c.drawRoundRect(p[0] - w, p[1] - h, p[0] + w, p[1] + h, 6 * d, 6 * d, ring);
                ring.setColor(Color.rgb(255, 200, 40)); ring.setStrokeWidth(3 * d); c.drawRoundRect(p[0] - w, p[1] - h, p[0] + w, p[1] + h, 6 * d, 6 * d, ring);
                return;
            }
            float r = (held & Keys.A) != 0 ? 7 * d : 10 * d;
            ring.setColor(Color.BLACK); ring.setStrokeWidth(4 * d); c.drawCircle(p[0], p[1], r, ring);
            ring.setColor(Color.WHITE); ring.setStrokeWidth(2 * d); c.drawCircle(p[0], p[1], r, ring);
        }
        private static int at(float x, float y) { return Math.max(0, Math.min(App.WIDTH - 1, (int) x)) | Math.max(0, Math.min(App.HEIGHT - 1, (int) y)) << 16; }
        private void tell(int what, MotionEvent e) {
            float[] p = {e.getX(), e.getY()};
            from.mapPoints(p);
            App.event(0x240, what << 8, at(p[0], p[1]));
        }

        // ---- a gamepad: Tango's launcher wants a mouse, so the d-pad goes from button to button (Screen.cs, Go) and the left stick moves a pointer. A taps, B is Escape, the right stick rolls
        private float aimX = App.WIDTH / 2f, aimY = App.HEIGHT / 2f, roll;
        private boolean aims, pressed, boxed;                 // boxed: the d-pad stands on a button
        private final int[] box = new int[5]; private int answers = -1;
        private final Keys.Steps steps = new Keys.Steps();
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
            int way = steps.step(Integer.lowestOneBit(b & (Keys.LEFT | Keys.RIGHT | Keys.UP | Keys.DOWN)), SystemClock.uptimeMillis());
            if (way != 0 && !pressed) App.event(0x300, way == Keys.LEFT ? 0 : way == Keys.UP ? 1 : way == Keys.RIGHT ? 2 : 3, at(aimX, aimY));
            int n = App.aim(box);
            if (n != answers) {
                if (answers >= 0) { aims = boxed = change = true; x = aimX = box[0]; y = aimY = box[1]; }
                answers = n;
            }
            if (dx != 0 || dy != 0) {
                aims = change = true; boxed = false;
                x = aimX = Math.max(0, Math.min(App.WIDTH - 1, aimX + dx * s)); y = aimY = Math.max(0, Math.min(App.HEIGHT - 1, aimY + dy * s));
                if (pressed) App.event(0x240, 1 << 8, at(aimX, aimY)); else App.event(0x200, 0, at(aimX, aimY));
            }
            if ((fresh & Keys.A) != 0 && !(boxed && box[4] == 1)) { aims = pressed = true; App.event(0x240, 0, at(aimX, aimY)); }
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
                case MotionEvent.ACTION_DOWN: two = aims = boxed = false; down = true; Keys.here(); tell(0, e); break;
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
