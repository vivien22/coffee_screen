package fr.coffee.journal;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Insets;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.Bundle;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import org.json.JSONObject;

import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * The page tools/journal_viewer.html of the firmware, with this class as its serial line. The machine is connected when it is
 * plugged in (that also opens the app, see the manifest), or by AndroidSerial.connect() (the Connect button of the page, for an app
 * opened by hand). The page gets linkChanged(connected, message); once connected, read()
 * gives journalReceived(text) or journalFailed(message), settings() and set(name, value) give settingsReceived(text) or
 * settingsFailed(message). Nothing else is ever sent to the machine than j, s, "s <name> <value>" and the weights.
 *
 * The Bluetooth scale (a Timemore Dot, ScaleLink) is looked for and connected by itself from the start of the app (the permissions
 * are asked first). Each of its weights goes to the machine as "w <grams>" while the machine is connected (it stops the extraction on
 * them, src/coffee/ScaleVolume.h); the page gets scaleChanged(state, grams, sending) and has a Tare button (AndroidSerial.tare()).
 * The screen of the phone stays on while the scale is connected.
 */
public class MainActivity extends Activity {

    private static final String ACTION_PERMISSION = "fr.coffee.journal.USB_PERMISSION";
    private static final String PREFERENCES = "journal";
    private static final String KEY_TEXT = "text";
    private static final String KEY_TIME = "time";
    private static final String JOURNAL = "j";
    private static final String SETTINGS = "s";
    private static final int ASK_BLUETOOTH = 1;

    private WebView web;
    private final ExecutorService serial = Executors.newSingleThreadExecutor();   // everything that touches the port
    private MachineLink link;        // null = not connected; used by the thread "serial" only
    private boolean busy = false;    // used by the UI thread only
    private boolean pageReady = false;       // the page can be told about the link (UI thread, as the next one)
    private boolean pluggedIn = false;       // the board was plugged in and is not connected yet: connect once the page is there

    // The scale: its weights are written by their own thread, never behind a command (a journal takes seconds). Only the last weight
    // waits: one write at a time, the older ones are dropped.
    private ScaleLink scale;
    private volatile MachineLink weightLink;   // the link while it is open (set by the thread "serial")
    private final ExecutorService weights = Executors.newSingleThreadExecutor();
    private final AtomicBoolean weightQueued = new AtomicBoolean(false);
    private volatile float latestWeight;
    private String scaleState = "off";         // UI thread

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

        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                pageReady = true;
                connectIfPluggedIn();
            }
        });
        web.loadUrl("file:///android_asset/journal_viewer.html");
        plugged(getIntent());   // opened by plugging the board in

        scale = new ScaleLink(this, new ScaleLink.Listener() {
            @Override
            public void onScaleState(String state) {
                scaleState = state;
                if (state.equals("connected")) {
                    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                } else {
                    getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                }
                call("scaleChanged(" + JSONObject.quote(state) + ", null, false)");
            }

            @Override
            public void onWeight(float grams) {
                sendWeight(grams);
                call("scaleChanged(" + JSONObject.quote(scaleState) + ", " + grams + ", " + (weightLink != null) + ")");
            }

            @Override
            public void onLinkInfo(String info) {
                call("scaleLink(" + JSONObject.quote(info) + ")");
            }
        }, preferences());
        startScale();
    }

    // ------------------------------------------------------------ the board plugged in

    // The app was already open (singleTask)
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        plugged(intent);
    }

    private void plugged(Intent intent) {
        if (intent != null && UsbManager.ACTION_USB_DEVICE_ATTACHED.equals(intent.getAction())) {
            pluggedIn = true;
            connectIfPluggedIn();
        }
    }

    private void connectIfPluggedIn() {
        if (pageReady && pluggedIn) {
            pluggedIn = false;
            // (the same intent comes back when the app is reopened from the recent apps, without the board: nothing then)
            if (MachineLink.find(this) != null) {
                connect();
            }
        }
    }

    // Back to the app: a scale not connected is looked for afresh (Android slows down or stops a search left in the background), a
    // connected one is disconnected and connected again
    @Override
    protected void onRestart() {
        super.onRestart();
        scale.refresh();
    }

    // ------------------------------------------------------------ the scale

    private static String[] bluetoothPermissions() {
        if (Build.VERSION.SDK_INT >= 31) {
            return new String[] {Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT};
        }
        return new String[] {Manifest.permission.ACCESS_FINE_LOCATION};   // a Bluetooth search needs it before Android 12
    }

    // The scale starts once the permissions are there (asked the first time)
    private void startScale() {
        for (String permission : bluetoothPermissions()) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(bluetoothPermissions(), ASK_BLUETOOTH);
                return;
            }
        }
        scale.start();
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if (requestCode != ASK_BLUETOOTH) {
            return;
        }
        for (int result : results) {
            if (result != PackageManager.PERMISSION_GRANTED) {
                scaleState = "no Bluetooth permission";
                call("scaleChanged(" + JSONObject.quote(scaleState) + ", null, false)");
                return;
            }
        }
        scale.start();
    }

    // The weight goes to the machine if it is connected: the last one only, on the thread "weights"
    private void sendWeight(float grams) {
        latestWeight = grams;
        if (weightLink == null || !weightQueued.compareAndSet(false, true)) {
            return;   // not connected, or a write is already waiting: it will take this weight
        }
        weights.execute(() -> {
            weightQueued.set(false);
            MachineLink target = weightLink;
            if (target != null) {
                try {
                    target.sendWeight(latestWeight);
                } catch (IOException ignored) {
                    // the machine is busy or gone: the next weight comes 100 ms later, a lost line is seen by the commands
                }
            }
        });
    }

    @Override
    protected void onDestroy() {
        scale.stop();
        weights.shutdown();
        unregisterReceiver(usbReceiver);
        serial.execute(this::closeLink);
        serial.shutdown();
        web.destroy();
        super.onDestroy();
    }

    // The Connect button, or the board plugged in: asks for the access to the device if needed, then opens the port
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
                weightLink = link;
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
        weightLink = null;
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
        public void tare() {
            runOnUiThread(() -> scale.tare());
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
