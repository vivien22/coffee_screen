package fr.coffee.journal;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanRecord;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.os.SystemClock;

import java.util.Locale;
import java.util.UUID;

/**
 * The Bluetooth link to the Timemore Dot, kept by itself: from start() to stop() it looks for the scale, connects, gets its weights,
 * and starts again when the scale goes away (switched off, out of range). The address of the last Dot is remembered: the next time it
 * is connected directly, the search is only for a new scale.
 *
 * The order on connection is the one of esp32_timemore_dot (the Dot is picky): notifications on FFF1, 500 ms, "gram", 200 ms,
 * standard weighing mode. Never a tare on connection (the user's tare is kept: the machine takes the weight at the start of the
 * extraction as its zero); tare() is only what the user asks with the button. Everything runs on the main thread: the Bluetooth callbacks are posted to it.
 *
 * The permissions (BLUETOOTH_SCAN and BLUETOOTH_CONNECT, the location before Android 12) are asked by MainActivity before start().
 */
@SuppressLint("MissingPermission")
final class ScaleLink {

    interface Listener {
        /** The state for the page: "searching", "connecting", "connected", "Bluetooth off"... */
        void onScaleState(String state);

        /** A weight in grams, in the gram unit and not overloaded */
        void onWeight(float grams);

        /** How fast the link is ("15 ms, 10 weights/s"), to see where a lag comes from. About once a second. */
        void onLinkInfo(String info);
    }

    private static final UUID SERVICE = uuid16(0xFFF0);
    private static final UUID WEIGHT = uuid16(0xFFF1);    // notifications of the scale
    private static final UUID COMMAND = uuid16(0xFFF2);   // commands to the scale
    private static final UUID CLIENT_CONFIG = uuid16(0x2902);

    private static final String KEY_ADDRESS = "scaleAddress";
    private static final long SETTLE_AFTER_SUBSCRIBE_MS = 500;
    private static final long SETTLE_BETWEEN_COMMANDS_MS = 200;
    private static final long RETRY_MS = 3000;             // after a lost link, or with the Bluetooth off
    private static final long DIRECT_CONNECT_MS = 10000;   // the remembered scale did not answer: search for any Dot
    private static final long DISCONNECT_WAIT_MS = 2000;   // a forced disconnection Android does not confirm: closed anyway
    private static final long RECONNECT_PAUSE_MS = 1000;   // then the scale gets a moment before it is connected again

    // The high priority (short connection interval) is asked again once the link is ready, then after these delays: see
    // askHighPriority(). The last one comes after the 5 s or so Android keeps its own parameters of the service discovery.
    private static final long[] PRIORITY_AGAIN_MS = {2000, 6000};

    // A link that got slow later (an interval above this, in units of 1.25 ms, or a slave latency) is asked to be fast again, but not
    // for ever: the scale may insist on its own parameters
    private static final int FAST_INTERVAL = 12;           // 15 ms, the longest of the high priority
    private static final long ASK_AGAIN_MIN_MS = 2000;
    private static final int ASK_AGAIN_MAX = 5;            // for one connection

    private final Context context;
    private final Listener listener;
    private final SharedPreferences preferences;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final TimemoreProtocol.FrameParser parser = new TimemoreProtocol.FrameParser();
    private final TimemoreProtocol.UnitGuard unitGuard = new TimemoreProtocol.UnitGuard();

    private boolean running = false;
    private BluetoothLeScanner scanner;   // not null while it scans
    private BluetoothGatt gatt;           // not null from the connection attempt to the loss
    private BluetoothGattCharacteristic command;
    private String state = "";
    private boolean direct = false;       // the attempt in progress is to the remembered scale
    private boolean skipDirect = false;   // that failed: the next attempt is a search
    private boolean renewing = false;     // a forced disconnection is in progress
    private boolean renewFirst = false;   // the first connection since start() is to be made again
    private int interval = 0;             // of the connection, units of 1.25 ms, 0 = Android did not say
    private int slaveLatency = 0;         // connection events the scale may skip
    private long askedAt = 0;
    private int asked = 0;
    private long countedSince = 0;        // the weights counted since then, for their rate
    private int counted = 0;

    ScaleLink(Context context, Listener listener, SharedPreferences preferences) {
        this.context = context.getApplicationContext();
        this.listener = listener;
        this.preferences = preferences;
    }

    private static UUID uuid16(int value) {
        return UUID.fromString(String.format(Locale.ROOT, "0000%04x-0000-1000-8000-00805f9b34fb", value));
    }

    void start() {
        if (running) {
            return;
        }
        running = true;
        renewFirst = true;
        begin();
    }

    /**
     * Back to the app: starts the search again now. A connected scale is disconnected and connected again, see renew().
     */
    void refresh() {
        if (!running || renewing) {
            return;
        }
        if ("connected".equals(state)) {
            renew();
            return;
        }
        main.removeCallbacksAndMessages(null);
        stopScan();
        closeGatt();
        skipDirect = false;
        direct = false;
        begin();
    }

    /*
     * A forced disconnection, then a new connection. After the app was closed and opened again the weights came about 1 s late,
     * although the link was fast (15 ms, 10 weights/s) and asking the high priority again changed nothing (seen by the user
     * 2026-12-08). The cause is not known, probably weights queued on the way; a new link starts empty. The disconnection is waited
     * for before the close(): closed at once, the link may stay up.
     */
    private void renew() {
        main.removeCallbacksAndMessages(null);
        renewing = true;
        setState("reconnecting");
        gatt.disconnect();
        main.postDelayed(this::renewed, DISCONNECT_WAIT_MS);
    }

    // The old link is gone
    private void renewed() {
        main.removeCallbacksAndMessages(null);
        renewing = false;
        skipDirect = false;
        closeGatt();
        main.postDelayed(this::begin, RECONNECT_PAUSE_MS);
    }

    void stop() {
        running = false;
        renewing = false;
        main.removeCallbacksAndMessages(null);
        stopScan();
        closeGatt();
        setState("off");
    }

    /** The tare button of the page: ignored without a connected scale */
    void tare() {
        if ("connected".equals(state)) {
            write(TimemoreProtocol.tareCommand());
        }
    }

    // ------------------------------------------------------------ search and connection

    // The remembered scale directly, else a search
    private void begin() {
        if (!running) {
            return;
        }
        BluetoothAdapter adapter = adapter();
        if (adapter == null || !adapter.isEnabled()) {
            setState("Bluetooth off");
            main.postDelayed(this::begin, RETRY_MS);
            return;
        }
        String address = preferences.getString(KEY_ADDRESS, null);
        if (address != null && BluetoothAdapter.checkBluetoothAddress(address) && !skipDirect) {
            connect(adapter.getRemoteDevice(address));
            direct = true;
            // a remembered scale that does not answer (another Dot, a factory reset): a search for any Dot after a while
            main.postDelayed(() -> {
                if (running && direct && !"connected".equals(state) && gatt != null) {
                    closeGatt();
                    scan();
                }
            }, DIRECT_CONNECT_MS);
        } else {
            scan();
        }
    }

    private void scan() {
        BluetoothAdapter adapter = adapter();
        if (adapter == null || !adapter.isEnabled()) {
            begin();
            return;
        }
        scanner = adapter.getBluetoothLeScanner();
        if (scanner == null) {
            main.postDelayed(this::begin, RETRY_MS);
            return;
        }
        setState("searching");
        ScanSettings settings = new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build();
        scanner.startScan(null, settings, scanCallback);   // no filter: the name of the Dot is matched in part
    }

    private void stopScan() {
        if (scanner != null) {
            try {
                scanner.stopScan(scanCallback);
            } catch (IllegalStateException ignored) {
                // the Bluetooth was switched off meanwhile
            }
            scanner = null;
        }
    }

    private final ScanCallback scanCallback = new ScanCallback() {
        @Override
        public void onScanResult(int callbackType, ScanResult result) {
            main.post(() -> found(result));
        }

        @Override
        public void onScanFailed(int errorCode) {
            main.post(() -> {
                scanner = null;
                setState("search failed (" + errorCode + ")");
                main.postDelayed(ScaleLink.this::begin, RETRY_MS);
            });
        }
    };

    // An advertisement: is it the Dot? Its name, or its service FFF0 with "dot" in the name (as esp32_timemore_dot)
    private void found(ScanResult result) {
        if (scanner == null || gatt != null) {
            return;
        }
        ScanRecord record = result.getScanRecord();
        String name = record != null ? record.getDeviceName() : null;
        if (name == null) {
            name = result.getDevice().getName();
        }
        boolean service = record != null && record.getServiceUuids() != null && record.getServiceUuids().contains(new ParcelUuid(SERVICE));
        boolean match = TimemoreProtocol.isDotName(name)
                || (service && name != null && name.toLowerCase(Locale.ROOT).contains("dot"));
        if (match) {
            stopScan();
            connect(result.getDevice());
        }
    }

    private void connect(BluetoothDevice device) {
        direct = false;
        setState("connecting");
        parser.reset();
        unitGuard.reset();
        command = null;
        interval = 0;
        slaveLatency = 0;
        asked = 0;
        askedAt = 0;
        countedSince = 0;
        counted = 0;
        gatt = device.connectGatt(context, false, gattCallback, BluetoothDevice.TRANSPORT_LE);
    }

    private void closeGatt() {
        if (gatt != null) {
            gatt.disconnect();
            gatt.close();
            gatt = null;
        }
        command = null;
    }

    // The link is lost (or never made): everything is closed, and it starts again a moment later
    private void lost(String why) {
        skipDirect = direct && !"connected".equals(state);   // the remembered scale did not answer: search next time
        direct = false;
        closeGatt();
        if (!running) {
            return;
        }
        setState(why);
        main.removeCallbacksAndMessages(null);
        main.postDelayed(this::begin, RETRY_MS);
    }

    // ------------------------------------------------------------ the GATT callbacks (posted to the main thread)

    private final BluetoothGattCallback gattCallback = new BluetoothGattCallback() {
        @Override
        public void onConnectionStateChange(BluetoothGatt g, int status, int newState) {
            main.post(() -> {
                if (g != gatt) {
                    return;   // an old link
                }
                if (renewing) {
                    if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                        renewed();
                    }
                } else if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                    // A first ask: the discovery goes faster. It may not hold (see askHighPriority()), it is asked again later.
                    g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH);
                    g.discoverServices();
                } else {
                    lost("lost");
                }
            });
        }

        @Override
        public void onServicesDiscovered(BluetoothGatt g, int status) {
            main.post(() -> {
                if (g != gatt) {
                    return;
                }
                BluetoothGattService service = g.getService(SERVICE);
                BluetoothGattCharacteristic weight = service != null ? service.getCharacteristic(WEIGHT) : null;
                command = service != null ? service.getCharacteristic(COMMAND) : null;
                BluetoothGattDescriptor config = weight != null ? weight.getDescriptor(CLIENT_CONFIG) : null;
                if (status != BluetoothGatt.GATT_SUCCESS || config == null || command == null) {
                    preferences.edit().remove(KEY_ADDRESS).apply();   // not a Dot after all: search again
                    lost("not a Timemore Dot");
                    return;
                }
                g.setCharacteristicNotification(weight, true);
                byte[] enable = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE;
                if (Build.VERSION.SDK_INT >= 33) {
                    g.writeDescriptor(config, enable);
                } else {
                    config.setValue(enable);
                    g.writeDescriptor(config);
                }
            });
        }

        @Override
        public void onDescriptorWrite(BluetoothGatt g, BluetoothGattDescriptor descriptor, int status) {
            main.post(() -> {
                if (g != gatt) {
                    return;
                }
                if (status != BluetoothGatt.GATT_SUCCESS) {
                    lost("subscription refused");
                    return;
                }
                preferences.edit().putString(KEY_ADDRESS, g.getDevice().getAddress()).apply();
                skipDirect = false;
                if (renewFirst) {
                    // the app was just opened: the scale may still have the link of before (see renew())
                    renewFirst = false;
                    renew();
                    return;
                }
                setState("connected");
                askHighPriority(g);
                for (long delay : PRIORITY_AGAIN_MS) {
                    main.postDelayed(() -> askHighPriority(g), delay);
                }
                main.postDelayed(() -> write(TimemoreProtocol.gramCommand()), SETTLE_AFTER_SUBSCRIBE_MS);
                main.postDelayed(() -> write(TimemoreProtocol.standardModeCommand()),
                        SETTLE_AFTER_SUBSCRIBE_MS + SETTLE_BETWEEN_COMMANDS_MS);
            });
        }

        // The parameters of the connection changed. Android calls it (since Android 8) but does not publish it: no @Override
        public void onConnectionUpdated(BluetoothGatt g, int newInterval, int latency, int timeout, int status) {
            main.post(() -> {
                if (g != gatt || status != BluetoothGatt.GATT_SUCCESS) {
                    return;
                }
                interval = newInterval;
                slaveLatency = latency;
                long now = SystemClock.elapsedRealtime();
                if ((interval > FAST_INTERVAL || slaveLatency > 0) && asked < ASK_AGAIN_MAX && now - askedAt >= ASK_AGAIN_MIN_MS) {
                    askedAt = now;
                    asked++;
                    // a moment later: not from within the change that has just been made
                    main.postDelayed(() -> askHighPriority(g), ASK_AGAIN_MIN_MS);
                }
            });
        }

        // Android 13 and later
        @Override
        public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic characteristic, byte[] value) {
            byte[] copy = value.clone();
            main.post(() -> notified(g, copy));
        }

        // Before Android 13
        @Override
        @SuppressWarnings("deprecation")
        public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic characteristic) {
            if (Build.VERSION.SDK_INT < 33) {
                byte[] copy = characteristic.getValue().clone();
                main.post(() -> notified(g, copy));
            }
        }
    };

    // The bytes of the scale: frames, the unit, the weights
    private void notified(BluetoothGatt g, byte[] data) {
        if (g != gatt || renewing) {
            return;   // an old link, or one being dropped
        }
        parser.feed(data);
        TimemoreProtocol.Frame frame;
        while ((frame = parser.next()) != null) {
            unitGuard.onFrame(frame);
            TimemoreProtocol.Weight weight = TimemoreProtocol.decodeWeight(frame);
            if (weight != null && !unitGuard.wrongUnit() && !weight.overload) {
                listener.onWeight(weight.grams);
                countWeight();
            }
        }
        if (unitGuard.shouldSendGram(SystemClock.elapsedRealtime())) {
            write(TimemoreProtocol.gramCommand());   // the unit was changed on the scale: back to grams
        }
    }

    // The rate of the weights over the last second, with the parameters of the connection
    private void countWeight() {
        long now = SystemClock.elapsedRealtime();
        if (countedSince == 0) {
            countedSince = now;
            return;
        }
        counted++;
        long elapsed = now - countedSince;
        if (elapsed < 1000) {
            return;
        }
        String info = Math.round(counted * 1000.0f / elapsed) + " weights/s";
        if (interval > 0) {
            info = String.format(Locale.ROOT, "%.0f ms", interval * 1.25f)
                    + (slaveLatency > 0 ? " x" + (slaveLatency + 1) : "") + ", " + info;
        }
        listener.onLinkInfo(info);
        countedSince = now;
        counted = 0;
    }

    /*
     * The weights late on the phone after a reconnection (seen by the user 2026-12-06; this is the likely cause, not yet confirmed by a
     * measure): the speed of the weights depends on the connection interval, and the ask made at the connection may not hold. Android sets its own fast parameters for the service
     * discovery and goes back to "balanced" (30-50 ms) a few seconds later, and the Dot may ask its own parameters (an interval up to
     * ~125 ms, with a slave latency) just after the connection. Whoever came last won, for the whole connection: one connection had
     * fresh weights, the next one late ones. So the high priority (7.5-15 ms) is asked again once the link is ready and twice more,
     * after those changes. Only for the link in use (g == gatt), connected: an ask for a closed link is ignored.
     */
    private void askHighPriority(BluetoothGatt g) {
        if (g != gatt || !"connected".equals(state)) {
            return;
        }
        g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH);
    }

    // Without a response: the Dot answers through the notifications
    @SuppressWarnings("deprecation")
    private void write(byte[] frame) {
        if (gatt == null || command == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= 33) {
            gatt.writeCharacteristic(command, frame, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE);
        } else {
            command.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE);
            command.setValue(frame);
            gatt.writeCharacteristic(command);
        }
    }

    private BluetoothAdapter adapter() {
        BluetoothManager manager = (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
        return manager != null ? manager.getAdapter() : null;
    }

    private void setState(String newState) {
        state = newState;
        listener.onScaleState(newState);
    }
}
