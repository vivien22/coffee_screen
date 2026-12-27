package fr.coffee.journal;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInstaller;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Insets;
import android.net.Uri;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import org.json.JSONObject;

import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * The page web/journal_viewer.html of the repository, with this class as its serial line. The machine is connected when it is
 * plugged in (that also opens the app, see the manifest), or by AndroidSerial.connect() (the Connect button of the page, for an app
 * opened by hand). The page gets linkChanged(connected, message); once connected, read()
 * gives journalReceived(text) or journalFailed(message), settings() and set(name, value) give settingsReceived(text) or
 * settingsFailed(message); heat() asks for the temperature and the boiler (heatReceived(text)). Nothing else is ever sent to the machine than j, h, s,
 * "s @<slot>" (the settings of one profile), "s <name> <value>" and the weights.
 *
 * The Bluetooth scale (a Timemore Dot, ScaleLink) is looked for and connected by itself from the start of the app (the permissions
 * are asked first). Each of its weights goes to the machine as "w <grams>" while the machine is connected (it stops the extraction on
 * them, machine/src/core/volume/ScaleVolume.h); the page gets scaleChanged(state, grams, sending) and has a Tare button (AndroidSerial.tare()).
 * The screen of the phone stays on while the scale is connected. When the machine asks for a tare (its line TARE), the scale is tared.
 *
 * Without the machine on the USB, the app uses the coffee bridge over the Wi-Fi (BridgeLink, an ESP32 plugged into the machine in
 * place of the phone): looked for when the page opens, and by Connect. The bridge holds the scale itself: the scale of the phone is
 * stopped meanwhile, and the state and the weight of the bridge are shown instead (polled); the Tare button tares through it. The
 * bridge also keeps an APK of this app: when it is not the one installed, the page offers to install it (AppUpdate). The page of the
 * bridge itself is opened over the journal (BridgePage).
 */
public class MainActivity extends Activity {

    private static final String ACTION_PERMISSION = "fr.coffee.journal.USB_PERMISSION";
    private static final String ACTION_INSTALL = "fr.coffee.journal.INSTALL";
    private static final String PERMISSION_INSTALL = "fr.coffee.journal.INSTALL_ANSWER";   // held by this app only (manifest)
    private static final String PREFERENCES = "journal";
    private static final String KEY_TEXT = "text";
    private static final String KEY_TIME = "time";
    private static final String JOURNAL = "j";
    private static final String SETTINGS = "s";
    private static final int ASK_BLUETOOTH = 1;

    private FrameLayout root;
    private WebView web;
    private BridgePage bridgePage;   // over the journal, null = not open (UI thread)
    private Object backCallback;     // an OnBackInvokedCallback while bridgePage is open (a class of Android 13)
    private final ExecutorService serial = Executors.newSingleThreadExecutor();   // everything that touches the port
    private MachineLink link;        // null = not connected; used by the thread "serial" only
    private boolean busy = false;    // used by the UI thread only
    private boolean heatAsked = false;   // an h is waiting for its answer (UI thread)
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

    // The coffee bridge over the Wi-Fi: its commands go by the thread "serial", its state is polled on the thread "poller"
    private static final long POLL_MS = 500;
    // Then the bridge is taken as gone: 14 s at least of 2 s timeouts, since it answers no poll while it waits 10 s for a silent R4
    private static final int POLL_FAILURES_MAX = 6;
    private HomeWifi wifi;
    private BridgeLink bridge;                  // null = not through the bridge; used by the thread "serial" only
    private BridgeLink polled;                  // the same, for the UI thread
    private int pollFailures = 0;               // UI thread
    private final ExecutorService poller = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());

    // The update of the app from the bridge (AppUpdate)
    private volatile String installedMd5 = "";   // of the APK running, read at the start
    private String offeredMd5 = "";              // the APK of the bridge shown by the page, "" = none (UI thread)
    private boolean updatingApp = false;         // downloading (UI thread): the bridge answers nothing else then

    // What the installer of Android says
    private final BroadcastReceiver installReceiver = new BroadcastReceiver() {
        @SuppressWarnings("deprecation")
        @Override
        public void onReceive(Context context, Intent intent) {
            int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
            if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                startActivity((Intent) intent.getParcelableExtra(Intent.EXTRA_INTENT));   // "install this update?"
            } else if (status != PackageInstaller.STATUS_SUCCESS) {   // (a success closes the app: nothing to show)
                String why = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
                appNotice("App not updated" + (why == null ? "" : ": " + why), true);
            }
        }
    };

    // The answer to the "allow access to the USB device?" question, and the machine being unplugged (or restarting)
    private final BroadcastReceiver usbReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (UsbManager.ACTION_USB_DEVICE_DETACHED.equals(intent.getAction())) {
                // (through the bridge the USB is not the machine: earphones or a stick unplugged change nothing)
                if (polled == null && MachineLink.find(MainActivity.this) == null) {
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

        wifi = new HomeWifi(this);
        wifi.start();

        web = new WebView(this);
        web.getSettings().setJavaScriptEnabled(true);   // the only page is ours, from the assets
        web.getSettings().setDomStorageEnabled(true);   // the "only complete coffees" filter
        web.addJavascriptInterface(new Bridge(), "AndroidSerial");

        // Android 15 draws under the status and navigation bars: the page is kept between them
        root = new FrameLayout(this);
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
            registerReceiver(installReceiver, new IntentFilter(ACTION_INSTALL), Context.RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(usbReceiver, filter);
            // No "not exported" yet: only a sender with our own permission is heard, else any app could have an intent started here.
            // The installer answers through our PendingIntent, so in the name of this app.
            registerReceiver(installReceiver, new IntentFilter(ACTION_INSTALL), PERMISSION_INSTALL, null);
        }
        new Thread(() -> installedMd5 = AppUpdate.installedMd5(this)).start();

        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                pageReady = true;
                call("scaleChanged(" + JSONObject.quote(scaleState) + ", null, false)");   // the scale started before the page
                if (!pluggedIn && MachineLink.find(MainActivity.this) == null) {
                    connectBridge(true);   // the machine is not on the USB: the bridge, if it is on this Wi-Fi
                }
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
    // connected one is asked to be fast again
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
        // No results: a second ask while the question is still open (leaveBridge()), it is the first one that gets the answer.
        // Through the bridge: it holds the scale, leaveBridge() starts the one of the phone.
        if (requestCode != ASK_BLUETOOTH || results.length == 0 || polled != null) {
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
        wifi.stop();
        polled = null;
        main.removeCallbacksAndMessages(null);
        poller.shutdown();
        weights.shutdown();
        unregisterReceiver(usbReceiver);
        unregisterReceiver(installReceiver);
        serial.execute(this::closeLink);
        serial.shutdown();
        if (bridgePage != null) {
            bridgePage.destroy();
        }
        web.destroy();
        super.onDestroy();
    }

    // The Connect button, or the board plugged in: asks for the access to the device if needed, then opens the port
    private void connect() {
        UsbDevice device = MachineLink.find(this);
        if (device == null) {
            connectBridge(false);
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
                link = MachineLink.open(this, device, () -> runOnUiThread(() -> scale.tare()));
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
        if (bridge != null) {
            bridge = null;
            runOnUiThread(this::leaveBridge);
        }
    }

    // ------------------------------------------------------------ the coffee bridge over the Wi-Fi

    // quiet: when the page opens, a bridge not found says nothing
    private void connectBridge(boolean quiet) {
        if (!quiet) {
            linkChanged(false, "Looking for the coffee bridge on the Wi-Fi...");
        }
        serial.execute(() -> {
            closeLink();
            BridgeLink found = BridgeLink.find(this, wifi, preferences());
            if (found == null) {
                if (!quiet) {
                    String message = wifi.current() == null
                            ? "No machine found. Plug the phone into the Arduino with a USB data cable, "
                                    + "or join the Wi-Fi of the coffee bridge (http://coffee-screen.local)."
                            : "The phone is on the Wi-Fi, but the coffee bridge does not answer: unplugged, out of range or on another "
                                    + "Wi-Fi. Or plug the phone into the Arduino with a USB data cable.";
                    runOnUiThread(() -> linkChanged(false, message));
                }
                return;
            }
            bridge = found;
            runOnUiThread(() -> {
                scale.stop();   // the bridge holds the scale: the phone leaves it alone
                polled = found;
                pollFailures = 0;
                poll();
                linkChanged(true, "");
            });
        });
    }

    private void leaveBridge() {
        polled = null;
        offeredMd5 = "";
        appNotice("", false);
        main.removeCallbacksAndMessages(null);
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (!isDestroyed()) {
            startScale();   // the scale of the phone again
        }
    }

    private void poll() {
        BridgeLink target = polled;
        if (target == null || poller.isShutdown()) {
            return;
        }
        poller.execute(() -> {
            try {
                JSONObject state = target.state();
                runOnUiThread(() -> bridgeState(target, state));
            } catch (IOException e) {
                runOnUiThread(() -> bridgeSilent(target));
            }
        });
    }

    private void bridgeState(BridgeLink target, JSONObject state) {
        if (polled != target) {
            return;   // left meanwhile
        }
        pollFailures = 0;
        String scaleNow = state.optString("scale", "?");
        boolean connectedScale = scaleNow.equals("connected");
        if (connectedScale) {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        } else {
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
        String grams = state.isNull("grams") ? "null" : String.valueOf(state.optDouble("grams"));
        call("scaleChanged(" + JSONObject.quote(scaleNow) + ", " + grams + ", " + state.optBoolean("r4") + ")");
        offerUpdate(state.optString("appMd5"));
        main.postDelayed(this::poll, POLL_MS);
    }

    private void bridgeSilent(BridgeLink target) {
        if (polled != target) {
            return;
        }
        if (!updatingApp && ++pollFailures >= POLL_FAILURES_MAX) {
            disconnect("The coffee bridge does not answer any more (Wi-Fi).");
            return;
        }
        main.postDelayed(this::poll, POLL_MS);
    }

    // ------------------------------------------------------------ the update of the app

    // The APK of the bridge is offered once when it is not the one installed
    private void offerUpdate(String md5) {
        if (updatingApp || installedMd5.isEmpty() || md5.equals(offeredMd5)) {
            return;
        }
        offeredMd5 = md5;
        boolean other = !md5.isEmpty() && !md5.equals(installedMd5);
        appNotice(other ? "Another version of the app is on the bridge." : "", other);
    }

    // The line at the top of the page, with its Update button; an empty text without a button removes it
    private void appNotice(String text, boolean button) {
        call("(function(t,b){var p=document.getElementById('appUpdate');if(!t&&!b){if(p)p.remove();return;}"
                + "if(!p){p=document.createElement('p');p.id='appUpdate';p.style.textAlign='center';document.body.prepend(p);}"
                + "p.textContent=t+' ';if(b){var u=document.createElement('button');u.textContent='Update';"
                + "u.onclick=function(){AndroidSerial.updateApp()};p.appendChild(u);}})("
                + JSONObject.quote(text) + "," + button + ")");
    }

    private void updateApp() {
        BridgeLink target = polled;
        if (target == null || updatingApp || offeredMd5.isEmpty()) {
            return;
        }
        if (!getPackageManager().canRequestPackageInstalls()) {
            appNotice("Allow this app to install apps, come back and tap Update.", true);
            startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName())));
            return;
        }
        updatingApp = true;
        appNotice("Downloading the app...", false);
        String md5 = offeredMd5;
        serial.execute(() -> {
            String failure = null;
            try {
                AppUpdate.install(this, target, md5, ACTION_INSTALL);
            } catch (IOException | RuntimeException e) {
                failure = "App not updated: " + e.getMessage();
            }
            String message = failure;
            runOnUiThread(() -> {
                updatingApp = false;
                // without a failure the installer asks now; the button stays in case the question is dismissed
                appNotice(message != null ? message : "Confirm the installation.", true);
            });
        });
    }

    // The temperature and the boiler for the button of the home page. Not a command of the user: nothing is refused while it goes (the
    // others wait their turn on the serial thread), and a failure only hides the button
    private void askHeat() {
        if (heatAsked || busy) {
            return;
        }
        heatAsked = true;
        serial.execute(() -> {
            String text = "";
            try {
                if (link != null) {
                    text = link.exchange("h");
                } else if (bridge != null) {
                    text = bridge.exchange("h", new long[] {-1});
                }
            } catch (Exception ignored) {
                // the next one is asked in a moment
            }
            String answer = text;
            runOnUiThread(() -> {
                heatAsked = false;
                call("heatReceived(" + JSONObject.quote(answer) + ")");
            });
        });
    }

    // Sends a command on the serial thread (several seconds at worst)
    private void send(String command) {
        if (busy && command.matches(SETTINGS + " boiler [01]")) {
            // The boiler switch of the home page is allowed during a read of the journal: it waits its turn on the serial thread (the
            // read goes on, `busy` stays), and the page already shows the new position. A failure is told, the line is left as it is.
            serial.execute(() -> {
                String message = null;
                String text = "";
                try {
                    if (link == null && bridge == null) {
                        throw new IOException("not connected");
                    }
                    text = link != null ? link.exchange(command) : bridge.exchange(command, new long[] {-1});
                } catch (Exception e) {
                    message = "Cannot talk to the machine: " + e.getMessage();
                }
                String failure = message;
                String answer = text;
                runOnUiThread(() -> call(failure != null ? "settingsFailed(" + JSONObject.quote(failure) + ")"
                                                         : "settingsReceived(" + JSONObject.quote(answer) + ")"));
            });
            return;
        }
        if (busy) {
            // another command is going on (a journal takes seconds): the page is told, else it would wait for an answer forever
            // (settings: the page stays busy until the command going on answers)
            String message = JSONObject.quote("The machine is answering another command: try again in a moment.");
            call(command.equals(JOURNAL) ? "journalFailed(" + message + ")" : "settingsRefused(" + message + ")");
            return;
        }
        busy = true;
        if (command.equals(JOURNAL)) {
            call("journalBusy()");
        }

        serial.execute(() -> {
            try {
                if (link == null && bridge == null) {
                    throw new IOException("not connected");
                }
                long[] copyTime = {-1};   // set by the bridge when it answers with the journal it kept
                String text = link != null ? link.exchange(command) : bridge.exchange(command, copyTime);
                runOnUiThread(() -> finish(command, text, copyTime[0]));
            } catch (Exception e) {
                // An error of the bridge (the machine is off) is only an answer: the bridge stays, poll() sees when it is gone.
                // An error of the USB: the line is not to be trusted any more, Connect again.
                boolean lost = bridge == null;
                if (lost) {
                    closeLink();
                }
                runOnUiThread(() -> {
                    busy = false;
                    fail(command, "Cannot talk to the machine: " + e.getMessage());
                    if (lost) {
                        linkChanged(false, "");
                    }
                });
            }
        });
    }

    // copyTime: -1 for an answer of the machine, else the time of the journal kept by the bridge (0 if unknown)
    private void finish(String command, String text, long copyTime) {
        busy = false;

        if (!command.equals(JOURNAL)) {
            call("settingsReceived(" + JSONObject.quote(text) + ")");
            return;
        }

        // A complete journal is kept, to be looked at again without the machine
        boolean copy = copyTime >= 0;
        long when = copy ? copyTime : System.currentTimeMillis();
        // a copy of the bridge never replaces a journal read later
        boolean newer = !copy || !preferences().contains(KEY_TEXT) || when > preferences().getLong(KEY_TIME, 0);
        if (MachineLink.complete(text) && newer) {
            preferences().edit().putString(KEY_TEXT, text).putLong(KEY_TIME, when).apply();
        }
        call("journalReceived(" + JSONObject.quote(text) + ", " + when + ", " + copy + ")");
    }

    private void fail(String command, String message) {
        String function = command.equals(JOURNAL) ? "journalFailed(" : "settingsFailed(";
        call(function + JSONObject.quote(message) + ")");
    }

    private void linkChanged(boolean connected, String message) {
        call("linkChanged(" + connected + ", " + JSONObject.quote(message) + ")");
        bridgeFooter(connected && polled != null);
        if (bridgePage != null && polled == null) {
            if (connected) {
                closeBridgePage();   // the machine was plugged into the phone: the journal shows it
            } else {
                bridgePage.lost(message);
            }
        }
    }

    // The link to the page of the bridge itself (state, R4 update) at the bottom, as on the PC: only while the bridge is the link
    private void bridgeFooter(boolean shown) {
        call("(function(){var f=document.getElementById('bridgeFoot');"
                + "if(!f){f=document.createElement('p');f.id='bridgeFoot';f.style.textAlign='center';"
                + "f.innerHTML='<a href=\"#\" onclick=\"AndroidSerial.bridgePage();return false\">Coffee bridge: state and R4 update</a>';"
                + "document.body.appendChild(f);}f.style.display=" + (shown ? "''" : "'none'") + ";})()");
    }

    // ------------------------------------------------------------ the page of the bridge, over the journal

    private void openBridgePage() {
        BridgeLink target = polled;
        if (target == null || bridgePage != null) {
            return;
        }
        bridgePage = new BridgePage(this, target.address(), this::closeBridgePage);
        web.setVisibility(View.INVISIBLE);   // still there, and still told about the machine
        root.addView(bridgePage);
        if (Build.VERSION.SDK_INT >= 33) {
            OnBackInvokedCallback callback = this::backOnBridgePage;
            backCallback = callback;
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, callback);
        }
        if (wifi.bind()) {
            bridgePage.load();
        } else {
            bridgePage.lost("The phone is not on the Wi-Fi of the coffee bridge.");
        }
    }

    private void closeBridgePage() {
        if (bridgePage == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback((OnBackInvokedCallback) backCallback);
            backCallback = null;
        }
        root.removeView(bridgePage);
        bridgePage.destroy();
        bridgePage = null;
        web.setVisibility(View.VISIBLE);
    }

    private void backOnBridgePage() {
        if (bridgePage != null) {
            bridgePage.back();
        }
    }

    // Before Android 16, which only calls the callback of openBridgePage() (and the versions before ignore that callback)
    @SuppressLint("GestureBackNavigation")   // Android 16 is served by that callback
    @SuppressWarnings("deprecation")
    @Override
    public void onBackPressed() {
        if (bridgePage != null) {
            backOnBridgePage();
        } else {
            super.onBackPressed();
        }
    }

    // Before the page is loaded its functions do not exist: nothing is sent (the state of the scale is sent once it is there)
    private void call(String javascript) {
        if (pageReady && !isDestroyed()) {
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
        public void updateApp() {
            runOnUiThread(MainActivity.this::updateApp);
        }

        @JavascriptInterface
        public void bridgePage() {
            runOnUiThread(MainActivity.this::openBridgePage);
        }

        @JavascriptInterface
        public void tare() {
            runOnUiThread(() -> {
                BridgeLink target = polled;
                if (target == null) {
                    scale.tare();
                    return;
                }
                poller.execute(() -> {
                    try {
                        target.tare();
                    } catch (IOException ignored) {
                        // no scale on the bridge: nothing to tare, as with the scale of the phone
                    }
                });
            });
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
        public void heat() {
            runOnUiThread(MainActivity.this::askHeat);
        }

        @JavascriptInterface
        public void settings(String slot) {
            // "" = the profile chosen on the machine
            runOnUiThread(() -> send(slot.matches("[0-8]") ? SETTINGS + " @" + slot : SETTINGS));
        }

        @JavascriptInterface
        public void set(String name, String value) {
            if (name.matches("(@[0-8] )?[a-z]{1,16}") && value.matches("[0-9]{1,6}([.,][0-9]{1,2})?")) {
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
