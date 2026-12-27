package io.github.mitch030504.sm64ds;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.os.PowerManager;

/** Keeps its process alive while it is not on the screen: the game is being built, somebody signs in in the browser, others play along. Also what the game holds on to, so that the launcher below it stays. */
public class Stay extends Service {
    /** The same for the game's process. */
    public static final class InGame extends Stay { }

    private PowerManager.WakeLock awake;
    private static int coming;              // asked for, not here yet. Android ends the app if it is called off before that, so then it goes by itself as soon as it is here
    private static boolean unwanted;

    static void on(Context c, Class<? extends Stay> which, String why) {
        unwanted = false;
        try { c.startForegroundService(new Intent(c, which).putExtra("why", why)); ++coming; }
        catch (RuntimeException e) { android.util.Log.w("sm64ds", "Android does not let the app stay: " + e); }          // it may be too late for that already; then it is as before
    }
    static void off(Context c, Class<? extends Stay> which) { if (coming > 0) unwanted = true; else c.stopService(new Intent(c, which)); }

    @Override public IBinder onBind(Intent i) { return new Binder(); }
    @Override public int onStartCommand(Intent i, int flags, int id) {
        NotificationManager n = getSystemService(NotificationManager.class);
        n.createNotificationChannel(new NotificationChannel("stay", "Running in the background", NotificationManager.IMPORTANCE_LOW));
        Intent back = getPackageManager().getLaunchIntentForPackage(getPackageName());
        String why = i == null ? null : i.getStringExtra("why");
        startForeground(1, new Notification.Builder(this, "stay").setSmallIcon(R.drawable.star).setContentTitle(why == null ? "Running" : why).setOngoing(true)
                .setContentIntent(PendingIntent.getActivity(this, 0, back, PendingIntent.FLAG_IMMUTABLE)).build());
        coming = Math.max(0, coming - 1);
        if (coming == 0 && unwanted) { unwanted = false; stopForeground(STOP_FOREGROUND_REMOVE); stopSelf(id); return START_NOT_STICKY; }
        if (awake == null) {
            awake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "sm64ds:stay");
            awake.acquire(3600_000);
        }
        return START_NOT_STICKY;
    }
    @Override public void onDestroy() { if (awake != null && awake.isHeld()) awake.release(); super.onDestroy(); }
}
