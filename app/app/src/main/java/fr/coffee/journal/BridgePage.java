package fr.coffee.journal;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.webkit.HttpAuthHandler;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.ByteArrayInputStream;
import java.util.Collections;

/**
 * The page of the coffee bridge itself (/status: its state, the console of the R4), shown over the journal. In the app and not in the
 * browser of the phone: the browser follows the default network of Android, so with a weak Wi-Fi the mobile data, where the bridge does
 * not exist. This process is bound to the Wi-Fi (HomeWifi), its WebViews with it.
 *
 * A WebView of its own, because what comes from the network must not reach the link of the journal page to the machine: the object
 * AndroidSerial exists only in the WebView it was given to, and this one is given none. It loads nothing but the bridge.
 *
 * The files (the R4 update) are not for the phone: no file chooser and no password are offered here.
 */
@SuppressLint({"ViewConstructor", "SetTextI18n"})   // never made from a layout file; the app is in English only
final class BridgePage extends LinearLayout {

    private static final String PATH = "/status";

    private final String address;   // of the bridge, as in its URLs (192.168.1.163)
    private final Runnable close;   // back to the journal
    private final LinearLayout notice;
    private final TextView noticeText;
    private final WebView web;
    private boolean failed = false;

    @SuppressLint("SetJavaScriptEnabled")   // the console of the page is a script; only the bridge is loaded (Client)
    BridgePage(Context context, String address, Runnable close) {
        super(context);
        this.address = address;
        this.close = close;
        setOrientation(VERTICAL);

        // What is said in place of the page, or above it, with a way back that does not depend on the page
        notice = new LinearLayout(context);
        notice.setOrientation(VERTICAL);
        notice.setGravity(Gravity.CENTER_HORIZONTAL);
        int margin = Math.round(16 * getResources().getDisplayMetrics().density);
        notice.setPadding(margin, margin, margin, margin);
        noticeText = new TextView(context);
        noticeText.setGravity(Gravity.CENTER_HORIZONTAL);
        notice.addView(noticeText);
        Button back = new Button(context);
        back.setText("Back to the journal");
        back.setOnClickListener(view -> close.run());
        notice.addView(back, new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
        addView(notice);

        web = new WebView(context);
        web.getSettings().setJavaScriptEnabled(true);
        web.getSettings().setAllowFileAccess(false);
        web.getSettings().setAllowContentAccess(false);
        web.setWebViewClient(new Client());
        addView(web, new LayoutParams(LayoutParams.MATCH_PARENT, 0, 1));

        // The field of the console is near the bottom of the page: it is kept above the keyboard, which Android 15 draws over the app.
        // (MainActivity already keeps this view above the navigation bar, which the keyboard covers.)
        setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT < 30) {
                return insets;
            }
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            Insets keyboard = insets.getInsets(WindowInsets.Type.ime());
            view.setPadding(0, 0, 0, Math.max(0, keyboard.bottom - bars.bottom));
            return WindowInsets.CONSUMED;   // else a WebView that makes room for the keyboard itself would do it twice
        });
    }

    /** The process must be on the Wi-Fi already (HomeWifi.bind()). */
    void load() {
        noticeText.setText("Opening the page of the coffee bridge...");
        web.loadUrl("http://" + address + PATH);
    }

    /** Said above the page, which stays with the last lines of its console: the bridge is gone, or refused. */
    void lost(String message) {
        failed = true;
        noticeText.setText(message);
        notice.setVisibility(VISIBLE);
    }

    /** The Back of the phone: from a page opened by this one (the journal as text, the log) to this one, from this one to the journal. */
    void back() {
        String url = web.getUrl();
        // By the path and not by the history alone: a Tare loads /status again, which may count as one more page
        if (!failed && url != null && !PATH.equals(Uri.parse(url).getPath()) && web.canGoBack()) {
            web.goBack();
        } else {
            close.run();
        }
    }

    void destroy() {
        web.destroy();
    }

    private boolean ofBridge(Uri url) {
        return "http".equals(url.getScheme()) && address.equalsIgnoreCase(url.getAuthority());
    }

    private final class Client extends WebViewClient {

        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            return !ofBridge(request.getUrl());   // true = not loaded, here or elsewhere
        }

        // The method above is not asked for a form nor for what a page loads (a picture, a fetch): the same rule for them.
        // (Not on the UI thread.)
        @Override
        public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
            if (ofBridge(request.getUrl())) {
                return null;   // loaded as usual
            }
            return new WebResourceResponse("text/plain", "utf-8", 403, "Not the bridge", Collections.emptyMap(),
                                           new ByteArrayInputStream(new byte[0]));
        }

        @Override
        public void onPageCommitVisible(WebView view, String url) {
            if (!failed) {
                notice.setVisibility(View.GONE);
            }
        }

        // Sending a firmware or cancelling a pending one: without the password the bridge answers an empty page
        @Override
        public void onReceivedHttpAuthRequest(WebView view, HttpAuthHandler handler, String host, String realm) {
            handler.cancel();
            web.setVisibility(GONE);
            lost("This needs the update password, which the app does not have: do it from a PC, on http://coffee-screen.local/status.");
        }

        // Only for the page itself: a question of its console without an answer is asked again 400 ms later, and MainActivity, which
        // polls the bridge, says when it is gone (lost())
        @Override
        public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
            if (request.isForMainFrame()) {
                web.setVisibility(GONE);   // the error page of the WebView
                lost("The coffee bridge does not answer (" + error.getDescription() + "). Is the phone still on its Wi-Fi?");
            }
        }
    }
}
