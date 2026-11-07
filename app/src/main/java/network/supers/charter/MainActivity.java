package network.supers.charter;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.content.UriPermission;
import android.content.res.ColorStateList;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.media.MediaMetadataRetriever;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;

import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.Player;
import androidx.media3.session.MediaController;
import androidx.media3.session.SessionToken;
import androidx.media3.ui.PlayerView;

import com.google.common.util.concurrent.ListenableFuture;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class MainActivity extends Activity {
    private static final int PICK_MEDIA = 100;
    private static final String PREFS = "charter_library";
    private static final int BG = 0xff202020;
    private static final int PANEL = 0xff2b2b2b;
    private static final int PLAYER_BG = 0xff1a1a1a;
    private static final int ACCENT = 0xffef9f09;
    private static final int TEXT = 0xfff5f5f5;
    private static final int MUTED = 0xffaeaeae;
    private static final int BORDER = 0xff424242;
    private static final String MODE_PREF = "playback_mode";
    private static final String REPEAT_PREF = "repeat";

    private static final class Entry {
        final Uri uri;
        final String title;
        final String artist;
        final long size;
        final boolean video;
        Entry(Uri uri, String title, String artist, long size, boolean video) {
            this.uri = uri;
            this.title = title;
            this.artist = artist;
            this.size = size;
            this.video = video;
        }
    }

    private static final class RowHolder {
        LinearLayout row;
        LinearLayout shell;
        ImageView cover;
        TextView title;
        TextView detail;
        ImageButton liked;
        ImageButton actions;
    }

    private final ArrayList<Entry> media = new ArrayList<>();
    private final ArrayList<Integer> visibleIndices = new ArrayList<>();
    private final ArrayList<Integer> queueIndices = new ArrayList<>();
    private final ExecutorService storage = Executors.newSingleThreadExecutor();
    private final Handler clock = new Handler(Looper.getMainLooper());
    private final PlaybackOrder playbackOrder = new PlaybackOrder();
    private final ArrayList<Entry> playbackSource = new ArrayList<>();
    private final HashMap<String, Entry> byUri = new HashMap<>();
    private PlaylistStore playlists;
    private MediaArtworkLoader artwork;
    private BaseAdapter adapter;
    private ListView library;
    private LinearLayout libraryPage;
    private LinearLayout playlistsPage;
    private LinearLayout settingsPage;
    private LinearLayout playlistItems;
    private TextView pageTitle;
    private Button backPlaylist;
    private TextView mediaCount;
    private TextView playlistTitle;
    private TextView modeDescription;
    private ImageView miniArtwork;
    private ImageButton repeatButton;
    private ImageButton shuffleButton;
    private ImageButton playPause;
    private Button libraryTab;
    private Button playlistsTab;
    private Button settingsTab;
    private Button queueButton;
    private String activePlaylist;
    private int page;
    private PlayerView videoView;
    private SeekBar seek;
    private Button clearSearch;
    private EditText search;
    private TextView nowPlaying;
    private TextView artistLabel;
    private TextView time;
    private ListenableFuture<MediaController> controllerFuture;
    private MediaController controller;
    private Intent pendingOpen;
    private int pendingIndex = -1;
    private boolean queueMode;
    private boolean destroyed;

    private final Player.Listener playbackListener = new Player.Listener() {
        @Override public void onEvents(Player player, Player.Events events) {
            updatePlaybackUi();
            refreshList();
        }
        @Override public void onPlayerError(PlaybackException error) {
            Toast.makeText(MainActivity.this, "This file could not be played", Toast.LENGTH_LONG).show();
        }
    };

    private final Runnable progressTick = new Runnable() {
        @Override public void run() {
            updateProgress();
            clock.postDelayed(this, 500);
        }
    };

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        int[] metrics = CharterGapi.metrics(getResources().getConfiguration().screenWidthDp);
        playlists = new PlaylistStore(this);
        artwork = new MediaArtworkLoader(this);
        String savedMode = getPreferences(MODE_PRIVATE).getString(MODE_PREF, PlaybackOrder.Mode.OFF.name());
        try { playbackOrder.setMode(PlaybackOrder.Mode.valueOf(savedMode)); }
        catch (IllegalArgumentException ignored) { playbackOrder.setMode(PlaybackOrder.Mode.OFF); }
        playbackOrder.setRepeat(getPreferences(MODE_PRIVATE).getBoolean(REPEAT_PREF, false));
        getWindow().setStatusBarColor(PLAYER_BG);
        getWindow().setNavigationBarColor(PLAYER_BG);
        LinearLayout root = column();
        root.setBackgroundColor(BG);

        LinearLayout brand = row();
        brand.setGravity(android.view.Gravity.CENTER_VERTICAL);
        brand.setPadding(dp(16), dp(8), dp(16), dp(8));
        brand.setBackgroundColor(PLAYER_BG);
        ImageView logo = new ImageView(this);
        logo.setImageResource(R.drawable.charter_logo);
        brand.addView(logo, new LinearLayout.LayoutParams(dp(34), dp(34)));
        TextView brandText = label("Charter Media Player", 18, TEXT);
        brandText.setTypeface(null, Typeface.BOLD);
        LinearLayout.LayoutParams brandParams = new LinearLayout.LayoutParams(0, dp(44), 1);
        brandParams.leftMargin = dp(10);
        brand.addView(brandText, brandParams);
        root.addView(brand);

        LinearLayout tabs = row();
        tabs.setPadding(dp(metrics[0]), dp(4), dp(metrics[0]), dp(4));
        tabs.setBackgroundColor(PLAYER_BG);
        libraryTab = tab("Library", R.drawable.icon_home, 0);
        playlistsTab = tab("Playlists", R.drawable.icon_heart, 1);
        settingsTab = tab("Settings", R.drawable.icon_settings, 2);
        tabs.addView(libraryTab, weighted(dp(44)));
        tabs.addView(playlistsTab, weighted(dp(44)));
        tabs.addView(settingsTab, weighted(dp(44)));
        root.addView(tabs);

        FrameLayout pages = new FrameLayout(this);
        root.addView(pages, new LinearLayout.LayoutParams(-1, 0, 1));
        libraryPage = column();
        libraryPage.setPadding(dp(metrics[0]), dp(8), dp(metrics[0]), 0);
        pages.addView(libraryPage);
        playlistsPage = column();
        playlistsPage.setPadding(dp(metrics[0]), dp(metrics[0]), dp(metrics[0]), dp(metrics[0]));
        pages.addView(playlistsPage);
        settingsPage = column();
        settingsPage.setPadding(dp(metrics[0]), dp(metrics[0]), dp(metrics[0]), dp(metrics[0]));
        pages.addView(settingsPage);

        backPlaylist = button("\u2190  Playlists", false);
        backPlaylist.setVisibility(View.GONE);
        backPlaylist.setOnClickListener(view -> {
            activePlaylist = null;
            showPage(1);
        });
        libraryPage.addView(backPlaylist, new LinearLayout.LayoutParams(-1, dp(36)));
        pageTitle = label("Library", 22, TEXT);
        pageTitle.setTypeface(null, Typeface.BOLD);
        libraryPage.addView(pageTitle);
        libraryPage.addView(label("Everything saved in Charter Media Player", 12, MUTED));

        LinearLayout searchRow = row();
        searchRow.setGravity(android.view.Gravity.CENTER_VERTICAL);
        searchRow.setBackground(panel(BG, BORDER, 8));
        searchRow.setPadding(dp(10), 0, dp(4), 0);
        ImageView searchIcon = new ImageView(this);
        searchIcon.setImageResource(R.drawable.icon_search);
        searchIcon.setColorFilter(MUTED);
        searchRow.addView(searchIcon, new LinearLayout.LayoutParams(dp(20), dp(20)));
        search = new EditText(this);
        search.setSingleLine(true);
        search.setTextSize(14);
        search.setTextColor(TEXT);
        search.setHintTextColor(MUTED);
        search.setHint("Search audio and video");
        search.setBackgroundColor(Color.TRANSPARENT);
        search.setPadding(dp(8), 0, 0, 0);
        search.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence value, int start, int count, int after) { }
            @Override public void onTextChanged(CharSequence value, int start, int before, int count) {
                clearSearch.setVisibility(value.length() == 0 || queueMode ? View.GONE : View.VISIBLE);
                if (!queueMode) refreshList();
            }
            @Override public void afterTextChanged(Editable value) { }
        });
        searchRow.addView(search, new LinearLayout.LayoutParams(0, dp(42), 1));
        clearSearch = button("\u00d7", false);
        clearSearch.setContentDescription("Clear search");
        clearSearch.setVisibility(View.GONE);
        clearSearch.setOnClickListener(view -> search.setText(""));
        searchRow.addView(clearSearch, new LinearLayout.LayoutParams(dp(38), dp(38)));
        libraryPage.addView(searchRow);

        LinearLayout tools = row();
        tools.setPadding(0, dp(10), 0, dp(6));
        queueButton = button("View queue", false);
        queueButton.setOnClickListener(view -> {
            queueMode = !queueMode;
            queueButton.setText(queueMode ? "View library" : "View queue");
            searchRow.setVisibility(queueMode ? View.GONE : View.VISIBLE);
            refreshList();
        });
        tools.addView(queueButton, weighted(dp(40)));
        Button importButton = button("Import", false);
        setButtonIcon(importButton, R.drawable.icon_add);
        importButton.setOnClickListener(view -> openPicker());
        tools.addView(importButton, weighted(dp(40)));
        Button refreshButton = button("Refresh", false);
        setButtonIcon(refreshButton, R.drawable.icon_refresh);
        refreshButton.setOnClickListener(view -> refreshLibrary());
        tools.addView(refreshButton, weighted(dp(40)));
        libraryPage.addView(tools);
        mediaCount = label("0 media items", 12, MUTED);
        libraryPage.addView(mediaCount);

        library = new ListView(this);
        library.setBackgroundColor(BG);
        library.setDivider(null);
        library.setSelector(android.R.color.transparent);
        adapter = new BaseAdapter() {
            @Override public int getCount() { return queueMode ? queueIndices.size() : visibleIndices.size(); }
            @Override public Object getItem(int position) { return entryAt(position); }
            @Override public long getItemId(int position) { return position; }
            @Override public View getView(int position, View convertView, ViewGroup parent) {
                return mediaRow(position, convertView);
            }
        };
        library.setAdapter(adapter);
        library.setOnItemClickListener((parent, view, position, id) -> {
            if (queueMode) {
                if (controller != null && position < controller.getMediaItemCount()) {
                    controller.seekTo(position, 0);
                    controller.play();
                }
            } else if (position < visibleIndices.size()) play(visibleIndices.get(position));
        });
        library.setOnItemLongClickListener((parent, view, position, id) -> {
            if (queueMode && controller != null && position < controller.getMediaItemCount()) {
                showQueueActions(position);
                return true;
            } else if (!queueMode && position < visibleIndices.size()) {
                showLibraryActions(visibleIndices.get(position));
                return true;
            }
            return false;
        });
        libraryPage.addView(library, new LinearLayout.LayoutParams(-1, 0, 1));

        buildPlaylistsPage();
        buildSettingsPage();

        videoView = new PlayerView(this);
        videoView.setUseController(false);
        videoView.setVisibility(View.GONE);
        root.addView(videoView, new LinearLayout.LayoutParams(-1, dp(180)));

        LinearLayout player = column();
        player.setPadding(dp(12), dp(8), dp(12), dp(8));
        player.setBackgroundColor(PLAYER_BG);
        LinearLayout track = row();
        track.setGravity(android.view.Gravity.CENTER_VERTICAL);
        miniArtwork = new ImageView(this);
        miniArtwork.setImageResource(R.drawable.icon_musical);
        miniArtwork.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        miniArtwork.setPadding(dp(14), dp(14), dp(14), dp(14));
        miniArtwork.setBackground(panel(PANEL, Color.TRANSPARENT, 5));
        track.addView(miniArtwork, new LinearLayout.LayoutParams(dp(48), dp(48)));
        LinearLayout trackLabels = column();
        trackLabels.setPadding(dp(10), 0, 0, 0);
        nowPlaying = label("Nothing playing", 14, TEXT);
        nowPlaying.setTypeface(null, Typeface.BOLD);
        nowPlaying.setSingleLine(true);
        nowPlaying.setEllipsize(android.text.TextUtils.TruncateAt.END);
        trackLabels.addView(nowPlaying);
        artistLabel = label("Library ready", 12, MUTED);
        trackLabels.addView(artistLabel);
        track.addView(trackLabels, new LinearLayout.LayoutParams(0, -2, 1));
        player.addView(track);

        LinearLayout controls = row();
        controls.setGravity(android.view.Gravity.CENTER);
        repeatButton = iconButton(R.drawable.icon_loop, "Repeat", this::toggleRepeat);
        controls.addView(repeatButton, weighted(dp(40)));
        controls.addView(iconButton(android.R.drawable.ic_media_previous, "Previous", this::previous), weighted(dp(40)));
        playPause = iconButton(android.R.drawable.ic_media_play, "Play", this::togglePlayback);
        controls.addView(playPause, weighted(dp(40)));
        controls.addView(iconButton(android.R.drawable.ic_media_next, "Next", this::next), weighted(dp(40)));
        shuffleButton = iconButton(R.drawable.icon_shuffle, "Shuffle", this::cycleShuffle);
        controls.addView(shuffleButton, weighted(dp(40)));
        player.addView(controls);

        seek = new SeekBar(this);
        seek.setProgressTintList(ColorStateList.valueOf(ACCENT));
        seek.setThumbTintList(ColorStateList.valueOf(TEXT));
        seek.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int value, boolean fromUser) { }
            @Override public void onStartTrackingTouch(SeekBar bar) { }
            @Override public void onStopTrackingTouch(SeekBar bar) {
                if (controller != null && controller.getMediaItemCount() > 0)
                    controller.seekTo(bar.getProgress());
            }
        });
        player.addView(seek, new LinearLayout.LayoutParams(-1, dp(26)));
        time = label("0:00 / 0:00", 11, MUTED);
        time.setGravity(android.view.Gravity.CENTER);
        player.addView(time);
        root.addView(player);
        setContentView(root);

        showPage(0);
        updateModeButtons();
        loadLibrary();
        if (Intent.ACTION_VIEW.equals(getIntent().getAction())) pendingOpen = getIntent();
    }
    @Override protected void onStart() {
        super.onStart();
        SessionToken token = new SessionToken(this, new ComponentName(this, PlaybackService.class));
        ListenableFuture<MediaController> requested =
                new MediaController.Builder(this, token).buildAsync();
        controllerFuture = requested;
        requested.addListener(() -> {
            if (destroyed || controllerFuture != requested) return;
            try {
                controller = requested.get();
                controller.addListener(playbackListener);
                videoView.setPlayer(controller);
                updatePlaybackUi();
                if (pendingOpen != null) {
                    Intent intent = pendingOpen;
                    pendingOpen = null;
                    openExternal(intent);
                } else if (pendingIndex >= 0) {
                    int index = pendingIndex;
                    pendingIndex = -1;
                    play(index);
                }
            } catch (Exception error) {
                Toast.makeText(this, "Playback service unavailable", Toast.LENGTH_LONG).show();
            }
        }, getMainExecutor());
        clock.post(progressTick);
    }

    @Override protected void onStop() {
        clock.removeCallbacks(progressTick);
        if (controller != null) {
            videoView.setPlayer(null);
            controller.removeListener(playbackListener);
            controller = null;
        }
        if (controllerFuture != null) {
            MediaController.releaseFuture(controllerFuture);
            controllerFuture = null;
        }
        super.onStop();
    }

    @Override protected void onDestroy() {
        destroyed = true;
        artwork.close();
        storage.shutdownNow();
        super.onDestroy();
    }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (!Intent.ACTION_VIEW.equals(intent.getAction())) return;
        if (controller == null) pendingOpen = intent;
        else openExternal(intent);
    }

    private LinearLayout column() {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        return view;
    }

    private LinearLayout row() {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.HORIZONTAL);
        return view;
    }

    private LinearLayout.LayoutParams weighted(int height) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, height, 1);
        params.setMargins(dp(2), 0, dp(2), 0);
        return params;
    }

    private GradientDrawable panel(int fill, int stroke, int radius) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(fill);
        drawable.setCornerRadius(dp(radius));
        if (stroke != Color.TRANSPARENT) drawable.setStroke(dp(1), stroke);
        return drawable;
    }

    private TextView label(String text, int size, int color) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setGravity(android.view.Gravity.CENTER_VERTICAL);
        view.setPadding(0, dp(3), 0, dp(3));
        return view;
    }

    private Button button(String text, boolean highlighted) {
        Button view = new Button(this);
        view.setAllCaps(false);
        view.setText(text);
        view.setTextSize(12);
        view.setTypeface(null, Typeface.BOLD);
        view.setTextColor(highlighted ? Color.BLACK : TEXT);
        view.setBackground(panel(highlighted ? ACCENT : PANEL,
                highlighted ? ACCENT : BORDER, 5));
        view.setMinWidth(0);
        view.setMinimumWidth(0);
        view.setPadding(dp(4), 0, dp(4), 0);
        return view;
    }

    private Button tab(String text, int icon, int destination) {
        Button view = button(text, false);
        setButtonIcon(view, icon);
        view.setOnClickListener(v -> showPage(destination));
        return view;
    }

    private void setButtonIcon(Button view, int icon) {
        android.graphics.drawable.Drawable image = getDrawable(icon);
        if (image != null) {
            image = image.mutate();
            image.setTint(TEXT);
            image.setBounds(0, 0, dp(17), dp(17));
            view.setCompoundDrawables(image, null, null, null);
            view.setCompoundDrawablePadding(dp(4));
        }
    }

    private ImageButton iconButton(int icon, String description, Runnable action) {
        ImageButton view = new ImageButton(this);
        view.setImageResource(icon);
        view.setColorFilter(TEXT);
        view.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        view.setPadding(dp(10), dp(10), dp(10), dp(10));
        view.setBackground(panel(PANEL, BORDER, 5));
        view.setContentDescription(description);
        view.setFocusable(false);
        view.setFocusableInTouchMode(false);
        view.setOnClickListener(v -> action.run());
        return view;
    }

    private void showPage(int destination) {
        page = destination;
        if (destination != 1) activePlaylist = null;
        libraryPage.setVisibility(destination == 0 || activePlaylist != null ? View.VISIBLE : View.GONE);
        playlistsPage.setVisibility(destination == 1 && activePlaylist == null ? View.VISIBLE : View.GONE);
        settingsPage.setVisibility(destination == 2 ? View.VISIBLE : View.GONE);
        pageTitle.setText(activePlaylist == null ? "Library" : activePlaylist);
        backPlaylist.setVisibility(activePlaylist == null ? View.GONE : View.VISIBLE);
        if (destination == 1 && activePlaylist == null) renderPlaylists();
        libraryTab.setBackground(panel(destination == 0 ? PANEL : PLAYER_BG,
                destination == 0 ? ACCENT : Color.TRANSPARENT, 5));
        playlistsTab.setBackground(panel(destination == 1 ? PANEL : PLAYER_BG,
                destination == 1 ? ACCENT : Color.TRANSPARENT, 5));
        settingsTab.setBackground(panel(destination == 2 ? PANEL : PLAYER_BG,
                destination == 2 ? ACCENT : Color.TRANSPARENT, 5));
        refreshList();
        updatePlaybackUi();
    }

    private void buildPlaylistsPage() {
        TextView heading = label("Playlists", 22, TEXT);
        heading.setTypeface(null, Typeface.BOLD);
        playlistsPage.addView(heading);
        playlistsPage.addView(label("Your liked songs and saved collections", 12, MUTED));
        Button create = button("New playlist", false);
        setButtonIcon(create, R.drawable.icon_add);
        LinearLayout.LayoutParams createParams = new LinearLayout.LayoutParams(-1, dp(42));
        createParams.setMargins(0, dp(12), 0, dp(8));
        playlistsPage.addView(create, createParams);
        create.setOnClickListener(view -> editPlaylistName(null));
        ScrollView scroll = new ScrollView(this);
        playlistItems = column();
        scroll.addView(playlistItems);
        playlistsPage.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
    }

    private void renderPlaylists() {
        if (playlistItems == null) return;
        playlistItems.removeAllViews();
        for (String name : playlists.names()) {
            LinearLayout line = row();
            line.setGravity(android.view.Gravity.CENTER_VERTICAL);
            line.setPadding(dp(12), dp(8), dp(12), dp(8));
            line.setBackground(panel(PANEL, BORDER, 5));
            ImageView icon = new ImageView(this);
            icon.setImageResource(name.equals(PlaylistStore.LIKED)
                    ? R.drawable.icon_heart : R.drawable.icon_folder);
            icon.setColorFilter(name.equals(PlaylistStore.LIKED) ? ACCENT : TEXT);
            line.addView(icon, new LinearLayout.LayoutParams(dp(28), dp(28)));
            LinearLayout description = column();
            description.setPadding(dp(12), 0, 0, 0);
            TextView title = label(name, 15, TEXT);
            title.setTypeface(null, Typeface.BOLD);
            description.addView(title);
            description.addView(label(playlists.items(name).size() + " media items", 12, MUTED));
            line.addView(description, new LinearLayout.LayoutParams(0, -2, 1));
            line.setOnClickListener(view -> {
                activePlaylist = name;
                queueMode = false;
                queueButton.setText("View queue");
                showPage(1);
            });
            if (!name.equals(PlaylistStore.LIKED))
                line.setOnLongClickListener(view -> { playlistActions(name); return true; });
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, dp(70));
            params.bottomMargin = dp(6);
            playlistItems.addView(line, params);
        }
    }

    private void editPlaylistName(String previous) {
        EditText input = new EditText(this);
        input.setSingleLine(true);
        input.setTextColor(TEXT);
        input.setHintTextColor(MUTED);
        input.setHint("Playlist name");
        if (previous != null) input.setText(previous);
        LinearLayout wrapper = column();
        wrapper.setPadding(dp(20), dp(4), dp(20), 0);
        wrapper.addView(input);
        new AlertDialog.Builder(this)
                .setTitle(previous == null ? "New playlist" : "Rename playlist")
                .setView(wrapper)
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Save", (dialog, which) -> {
                    String name = input.getText().toString().trim();
                    boolean ok = previous == null ? playlists.create(name) : playlists.rename(previous, name);
                    if (!ok) Toast.makeText(this, "Choose a unique playlist name", Toast.LENGTH_SHORT).show();
                    else {
                        if (previous != null && previous.equals(activePlaylist)) activePlaylist = name;
                        renderPlaylists();
                        refreshList();
                    }
                }).show();
    }

    private void playlistActions(String name) {
        new AlertDialog.Builder(this).setTitle(name)
                .setItems(new String[] { "Rename", "Delete" }, (dialog, choice) -> {
                    if (choice == 0) editPlaylistName(name);
                    else new AlertDialog.Builder(this).setTitle("Delete " + name + "?")
                            .setMessage("The media files stay in your library.")
                            .setNegativeButton("Cancel", null)
                            .setPositiveButton("Delete", (confirm, which) -> {
                                playlists.delete(name);
                                if (name.equals(activePlaylist)) activePlaylist = null;
                                showPage(1);
                            }).show();
                }).show();
    }

    private void buildSettingsPage() {
        ScrollView scroll = new ScrollView(this);
        LinearLayout cards = column();
        scroll.addView(cards);
        settingsPage.addView(scroll, new LinearLayout.LayoutParams(-1, -1));
        TextView heading = label("Settings", 22, TEXT);
        heading.setTypeface(null, Typeface.BOLD);
        cards.addView(heading);
        cards.addView(label("Playback and library options", 12, MUTED));
        LinearLayout playback = settingCard(cards, "Playback", "Choose how Charter moves through your music.");
        modeDescription = label("Shuffle: Off", 13, TEXT);
        playback.addView(modeDescription);
        Button mode = button("Change shuffle mode", false);
        mode.setOnClickListener(view -> cycleShuffle());
        playback.addView(mode, new LinearLayout.LayoutParams(-1, dp(42)));
        Button repeat = button("Toggle repeat", false);
        repeat.setOnClickListener(view -> toggleRepeat());
        playback.addView(repeat, new LinearLayout.LayoutParams(-1, dp(42)));
        LinearLayout librarySettings = settingCard(cards, "Library", "Recheck imported files and their details.");
        Button refresh = button("Refresh library", false);
        refresh.setOnClickListener(view -> refreshLibrary());
        librarySettings.addView(refresh, new LinearLayout.LayoutParams(-1, dp(42)));
        LinearLayout about = settingCard(cards, "About", "Charter Media Player for Android");
        String version = "Unknown";
        try { version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName; }
        catch (Exception ignored) { }
        about.addView(label("Version " + version, 13, MUTED));
    }

    private LinearLayout settingCard(LinearLayout parent, String title, String description) {
        LinearLayout card = column();
        card.setPadding(dp(14), dp(10), dp(14), dp(12));
        card.setBackground(panel(PANEL, BORDER, 6));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(10);
        parent.addView(card, params);
        TextView heading = label(title, 16, TEXT);
        heading.setTypeface(null, Typeface.BOLD);
        card.addView(heading);
        card.addView(label(description, 12, MUTED));
        return card;
    }

    @Override public void onBackPressed() {
        if (activePlaylist != null) {
            activePlaylist = null;
            showPage(1);
        } else if (queueMode) {
            queueMode = false;
            queueButton.setText("View queue");
            showPage(0);
        } else if (page != 0) showPage(0);
        else super.onBackPressed();
    }

    private Entry entryAt(int position) {
        if (!queueMode) {
            if (position < 0 || position >= visibleIndices.size()) return null;
            return media.get(visibleIndices.get(position));
        }
        if (controller == null || position < 0 || position >= controller.getMediaItemCount()) return null;
        MediaItem item = controller.getMediaItemAt(position);
        Entry known = byUri.get(item.mediaId);
        if (known != null) return known;
        Uri uri = item.localConfiguration == null ? Uri.EMPTY : item.localConfiguration.uri;
        CharSequence title = item.mediaMetadata.title;
        return new Entry(uri, title == null ? "Unknown media" : title.toString(),
                "External media", 0, false);
    }

    private View mediaRow(int position, View recycled) {
        Entry entry = entryAt(position);
        if (entry == null) return new View(this);
        RowHolder holder;
        if (recycled != null && recycled.getTag() instanceof RowHolder) {
            holder = (RowHolder) recycled.getTag();
        } else {
            holder = new RowHolder();
            holder.row = row();
            holder.row.setGravity(android.view.Gravity.CENTER_VERTICAL);
            holder.row.setPadding(dp(7), dp(4), dp(5), dp(4));
            holder.cover = new ImageView(this);
            holder.cover.setScaleType(ImageView.ScaleType.FIT_CENTER);
            holder.cover.setBackgroundColor(PLAYER_BG);
            holder.row.addView(holder.cover, new LinearLayout.LayoutParams(dp(64), dp(52)));
            LinearLayout details = column();
            details.setPadding(dp(9), 0, dp(4), 0);
            holder.title = label("", 13, TEXT);
            holder.title.setTypeface(null, Typeface.BOLD);
            holder.title.setSingleLine(true);
            holder.title.setEllipsize(android.text.TextUtils.TruncateAt.END);
            details.addView(holder.title);
            holder.detail = label("", 11, MUTED);
            holder.detail.setSingleLine(true);
            holder.detail.setEllipsize(android.text.TextUtils.TruncateAt.END);
            details.addView(holder.detail);
            holder.row.addView(details, new LinearLayout.LayoutParams(0, -2, 1));
            holder.liked = iconButton(R.drawable.icon_heart, "Add to Liked", () -> { });
            holder.liked.setBackgroundColor(Color.TRANSPARENT);
            holder.row.addView(holder.liked, new LinearLayout.LayoutParams(dp(38), dp(38)));
            holder.actions = iconButton(android.R.drawable.ic_menu_more, "Media actions", () -> { });
            holder.actions.setBackgroundColor(Color.TRANSPARENT);
            holder.row.addView(holder.actions, new LinearLayout.LayoutParams(dp(38), dp(38)));
            holder.shell = column();
            holder.shell.addView(holder.row, new LinearLayout.LayoutParams(-1, dp(64)));
            View divider = new View(this);
            divider.setBackgroundColor(BORDER);
            holder.shell.addView(divider, new LinearLayout.LayoutParams(-1, dp(1)));
            holder.shell.setTag(holder);
        }
        String key = entry.uri.toString();
        String selected = controller == null || controller.getCurrentMediaItem() == null
                ? "" : controller.getCurrentMediaItem().mediaId;
        holder.row.setBackground(panel(key.equals(selected) ? 0xff493819 : PANEL,
                Color.TRANSPARENT, 3));
        holder.title.setText(entry.title);
        String artist = entry.artist.isEmpty() ? (entry.video ? "Video" : "Unknown artist") : entry.artist;
        holder.detail.setText(artist + (entry.size > 0 ? "  \u00b7  " + formatSize(entry.size) : ""));
        if (!key.equals(holder.cover.getTag())) {
            holder.cover.setImageResource(R.drawable.icon_musical);
            holder.cover.setPadding(dp(6), dp(6), dp(6), dp(6));
            bindArtwork(holder.cover, entry);
        }
        holder.liked.setVisibility(queueMode ? View.GONE : View.VISIBLE);
        holder.liked.setColorFilter(playlists.isLiked(key) ? ACCENT : MUTED);
        holder.liked.setContentDescription(playlists.isLiked(key) ? "Remove from Liked" : "Add to Liked");
        holder.liked.setOnClickListener(view -> {
            playlists.toggleLiked(key);
            refreshList();
        });
        holder.actions.setOnClickListener(view -> {
            if (queueMode) showQueueActions(position);
            else showLibraryActions(visibleIndices.get(position));
        });
        return holder.shell;
    }

    private void bindArtwork(ImageView target, Entry entry) {
        String key = entry.uri.toString();
        target.setTag(key);
        artwork.load(entry.uri, entry.video, (uri, bitmap) -> {
            if (!key.equals(target.getTag())) return;
            if (bitmap == null) return;
            target.setPadding(0, 0, 0, 0);
            target.setImageBitmap(bitmap);
        });
    }

    private String formatSize(long bytes) {
        if (bytes < 1024 * 1024) return String.format(Locale.US, "%.0f KB", bytes / 1024.0);
        return String.format(Locale.US, "%.1f MB", bytes / (1024.0 * 1024.0));
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private void openPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] { "audio/*", "video/*" });
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION |
                Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, PICK_MEDIA);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_MEDIA || result != RESULT_OK || data == null) return;
        ArrayList<Uri> selected = new ArrayList<>();
        ClipData clips = data.getClipData();
        if (clips != null) {
            for (int i = 0; i < clips.getItemCount(); i++) selected.add(clips.getItemAt(i).getUri());
        } else if (data.getData() != null) selected.add(data.getData());
        storage.execute(() -> {
            ArrayList<Entry> imported = new ArrayList<>();
            int failed = 0;
            for (Uri uri : selected) {
                try {
                    getContentResolver().takePersistableUriPermission(uri,
                            Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException ignored) { }
                if (!hasPersistedAccess(uri) || !canRead(uri)) {
                    failed++;
                    continue;
                }
                String title = titleOf(uri);
                imported.add(inspect(uri, title, isVideo(uri, title, null)));
            }
            int failures = failed;
            runOnUiThread(() -> {
                if (destroyed) return;
                for (Entry entry : imported) addMedia(entry);
                saveLibrary();
                refreshList();
                if (failures > 0) Toast.makeText(this,
                        failures + " file(s) could not be kept in the library", Toast.LENGTH_LONG).show();
            });
        });
    }

    private boolean hasPersistedAccess(Uri uri) {
        for (UriPermission permission : getContentResolver().getPersistedUriPermissions())
            if (permission.isReadPermission() && permission.getUri().equals(uri)) return true;
        return false;
    }

    private boolean canRead(Uri uri) {
        try (ParcelFileDescriptor file = getContentResolver().openFileDescriptor(uri, "r")) {
            return file != null;
        } catch (Exception error) { return false; }
    }

    private void addMedia(Entry entry) {
        for (Entry existing : media) if (existing.uri.equals(entry.uri)) return;
        media.add(entry);
        byUri.put(entry.uri.toString(), entry);
    }

    private Entry inspect(Uri uri, String fallbackTitle, boolean video) {
        String title = fallbackTitle;
        String artist = "";
        long size = 0;
        try (Cursor cursor = getContentResolver().query(uri,
                new String[] { OpenableColumns.SIZE }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) size = cursor.getLong(0);
        } catch (Exception ignored) { }
        MediaMetadataRetriever retriever = new MediaMetadataRetriever();
        try {
            retriever.setDataSource(this, uri);
            String embeddedTitle = retriever.extractMetadata(MediaMetadataRetriever.METADATA_KEY_TITLE);
            if (embeddedTitle != null && !embeddedTitle.trim().isEmpty()) title = embeddedTitle.trim();
            String embeddedArtist = retriever.extractMetadata(MediaMetadataRetriever.METADATA_KEY_ARTIST);
            if (embeddedArtist != null) artist = embeddedArtist.trim();
        } catch (Exception ignored) { }
        finally { try { retriever.release(); } catch (Exception ignored) { } }
        return new Entry(uri, title, artist, size, video);
    }

    private String titleOf(Uri uri) {
        try (Cursor cursor = getContentResolver().query(uri,
                new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                String name = cursor.getString(0);
                if (name != null && !name.isEmpty()) return name;
            }
        } catch (Exception ignored) { }
        return uri.getLastPathSegment() == null ? "Unknown media" : uri.getLastPathSegment();
    }

    private boolean isVideo(Uri uri, String title, String explicitMime) {
        String mime = explicitMime;
        if (mime == null) mime = getContentResolver().getType(uri);
        return (mime != null && mime.startsWith("video/")) ||
                title.toLowerCase(Locale.ROOT).matches(".*\\.(mp4|m4v|mov|mkv|webm|avi)$");
    }

    private void loadLibrary() {
        String json = getPreferences(MODE_PRIVATE).getString(PREFS, "[]");
        storage.execute(() -> {
            ArrayList<Entry> saved = new ArrayList<>();
            boolean changed = false;
            try {
                JSONArray records = new JSONArray(json);
                for (int i = 0; i < records.length(); i++) {
                    Object record = records.get(i);
                    Uri uri;
                    String title;
                    String artist;
                    long size;
                    boolean video;
                    if (record instanceof JSONObject) {
                        JSONObject object = (JSONObject) record;
                        uri = Uri.parse(object.getString("uri"));
                        title = object.optString("title", "Unknown media");
                        artist = object.optString("artist", "");
                        size = object.optLong("size", 0);
                        video = object.optBoolean("video", false);
                    } else {
                        uri = Uri.parse((String) record);
                        title = titleOf(uri);
                        artist = "";
                        size = 0;
                        video = isVideo(uri, title, null);
                        changed = true;
                    }
                    if (hasPersistedAccess(uri) && canRead(uri))
                        saved.add(new Entry(uri, title, artist, size, video));
                    else changed = true;
                }
            } catch (Exception error) { changed = true; }
            boolean rewrite = changed;
            runOnUiThread(() -> {
                if (destroyed) return;
                for (Entry entry : saved) addMedia(entry);
                refreshList();
                if (rewrite) saveLibrary();
            });
        });
    }

    private void refreshLibrary() {
        ArrayList<Entry> snapshot = new ArrayList<>(media);
        Toast.makeText(this, "Refreshing library", Toast.LENGTH_SHORT).show();
        storage.execute(() -> {
            ArrayList<Entry> updated = new ArrayList<>();
            for (Entry entry : snapshot) {
                if (hasPersistedAccess(entry.uri) && canRead(entry.uri))
                    updated.add(inspect(entry.uri, titleOf(entry.uri), entry.video));
            }
            runOnUiThread(() -> {
                if (destroyed) return;
                for (Entry old : snapshot) {
                    if (!containsUri(updated, old.uri)) playlists.removeMedia(old.uri.toString());
                }
                media.clear();
                byUri.clear();
                for (Entry entry : updated) addMedia(entry);
                artwork.clear();
                saveLibrary();
                refreshList();
                renderPlaylists();
                Toast.makeText(this, "Library refreshed", Toast.LENGTH_SHORT).show();
            });
        });
    }

    private boolean containsUri(List<Entry> entries, Uri uri) {
        for (Entry entry : entries) if (entry.uri.equals(uri)) return true;
        return false;
    }

    private void saveLibrary() {
        JSONArray saved = new JSONArray();
        for (Entry entry : media) {
            JSONObject object = new JSONObject();
            try {
                object.put("uri", entry.uri.toString());
                object.put("title", entry.title);
                object.put("artist", entry.artist);
                object.put("size", entry.size);
                object.put("video", entry.video);
                saved.put(object);
            } catch (Exception ignored) { }
        }
        getPreferences(MODE_PRIVATE).edit().putString(PREFS, saved.toString()).apply();
    }

    private MediaItem mediaItem(Entry entry) {
        return new MediaItem.Builder().setMediaId(entry.uri.toString()).setUri(entry.uri)
                .setMediaMetadata(new MediaMetadata.Builder().setTitle(entry.title)
                        .setArtist(entry.artist).build()).build();
    }

    private void play(int index) {
        if (index < 0 || index >= media.size()) return;
        if (controller == null) { pendingIndex = index; return; }
        ArrayList<Entry> source = new ArrayList<>();
        if (activePlaylist == null) source.addAll(media);
        else for (String uri : playlists.items(activePlaylist)) {
            Entry entry = byUri.get(uri);
            if (entry != null) source.add(entry);
        }
        boolean resetOrder = !sameSource(source);
        playbackSource.clear();
        playbackSource.addAll(source);
        if (!containsUri(playbackSource, media.get(index).uri)) playbackSource.add(media.get(index));
        buildQueue(media.get(index), 0, true, resetOrder);
    }

    private boolean sameSource(List<Entry> source) {
        if (source.size() != playbackSource.size()) return false;
        for (int i = 0; i < source.size(); i++)
            if (!source.get(i).uri.equals(playbackSource.get(i).uri)) return false;
        return true;
    }

    private void buildQueue(Entry selected, long position, boolean shouldPlay, boolean resetOrder) {
        if (controller == null || selected == null) return;
        if (resetOrder) {
            ArrayList<PlaybackOrder.Track> tracks = new ArrayList<>();
            for (Entry entry : playbackSource)
                tracks.add(new PlaybackOrder.Track(entry.uri.toString(), entry.title,
                        entry.artist, entry.video));
            playbackOrder.setTracks(tracks);
        }
        playbackOrder.select(selected.uri.toString());
        ArrayList<MediaItem> items = new ArrayList<>();
        for (PlaybackOrder.Track track : playbackOrder.queueOrder()) {
            Entry entry = byUri.get(track.id);
            if (entry != null) items.add(mediaItem(entry));
        }
        if (items.isEmpty()) items.add(mediaItem(selected));
        int start = Math.max(0, Math.min(items.size() - 1, playbackOrder.queueIndex()));
        controller.setShuffleModeEnabled(false);
        controller.setRepeatMode(playbackOrder.isRepeat()
                ? Player.REPEAT_MODE_ALL : Player.REPEAT_MODE_OFF);
        controller.setMediaItems(items, start, position);
        controller.prepare();
        if (shouldPlay) controller.play();
    }

    private void cycleShuffle() {
        PlaybackOrder.Mode current = playbackOrder.getMode();
        PlaybackOrder.Mode next = current == PlaybackOrder.Mode.OFF
                ? PlaybackOrder.Mode.SHUFFLE : current == PlaybackOrder.Mode.SHUFFLE
                ? PlaybackOrder.Mode.SMART : PlaybackOrder.Mode.OFF;
        playbackOrder.setMode(next);
        getPreferences(MODE_PRIVATE).edit().putString(MODE_PREF, next.name()).apply();
        Entry selected = controller == null || controller.getCurrentMediaItem() == null ? null
                : byUri.get(controller.getCurrentMediaItem().mediaId);
        if (selected != null && !selected.video) {
            if (playbackSource.isEmpty()) playbackSource.addAll(media);
            buildQueue(selected, controller.getCurrentPosition(), controller.isPlaying(), true);
        }
        updateModeButtons();
    }

    private void toggleRepeat() {
        boolean repeat = !playbackOrder.isRepeat();
        playbackOrder.setRepeat(repeat);
        getPreferences(MODE_PRIVATE).edit().putBoolean(REPEAT_PREF, repeat).apply();
        if (controller != null) controller.setRepeatMode(repeat
                ? Player.REPEAT_MODE_ALL : Player.REPEAT_MODE_OFF);
        updateModeButtons();
    }

    private void updateModeButtons() {
        if (repeatButton == null || shuffleButton == null) return;
        repeatButton.setColorFilter(playbackOrder.isRepeat() ? ACCENT : TEXT);
        PlaybackOrder.Mode mode = playbackOrder.getMode();
        shuffleButton.setImageResource(mode == PlaybackOrder.Mode.SMART
                ? R.drawable.icon_smart : R.drawable.icon_shuffle);
        shuffleButton.setColorFilter(mode == PlaybackOrder.Mode.OFF ? TEXT : ACCENT);
        shuffleButton.setContentDescription(mode == PlaybackOrder.Mode.SMART
                ? "Smart shuffle" : mode == PlaybackOrder.Mode.SHUFFLE ? "Shuffle" : "Shuffle off");
        if (modeDescription != null) modeDescription.setText("Shuffle: "
                + (mode == PlaybackOrder.Mode.SMART ? "Smart" : mode == PlaybackOrder.Mode.SHUFFLE ? "On" : "Off")
                + "  ·  Repeat: " + (playbackOrder.isRepeat() ? "On" : "Off"));
    }

    private void openExternal(Intent intent) {
        Uri uri = intent.getData();
        if (uri == null || controller == null) return;
        String title = titleOf(uri);
        if (!canRead(uri)) {
            Toast.makeText(this, "Charter cannot open this file", Toast.LENGTH_LONG).show();
            return;
        }
        controller.setMediaItem(mediaItem(new Entry(uri, title, "", 0,
                isVideo(uri, title, intent.getType()))));
        controller.prepare();
        controller.play();
        setIntent(new Intent(Intent.ACTION_MAIN));
    }

    private void togglePlayback() {
        if (controller == null) return;
        if (controller.getMediaItemCount() == 0) {
            if (!media.isEmpty()) play(0);
        } else if (controller.isPlaying()) controller.pause();
        else controller.play();
    }

    private void previous() {
        if (controller == null) return;
        if (controller.getCurrentPosition() > 3000) controller.seekTo(0);
        else if (controller.hasPreviousMediaItem()) controller.seekToPreviousMediaItem();
        else controller.seekTo(0);
    }

    private void next() {
        if (controller != null && controller.hasNextMediaItem()) controller.seekToNextMediaItem();
    }

    private void showLibraryActions(int index) {
        Entry entry = media.get(index);
        ArrayList<String> choices = new ArrayList<>();
        choices.add("Play next");
        choices.add("Add to queue");
        choices.add("Add to playlist");
        choices.add(playlists.isLiked(entry.uri.toString()) ? "Remove from Liked" : "Add to Liked");
        if (activePlaylist != null) choices.add("Remove from this playlist");
        choices.add("Remove from library");
        new AlertDialog.Builder(this).setTitle(entry.title)
                .setItems(choices.toArray(new String[0]), (dialog, choice) -> {
                    String selected = choices.get(choice);
                    if (selected.equals("Remove from library")) {
                        media.remove(entry);
                        byUri.remove(entry.uri.toString());
                        playlists.removeMedia(entry.uri.toString());
                        saveLibrary();
                        refreshList();
                    } else if (selected.equals("Add to playlist")) addToPlaylist(entry);
                    else if (selected.contains("Liked")) {
                        playlists.toggleLiked(entry.uri.toString());
                        refreshList();
                    } else if (selected.equals("Remove from this playlist")) {
                        playlists.remove(activePlaylist, entry.uri.toString());
                        refreshList();
                    } else if (controller != null) {
                        if (controller.getMediaItemCount() == 0) {
                            controller.setMediaItem(mediaItem(entry));
                            controller.prepare();
                        } else if (selected.equals("Play next"))
                            controller.addMediaItem(controller.getCurrentMediaItemIndex() + 1, mediaItem(entry));
                        else controller.addMediaItem(mediaItem(entry));
                    }
                }).show();
    }

    private void addToPlaylist(Entry entry) {
        ArrayList<String> names = new ArrayList<>(playlists.names());
        names.remove(PlaylistStore.LIKED);
        if (names.isEmpty()) {
            Toast.makeText(this, "Create a playlist first", Toast.LENGTH_SHORT).show();
            showPage(1);
            return;
        }
        new AlertDialog.Builder(this).setTitle("Add to playlist")
                .setItems(names.toArray(new String[0]), (dialog, choice) -> {
                    playlists.add(names.get(choice), entry.uri.toString());
                    Toast.makeText(this, "Added to " + names.get(choice), Toast.LENGTH_SHORT).show();
                    renderPlaylists();
                }).show();
    }

    private void showQueueActions(int index) {
        if (controller == null || index >= controller.getMediaItemCount()) return;
        CharSequence title = controller.getMediaItemAt(index).mediaMetadata.title;
        new AlertDialog.Builder(this).setTitle(title == null ? "Queued media" : title)
                .setItems(new String[] { "Remove from queue" },
                        (dialog, choice) -> controller.removeMediaItem(index))
                .show();
    }

    private void refreshList() {
        visibleIndices.clear();
        queueIndices.clear();
        if (queueMode) {
            if (controller != null) {
                for (int i = 0; i < controller.getMediaItemCount(); i++) queueIndices.add(i);
            }
        } else {
            String query = search.getText().toString().trim().toLowerCase(Locale.ROOT);
            if (activePlaylist == null) {
                for (int i = 0; i < media.size(); i++) {
                    Entry entry = media.get(i);
                    if (entry.title.toLowerCase(Locale.ROOT).contains(query)
                            || entry.artist.toLowerCase(Locale.ROOT).contains(query)) visibleIndices.add(i);
                }
            } else {
                for (String key : playlists.items(activePlaylist)) {
                    Entry entry = byUri.get(key);
                    if (entry == null) continue;
                    if (entry.title.toLowerCase(Locale.ROOT).contains(query)
                            || entry.artist.toLowerCase(Locale.ROOT).contains(query))
                        visibleIndices.add(media.indexOf(entry));
                }
            }
        }
        if (mediaCount != null) mediaCount.setText(queueMode
                ? queueIndices.size() + " queued media items"
                : visibleIndices.size() + " media items");
        adapter.notifyDataSetChanged();
    }

    private void updatePlaybackUi() {
        if (controller == null) return;
        MediaItem item = controller.getCurrentMediaItem();
        if (item == null) {
            nowPlaying.setText("Nothing playing");
            artistLabel.setText("Library ready");
            videoView.setVisibility(View.GONE);
            playPause.setImageResource(android.R.drawable.ic_media_play);
            miniArtwork.setImageResource(R.drawable.icon_musical);
            miniArtwork.setTag(null);
        } else {
            CharSequence title = item.mediaMetadata.title;
            String name = title == null ? "Unknown media" : title.toString();
            nowPlaying.setText(name);
            Entry entry = byUri.get(item.mediaId);
            artistLabel.setText(entry == null || entry.artist.isEmpty()
                    ? (entry != null && entry.video ? "Video" : "Unknown artist") : entry.artist);
            if (entry != null && !item.mediaId.equals(miniArtwork.getTag())) {
                miniArtwork.setImageResource(R.drawable.icon_musical);
                miniArtwork.setPadding(dp(14), dp(14), dp(14), dp(14));
                bindArtwork(miniArtwork, entry);
            }
            boolean video = entry != null && entry.video;
            if (entry == null && item.localConfiguration != null)
                video = isVideo(item.localConfiguration.uri, name, null);
            videoView.setVisibility(video && (page == 0 || activePlaylist != null)
                    ? View.VISIBLE : View.GONE);
            playPause.setImageResource(controller.isPlaying()
                    ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play);
            playPause.setContentDescription(controller.isPlaying() ? "Pause" : "Play");
        }
        updateProgress();
    }

    private void updateProgress() {
        if (controller == null) return;
        long duration = Math.max(0, controller.getDuration());
        long position = Math.max(0, controller.getCurrentPosition());
        seek.setMax((int) Math.min(Integer.MAX_VALUE, Math.max(1, duration)));
        if (!seek.isPressed()) seek.setProgress((int) Math.min(Integer.MAX_VALUE, position));
        time.setText(formatTime(position) + " / " + formatTime(duration));
    }

    private String formatTime(long millis) {
        long seconds = millis / 1000;
        long hours = seconds / 3600;
        if (hours > 0) return String.format(Locale.US, "%d:%02d:%02d",
                hours, (seconds / 60) % 60, seconds % 60);
        return String.format(Locale.US, "%d:%02d", seconds / 60, seconds % 60);
    }
}
