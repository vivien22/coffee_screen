package fr.coffee.journal;

/**
 * The bar behind the text of the line "Downloading the app...": the share of the APK received, told when it grows and at most every
 * 100 ms (and once at its end). Without a length announced nothing is told: the text stays alone. Nothing of Android here.
 */
final class DownloadProgress {

    private static final long PERIOD_MS = 100;

    interface Listener {
        void percent(int percent);
    }

    private final long total;       // bytes announced, 0 or less = unknown
    private final Listener listener;
    private int told = 0;
    private long toldAt;

    DownloadProgress(long total, Listener listener) {
        this.total = total;
        this.listener = listener;
        toldAt = -PERIOD_MS;
    }

    /** received: all the bytes so far; nowMs: a clock that only goes forward, from any origin. */
    void received(long received, long nowMs) {
        if (total <= 0) {
            return;
        }
        int percent = (int) Math.min(100, received * 100 / total);
        if (percent > told && (percent == 100 || told == 0 || nowMs - toldAt >= PERIOD_MS)) {
            told = percent;
            toldAt = nowMs;
            listener.percent(percent);
        }
    }

    /**
     * The JavaScript that fills the background of the line, from the left. One colour for the light and the dark theme: the accent of the
     * page, seen through, so that its text reads over the filled part as over the empty one.
     */
    static String script(int percent) {
        return "(function(){var p=document.getElementById('appUpdate');if(p)p.style.background="
                + "'linear-gradient(to right,rgba(79,179,189,.35) " + percent + "%,transparent " + percent + "%)';})()";
    }
}
