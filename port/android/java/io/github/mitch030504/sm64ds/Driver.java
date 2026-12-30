package io.github.mitch030504.sm64ds;

import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipInputStream;
import org.json.JSONException;
import org.json.JSONObject;

/** A Vulkan driver the player chose instead of the phone's own: a .zip as other emulators take it (libadrenotools' ADPKG.md), a meta.json with the library beside it. native/driver.c loads it, says what the files are for, and switches it off when it shows nothing. */
final class Driver {
    private static final long MOST = 256L << 20;
    private final File dir, fresh, on, trying;
    Driver(File in) { dir = new File(in, "driver"); fresh = new File(in, "driver.new"); on = new File(in, "driver.on"); trying = new File(in, "driver.trying"); }

    /** What the installed one is called, or null. */
    String name() { try { return name(meta(dir)); } catch (IOException e) { return null; } }
    boolean on() { return on.exists(); }
    /** From the game's next start on. */
    void use(boolean yes) throws IOException {
        if (on.exists() && !on.delete()) throw new IOException("The setting could not be changed");
        if (!yes) return;
        JSONObject m = meta(dir);
        File part = new File(on.getPath() + ".part");
        try (OutputStream o = new FileOutputStream(part)) { o.write((library(m) + "\n" + name(m) + "\n").getBytes(StandardCharsets.UTF_8)); }
        trying.delete();
        if (!part.renameTo(on)) throw new IOException("The setting could not be changed");
    }
    void remove() throws IOException { use(false); Saves.away(dir); trying.delete(); }

    /** The package takes the place of the one before and is used. When it is none, nothing changes. */
    void read(InputStream from, int api) throws IOException {
        Saves.away(fresh);
        String root = fresh.getCanonicalPath() + "/";
        try (ZipInputStream z = new ZipInputStream(from)) {
            int n = 0; long room = MOST;
            for (ZipEntry e; (e = z.getNextEntry()) != null;) {
                if (++n > 1000) throw new IOException("That package is too large");
                File f = new File(fresh, e.getName());
                if (!(f.getCanonicalPath() + "/").startsWith(root)) throw new IOException("That package is not safe: it has a file that wants to be elsewhere");
                if (e.isDirectory()) continue;
                f.getParentFile().mkdirs();
                try (OutputStream o = new FileOutputStream(f)) { room -= Saves.copy(z, o, room); }
            }
            JSONObject m = meta(fresh);
            if (m.optInt("minApi") > api) throw new IOException("That driver needs a newer Android");
            if (!arm(new File(fresh, library(m)))) throw new IOException("That driver is not for this phone's processor (64-bit ARM)");
            use(false);
            Saves.away(dir);
            if (!fresh.renameTo(dir)) throw new IOException("There is no room for the driver");
            use(true);
        } catch (ZipException | EOFException e) { throw new IOException("That .zip is damaged or not safe");
        } finally { Saves.away(fresh); }
    }
    private static JSONObject meta(File dir) throws IOException {
        File f = new File(dir, "meta.json");
        if (!f.isFile()) throw new IOException("That is not a driver package: it has no meta.json");
        if (f.length() > 1 << 16) throw new IOException("The meta.json of that package is too large");
        try { return new JSONObject(new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8)); }
        catch (JSONException | StackOverflowError e) { throw new IOException("The meta.json of that package can't be read"); }
    }
    private static String library(JSONObject m) throws IOException {
        String s = m.optString("libraryName");
        if (!s.matches("[A-Za-z0-9._+-]{1,100}\\.so")) throw new IOException("The meta.json of that package names no driver");
        return s;
    }
    private static String name(JSONObject m) {
        String n = m.optString("name"), v = m.optString("driverVersion");
        String s = (n.contains(v) ? n : n + " " + v).replaceAll("\\p{C}", " ").trim();
        return s.isEmpty() ? "without a name" : s.substring(0, Math.min(s.length(), 80));
    }
    /** An ELF file's head: 64 bit, little end first, a library, for AArch64. */
    private static boolean arm(File f) throws IOException {
        if (!f.isFile()) throw new IOException("The driver that the meta.json names is not in that package");
        byte[] b = new byte[20];
        try (InputStream i = new FileInputStream(f)) { if (i.read(b) != 20) return false; }
        return b[0] == 0x7F && b[1] == 'E' && b[2] == 'L' && b[3] == 'F' && b[4] == 2 && b[5] == 1 && b[16] == 3 && b[17] == 0 && (b[18] & 255) == 183 && b[19] == 0;
    }

    /** build/test.sh, in an empty folder of its own. */
    public static void main(String[] a) throws IOException {
        File in = new File(a[0]);
        Driver d = new Driver(in);
        byte[] lib = new byte[64], pc;
        System.arraycopy(new byte[]{0x7F, 'E', 'L', 'F', 2, 1, 1}, 0, lib, 0, 7); lib[16] = 3; lib[18] = (byte) 183;
        pc = lib.clone(); pc[18] = 62;
        String meta = "{\"schemaVersion\": 1, \"name\": \"Turnip\\n\", \"driverVersion\": \"25.0\", \"minApi\": 27, \"libraryName\": \"vulkan.t.so\"}";
        assert d.name() == null && !d.on();
        d.read(zip("meta.json", meta, "vulkan.t.so", lib, "more/notes.txt", "x"), 36);
        assert d.on() && d.name().equals("Turnip  25.0") && new String(Files.readAllBytes(d.on.toPath())).equals("vulkan.t.so\nTurnip  25.0\n") && new File(in, "driver/more/notes.txt").exists();
        try { assert name(new JSONObject("{\"name\": \"PanVK 4 (Mesa 27)\", \"driverVersion\": \"Mesa 27\"}")).equals("PanVK 4 (Mesa 27)"); } catch (JSONException e) { throw new AssertionError(e); }
        d.use(false); assert !d.on() && d.name() != null;
        assert d.trying.createNewFile(); d.use(true); assert d.on() && !d.trying.exists();
        String[] says = {"no meta.json", "no meta.json", "can't be read", "can't be read", "names no driver", "names no driver", "not in that package", "processor", "processor", "newer Android", "not safe", "not safe", "too large", "too large", "too large", "damaged"};
        InputStream[] bad = {new java.io.ByteArrayInputStream("no zip at all".getBytes()), zip("in/meta.json", meta, "vulkan.t.so", lib), zip("meta.json", "{", "vulkan.t.so", lib), zip("meta.json", "[".repeat(60000), "vulkan.t.so", lib),
            zip("meta.json", "{}", "vulkan.t.so", lib), zip("meta.json", meta.replace("vulkan.t", "../vulkan.t"), "vulkan.t.so", lib), zip("meta.json", meta), zip("meta.json", meta, "vulkan.t.so", pc), zip("meta.json", meta, "vulkan.t.so", "short"),
            zip("meta.json", meta.replace("27", "99"), "vulkan.t.so", lib), zip("../driver.on", "x", "meta.json", meta, "vulkan.t.so", lib), zip("a/../../../out", "x"), zip("meta.json", meta + " ".repeat(70000), "vulkan.t.so", lib), many(), huge(),
            new java.io.ByteArrayInputStream(zip("vulkan.t.so", lib).readAllBytes(), 0, 50)};
        for (int k = 0; k < bad.length; k++) {
            try { d.read(bad[k], 36); assert false : k; } catch (IOException right) { assert right.getMessage().contains(says[k]) : k + ": " + right; }
            assert d.on() && d.name().equals("Turnip  25.0") && !d.fresh.exists() && !new File(in.getParentFile(), "out").exists() : k;
        }
        d.remove(); assert !d.on() && d.name() == null && in.list().length == 0;
        System.out.println("drivers: ok");
    }
    private static InputStream zip(Object... it) throws IOException {
        java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
        try (java.util.zip.ZipOutputStream z = new java.util.zip.ZipOutputStream(b)) {
            for (int k = 0; k < it.length; k += 2) { z.putNextEntry(new ZipEntry((String) it[k])); z.write(it[k + 1] instanceof byte[] ? (byte[]) it[k + 1] : ((String) it[k + 1]).getBytes()); }
        }
        return new java.io.ByteArrayInputStream(b.toByteArray());
    }
    private static InputStream many() throws IOException { Object[] o = new Object[2002]; for (int k = 0; k < o.length; k += 2) { o[k] = "f" + k + "/"; o[k + 1] = ""; } return zip(o); }
    /** A small file that unpacks to more than there is room for. */
    private static InputStream huge() throws IOException {
        java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
        try (java.util.zip.ZipOutputStream z = new java.util.zip.ZipOutputStream(b)) { z.putNextEntry(new ZipEntry("vulkan.t.so")); byte[] none = new byte[1 << 20]; for (int k = 0; k <= 256; k++) z.write(none); }
        return new java.io.ByteArrayInputStream(b.toByteArray());
    }
}
