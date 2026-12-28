package fr.coffee.journal;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.Network;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.os.Build;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

/**
 * The machine over the Wi-Fi: the ESP32 bridge (bridge/ of this repository) plugged into the R4 in place of the phone, at
 * http://coffee-screen.local. It holds the scale itself and sends its weights to the R4; the app reads the journal and the settings
 * through it (POST /command?c=...), polls its state (/state) and asks it for a tare (POST /tare). Its methods block: never on the UI thread.
 *
 * Found by its address remembered from the last time, else by a search of the local network (the bridge announces _http._tcp under
 * the name coffee-screen), else by the name coffee-screen.local. Always on the Wi-Fi (HomeWifi), whatever the default network is.
 */
final class BridgeLink {

    private static final String KEY_ADDRESS = "bridgeAddress";
    private static final String SERVICE_TYPE = "_http._tcp.";
    private static final String SERVICE_NAME = "coffee-screen";
    private static final long SEARCH_TIMEOUT_MS = 6000;
    private static final int CHECK_TIMEOUT_MS = 2000;
    private static final int WIFI_TIMEOUT_MS = 2000;       // for a Wi-Fi that is coming (back)
    private static final int COMMAND_TIMEOUT_MS = 20000;   // the bridge waits 10 s at most for the R4

    private final HomeWifi wifi;
    private final String base;   // http://192.168.1.163

    private BridgeLink(HomeWifi wifi, String address) {
        this.wifi = wifi;
        base = "http://" + address;
    }

    /** The bridge, or null if there is no Wi-Fi or if none answers on it. */
    static BridgeLink find(Context context, HomeWifi wifi, SharedPreferences preferences) {
        Network network = wifi.await(WIFI_TIMEOUT_MS);
        if (network == null) {
            return null;
        }
        String remembered = preferences.getString(KEY_ADDRESS, null);
        if (remembered != null && answers(wifi, remembered)) {
            return new BridgeLink(wifi, remembered);
        }
        String found = search(context, network);
        if (found != null && answers(wifi, found)) {
            preferences.edit().putString(KEY_ADDRESS, found).apply();
            return new BridgeLink(wifi, found);
        }
        if (answers(wifi, SERVICE_NAME + ".local")) {   // a phone that resolves the .local names itself
            return new BridgeLink(wifi, SERVICE_NAME + ".local");
        }
        return null;
    }

    private static boolean answers(HomeWifi wifi, String address) {
        try {
            new BridgeLink(wifi, address).state(CHECK_TIMEOUT_MS);
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    // The address of the bridge on the local network (mDNS), or null
    private static String search(Context context, Network network) {
        NsdManager nsd = (NsdManager) context.getSystemService(Context.NSD_SERVICE);
        AtomicReference<String> address = new AtomicReference<>();
        CountDownLatch done = new CountDownLatch(1);

        NsdManager.DiscoveryListener discovery = new NsdManager.DiscoveryListener() {
            @Override
            public void onServiceFound(NsdServiceInfo service) {
                if (!service.getServiceName().equalsIgnoreCase(SERVICE_NAME)) {
                    return;
                }
                nsd.resolveService(service, new NsdManager.ResolveListener() {
                    @Override
                    public void onServiceResolved(NsdServiceInfo resolved) {
                        if (resolved.getHost() != null) {
                            address.set(resolved.getHost().getHostAddress());
                        }
                        done.countDown();
                    }

                    @Override
                    public void onResolveFailed(NsdServiceInfo failed, int errorCode) {
                        // another resolution was going on: the search waits for its end
                    }
                });
            }

            @Override public void onDiscoveryStarted(String serviceType) { }
            @Override public void onServiceLost(NsdServiceInfo service) { }
            @Override public void onDiscoveryStopped(String serviceType) { }
            @Override public void onStartDiscoveryFailed(String serviceType, int errorCode) { done.countDown(); }
            @Override public void onStopDiscoveryFailed(String serviceType, int errorCode) { }
        };

        if (Build.VERSION.SDK_INT >= 33) {
            nsd.discoverServices(SERVICE_TYPE, NsdManager.PROTOCOL_DNS_SD, network, Runnable::run, discovery);
        } else {   // no choice of the network yet
            nsd.discoverServices(SERVICE_TYPE, NsdManager.PROTOCOL_DNS_SD, discovery);
        }
        try {
            done.await(SEARCH_TIMEOUT_MS, TimeUnit.MILLISECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        try {
            nsd.stopServiceDiscovery(discovery);
        } catch (IllegalArgumentException ignored) {
            // the search did not start
        }
        return address.get();
    }

    String address() {
        return base.substring("http://".length());
    }

    /**
     * A console command (j, s, s @N, s name value): the text of the R4, the same as over the USB. A cut answer is returned too.
     * copyTime[0] is set when the bridge answers j with the journal it kept (the machine off): the time of that read in ms, 0 if
     * unknown. It is left as it is for an answer of the R4.
     */
    String exchange(String command, long[] copyTime) throws IOException {
        return request("POST", "/command?c=" + URLEncoder.encode(command, "UTF-8"), COMMAND_TIMEOUT_MS, copyTime);
    }

    /** {"r4":true,"scale":"connected","grams":36.4,"battery":80,...}, grams null without a weight */
    JSONObject state() throws IOException {
        return state(CHECK_TIMEOUT_MS);
    }

    private JSONObject state(int timeoutMs) throws IOException {
        try {
            return new JSONObject(request("GET", "/state", timeoutMs));
        } catch (JSONException e) {
            throw new IOException("not the coffee bridge");
        }
    }

    /** The APK the bridge keeps, written to out; returns its MD5. The listener is told the share received. */
    String downloadApp(OutputStream out, DownloadProgress.Listener listener) throws IOException {
        HttpURLConnection connection = open("/app.apk");
        try {
            connection.setConnectTimeout(COMMAND_TIMEOUT_MS);
            connection.setReadTimeout(COMMAND_TIMEOUT_MS);
            if (connection.getResponseCode() != 200) {
                throw new IOException("the bridge answered " + connection.getResponseCode());
            }
            try (InputStream in = connection.getInputStream()) {
                return AppUpdate.copy(in, out, new DownloadProgress(connection.getContentLength(), listener));
            }
        } finally {
            connection.disconnect();
        }
    }

    // On the Wi-Fi of this moment (the phone may have changed of access point); it also resolves the name there
    private HttpURLConnection open(String path) throws IOException {
        Network network = wifi.await(WIFI_TIMEOUT_MS);
        if (network == null) {
            throw new IOException("the phone is not on the Wi-Fi");
        }
        return (HttpURLConnection) network.openConnection(URI.create(base + path).toURL());
    }

    void tare() throws IOException {
        request("POST", "/tare", CHECK_TIMEOUT_MS);
    }

    private String request(String method, String path, int timeoutMs) throws IOException {
        return request(method, path, timeoutMs, null);
    }

    // The text of the answer; an error of the bridge (R4 absent, no answer) is thrown with its text
    private String request(String method, String path, int timeoutMs, long[] copyTime) throws IOException {
        HttpURLConnection connection = open(path);
        try {
            connection.setRequestMethod(method);
            if (method.equals("POST")) {
                connection.setRequestProperty("X-Coffee", "1");   // the bridge wants it of what acts (ActionRequest.h)
            }
            connection.setInstanceFollowRedirects(false);   // the tare answers with a redirection to its page
            connection.setConnectTimeout(timeoutMs);
            connection.setReadTimeout(timeoutMs);
            int code = connection.getResponseCode();
            InputStream stream = code >= 400 ? connection.getErrorStream() : connection.getInputStream();
            String text = stream == null ? "" : read(stream);
            if (code >= 400) {
                throw new IOException(text.isEmpty() ? "the bridge answered " + code : text.trim());
            }
            String kept = connection.getHeaderField("X-Journal-Time");
            if (copyTime != null && kept != null) {
                try {
                    copyTime[0] = Long.parseLong(kept.trim()) * 1000;
                } catch (NumberFormatException e) {
                    copyTime[0] = 0;
                }
            }
            return text;
        } finally {
            connection.disconnect();
        }
    }

    private static String read(InputStream stream) throws IOException {
        try (InputStream in = stream) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[8192];
            for (int n; (n = in.read(buffer)) > 0; ) {
                out.write(buffer, 0, n);
            }
            return out.toString(StandardCharsets.US_ASCII.name());
        }
    }
}
