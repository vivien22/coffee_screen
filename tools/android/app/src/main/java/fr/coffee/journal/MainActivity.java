package fr.coffee.journal;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.graphics.Insets;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.Bundle;
import android.view.WindowInsets;
import android.webkit.JavascriptInterface;
import android.webkit.WebView;
import android.widget.FrameLayout;

import org.json.JSONObject;

import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * The page tools/journal_viewer.html of the firmware, with this class as its serial line. Nothing talks to the machine by itself:
 * the page calls AndroidSerial.connect() (the Connect button) and gets linkChanged(connected, message); once connected, read()
 * gives journalReceived(text) or journalFailed(message), settings() and set(name, value) give settingsReceived(text) or
 * settingsFailed(message). Nothing else is ever sent to the machine than j, s and "s <name> <value>".
 */
public class MainActivity extends Activity {

    private static final String ACTION_PERMISSION = "fr.coffee.journal.USB_PERMISSION";
    private static final String PREFERENCES = "journal";
    private static final String KEY_TEXT = "text";
    private static final String KEY_TIME = "time";
    private static final String JOURNAL = "j";
    private static final String SETTINGS = "s";

    private WebView web;
    private final ExecutorService serial = Executors.newSingleThreadExecutor();   // everything that touches the port
    private MachineLink link;        // null = not connected; used by the thread "serial" only
    private boolean busy = false;    // used by the UI thread only

    // The answer to the "allow access to the USB device?" question, and the machine being unplugged (or restarting)
    private final BroadcastReceiver usbReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (UsbManager.ACTION_USB_DEVICE_DETACHED.equals(intent.getAction())) {
                if (MachineLink.find(MainActivity.this) == null) {
                    disconnect("The machine was unplugged (or restarted).");
                }
            } else if (intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)) {
                connect();
            } else {
                linkChanged(false, "Access to the USB device was refused.");
            }
        }
    };

    @SuppressLint({"SetJavaScriptEnabled", "UnspecifiedRegisterReceiverFlag"})
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        web = new WebView(this);
        web.getSettings().setJavaScriptEnabled(true);   // the only page is ours, from the assets
        web.getSettings().setDomStorageEnabled(true);   // the "only target reached" filter
        web.addJavascriptInterface(new Bridge(), "AndroidSerial");

        // Android 15 draws under the status and navigation bars: the page is kept between them
        FrameLayout root = new FrameLayout(this);
        root.addView(web);
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            }
            return insets;
        });
        setContentView(root);

        IntentFilter filter = new IntentFilter(ACTION_PERMISSION);
        filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(usbReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(usbReceiver, filter);
        }

        web.loadUrl("file:///android_asset/journal_viewer.html");
    }

    @Override
    protected void onDestroy() {
        unregisterReceiver(usbReceiver);
        serial.execute(this::closeLink);
        serial.shutdown();
        web.destroy();
        super.onDestroy();
    }

    // The Connect button: asks for the access to the device if needed, then opens the port
    private void connect() {
        UsbDevice device = MachineLink.find(this);
        if (device == null) {
            linkChanged(false, "No machine found. Plug the phone into the Arduino with a USB data cable.");
            return;
        }

        UsbManager manager = (UsbManager) getSystemService(Context.USB_SERVICE);
        if (!manager.hasPermission(device)) {
            // The intent names our package: required for a mutable PendingIntent since Android 14
            Intent answer = new Intent(ACTION_PERMISSION).setPackage(getPackageName());
            int flags = Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0;
            manager.requestPermission(device, PendingIntent.getBroadcast(this, 0, answer, flags));
            return;
        }

        serial.execute(() -> {
            try {
                closeLink();
                link = MachineLink.open(this, device);
                runOnUiThread(() -> linkChanged(true, ""));
            } catch (Exception e) {
                runOnUiThread(() -> linkChanged(false, "Cannot connect: " + e.getMessage()));
            }
        });
    }

    private void disconnect(String message) {
        serial.execute(() -> {
            closeLink();
            runOnUiThread(() -> linkChanged(false, message));
        });
    }

    private void closeLink() {
        if (link != null) {
            link.close();
            link = null;
        }
    }

    // Sends a command on the serial thread (several seconds at worst)
    private void send(String command) {
        if (busy) {
            return;
        }
        busy = true;
        if (command.equals(JOURNAL)) {
            call("journalBusy()");
        }

        serial.execute(() -> {
            try {
                if (link == null) {
                    throw new IOException("not connected");
                }
                String text = link.exchange(command);
                runOnUiThread(() -> finish(command, text));
            } catch (Exception e) {
                closeLink();   // the line is not to be trusted any more: Connect again
                runOnUiThread(() -> {
                    busy = false;
                    fail(command, "Cannot talk to the machine: " + e.getMessage());
                    linkChanged(false, "");
                });
            }
        });
    }

    private void finish(String command, String text) {
        busy = false;

        if (!command.equals(JOURNAL)) {
            call("settingsReceived(" + JSONObject.quote(text) + ")");
            return;
        }

        // A complete journal is kept, to be looked at again without the machine
        long now = System.currentTimeMillis();
        if (MachineLink.complete(text)) {
            preferences().edit().putString(KEY_TEXT, text).putLong(KEY_TIME, now).apply();
        }
        call("journalReceived(" + JSONObject.quote(text) + ", " + now + ")");
    }

    private void fail(String command, String message) {
        String function = command.equals(JOURNAL) ? "journalFailed(" : "settingsFailed(";
        call(function + JSONObject.quote(message) + ")");
    }

    private void linkChanged(boolean connected, String message) {
        call("linkChanged(" + connected + ", " + JSONObject.quote(message) + ")");
    }

    private void call(String javascript) {
        if (!isDestroyed()) {
            web.evaluateJavascript(javascript, null);
        }
    }

    private SharedPreferences preferences() {
        return getSharedPreferences(PREFERENCES, MODE_PRIVATE);
    }

    // What the page can ask. These methods run on a thread of the WebView, not on the UI thread.
    private class Bridge {

        @JavascriptInterface
        public void connect() {
            runOnUiThread(MainActivity.this::connect);
        }

        @JavascriptInterface
        public void disconnect() {
            runOnUiThread(() -> MainActivity.this.disconnect(""));
        }

        @JavascriptInterface
        public void read() {
            runOnUiThread(() -> send(JOURNAL));
        }

        @JavascriptInterface
        public void settings() {
            runOnUiThread(() -> send(SETTINGS));
        }

        @JavascriptInterface
        public void set(String name, String value) {
            if (name.matches("[a-z]{1,16}") && value.matches("[0-9]{1,6}([.,][0-9])?")) {
                runOnUiThread(() -> send(SETTINGS + " " + name + " " + value));
            } else {
                runOnUiThread(() -> fail(SETTINGS, "Not a number: " + value));
            }
        }

        @JavascriptInterface
        public String savedText() {
            return preferences().getString(KEY_TEXT, "");
        }

        @JavascriptInterface
        public double savedTime() {
            return preferences().getLong(KEY_TIME, 0);
        }
    }
}
