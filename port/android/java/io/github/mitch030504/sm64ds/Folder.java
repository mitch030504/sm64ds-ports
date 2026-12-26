package io.github.mitch030504.sm64ds;

import android.database.Cursor;
import android.database.MatrixCursor;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import android.webkit.MimeTypeMap;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.Arrays;
import java.util.List;

/** The game's folder in Android's Files app: mods, saves, play logs. On a PC all of it lies next to the program; here nobody could reach it otherwise. */
public final class Folder extends DocumentsProvider {
    static final String AT = "io.github.mitch030504.sm64ds.files";
    /** What a player has business with. Not the programs: who writes there runs as this app. */
    private static final List<String> SHOWN = Arrays.asList("mods", "save", "playlog", "music", "hd_ui", "textures_hd", "settings.json");
    private static final String TOP = ".";

    private File kit() throws FileNotFoundException {
        try { return new File(getContext().getFilesDir(), "kit").getCanonicalFile(); } catch (IOException e) { throw new FileNotFoundException(e.getMessage()); }
    }
    /** The file with this name below the folder; refuses all that isn't shown, links that lead out as well. */
    private File file(String id) throws FileNotFoundException {
        File kit = kit(), f;
        if (id.equals(TOP)) return kit;
        try { f = new File(kit, id).getCanonicalFile(); } catch (IOException e) { throw new FileNotFoundException(id); }
        if (!f.getPath().startsWith(kit.getPath() + "/") || f.getName().equals("account.dat") || !SHOWN.contains(f.getPath().substring(kit.getPath().length() + 1).split("/")[0])) throw new FileNotFoundException(id);
        return f;
    }
    private String id(File f) throws FileNotFoundException { return f.equals(kit()) ? TOP : f.getPath().substring(kit().getPath().length() + 1); }
    private static String type(File f) {
        if (f.isDirectory()) return Document.MIME_TYPE_DIR;
        String n = f.getName().toLowerCase(java.util.Locale.ROOT), t = MimeTypeMap.getSingleton().getMimeTypeFromExtension(n.substring(n.lastIndexOf('.') + 1));
        return t == null ? "application/octet-stream" : t;
    }

    @Override public boolean onCreate() { return true; }
    @Override public Cursor queryRoots(String[] want) throws FileNotFoundException {
        MatrixCursor c = new MatrixCursor(want != null ? want : new String[]{Root.COLUMN_ROOT_ID, Root.COLUMN_DOCUMENT_ID, Root.COLUMN_TITLE, Root.COLUMN_ICON, Root.COLUMN_FLAGS, Root.COLUMN_SUMMARY});
        if (kit().isDirectory()) new File(kit(), "textures_hd").mkdir();         // where a pack of HD textures goes; a PC's player makes it
        if (kit().isDirectory()) c.newRow().add(Root.COLUMN_ROOT_ID, TOP).add(Root.COLUMN_DOCUMENT_ID, TOP).add(Root.COLUMN_TITLE, "SM64 DS").add(Root.COLUMN_ICON, R.mipmap.icon)
            .add(Root.COLUMN_SUMMARY, "Mods, saves, play logs").add(Root.COLUMN_FLAGS, Root.FLAG_LOCAL_ONLY | Root.FLAG_SUPPORTS_CREATE | Root.FLAG_SUPPORTS_IS_CHILD);
        return c;
    }
    private MatrixCursor list(String[] want) { return new MatrixCursor(want != null ? want : new String[]{Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_FLAGS, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED}); }
    private void row(MatrixCursor c, File f) throws FileNotFoundException {
        String id = id(f);
        boolean top = id.equals(TOP), own = !top && id.indexOf('/') < 0;          // the shown folders themselves stay
        c.newRow().add(Document.COLUMN_DOCUMENT_ID, id).add(Document.COLUMN_DISPLAY_NAME, top ? "SM64 DS" : f.getName()).add(Document.COLUMN_MIME_TYPE, type(f)).add(Document.COLUMN_SIZE, f.isDirectory() ? null : f.length())
            .add(Document.COLUMN_LAST_MODIFIED, f.lastModified()).add(Document.COLUMN_FLAGS, top ? 0 : (f.isDirectory() ? Document.FLAG_DIR_SUPPORTS_CREATE : Document.FLAG_SUPPORTS_WRITE) | (own ? 0 : Document.FLAG_SUPPORTS_DELETE | Document.FLAG_SUPPORTS_RENAME));
    }
    @Override public Cursor queryDocument(String id, String[] want) throws FileNotFoundException {
        File f = file(id);
        if (!f.exists()) throw new FileNotFoundException(id);
        MatrixCursor c = list(want); row(c, f); return c;
    }
    @Override public Cursor queryChildDocuments(String id, String[] want, String order) throws FileNotFoundException {
        MatrixCursor c = list(want);
        File[] all = file(id).listFiles();
        if (all != null) for (File f : all) { try { row(c, file(id.equals(TOP) ? f.getName() : id + "/" + f.getName())); } catch (FileNotFoundException not) { /* not shown */ } }
        return c;
    }
    @Override public boolean isChildDocument(String parent, String id) {
        try { return parent.equals(TOP) || file(id).getPath().startsWith(file(parent).getPath() + "/"); } catch (FileNotFoundException e) { return false; }
    }
    /** The way there from the top: only with this the Files app opens a folder itself. */
    @Override public DocumentsContract.Path findDocumentPath(String from, String id) throws FileNotFoundException {
        java.util.LinkedList<String> way = new java.util.LinkedList<>();
        for (File f = file(id); ; f = f.getParentFile()) { way.addFirst(id(f)); if (id(f).equals(TOP) || id(f).equals(from)) break; }
        return new DocumentsContract.Path(from == null ? TOP : null, way);
    }
    @Override public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal s) throws FileNotFoundException { return ParcelFileDescriptor.open(file(id), ParcelFileDescriptor.parseMode(mode)); }

    /** A free place for this name in the folder. */
    private File free(String folder, String name) throws FileNotFoundException {
        if (name.indexOf('/') >= 0 || folder.equals(TOP)) throw new FileNotFoundException(name);
        int dot = name.lastIndexOf('.'), n = 1;
        String a = dot > 0 ? name.substring(0, dot) : name, b = dot > 0 ? name.substring(dot) : "";
        File f = file(folder + "/" + name);
        while (f.exists()) f = file(folder + "/" + a + " (" + n++ + ")" + b);
        return f;
    }
    @Override public String createDocument(String folder, String type, String name) throws FileNotFoundException {
        File f = free(folder, name);
        try { if (Document.MIME_TYPE_DIR.equals(type) ? !f.mkdir() : !f.createNewFile()) throw new IOException(); } catch (IOException e) { throw new FileNotFoundException(name); }
        return id(f);
    }
    @Override public String renameDocument(String id, String name) throws FileNotFoundException {
        if (id.indexOf('/') < 0) throw new FileNotFoundException(id);
        File f = file(id), to = free(id.substring(0, id.lastIndexOf('/')), name);
        if (!f.renameTo(to)) throw new FileNotFoundException(id);
        return id(to);
    }
    @Override public void deleteDocument(String id) throws FileNotFoundException {
        if (id.indexOf('/') < 0) throw new FileNotFoundException(id);
        away(file(id));
    }
    private void away(File f) throws FileNotFoundException {
        File[] in = f.listFiles();
        if (in != null) for (File g : in) { if (java.nio.file.Files.isSymbolicLink(g.toPath())) g.delete(); else away(g); }        // never what a link leads to
        if (!f.delete()) throw new FileNotFoundException(f.getName());
    }
}
