package fr.coffee.journal;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.os.Build;

import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.math.BigInteger;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Locale;

/**
 * The update of the app over the Wi-Fi: the coffee bridge keeps an APK (tools/check.sh sends it) and tells its MD5 in /state. When it
 * is not the MD5 of the APK installed here, it is downloaded and given to the installer of Android, which asks the user to confirm and
 * only takes an APK signed with the same key. Its methods block: never on the UI thread.
 */
final class AppUpdate {

    private AppUpdate() { }

    /** The MD5 of the APK installed, "" if it cannot be read (then nothing is offered). */
    static String installedMd5(Context context) {
        try (InputStream in = new FileInputStream(context.getApplicationInfo().sourceDir)) {
            return copy(in, null, null);
        } catch (IOException e) {
            return "";
        }
    }

    /**
     * Downloads the APK of the bridge into an install session and commits it: the answer of the installer comes to the broadcast
     * action given. An APK that is not the announced one (a cut download, another one sent meanwhile) is thrown away. The listener is
     * told the share received, on this thread.
     */
    static void install(Context context, BridgeLink bridge, String md5, String action, DownloadProgress.Listener listener)
            throws IOException {
        PackageInstaller installer = context.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(context.getPackageName());
        int id = installer.createSession(params);
        boolean committed = false;
        try (PackageInstaller.Session session = installer.openSession(id)) {
            try (OutputStream out = session.openWrite("app.apk", 0, -1)) {
                if (!bridge.downloadApp(out, listener).equals(md5)) {
                    throw new IOException("the download is not complete");
                }
                session.fsync(out);
            }
            Intent answer = new Intent(action).setPackage(context.getPackageName());
            int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
            session.commit(PendingIntent.getBroadcast(context, id, answer, flags).getIntentSender());
            committed = true;
        } finally {
            if (!committed) {
                installer.abandonSession(id);
            }
        }
    }

    /** Copies the stream (out and progress may be null) and returns the MD5 of what was read. */
    static String copy(InputStream in, OutputStream out, DownloadProgress progress) throws IOException {
        try {
            MessageDigest digest = MessageDigest.getInstance("MD5");
            byte[] buffer = new byte[8192];
            long received = 0;
            for (int n; (n = in.read(buffer)) > 0; ) {
                digest.update(buffer, 0, n);
                if (out != null) {
                    out.write(buffer, 0, n);
                }
                if (progress != null) {
                    received += n;
                    progress.received(received, System.nanoTime() / 1_000_000);
                }
            }
            return String.format(Locale.ROOT, "%032x", new BigInteger(1, digest.digest()));
        } catch (NoSuchAlgorithmException e) {
            throw new IOException("no MD5 on this phone");
        }
    }
}
