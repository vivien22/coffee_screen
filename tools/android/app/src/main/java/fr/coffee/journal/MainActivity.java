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
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import org.json.JSONObject;

/**
 * The page tools/journal_viewer.html of the firmware, with this class as its serial line: the page calls AndroidSerial.read()
 * and gets the answer of the machine in journalReceived(text) or journalFailed(message). For the settings it calls
 * settings() or set(name, value) and gets settingsReceived(text) or settingsFailed(message). Nothing else is ever sent to
 * the machine than j, s and "s <name> <value>".
 */
public class MainActivity extends Activity {

    private static final String ACTION_PERMISSION = "fr.coffee.journal.USB_PERMISSION";
    private static final String PREFERENCES = "journal";
    private static final String KEY_TEXT = "text";
    private static final String KEY_TIME = "time";
    private static final String JOURNAL = "j";
    private static final String SETTINGS = "s";

    private WebView web;
    private boolean pageReady = false;
    private boolean reading = false;
    private String waiting = JOURNAL;   // the command that waits for the access to the device

    // The answer of the user to the "allow access to the USB device?" question
    private final BroadcastReceiver permissionReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)) {
                send(waiting);
            } else {
                fail(waiting, "Access to the USB device was refused.");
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
        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                pageReady = true;
                if (JournalReader.find(MainActivity.this) != null) {
                    send(JOURNAL);   // the machine is already there: no need to push the button
                }
            }
        });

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
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(permissionReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(permissionReceiver, filter);
        }

        web.loadUrl("file:///android_asset/journal_viewer.html");
    }

    // The machine was plugged in while the app was already open
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (UsbManager.ACTION_USB_DEVICE_ATTACHED.equals(intent.getAction()) && pageReady) {
            send(JOURNAL);
        }
    }

    @Override
    protected void onDestroy() {
        unregisterReceiver(permissionReceiver);
        web.destroy();
        super.onDestroy();
    }

    // Sends a command on another thread (several seconds at worst), asking for the access to the device first
    private void send(String command) {
        if (reading) {
            return;
        }

        UsbDevice device = JournalReader.find(this);
        if (device == null) {
            fail(command, "No machine found. Plug the phone into the Arduino with a USB data cable.");
            return;
        }

        UsbManager manager = (UsbManager) getSystemService(Context.USB_SERVICE);
        if (!manager.hasPermission(device)) {
            waiting = command;
            // The intent names our package: required for a mutable PendingIntent since Android 14
            Intent answer = new Intent(ACTION_PERMISSION).setPackage(getPackageName());
            int flags = Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0;
            manager.requestPermission(device, PendingIntent.getBroadcast(this, 0, answer, flags));
            return;
        }

        reading = true;
        if (command.equals(JOURNAL)) {
            call("journalBusy()");
        }

        new Thread(() -> {
            try {
                String text = JournalReader.exchange(this, device, command);
                runOnUiThread(() -> finish(command, text));
            } catch (Exception e) {
                runOnUiThread(() -> {
                    reading = false;
                    fail(command, "Cannot talk to the machine: " + e.getMessage());
                });
            }
        }).start();
    }

    private void finish(String command, String text) {
        reading = false;

        if (!command.equals(JOURNAL)) {
            call("settingsReceived(" + JSONObject.quote(text) + ")");
            return;
        }

        // A complete journal is kept, to be looked at again without the machine
        long now = System.currentTimeMillis();
        if (JournalReader.complete(text)) {
            preferences().edit().putString(KEY_TEXT, text).putLong(KEY_TIME, now).apply();
        }
        call("journalReceived(" + JSONObject.quote(text) + ", " + now + ")");
    }

    private void fail(String command, String message) {
        String function = command.equals(JOURNAL) ? "journalFailed(" : "settingsFailed(";
        call(function + JSONObject.quote(message) + ")");
    }

    private void call(String javascript) {
        web.evaluateJavascript(javascript, null);
    }

    private SharedPreferences preferences() {
        return getSharedPreferences(PREFERENCES, MODE_PRIVATE);
    }

    // What the page can ask. These methods run on a thread of the WebView, not on the UI thread.
    private class Bridge {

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

        // Sends the text of the last journal to another app (mail, Drive, Quick Share...)
        @JavascriptInterface
        public void share() {
            Intent send = new Intent(Intent.ACTION_SEND);
            send.setType("text/plain");
            send.putExtra(Intent.EXTRA_SUBJECT, "Journal of the coffee machine");
            send.putExtra(Intent.EXTRA_TEXT, savedText());
            runOnUiThread(() -> startActivity(Intent.createChooser(send, "Share the journal")));
        }
    }
}
