package network.supers.charter;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Random;
import java.util.Set;

/** Plans an audio queue while keeping shuffle history stable for Previous and Next. */
public final class PlaybackOrder {
    public enum Mode { OFF, SHUFFLE, SMART }

    public static final class Track {
        public final String id;
        public final String title;
        public final String artist;
        public final boolean video;
        public final boolean autoEligible;

        public Track(String id, String title, String artist, boolean video) {
            this(id, title, artist, video, true);
        }

        public Track(String id, String title, String artist, boolean video,
                boolean autoEligible) {
            if (id == null || id.isEmpty()) throw new IllegalArgumentException("Track id is required");
            this.id = id;
            this.title = title == null ? "" : title;
            this.artist = artist == null ? "" : artist;
            this.video = video;
            this.autoEligible = autoEligible;
        }
    }

    private final Random random;
    private final LinkedHashMap<String, Track> tracks = new LinkedHashMap<>();
    private final ArrayList<String> history = new ArrayList<>();
    private final ArrayList<String> planned = new ArrayList<>();
    private final Set<String> seenThisCycle = new HashSet<>();
    private Mode mode = Mode.OFF;
    private boolean repeat;
    private boolean queueBuilt;
    private int historyPosition = -1;

    public PlaybackOrder() {
        this(new Random());
    }

    PlaybackOrder(Random random) {
        this.random = random;
    }

    /** Replaces the source library. Call select() again to restore a playing item. */
    public void setTracks(List<Track> library) {
        tracks.clear();
        if (library != null) {
            for (Track track : library) {
                if (track != null) tracks.put(track.id, track);
            }
        }
        resetOrder();
    }

    /** Changing shuffle mode discards the generated queue and navigation history. */
    public void setMode(Mode nextMode) {
        if (nextMode == null) throw new IllegalArgumentException("Mode is required");
        if (mode == nextMode) return;
        mode = nextMode;
        resetOrder();
    }

    public Mode getMode() {
        return mode;
    }

    public void setRepeat(boolean enabled) {
        repeat = enabled;
    }

    public boolean isRepeat() {
        return repeat;
    }

    /** Selects a track manually. A video is playable but never enters an automatic music queue. */
    public Track select(String id) {
        Track selected = tracks.get(id);
        if (selected == null) return null;
        Track current = current();
        if (current != null && current.id.equals(id)) return current;
        if (current != null && (current.video || selected.video)) resetOrder();
        while (history.size() > historyPosition + 1) history.remove(history.size() - 1);
        history.add(id);
        historyPosition = history.size() - 1;
        seenThisCycle.add(id);
        planned.clear();
        queueBuilt = false;
        return selected;
    }

    public Track current() {
        if (historyPosition < 0 || historyPosition >= history.size()) return null;
        return tracks.get(history.get(historyPosition));
    }

    /** Returns null at the start. In OFF mode, Previous follows library order. */
    public Track previous() {
        Track current = current();
        if (current == null || current.video) return null;
        if (mode == Mode.OFF) {
            List<Track> audio = audioTracks();
            int index = indexOf(audio, current.id);
            if (index < 0) return null;
            int previous = index - 1;
            if (previous < 0) previous = repeat ? audio.size() - 1 : -1;
            return previous < 0 ? null : select(audio.get(previous).id);
        }
        if (historyPosition == 0) return null;
        historyPosition--;
        return current();
    }

    /** Reuses recorded forward history before taking another planned shuffle item. */
    public Track next() {
        Track current = current();
        if (current != null && current.video) return null;
        if (mode == Mode.OFF) {
            List<Track> audio = audioTracks();
            if (audio.isEmpty()) return null;
            int index = current == null ? -1 : indexOf(audio, current.id);
            int next = index + 1;
            if (next >= audio.size()) next = repeat ? 0 : -1;
            return next < 0 ? null : select(audio.get(next).id);
        }
        if (historyPosition + 1 < history.size()) {
            historyPosition++;
            return current();
        }
        if (!queueBuilt) buildQueue();
        if (planned.isEmpty() && repeat) {
            seenThisCycle.clear();
            if (current != null) seenThisCycle.add(current.id);
            queueBuilt = false;
            buildQueue();
        }
        if (planned.isEmpty()) return null;
        String id = planned.remove(0);
        history.add(id);
        historyPosition = history.size() - 1;
        seenThisCycle.add(id);
        return current();
    }

    /** Only future tracks, including recorded forward history after Previous. */
    public List<Track> upcoming() {
        Track current = current();
        if (current != null && current.video) return Collections.emptyList();
        ArrayList<Track> result = new ArrayList<>();
        if (mode == Mode.OFF) {
            List<Track> audio = audioTracks();
            int index = current == null ? -1 : indexOf(audio, current.id);
            for (int i = index + 1; i < audio.size(); i++) result.add(audio.get(i));
            return result;
        }
        for (int i = historyPosition + 1; i < history.size(); i++) {
            Track track = tracks.get(history.get(i));
            if (track != null && !track.video) result.add(track);
        }
        if (!queueBuilt) buildQueue();
        for (String id : planned) {
            Track track = tracks.get(id);
            if (track != null) result.add(track);
        }
        return result;
    }

    /** Full finite Media3 queue; use queueIndex() as the start index. */
    public List<Track> queueOrder() {
        Track current = current();
        if (current != null && current.video) return Collections.singletonList(current);
        if (mode == Mode.OFF) {
            List<Track> eligible = audioTracks();
            if (current == null || current.autoEligible) return eligible;
            ArrayList<Track> result = new ArrayList<>(eligible.size() + 1);
            result.add(current);
            result.addAll(eligible);
            return result;
        }
        ArrayList<Track> result = new ArrayList<>();
        for (String id : history) {
            Track track = tracks.get(id);
            if (track != null && !track.video) result.add(track);
        }
        if (!queueBuilt) buildQueue();
        for (String id : planned) {
            Track track = tracks.get(id);
            if (track != null) result.add(track);
        }
        return result;
    }

    public int queueIndex() {
        Track current = current();
        if (current == null) return -1;
        if (current.video) return 0;
        if (!current.autoEligible && mode == Mode.OFF) return 0;
        return mode == Mode.OFF ? indexOf(audioTracks(), current.id) : historyPosition;
    }

    private void resetOrder() {
        history.clear();
        planned.clear();
        seenThisCycle.clear();
        historyPosition = -1;
        queueBuilt = false;
    }

    private List<Track> audioTracks() {
        ArrayList<Track> audio = new ArrayList<>();
        for (Track track : tracks.values())
            if (!track.video && track.autoEligible) audio.add(track);
        return audio;
    }

    private int indexOf(List<Track> list, String id) {
        for (int i = 0; i < list.size(); i++) if (list.get(i).id.equals(id)) return i;
        return -1;
    }

    private void buildQueue() {
        queueBuilt = true;
        planned.clear();
        ArrayList<Track> pool = new ArrayList<>();
        for (Track track : tracks.values()) {
            if (!track.video && track.autoEligible && !seenThisCycle.contains(track.id))
                pool.add(track);
        }
        if (mode == Mode.SHUFFLE) {
            Collections.shuffle(pool, random);
            for (Track track : pool) planned.add(track.id);
            return;
        }
        if (mode != Mode.SMART) return;

        ArrayList<String> recentArtists = new ArrayList<>(5);
        for (int i = historyPosition; i >= 0 && recentArtists.size() < 5; i--) {
            Track track = tracks.get(history.get(i));
            if (track != null) recentArtists.add(artistKey(track));
        }
        while (!pool.isEmpty()) {
            int bestScore = Integer.MAX_VALUE;
            int choice = 0;
            int ties = 0;
            for (int i = 0; i < pool.size(); i++) {
                String artist = artistKey(pool.get(i));
                int score = !recentArtists.contains(artist) ? 0
                        : (!recentArtists.isEmpty() && recentArtists.get(0).equals(artist) ? 3 : 2);
                if (score < bestScore) {
                    bestScore = score;
                    choice = i;
                    ties = 1;
                } else if (score == bestScore && random.nextInt(++ties) == 0) {
                    choice = i;
                }
            }
            Track chosen = pool.remove(choice);
            planned.add(chosen.id);
            recentArtists.add(0, artistKey(chosen));
            if (recentArtists.size() > 5) recentArtists.remove(5);
        }
    }

    private String artistKey(Track track) {
        String artist = track.artist.trim();
        if (artist.isEmpty() || artist.equalsIgnoreCase("Unknown artist")) return "unknown:" + track.id;
        return artist.toLowerCase(Locale.ROOT);
    }
}
