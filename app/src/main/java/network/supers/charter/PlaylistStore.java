package network.supers.charter;

import android.content.Context;
import android.content.SharedPreferences;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** Saved playlists contain URI keys from the local Charter library. */
public final class PlaylistStore {
    public static final String LIKED = "Liked";

    private static final String PREF_FILE = "charter_playlists";
    private static final String PREF_DATA = "data";

    private final SharedPreferences preferences;
    private final LinkedHashSet<String> liked = new LinkedHashSet<>();
    private final LinkedHashMap<String, LinkedHashSet<String>> playlists = new LinkedHashMap<>();

    public PlaylistStore(Context context) {
        preferences = context.getApplicationContext()
                .getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE);
        load();
    }

    public synchronized List<String> names() {
        ArrayList<String> result = new ArrayList<>(playlists.size() + 1);
        result.add(LIKED);
        result.addAll(playlists.keySet());
        return result;
    }

    public synchronized List<String> items(String name) {
        LinkedHashSet<String> entries = entriesFor(name);
        return entries == null ? new ArrayList<>() : new ArrayList<>(entries);
    }

    public synchronized boolean create(String name) {
        String clean = cleanName(name);
        if (clean.isEmpty() || keyFor(clean) != null || isLikedName(clean)) return false;
        playlists.put(clean, new LinkedHashSet<>());
        save();
        return true;
    }

    public synchronized boolean rename(String oldName, String newName) {
        String oldKey = keyFor(oldName);
        String clean = cleanName(newName);
        if (oldKey == null || clean.isEmpty() || isLikedName(clean)) return false;
        String existing = keyFor(clean);
        if (existing != null && !existing.equals(oldKey)) return false;
        if (oldKey.equals(clean)) return true;

        LinkedHashMap<String, LinkedHashSet<String>> renamed = new LinkedHashMap<>();
        for (Map.Entry<String, LinkedHashSet<String>> entry : playlists.entrySet()) {
            renamed.put(entry.getKey().equals(oldKey) ? clean : entry.getKey(), entry.getValue());
        }
        playlists.clear();
        playlists.putAll(renamed);
        save();
        return true;
    }

    public synchronized boolean delete(String name) {
        String key = keyFor(name);
        if (key == null) return false;
        playlists.remove(key);
        save();
        return true;
    }

    public synchronized boolean add(String name, String uri) {
        LinkedHashSet<String> entries = entriesFor(name);
        String clean = cleanUri(uri);
        if (entries == null || clean.isEmpty() || !entries.add(clean)) return false;
        save();
        return true;
    }

    public synchronized boolean remove(String name, String uri) {
        LinkedHashSet<String> entries = entriesFor(name);
        String clean = cleanUri(uri);
        if (entries == null || clean.isEmpty() || !entries.remove(clean)) return false;
        save();
        return true;
    }

    public synchronized boolean contains(String name, String uri) {
        LinkedHashSet<String> entries = entriesFor(name);
        return entries != null && entries.contains(cleanUri(uri));
    }

    public synchronized boolean isLiked(String uri) {
        return liked.contains(cleanUri(uri));
    }

    /** Returns the new liked state. */
    public synchronized boolean toggleLiked(String uri) {
        String clean = cleanUri(uri);
        if (clean.isEmpty()) return false;
        boolean next = !liked.contains(clean);
        setLiked(clean, next);
        return next;
    }

    /** Returns whether the state changed. */
    public synchronized boolean setLiked(String uri, boolean value) {
        String clean = cleanUri(uri);
        if (clean.isEmpty()) return false;
        boolean changed = value ? liked.add(clean) : liked.remove(clean);
        if (changed) save();
        return changed;
    }

    /** Removes a deleted library entry from every saved playlist. */
    public synchronized void removeMedia(String uri) {
        String clean = cleanUri(uri);
        if (clean.isEmpty()) return;
        boolean changed = liked.remove(clean);
        for (LinkedHashSet<String> entries : playlists.values()) changed |= entries.remove(clean);
        if (changed) save();
    }

    private LinkedHashSet<String> entriesFor(String name) {
        if (isLikedName(name)) return liked;
        String key = keyFor(name);
        return key == null ? null : playlists.get(key);
    }

    private String keyFor(String name) {
        String clean = cleanName(name).toLowerCase(Locale.ROOT);
        if (clean.isEmpty()) return null;
        for (String key : playlists.keySet()) {
            if (key.toLowerCase(Locale.ROOT).equals(clean)) return key;
        }
        return null;
    }

    private static boolean isLikedName(String name) {
        return LIKED.equalsIgnoreCase(cleanName(name));
    }

    private static String cleanName(String name) {
        return name == null ? "" : name.trim();
    }

    private static String cleanUri(String uri) {
        return uri == null ? "" : uri.trim();
    }

    private static void readItems(JSONArray array, LinkedHashSet<String> target) {
        if (array == null) return;
        for (int i = 0; i < array.length(); i++) {
            String value = cleanUri(array.optString(i, ""));
            if (!value.isEmpty()) target.add(value);
        }
    }

    private void load() {
        try {
            JSONObject root = new JSONObject(preferences.getString(PREF_DATA, "{}"));
            readItems(root.optJSONArray("liked"), liked);
            JSONArray saved = root.optJSONArray("playlists");
            if (saved == null) return;
            for (int i = 0; i < saved.length(); i++) {
                JSONObject item = saved.optJSONObject(i);
                if (item == null) continue;
                String name = cleanName(item.optString("name", ""));
                if (name.isEmpty() || isLikedName(name) || keyFor(name) != null) continue;
                LinkedHashSet<String> entries = new LinkedHashSet<>();
                readItems(item.optJSONArray("items"), entries);
                playlists.put(name, entries);
            }
        } catch (Exception ignored) {
            liked.clear();
            playlists.clear();
        }
    }

    private void save() {
        JSONObject root = new JSONObject();
        JSONArray list = new JSONArray();
        try {
            root.put("version", 1);
            root.put("liked", new JSONArray(liked));
            for (Map.Entry<String, LinkedHashSet<String>> entry : playlists.entrySet()) {
                JSONObject item = new JSONObject();
                item.put("name", entry.getKey());
                item.put("items", new JSONArray(entry.getValue()));
                list.put(item);
            }
            root.put("playlists", list);
            preferences.edit().putString(PREF_DATA, root.toString()).apply();
        } catch (Exception ignored) { }
    }
}
