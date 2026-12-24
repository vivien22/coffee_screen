package fr.coffee.journal;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;

/**
 * The Wi-Fi the phone is on, even when it is not the default network of Android: with a weak Wi-Fi the phone may send everything by the
 * mobile data, where the coffee bridge does not exist. BridgeLink opens its connections on this network.
 *
 * The whole process is bound to it too: a WebView cannot be given a network, it takes the one of its process (BridgePage). The app may
 * do it because it reaches nothing but the bridge; something that needs the internet would have to choose its network itself.
 */
final class HomeWifi extends ConnectivityManager.NetworkCallback {

    private final ConnectivityManager manager;
    private Network network;   // null = no Wi-Fi; guarded by this

    HomeWifi(Context context) {
        manager = context.getSystemService(ConnectivityManager.class);
    }

    void start() {
        // A request, not only a callback: Android then keeps this Wi-Fi up and open to the app while the mobile data is the default.
        // Internet is not asked for: the local network is enough.
        manager.requestNetwork(new NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build(), this);
    }

    synchronized void stop() {
        manager.unregisterNetworkCallback(this);
        network = null;
        manager.bindProcessToNetwork(null);   // the process may live on without its activity
    }

    /**
     * Binds the process to the Wi-Fi; false if there is none. Done at each new Wi-Fi, and again before a WebView loads: the end of a
     * previous activity (stop()) may come after the start of this one, and undo it.
     */
    synchronized boolean bind() {
        return network != null && manager.bindProcessToNetwork(network);
    }

    synchronized Network current() {
        return network;
    }

    /** The Wi-Fi, waited for if there is none yet (the app just started, or the phone changes of access point); null after timeoutMs. */
    synchronized Network await(long timeoutMs) {
        long end = System.nanoTime() + timeoutMs * 1_000_000;
        try {
            for (long left; network == null && (left = (end - System.nanoTime()) / 1_000_000) > 0; ) {
                wait(left);
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        return network;
    }

    @Override
    public synchronized void onAvailable(Network available) {
        network = available;
        bind();
        notifyAll();
    }

    @Override
    public synchronized void onLost(Network lost) {
        if (lost.equals(network)) {   // else the phone is already on another Wi-Fi
            network = null;
            manager.bindProcessToNetwork(null);   // the binding does not end by itself: every connection would fail
        }
    }
}
