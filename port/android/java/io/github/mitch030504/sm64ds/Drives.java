package io.github.mitch030504.sm64ds;

import android.content.Context;
import android.os.Build;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.text.format.Formatter;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;

/** SD cards and USB drives on which the game can be built: the download, the translated game and its pieces. The finished game is on the phone: Android runs nothing from such a drive.
    build.place: the chosen folder (empty: the phone), which native/app.c reads, and then the drives the player was asked about. */
final class Drives {
    /** usb: Android shows it only to an app that may manage all files. */
    static final class Drive {
        final String id, name; final File folder; final boolean usb;
        Drive(String id, String name, File folder, boolean usb) { this.id = id; this.name = name; this.folder = folder; this.usb = usb; }
        boolean allowed() { return !usb || manager(); }
        /** Allowed since this process began: Android lets only a new one in. */
        boolean late() { return usb && manager() && !EARLY; }
    }
    private static boolean manager() { return Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager(); }
    private static final boolean EARLY = manager();
    private final Context on;
    private final File place;
    Drives(Context c) { on = c; place = new File(c.getFilesDir(), "build.place"); }

    List<Drive> find() {
        StorageManager all = on.getSystemService(StorageManager.class);
        List<Drive> found = new ArrayList<>();
        Set<String> cards = new LinkedHashSet<>();
        File[] own = on.getExternalFilesDirs(null);
        for (int k = 1; k < own.length; k++) {
            StorageVolume v = own[k] == null ? null : all.getStorageVolume(own[k]);
            if (v == null || !there(v)) continue;
            cards.add(id(v));
            found.add(new Drive(id(v), v.getDescription(on), new File(own[k], "build"), false));
        }
        if (Build.VERSION.SDK_INT >= 30) for (StorageVolume v : all.getStorageVolumes())
            if (there(v) && v.getDirectory() != null && !cards.contains(id(v))) found.add(new Drive(id(v), v.getDescription(on), new File(v.getDirectory(), "sm64ds-build"), true));
        return found;
    }
    private static boolean there(StorageVolume v) { return !v.isPrimary() && v.isRemovable() && Environment.MEDIA_MOUNTED.equals(v.getState()); }
    private static String id(StorageVolume v) { return v.getUuid() != null ? v.getUuid() : String.valueOf(v); }

    private List<String> lines() { try { return Files.readAllLines(place.toPath()); } catch (IOException e) { return new ArrayList<>(); } }
    /** The chosen drive, or null: the phone, also as long as the drive is not there or cannot be written. */
    Drive chosen(List<Drive> found) {
        List<String> l = lines();
        for (Drive d : found) if (!l.isEmpty() && d.folder.getPath().equals(l.get(0)) && d.folder.canWrite()) return d;
        return null;
    }
    /** Is there one the player was not asked about? */
    boolean news(List<Drive> found) {
        List<String> l = lines();
        for (Drive d : found) if (l.lastIndexOf(d.id) < 1) return true;
        return false;
    }
    /** All of them were asked about, and the choice stays. */
    void asked(List<Drive> found) throws IOException { List<String> l = lines(); write(l.isEmpty() ? "" : l.get(0), found); }
    void use(Drive d, List<Drive> found) throws IOException {
        List<String> l = lines();
        String was = l.isEmpty() ? "" : l.get(0), now = d == null ? "" : d.folder.getPath();
        if (d != null && !d.late()) {
            File test = new File(d.folder, ".try");
            d.folder.mkdirs();
            try { test.createNewFile(); } catch (IOException e) { /* the next line */ }
            if (!test.delete()) throw new IOException("The app can't write on that drive");
        }
        write(now, found);
        if (!was.isEmpty() && !was.equals(now)) clean(new File(was));
    }
    private void write(String folder, List<Drive> found) throws IOException {
        Set<String> ids = new LinkedHashSet<>();
        List<String> l = lines();
        if (l.size() > 1) ids.addAll(l.subList(1, l.size()));
        for (Drive d : found) ids.add(d.id);
        File part = new File(place.getPath() + ".new");
        Files.write(part.toPath(), (folder + "\n" + String.join("\n", ids) + "\n").getBytes(StandardCharsets.UTF_8));
        if (!part.renameTo(place)) throw new IOException("There is no room for the file");
    }
    /** What an unfinished download or build left there, and nothing else. */
    private static void clean(File folder) {
        for (String n : new String[]{"game.part/obj", "game.part"}) {
            File[] in = new File(folder, n).listFiles();
            if (in != null) for (File f : in) f.delete();
            new File(folder, n).delete();
        }
        for (String n : new String[]{"kit.zip", "kit.zip.part", "kit.zip.sha256", "kit.zip.sha256.part"}) new File(folder, n).delete();
        folder.delete();
    }

    String phone() { return "This phone" + free(on.getFilesDir()); }
    String line(Drive d) { return d.name + (d.allowed() ? free(d.folder.getParentFile()) : ""); }
    private String free(File f) { long n = f.getUsableSpace(); return n > 0 ? " (" + Formatter.formatShortFileSize(on, n) + " free)" : ""; }
}
