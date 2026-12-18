package com.starry.menu.ui.view;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.Handler;
import android.os.Looper;
import android.util.LruCache;

import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;

/** Tiny remote avatar loader: memory cache + background fetch, callback posted to the main thread. */
final class AvatarLoader {
    interface Callback {
        void onLoaded(String url, Bitmap bitmap);
    }

    private static final LruCache<String, Bitmap> CACHE = new LruCache<String, Bitmap>(8 * 1024 * 1024) {
        @Override
        protected int sizeOf(String key, Bitmap value) {
            return value == null ? 0 : value.getByteCount();
        }
    };
    private static final ExecutorService POOL = Executors.newFixedThreadPool(2, new ThreadFactory() {
        @Override
        public Thread newThread(Runnable runnable) {
            Thread thread = new Thread(runnable, "starlight-avatar");
            thread.setDaemon(true);
            return thread;
        }
    });
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    private AvatarLoader() {
    }

    static Bitmap cached(String url) {
        return url == null || url.isEmpty() ? null : CACHE.get(url);
    }

    static void load(final String url, final Callback callback) {
        if (url == null || url.isEmpty() || callback == null) return;
        final Bitmap hit = CACHE.get(url);
        if (hit != null) {
            MAIN.post(new Runnable() {
                @Override
                public void run() { callback.onLoaded(url, hit); }
            });
            return;
        }
        POOL.execute(new Runnable() {
            @Override
            public void run() {
                Bitmap fetched = null;
                HttpURLConnection conn = null;
                try {
                    URL u = new URL(url);
                    String scheme = u.getProtocol();
                    if (!"https".equalsIgnoreCase(scheme) && !"http".equalsIgnoreCase(scheme)) return;
                    conn = (HttpURLConnection) u.openConnection();
                    conn.setConnectTimeout(8000);
                    conn.setReadTimeout(8000);
                    conn.setInstanceFollowRedirects(true);
                    conn.setRequestProperty("User-Agent", "StarlightMenu/1.0");
                    conn.setRequestMethod("GET");
                    if (conn.getResponseCode() != 200) return;
                    InputStream in = conn.getInputStream();
                    try {
                        fetched = BitmapFactory.decodeStream(in);
                    } finally {
                        try { in.close(); } catch (Throwable ignored) { }
                    }
                    if (fetched != null) CACHE.put(url, fetched);
                } catch (Throwable ignored) {
                    fetched = null;
                } finally {
                    if (conn != null) conn.disconnect();
                }
                final Bitmap result = fetched;
                MAIN.post(new Runnable() {
                    @Override
                    public void run() { callback.onLoaded(url, result); }
                });
            }
        });
    }
}
