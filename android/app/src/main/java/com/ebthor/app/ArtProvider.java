package com.ebthor.app;

import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.graphics.Point;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

/**
 * Launcher art, served from inside the app: "Earthbound DS" appears in the system file
 * picker (the one a launcher such as Cocoon opens for Upload), so the player can choose an
 * icon, hero, logo or jingle without anything being saved to their storage. Our own original
 * art is always there; the title logo, town scene and title theme made from the player's
 * game join it once they are made (MainActivity.makeLauncherArt). Read only.
 */
public final class ArtProvider extends DocumentsProvider {
    static final String AUTHORITY = "com.ebthor.app.art";
    private static final String ROOT = "root";

    /** One file for each kind of art a launcher asks for: {document id, name shown, type,
     *  where it comes from ("asset:..." or "made:..."), and for our own art the made file
     *  that takes its place once there is one}. So the list is the icon, logo and hero until
     *  the art from the game is made, then icon, logo, both heroes and the jingle. */
    private static final String[][] FILES = {
        {"icon", "Icon.png", "image/png", "asset:launcher/icon.png", null},
        {"title-logo", "Logo.gif", "image/gif", "made:logo.gif", null},
        {"logo", "Logo.webp", "image/webp", "asset:launcher/logo.webp", "logo.gif"},
        {"title-hero", "Hero (top screen).gif", "image/gif", "made:hero.gif", null},
        {"hero", "Hero (top screen).webp", "image/webp", "asset:launcher/hero.webp", "hero.gif"},
        {"title-hero-bottom", "Hero (bottom screen).gif", "image/gif", "made:hero-bottom.gif", null},
        {"title-jingle", "Jingle.wav", "audio/wav", "made:jingle.wav", null},
    };

    private static final String[] ROOT_COLS = {Root.COLUMN_ROOT_ID, Root.COLUMN_FLAGS, Root.COLUMN_TITLE,
            Root.COLUMN_SUMMARY, Root.COLUMN_DOCUMENT_ID, Root.COLUMN_ICON, Root.COLUMN_MIME_TYPES};
    private static final String[] DOC_COLS = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_MIME_TYPE,
            Document.COLUMN_DISPLAY_NAME, Document.COLUMN_LAST_MODIFIED, Document.COLUMN_FLAGS, Document.COLUMN_SIZE};

    /** Where the art made from the game lives (private to the app). */
    static File madeDir(Context c) { return new File(c.getFilesDir(), "launcher_art"); }

    /** Tells open pickers the list changed (art was just made). */
    static void changed(Context c) {
        c.getContentResolver().notifyChange(DocumentsContract.buildChildDocumentsUri(AUTHORITY, ROOT), null, false);
        c.getContentResolver().notifyChange(DocumentsContract.buildRootsUri(AUTHORITY), null, false);
    }

    @Override public boolean onCreate() { return true; }

    @Override public Cursor queryRoots(String[] projection) {
        MatrixCursor c = new MatrixCursor(projection != null ? projection : ROOT_COLS);
        MatrixCursor.RowBuilder r = c.newRow();
        r.add(Root.COLUMN_ROOT_ID, ROOT);
        r.add(Root.COLUMN_FLAGS, Root.FLAG_LOCAL_ONLY);
        r.add(Root.COLUMN_TITLE, "Earthbound DS");
        r.add(Root.COLUMN_SUMMARY, "Launcher art");
        r.add(Root.COLUMN_DOCUMENT_ID, ROOT);
        r.add(Root.COLUMN_ICON, R.mipmap.ic_launcher);
        r.add(Root.COLUMN_MIME_TYPES, "image/*\naudio/*");
        c.setNotificationUri(getContext().getContentResolver(), DocumentsContract.buildRootsUri(AUTHORITY));
        return c;
    }

    @Override public Cursor queryDocument(String id, String[] projection) throws FileNotFoundException {
        MatrixCursor c = new MatrixCursor(projection != null ? projection : DOC_COLS);
        if (ROOT.equals(id)) {
            MatrixCursor.RowBuilder r = c.newRow();
            r.add(Document.COLUMN_DOCUMENT_ID, ROOT);
            r.add(Document.COLUMN_MIME_TYPE, Document.MIME_TYPE_DIR);
            r.add(Document.COLUMN_DISPLAY_NAME, "Earthbound DS");
            r.add(Document.COLUMN_FLAGS, 0);
            return c;
        }
        String[] f = find(id);
        if (f == null || !exists(f)) throw new FileNotFoundException(id);
        addRow(c, f);
        return c;
    }

    @Override public Cursor queryChildDocuments(String parent, String[] projection, String sortOrder) throws FileNotFoundException {
        if (!ROOT.equals(parent)) throw new FileNotFoundException(parent);
        MatrixCursor c = new MatrixCursor(projection != null ? projection : DOC_COLS);
        for (String[] f : FILES) if (exists(f)) addRow(c, f);
        c.setNotificationUri(getContext().getContentResolver(), DocumentsContract.buildChildDocumentsUri(AUTHORITY, ROOT));
        return c;
    }

    @Override public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal signal) throws FileNotFoundException {
        if (mode.indexOf('w') >= 0) throw new FileNotFoundException("read only");
        String[] f = find(id);
        if (f == null) throw new FileNotFoundException(id);
        return ParcelFileDescriptor.open(file(f), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override public AssetFileDescriptor openDocumentThumbnail(String id, Point size, CancellationSignal signal) throws FileNotFoundException {
        ParcelFileDescriptor p = openDocument(id, "r", signal);
        return new AssetFileDescriptor(p, 0, AssetFileDescriptor.UNKNOWN_LENGTH);
    }

    @Override public boolean isChildDocument(String parent, String id) { return ROOT.equals(parent) && find(id) != null; }

    private static String[] find(String id) {
        for (String[] f : FILES) if (f[0].equals(id)) return f;
        return null;
    }

    private boolean exists(String[] f) {
        File made = madeDir(getContext());
        if (f[3].startsWith("made:")) return new File(made, f[3].substring(5)).length() > 0;
        return f[4] == null || new File(made, f[4]).length() == 0;
    }

    private void addRow(MatrixCursor c, String[] f) throws FileNotFoundException {
        File file = file(f);
        int flags = f[2].startsWith("image/") ? Document.FLAG_SUPPORTS_THUMBNAIL : 0;
        MatrixCursor.RowBuilder r = c.newRow();
        r.add(Document.COLUMN_DOCUMENT_ID, f[0]);
        r.add(Document.COLUMN_MIME_TYPE, f[2]);
        r.add(Document.COLUMN_DISPLAY_NAME, f[1]);
        r.add(Document.COLUMN_LAST_MODIFIED, file.lastModified());
        r.add(Document.COLUMN_FLAGS, flags);
        r.add(Document.COLUMN_SIZE, file.length());
    }

    /** The file behind a document: made art as it is; our own art copied out of the APK once
     *  (a file descriptor cannot point inside it), again whenever the app is updated. */
    private File file(String[] f) throws FileNotFoundException {
        Context ctx = getContext();
        if (f[3].startsWith("made:")) {
            File m = new File(madeDir(ctx), f[3].substring(5));
            if (m.length() == 0) throw new FileNotFoundException(f[0]);
            return m;
        }
        String asset = f[3].substring(6);
        File dir = new File(ctx.getFilesDir(), "launcher_own");
        File out = new File(dir, asset.substring(asset.lastIndexOf('/') + 1));
        long stamp;
        try { stamp = ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0).lastUpdateTime; }
        catch (Exception e) { stamp = 0; }
        synchronized (ArtProvider.class) {
            if (out.length() > 0 && out.lastModified() >= stamp) return out;
            dir.mkdirs();
            File part = new File(dir, out.getName() + ".part");
            try (InputStream in = ctx.getAssets().open(asset); OutputStream o = new FileOutputStream(part)) {
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0; ) o.write(buf, 0, n);
            } catch (Exception e) {
                part.delete();
                throw new FileNotFoundException(asset);
            }
            if (!part.renameTo(out)) { part.delete(); throw new FileNotFoundException(asset); }
            return out;
        }
    }
}
