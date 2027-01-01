package io.github.mitch030504.sm64ds;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.Point;
import android.net.Uri;
import android.os.Build;
import android.os.FileObserver;
import android.provider.MediaStore;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;
import android.view.Display;
import android.view.Surface;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** The app's other half, native/app.c, and what both activities do alike. */
final class App {
    static { System.loadLibrary("main"); }
    static native void begin(AssetManager assets, String outside, String inside, String programs, int width, int height, int hz, boolean game);
    /** What Java has to do next, or null: "open ADDRESS", "pick mod", "play", "back", "end". */
    static native String order();
    /** The status text; to[0] receives 0 to 100, -1 nobody knows, -2 the ROM is asked for, -3 it failed. */
    static native String said(int[] to);
    /** 0 the launcher is not there yet, 1 as before, 2 a new picture is in the bitmap. */
    static native int picture(Bitmap b);
    /** Something is to be written in the launcher, so far down in its picture; 0 not. */
    static native boolean home();
    static native int writing();
    /** Where the launcher's d-pad is: middle x, y, width, height, and 1 on a slider. The answer goes up with every step. */
    static native int aim(int[] to);
    /** Once more, after it failed. */
    static native void retry();
    static native void event(int message, int w, int l);
    /** from: 0 the controls on the screen, 1 a gamepad. Buttons as XInput has them, +y up. */
    static native void pad(int from, boolean on, int buttons, float lt, float rt, float lx, float ly, float rx, float ry);
    /** The launcher itself is waiting for a gamepad's button. */
    static native boolean asked();
    static native void surface(Surface s, int width, int height);
    static native void press(int key, boolean down);
    /** The DS's lower screen, on a device with two: Second.java. x, y: 0 to 1 across it. */
    static native void secondSurface(Surface s, int width, int height);
    static native void second(float x, float y, boolean down);
    static native void letter(int c);
    static native void mouse(int x, int y, int button, boolean down);
    static native void mouseBy(int x, int y);
    static native void wheel(int steps);
    /** The 3D this sharp, in percent of the screen each way. */
    static native void three(int percent);
    static native void away(boolean on);
    static native void quit();
    /** The answer to the order "paste". */
    static native void pasted(String text);
    /** native/touch.h: 1 a level, 2 a menu to tap in, 4 something is to be written, 8 others play along, 16 the game holds the pointer. */
    static native int state();

    static final int WIDTH = 1440, HEIGHT = 1080;           // native/link.h

    static void start(Activity a, boolean game) {
        a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        WindowManager.LayoutParams l = a.getWindow().getAttributes();
        l.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30 ? 3 : 1;          // the picture goes under the camera's hole; the controls keep away from it
        a.getWindow().setAttributes(l);
        Point p = new Point();
        a.getWindowManager().getDefaultDisplay().getRealSize(p);
        float hz = 0;
        for (Display.Mode m : a.getWindowManager().getDefaultDisplay().getSupportedModes()) hz = Math.max(hz, m.getRefreshRate());
        try { Os.setenv("SM64DS_OURS", a.getPackageManager().getPackageInfo(a.getPackageName(), 0).versionName + " SM64DS-android.apk", true); }        // the launcher looks for a newer one: NewRelease.cs
        catch (ErrnoException | PackageManager.NameNotFoundException e) { Log.e("sm64ds", "version", e); }
        begin(a.getAssets(), String.valueOf(a.getExternalFilesDir(null)), a.getFilesDir().getPath(), a.getApplicationInfo().nativeLibraryDir, p.x, p.y, Math.round(hz), game);
    }

    /** What the game or the launcher writes for the player (screenshots, F6 reports) goes to the phone's Downloads, where files of this app can be found. Keep what it returns. */
    static FileObserver downloads(Activity a, String folder, String type) {
        File dir = new File(a.getExternalFilesDir(null), folder);
        dir.mkdirs();
        FileObserver o = new FileObserver(dir.getPath(), FileObserver.CLOSE_WRITE | FileObserver.MOVED_TO) {
            @Override public void onEvent(int what, String name) {
                if (name == null) return;
                File f = new File(dir, name);
                if (give(a, f, name, type)) f.delete();                                   // else it stays where it was written
            }
        };
        o.startWatching();
        return o;
    }
    /** A copy of the file in the phone's Downloads. */
    static boolean give(Activity a, File f, String name, String type) {
        ContentResolver r = a.getContentResolver();
        ContentValues v = new ContentValues();
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, name); v.put(MediaStore.MediaColumns.MIME_TYPE, type); v.put(MediaStore.MediaColumns.IS_PENDING, 1);
        Uri u = f.length() > 0 ? r.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v) : null;
        if (u == null) return false;
        try (InputStream in = new FileInputStream(f); OutputStream out = r.openOutputStream(u)) {
            byte[] b = new byte[1 << 16];
            for (int n; (n = in.read(b)) > 0;) out.write(b, 0, n);
        } catch (IOException e) { r.delete(u, null, null); return false; }
        v.clear(); v.put(MediaStore.MediaColumns.IS_PENDING, 0);
        r.update(u, v, null, null);
        return true;
    }

    /** Nothing of Android's own over the picture, until somebody swipes from the edge. */
    @SuppressWarnings("deprecation")
    static void whole(Activity a) {
        View v = a.getWindow().getDecorView();
        if (Build.VERSION.SDK_INT >= 30) {
            a.getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController c = v.getWindowInsetsController();
            if (c == null) return;
            c.hide(WindowInsets.Type.systemBars());
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        } else v.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }
}
