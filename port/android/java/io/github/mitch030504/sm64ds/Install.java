package io.github.mitch030504.sm64ds;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInstaller;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.widget.Toast;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** Hands update.apk, which the launcher fetched and checked (x86/launcher/hook/NewRelease.cs), to Android's installer. That asks the player, and takes only what is signed with the same key. Both apps, phone and Quest. */
public final class Install extends Activity {
    private BroadcastReceiver answer;
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        String name = getPackageName() + ".INSTALL";
        answer = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) {
                int is = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                if (is == PackageInstaller.STATUS_PENDING_USER_ACTION) { startActivity(i.<Intent>getParcelableExtra(Intent.EXTRA_INTENT)); return; }
                if (is != PackageInstaller.STATUS_SUCCESS) done(is == PackageInstaller.STATUS_FAILURE_ABORTED ? null : i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
            }
        };
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(answer, new IntentFilter(name), Context.RECEIVER_NOT_EXPORTED); else registerReceiver(answer, new IntentFilter(name));
        PendingIntent to = PendingIntent.getBroadcast(this, 0, new Intent(name).setPackage(getPackageName()), PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0));
        new Thread(() -> {
            File f = new File(getFilesDir(), "update.apk");
            PackageInstaller all = getPackageManager().getPackageInstaller();
            try {
                for (PackageInstaller.SessionInfo old : all.getMySessions()) all.abandonSession(old.getSessionId());
                PackageInstaller.SessionParams p = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
                p.setAppPackageName(getPackageName()); p.setSize(f.length());
                try (PackageInstaller.Session s = all.openSession(all.createSession(p))) {
                    try (InputStream in = new FileInputStream(f); OutputStream out = s.openWrite("app", 0, f.length())) {
                        byte[] part = new byte[1 << 17];
                        for (int n; (n = in.read(part)) > 0;) out.write(part, 0, n);
                        s.fsync(out);
                    }
                    s.commit(to.getIntentSender());
                }
            } catch (IOException | RuntimeException e) { Log.e("sm64ds", "update", e); runOnUiThread(() -> done(e.getMessage())); }
        }).start();
    }
    private void done(String wrong) {
        if (wrong != null) Toast.makeText(this, "The new version was not installed: " + wrong, Toast.LENGTH_LONG).show();
        finish();
    }
    @Override protected void onDestroy() { super.onDestroy(); unregisterReceiver(answer); }
}
