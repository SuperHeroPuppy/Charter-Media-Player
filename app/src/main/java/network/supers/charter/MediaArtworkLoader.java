package network.supers.charter;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.MediaMetadataRetriever;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.LruCache;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Loads small local covers without decoding media on the UI thread. */
final class MediaArtworkLoader implements AutoCloseable {
    interface Callback {
        /** Runs on the main thread. Artwork is null when the file has no usable image. */
        void onArtwork(Uri uri, Bitmap artwork);
    }

    private static final int MAX_SIDE_PX = 128;
    private static final int CACHE_BYTES = 8 * 1024 * 1024;
    private static final int MISSING_LIMIT = 512;

    private final Context context;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService workers = Executors.newFixedThreadPool(2);
    private final LruCache<String, Bitmap> cache = new LruCache<String, Bitmap>(CACHE_BYTES) {
        @Override protected int sizeOf(String key, Bitmap bitmap) {
            return bitmap.getByteCount();
        }
    };
    private final Map<String, List<Callback>> pending = new HashMap<>();
    private final LinkedHashMap<String, Boolean> missing =
            new LinkedHashMap<String, Boolean>(MISSING_LIMIT, 0.75f, true) {
                @Override protected boolean removeEldestEntry(Map.Entry<String, Boolean> eldest) {
                    return size() > MISSING_LIMIT;
                }
            };
    private boolean closed;

    MediaArtworkLoader(Context context) {
        this.context = context.getApplicationContext();
    }

    void load(Uri uri, boolean video, Callback callback) {
        if (uri == null || callback == null) return;
        String key = (video ? "v:" : "a:") + uri;
        Bitmap cached;
        boolean unavailable;
        synchronized (this) {
            if (closed) return;
            cached = cache.get(key);
            unavailable = missing.containsKey(key);
            if (cached == null && !unavailable) {
                List<Callback> callbacks = pending.get(key);
                if (callbacks != null) {
                    callbacks.add(callback);
                    return;
                }
                callbacks = new ArrayList<>();
                callbacks.add(callback);
                pending.put(key, callbacks);
            }
        }
        if (cached != null || unavailable) {
            dispatch(callback, uri, cached);
            return;
        }
        workers.execute(() -> {
            Bitmap result = decode(uri, video);
            main.post(() -> {
                List<Callback> callbacks;
                synchronized (MediaArtworkLoader.this) {
                    callbacks = pending.remove(key);
                    if (closed) {
                        if (result != null) result.recycle();
                        return;
                    }
                    if (result == null) missing.put(key, Boolean.TRUE);
                    else cache.put(key, result);
                }
                if (callbacks != null) {
                    for (Callback listener : callbacks) listener.onArtwork(uri, result);
                }
            });
        });
    }

    /** Rechecks previously missing covers and frees cached thumbnails. */
    synchronized void clear() {
        cache.evictAll();
        missing.clear();
    }

    @Override public synchronized void close() {
        if (closed) return;
        closed = true;
        pending.clear();
        missing.clear();
        cache.evictAll();
        workers.shutdownNow();
    }

    private void dispatch(Callback callback, Uri uri, Bitmap bitmap) {
        if (Looper.myLooper() == Looper.getMainLooper()) callback.onArtwork(uri, bitmap);
        else main.post(() -> callback.onArtwork(uri, bitmap));
    }

    private Bitmap decode(Uri uri, boolean video) {
        MediaMetadataRetriever retriever = new MediaMetadataRetriever();
        try {
            retriever.setDataSource(context, uri);
            if (video) {
                Bitmap frame = videoFrame(retriever);
                if (frame != null) return fit(frame);
            }
            byte[] embedded = retriever.getEmbeddedPicture();
            if (embedded == null || embedded.length == 0) return null;
            BitmapFactory.Options bounds = new BitmapFactory.Options();
            bounds.inJustDecodeBounds = true;
            BitmapFactory.decodeByteArray(embedded, 0, embedded.length, bounds);
            if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return null;
            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inSampleSize = 1;
            while (Math.max(bounds.outWidth / options.inSampleSize,
                    bounds.outHeight / options.inSampleSize) > MAX_SIDE_PX * 2)
                options.inSampleSize *= 2;
            Bitmap decoded = BitmapFactory.decodeByteArray(embedded, 0, embedded.length, options);
            return decoded == null ? null : fit(decoded);
        } catch (Exception | LinkageError ignored) {
            return null;
        } finally {
            try { retriever.release(); } catch (Exception ignored) { }
        }
    }

    private Bitmap videoFrame(MediaMetadataRetriever retriever) {
        if (Build.VERSION.SDK_INT >= 27) {
            try {
                int width = Integer.parseInt(retriever.extractMetadata(
                        MediaMetadataRetriever.METADATA_KEY_VIDEO_WIDTH));
                int height = Integer.parseInt(retriever.extractMetadata(
                        MediaMetadataRetriever.METADATA_KEY_VIDEO_HEIGHT));
                if (width > 0 && height > 0) {
                    float scale = Math.min(1f, MAX_SIDE_PX / (float) Math.max(width, height));
                    Bitmap scaled = retriever.getScaledFrameAtTime(0,
                            MediaMetadataRetriever.OPTION_CLOSEST_SYNC,
                            Math.max(1, Math.round(width * scale)),
                            Math.max(1, Math.round(height * scale)));
                    if (scaled != null) return scaled;
                }
            } catch (Exception ignored) { }
        }
        return retriever.getFrameAtTime(0, MediaMetadataRetriever.OPTION_CLOSEST_SYNC);
    }

    private Bitmap fit(Bitmap source) {
        int width = source.getWidth();
        int height = source.getHeight();
        if (width <= 0 || height <= 0) {
            source.recycle();
            return null;
        }
        int longest = Math.max(width, height);
        if (longest <= MAX_SIDE_PX) return source;
        float scale = MAX_SIDE_PX / (float) longest;
        Bitmap result = Bitmap.createScaledBitmap(source,
                Math.max(1, Math.round(width * scale)),
                Math.max(1, Math.round(height * scale)), true);
        if (result != source) source.recycle();
        return result;
    }
}
