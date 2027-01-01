package io.github.mitch030504.sm64ds;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/** The game's folder "save" as one .zip and back. A backup is first read whole into save.new; only then it changes places with the present one, which stays as save.before. */
final class Saves {
    private static final long MOST = 64L << 20;
    private final File save, fresh, before, swapping;
    private final Rename renamer;
    interface Rename { boolean move(File from, File to); }
    Saves(File kit) { this(kit, File::renameTo); }
    Saves(File kit, Rename renamer) { save = new File(kit, "save"); fresh = new File(kit, "save.new"); before = new File(kit, "save.before"); swapping = new File(kit, "save.swap"); this.renamer = renamer; }

    /** Who this phone is for Tango's server: neither in a backup, which may be given away, nor taken from one. */
    private static boolean own(String name) { return name.equals("account.dat") || name.equals("lobby_install.txt"); }
    boolean recover() {
        if (swapping.exists()) return swap();
        if (!save.exists() && before.isDirectory()) return before.renameTo(save);
        return true;
    }
    boolean empty() { return count(save) == 0; }
    boolean undo() { return before.isDirectory() || swapping.isDirectory(); }
    private static int count(File dir) {
        int n = 0;
        File[] all = dir.listFiles();
        if (all != null) for (File f : all) n += f.isDirectory() ? count(f) : own(f.getName()) ? 0 : 1;
        return n;
    }

    void write(OutputStream to) throws IOException {
        if (!recover()) throw new IOException("Finish Undo before making a backup");
        try (ZipOutputStream z = new ZipOutputStream(to)) { add(z, save, "save/"); }
    }
    private static void add(ZipOutputStream z, File dir, String at) throws IOException {
        File[] all = dir.listFiles();
        if (all != null) for (File f : all) {
            if (f.isDirectory()) add(z, f, at + f.getName() + "/");
            else if (!own(f.getName())) {
                z.putNextEntry(new ZipEntry(at + f.getName()));
                try (InputStream i = new FileInputStream(f)) { copy(i, z, MOST); }
                z.closeEntry();
            }
        }
    }
    static long copy(InputStream i, OutputStream o, long most) throws IOException {
        byte[] b = new byte[1 << 16];
        long all = 0;
        for (int n; (n = i.read(b)) > 0; o.write(b, 0, n)) if ((all += n) > most) throw new IOException("That file is too large");
        return all;
    }

    /** Reads a backup into save.new: how many files. Changes nothing yet. */
    int read(InputStream from) throws IOException {
        if (!recover()) throw new IOException("Finish Undo before restoring");
        away(fresh);
        String root = fresh.getCanonicalPath() + "/";
        int n = 0; long room = MOST;
        try (ZipInputStream z = new ZipInputStream(from)) {
            for (ZipEntry e; (e = z.getNextEntry()) != null;) {
                if (e.isDirectory() || !e.getName().startsWith("save/")) continue;
                File f = new File(fresh, e.getName().substring(5));
                if (!f.getCanonicalPath().startsWith(root)) throw new IOException("That is not a backup of this app");       // a name that leads out
                if (own(f.getName())) continue;
                if (++n > 5000) throw new IOException("That backup is too large");
                f.getParentFile().mkdirs();
                try (OutputStream o = new FileOutputStream(f)) { room -= copy(z, o, room); }
            }
            if (n == 0) throw new IOException("That is not a backup of this app");
        } catch (IOException | RuntimeException e) { away(fresh); throw e; }
        return n;
    }
    /** What read() read takes the place of the saves. */
    boolean put() {
        if (swapping.exists()) return false;
        try {
            for (String s : new String[]{"account.dat", "lobby_install.txt"}) {
                File f = new File(save, s);
                if (f.exists()) try (InputStream i = new FileInputStream(f); OutputStream o = new FileOutputStream(new File(fresh, s))) { copy(i, o, MOST); }
            }
        } catch (IOException e) { away(fresh); return false; }
        away(before);
        if (save.exists() && !save.renameTo(before)) return false;
        if (fresh.renameTo(save)) return true;
        before.renameTo(save);
        return false;
    }
    /** The saves and those from before the last restore change places. An interrupted swap is finished, never cleaned away. */
    boolean swap() {
        /* Disk state is authoritative: a process can die after a rename but before its caller sees the result. */
        if (!swapping.exists()) {
            if (!before.isDirectory() || !save.isDirectory()) return false;
            renamer.move(save, swapping);
            if (!swapping.isDirectory()) return false;
        }
        if (save.exists() && before.exists()) return false;                 // not a state of this swap: leave every generation where it is
        if (!save.exists()) {
            if (!before.isDirectory()) return false;
            renamer.move(before, save);
            if (!save.isDirectory()) return false;
        }
        if (!before.exists()) {
            renamer.move(swapping, before);
            if (!before.isDirectory()) return false;
        }
        return !swapping.exists() && save.isDirectory() && before.isDirectory();
    }
    static void away(File f) {
        File[] in = java.nio.file.Files.isSymbolicLink(f.toPath()) ? null : f.listFiles();
        if (in != null) for (File g : in) away(g);
        f.delete();
    }

    /** java -ea Saves.java FOLDER, in an empty folder of its own (build/test.sh). */
    public static void main(String[] a) throws IOException {
        File kit = new File(a[0]);
        Saves s = new Saves(kit);
        assert s.empty() && !s.undo();
        text(new File(kit, "save/deep/one"), "1"); text(new File(kit, "save/two"), "2"); text(new File(kit, "save/account.dat"), "secret");
        java.io.ByteArrayOutputStream z = new java.io.ByteArrayOutputStream();
        s.write(z);
        assert !new String(z.toByteArray(), java.nio.charset.StandardCharsets.ISO_8859_1).contains("account.dat");
        text(new File(kit, "save/two"), "later");
        assert s.read(new java.io.ByteArrayInputStream(z.toByteArray())) == 2 && text(new File(kit, "save/two")).equals("later");
        assert s.put() && text(new File(kit, "save/two")).equals("2") && text(new File(kit, "save/deep/one")).equals("1") && text(new File(kit, "save/account.dat")).equals("secret");
        assert s.undo() && s.swap() && text(new File(kit, "save/two")).equals("later") && s.swap() && text(new File(kit, "save/two")).equals("2");
        for (String bad : new String[]{"save/../../out", "other/file"}) {
            z.reset();
            try (ZipOutputStream o = new ZipOutputStream(z)) { o.putNextEntry(new ZipEntry(bad)); o.write(1); }
            try { s.read(new java.io.ByteArrayInputStream(z.toByteArray())); assert false : bad; } catch (IOException right) { assert text(new File(kit, "save/two")).equals("2") && !new File(kit, "save.new").exists(); }
        }
        File faults = new File(kit, "faults");
        for (int fail : new int[]{1, 2, 3}) {
            File k = new File(faults, "rename" + fail);
            text(new File(k, "save/value"), "current"); text(new File(k, "save.before/value"), "previous");
            int[] calls = {0};
            Saves interrupted = new Saves(k, (from, to) -> { if (++calls[0] == fail) return false; return from.renameTo(to); });
            assert !interrupted.swap() && interrupted.undo();
            both(k, "current", "previous");
            if (fail > 1) { assert !new Saves(k).put(); both(k, "current", "previous"); }
            assert new Saves(k).swap();
            assert text(new File(k, "save/value")).equals("previous") && text(new File(k, "save.before/value")).equals("current") && !new File(k, "save.swap").exists();
        }
        for (int fail : new int[]{1, 2, 3}) {
            File k = new File(faults, "crash" + fail);
            text(new File(k, "save/value"), "current"); text(new File(k, "save.before/value"), "previous");
            int[] calls = {0};
            Saves interrupted = new Saves(k, (from, to) -> {
                if (++calls[0] != fail) return from.renameTo(to);
                if (!from.renameTo(to)) throw new AssertionError("rename " + fail);
                throw new Crash();
            });
            try { interrupted.swap(); assert false : "crash " + fail; } catch (Crash expected) { }
            both(k, "current", "previous");
            assert new Saves(k).recover();
            assert text(new File(k, "save/value")).equals("previous") && text(new File(k, "save.before/value")).equals("current");
        }
        System.out.println("saves: ok");
    }
    private static void both(File kit, String current, String previous) throws IOException {
        int now = 0, old = 0;
        for (String name : new String[]{"save", "save.before", "save.swap", "save.new"}) {
            File f = new File(kit, name + "/value");
            if (!f.exists()) continue;
            String value = text(f);
            if (value.equals(current)) ++now; else if (value.equals(previous)) ++old; else throw new AssertionError(value);
        }
        assert now == 1 && old == 1;
    }
    private static final class Crash extends RuntimeException { }
    private static void text(File f, String s) throws IOException { f.getParentFile().mkdirs(); try (OutputStream o = new FileOutputStream(f)) { o.write(s.getBytes()); } }
    private static String text(File f) throws IOException { return new String(java.nio.file.Files.readAllBytes(f.toPath())); }
}
