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
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.view.ViewGroup;
import android.view.MotionEvent;
import android.view.WindowInsets;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.PopupMenu;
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
import java.util.LinkedHashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.io.File;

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
    private static final String SYNC_ADDRESS_PREF = "sync_manual_address";

    private static final class Entry {
        final Uri uri;
        final String title;
        final String artist;
        final long size;
        final boolean video;
        final boolean starred;
        Entry(Uri uri, String title, String artist, long size, boolean video) {
            this(uri, title, artist, size, video, false);
        }
        Entry(Uri uri, String title, String artist, long size, boolean video,
              boolean starred) {
            this.uri = uri;
            this.title = title;
            this.artist = artist;
            this.size = size;
            this.video = video;
            this.starred = starred;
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
    private final ExecutorService syncExecutor = Executors.newSingleThreadExecutor();
    private LibrarySyncClient.Session librarySyncSession;
    private final Handler clock = new Handler(Looper.getMainLooper());
    private final PlaybackOrder playbackOrder = new PlaybackOrder();
    private final ArrayList<Entry> playbackSource = new ArrayList<>();
    private final HashSet<String> queuedExcludedIds = new HashSet<>();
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
    private LinearLayout searchRow;
    private ImageButton libraryMenuButton;
    private LinearLayout expandedPlayer;
    private ImageView miniArtwork;
    private ImageButton repeatButton;
    private ImageButton shuffleButton;
    private ImageButton playPause;
    private Button libraryTab;
    private Button playlistsTab;
    private ImageButton settingsTab;
    private String activePlaylist;
    private String playbackPlaylist;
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
    private float pullStartY;
    private boolean pullEligible;
    private boolean pullHintShown;
    private boolean playerExpanded;
    private boolean destroyed;

    private final Player.Listener playbackListener = new Player.Listener() {
        @Override public void onEvents(Player player, Player.Events events) {
            prunePlayedBlacklist();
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
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            int top = Build.VERSION.SDK_INT >= 30
                    ? insets.getInsets(WindowInsets.Type.statusBars()).top
                    : insets.getSystemWindowInsetTop();
            int bottom = Build.VERSION.SDK_INT >= 30
                    ? insets.getInsets(WindowInsets.Type.navigationBars()).bottom
                    : insets.getSystemWindowInsetBottom();
            view.setPadding(0, top + dp(4), 0, bottom + dp(2));
            return insets;
        });

        LinearLayout tabs = row();
        tabs.setGravity(android.view.Gravity.CENTER_VERTICAL);
        tabs.setPadding(dp(metrics[0]), dp(5), dp(metrics[0]), dp(5));
        tabs.setBackgroundColor(PLAYER_BG);
        libraryTab = tab("Library", R.drawable.icon_home, 0);
        playlistsTab = tab("Playlists", R.drawable.icon_heart, 1);
        libraryMenuButton = iconButton(R.drawable.icon_menu, "Library menu",
                this::showGlobalMenu);
        libraryMenuButton.setBackgroundColor(Color.TRANSPARENT);
        settingsTab = iconButton(R.drawable.icon_settings, "Settings", () -> showPage(2));
        settingsTab.setBackgroundColor(Color.TRANSPARENT);
        tabs.addView(libraryTab, weighted(dp(38)));
        tabs.addView(playlistsTab, weighted(dp(38)));
        tabs.addView(libraryMenuButton, new LinearLayout.LayoutParams(dp(38), dp(38)));
        tabs.addView(settingsTab, new LinearLayout.LayoutParams(dp(38), dp(38)));
        root.addView(tabs);

        FrameLayout pages = new FrameLayout(this);
        root.addView(pages, new LinearLayout.LayoutParams(-1, 0, 1));
        libraryPage = column();
        libraryPage.setPadding(dp(metrics[0]), dp(4), dp(metrics[0]), 0);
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
        pageTitle = label("Library", 20, TEXT);
        pageTitle.setTypeface(null, Typeface.BOLD);
        pageTitle.setVisibility(View.GONE);
        libraryPage.addView(pageTitle);

        searchRow = row();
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
        searchRow.addView(search, new LinearLayout.LayoutParams(0, dp(38), 1));
        clearSearch = button("\u00d7", false);
        clearSearch.setContentDescription("Clear search");
        clearSearch.setVisibility(View.GONE);
        clearSearch.setOnClickListener(view -> search.setText(""));
        searchRow.addView(clearSearch, new LinearLayout.LayoutParams(dp(38), dp(38)));
        libraryPage.addView(searchRow);

        mediaCount = label("0 media items", 11, MUTED);
        libraryPage.addView(mediaCount);

        library = new ListView(this);
        library.setBackgroundColor(BG);
        library.setDivider(null);
        library.setSelector(android.R.color.transparent);
        library.setOverScrollMode(View.OVER_SCROLL_ALWAYS);
        library.setOnTouchListener((view, event) -> handleLibraryPull(event));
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

        LinearLayout playerFrame = column();
        playerFrame.setPadding(dp(10), dp(3), dp(10), dp(7));
        playerFrame.setBackgroundColor(BG);
        LinearLayout player = column();
        player.setPadding(dp(7), dp(5), dp(7), dp(5));
        player.setBackground(panel(PANEL, BORDER, 11));
        LinearLayout track = row();
        track.setGravity(android.view.Gravity.CENTER_VERTICAL);
        track.setOnClickListener(view -> setPlayerExpanded(true));
        track.setContentDescription("Show playback options");
        miniArtwork = new ImageView(this);
        miniArtwork.setImageResource(R.drawable.icon_musical);
        miniArtwork.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        miniArtwork.setPadding(dp(9), dp(9), dp(9), dp(9));
        miniArtwork.setBackground(panel(PANEL, Color.TRANSPARENT, 5));
        track.addView(miniArtwork, new LinearLayout.LayoutParams(dp(34), dp(34)));
        LinearLayout trackLabels = column();
        trackLabels.setPadding(dp(8), 0, dp(4), 0);
        LinearLayout titleLine = row();
        titleLine.setGravity(android.view.Gravity.CENTER_VERTICAL);
        nowPlaying = label("Nothing playing", 13, TEXT);
        nowPlaying.setTypeface(null, Typeface.BOLD);
        nowPlaying.setSingleLine(true);
        nowPlaying.setEllipsize(android.text.TextUtils.TruncateAt.END);
        nowPlaying.setPadding(0, 0, 0, 0);
        titleLine.addView(nowPlaying, new LinearLayout.LayoutParams(0, -2, 1));
        time = label("0:00 / 0:00", 10, MUTED);
        time.setSingleLine(true);
        time.setPadding(0, 0, 0, 0);
        LinearLayout.LayoutParams timeParams = new LinearLayout.LayoutParams(-2, -2);
        timeParams.leftMargin = dp(6);
        titleLine.addView(time, timeParams);
        trackLabels.addView(titleLine);
        artistLabel = label("Library ready", 11, MUTED);
        artistLabel.setSingleLine(true);
        artistLabel.setEllipsize(android.text.TextUtils.TruncateAt.END);
        artistLabel.setPadding(0, 0, 0, 0);
        trackLabels.addView(artistLabel);
        track.addView(trackLabels, new LinearLayout.LayoutParams(0, -2, 1));
        player.addView(track, new LinearLayout.LayoutParams(-1, dp(42)));

        expandedPlayer = column();
        expandedPlayer.setVisibility(View.GONE);
        LinearLayout controls = row();
        controls.setGravity(android.view.Gravity.CENTER);
        repeatButton = iconButton(R.drawable.icon_loop, "Repeat", this::toggleRepeat);
        repeatButton.setPadding(dp(6), dp(6), dp(6), dp(6));
        repeatButton.setBackgroundColor(Color.TRANSPARENT);
        repeatButton.setVisibility(View.GONE);
        controls.addView(repeatButton, playerControlParams(32));
        ImageButton previousButton = iconButton(android.R.drawable.ic_media_previous,
                "Previous", this::previous);
        previousButton.setPadding(dp(6), dp(6), dp(6), dp(6));
        previousButton.setBackgroundColor(Color.TRANSPARENT);
        controls.addView(previousButton, playerControlParams(32));
        playPause = iconButton(android.R.drawable.ic_media_play, "Play", this::togglePlayback);
        playPause.setPadding(dp(7), dp(7), dp(7), dp(7));
        playPause.setBackground(panel(ACCENT, ACCENT, 7));
        playPause.setColorFilter(Color.BLACK);
        controls.addView(playPause, playerControlParams(34));
        ImageButton nextButton = iconButton(android.R.drawable.ic_media_next, "Next", this::next);
        nextButton.setPadding(dp(6), dp(6), dp(6), dp(6));
        nextButton.setBackgroundColor(Color.TRANSPARENT);
        controls.addView(nextButton, playerControlParams(32));
        shuffleButton = iconButton(R.drawable.icon_shuffle, "Shuffle", this::cycleShuffle);
        shuffleButton.setPadding(dp(6), dp(6), dp(6), dp(6));
        shuffleButton.setBackgroundColor(Color.TRANSPARENT);
        shuffleButton.setVisibility(View.GONE);
        controls.addView(shuffleButton, playerControlParams(32));
        player.addView(controls, new LinearLayout.LayoutParams(-1, dp(34)));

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
        expandedPlayer.addView(seek, new LinearLayout.LayoutParams(-1, dp(24)));
        player.addView(expandedPlayer);
        playerFrame.addView(player);
        root.addView(playerFrame);
        setContentView(root);
        root.requestApplyInsets();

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
        if (librarySyncSession != null) librarySyncSession.cancel();
        syncExecutor.shutdownNow();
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

    private LinearLayout.LayoutParams playerControlParams(int size) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(dp(size), dp(size));
        params.setMargins(dp(7), 0, dp(7), 0);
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
        pageTitle.setVisibility(activePlaylist == null ? View.GONE : View.VISIBLE);
        backPlaylist.setVisibility(activePlaylist == null ? View.GONE : View.VISIBLE);
        if (destination == 1 && activePlaylist == null) renderPlaylists();
        libraryTab.setBackground(panel(PANEL, destination == 0 ? ACCENT : BORDER, 7));
        playlistsTab.setBackground(panel(PANEL, destination == 1 ? ACCENT : BORDER, 7));
        settingsTab.setBackground(panel(destination == 2 ? PANEL : PLAYER_BG,
                destination == 2 ? ACCENT : Color.TRANSPARENT, 5));
        refreshList();
        updatePlaybackUi();
    }

    private void showGlobalMenu() {
        PopupMenu menu = new PopupMenu(this, libraryMenuButton);
        menu.getMenu().add(0, 1, 0, queueMode ? "View library" : "View queue");
        menu.getMenu().add(0, 2, 1, "Import media");
        menu.setOnMenuItemClickListener(item -> {
            if (item.getItemId() == 1) {
                activePlaylist = null;
                setQueueMode(!queueMode);
                showPage(0);
            } else if (item.getItemId() == 2) openPicker();
            return true;
        });
        menu.show();
    }

    private void setQueueMode(boolean show) {
        queueMode = show;
        searchRow.setVisibility(show ? View.GONE : View.VISIBLE);
        clearSearch.setVisibility(show || search.length() == 0 ? View.GONE : View.VISIBLE);
        refreshList();
    }

    private boolean handleLibraryPull(MotionEvent event) {
        if (queueMode) return false;
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
            View first = library.getChildAt(0);
            pullEligible = library.getFirstVisiblePosition() == 0
                    && (first == null || first.getTop() >= library.getListPaddingTop());
            pullStartY = event.getY();
        } else if (event.getActionMasked() == MotionEvent.ACTION_MOVE && pullEligible) {
            float distance = event.getY() - pullStartY;
            if (distance >= dp(96)) {
                mediaCount.setText("Release to refresh library");
                pullHintShown = true;
            } else if (distance >= dp(24)) {
                mediaCount.setText("Pull down to refresh library");
                pullHintShown = true;
            }
        } else if (event.getActionMasked() == MotionEvent.ACTION_UP) {
            boolean refresh = pullEligible && event.getY() - pullStartY >= dp(96);
            pullEligible = false;
            if (refresh) refreshLibrary();
            else if (pullHintShown) updateCountLabel();
            pullHintShown = false;
        } else if (event.getActionMasked() == MotionEvent.ACTION_CANCEL) {
            pullEligible = false;
            if (pullHintShown) updateCountLabel();
            pullHintShown = false;
        }
        return false;
    }

    private void setPlayerExpanded(boolean expanded) {
        playerExpanded = expanded;
        expandedPlayer.setVisibility(expanded ? View.VISIBLE : View.GONE);
        repeatButton.setVisibility(expanded ? View.VISIBLE : View.GONE);
        shuffleButton.setVisibility(expanded ? View.VISIBLE : View.GONE);
    }

    private void buildPlaylistsPage() {
        Button create = button("New playlist", false);
        setButtonIcon(create, R.drawable.icon_add);
        LinearLayout.LayoutParams createParams = new LinearLayout.LayoutParams(-1, dp(36));
        createParams.setMargins(0, 0, 0, dp(8));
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
            if (!name.equals(PlaylistStore.LIKED)) {
                ImageButton more = iconButton(android.R.drawable.ic_menu_more,
                        "Playlist actions for " + name, () -> { });
                more.setBackgroundColor(Color.TRANSPARENT);
                more.setOnClickListener(view -> playlistActions(name, more));
                line.addView(more, new LinearLayout.LayoutParams(dp(38), dp(38)));
            }
            line.setOnClickListener(view -> {
                activePlaylist = name;
                setQueueMode(false);
                showPage(1);
            });
            if (!name.equals(PlaylistStore.LIKED))
                line.setOnLongClickListener(view -> { playlistActions(name, line); return true; });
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
                        if (previous != null && previous.equals(playbackPlaylist)) playbackPlaylist = name;
                        renderPlaylists();
                        refreshList();
                    }
                }).show();
    }

    private void playlistActions(String name, View anchor) {
        PopupMenu menu = new PopupMenu(this, anchor);
        menu.getMenu().add(0, 1, 0, "Rename");
        menu.getMenu().add(0, 2, 1, "Delete");
        menu.setOnMenuItemClickListener(item -> {
            if (item.getItemId() == 1) editPlaylistName(name);
            else if (item.getItemId() == 2)
                new AlertDialog.Builder(this).setTitle("Delete " + name + "?")
                        .setMessage("The media files stay in your library.")
                        .setNegativeButton("Cancel", null)
                        .setPositiveButton("Delete", (dialog, which) -> {
                            if (!playlists.delete(name)) {
                                Toast.makeText(this, "Playlist could not be deleted", Toast.LENGTH_SHORT).show();
                                return;
                            }
                            if (name.equals(activePlaylist)) activePlaylist = null;
                            if (name.equals(playbackPlaylist)) {
                                playbackPlaylist = null;
                                playbackSource.clear();
                            }
                            showPage(1);
                        }).show();
            return true;
        });
        menu.show();
    }

    private void buildSettingsPage() {
        ScrollView scroll = new ScrollView(this);
        LinearLayout cards = column();
        scroll.addView(cards);
        settingsPage.addView(scroll, new LinearLayout.LayoutParams(-1, -1));
        TextView heading = label("Settings", 22, TEXT);
        heading.setTypeface(null, Typeface.BOLD);
        cards.addView(heading);
        cards.addView(label("App information", 12, MUTED));
        LinearLayout sync = settingCard(cards, "Library synchronize",
                "Bring your music and song details from Charter on Windows.");
        View syncTitle = sync.getChildAt(0);
        sync.removeView(syncTitle);
        LinearLayout syncHeader = new LinearLayout(this);
        syncHeader.setGravity(android.view.Gravity.CENTER_VERTICAL);
        syncHeader.addView(syncTitle, new LinearLayout.LayoutParams(0, -2, 1));
        ImageButton connectionSettings = iconButton(R.drawable.icon_settings,
                "Synchronization connection settings", () -> showSyncConnectionSettings(null));
        connectionSettings.setBackgroundColor(Color.TRANSPARENT);
        syncHeader.addView(connectionSettings, new LinearLayout.LayoutParams(dp(44), dp(44)));
        sync.addView(syncHeader, 0);
        Button connect = button("Connect to Windows", true);
        sync.addView(connect);
        connect.setOnClickListener(view -> showLibrarySync());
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
        if (playerExpanded) setPlayerExpanded(false);
        else if (activePlaylist != null) {
            activePlaylist = null;
            showPage(1);
        } else if (queueMode) {
            setQueueMode(false);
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
        boolean blacklisted = !queueMode && playlists.isBlacklisted(activePlaylist, key);
        holder.row.setBackground(panel(blacklisted ? 0xff462020
                : key.equals(selected) ? 0xff493819 : PANEL,
                blacklisted ? 0xffaa3737 : Color.TRANSPARENT, 3));
        holder.title.setText(entry.title);
        String artist = entry.artist.isEmpty() ? (entry.video ? "Video" : "Unknown artist") : entry.artist;
        holder.detail.setText(artist + (entry.size > 0 ? "  \u00b7  " + formatSize(entry.size) : "")
                + (blacklisted ? "  \u00b7  Excluded" : ""));
        holder.detail.setTextColor(blacklisted ? 0xffffaaaa : MUTED);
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

    private boolean hasLibraryAccess(Uri uri) {
        if (!"file".equals(uri.getScheme()))
            return hasPersistedAccess(uri) && canRead(uri);
        try {
            File root = new File(getFilesDir(), "synced_media").getCanonicalFile();
            File file = new File(uri.getPath()).getCanonicalFile();
            return file.getPath().startsWith(root.getPath() + File.separator) && file.isFile();
        } catch (Exception error) { return false; }
    }

    private void styleSyncDialog(AlertDialog dialog) {
        if (dialog.getWindow() != null)
            dialog.getWindow().setBackgroundDrawable(panel(PANEL, BORDER, 12));
        for (int which : new int[] {AlertDialog.BUTTON_POSITIVE, AlertDialog.BUTTON_NEGATIVE,
                AlertDialog.BUTTON_NEUTRAL}) {
            Button action = dialog.getButton(which);
            if (action != null) action.setTextColor(ACCENT);
        }
    }

    private void showSyncConnectionSettings(Runnable changed) {
        LinearLayout form = column();
        form.setPadding(dp(20), dp(16), dp(20), dp(8));
        TextView title = label("Connection settings", 18, TEXT);
        title.setTypeface(null, Typeface.BOLD);
        form.addView(title);
        form.addView(label("Charter finds your computer automatically. Only enter an address here if you need a manual connection.", 13, MUTED));
        EditText address = new EditText(this);
        address.setSingleLine(true);
        address.setTextColor(TEXT);
        address.setHintTextColor(MUTED);
        address.setHint("Computer IP address (optional)");
        address.setInputType(android.text.InputType.TYPE_CLASS_TEXT |
                android.text.InputType.TYPE_TEXT_VARIATION_URI);
        address.setText(getSharedPreferences(PREFS, MODE_PRIVATE).getString(SYNC_ADDRESS_PREF, ""));
        form.addView(address, new LinearLayout.LayoutParams(-1, dp(52)));
        form.addView(label("Leave this blank to use automatic connection. A custom port can follow the address, separated by a colon.", 12, MUTED));
        AlertDialog dialog = new AlertDialog.Builder(this).setView(form)
                .setPositiveButton("Save", null)
                .setNeutralButton("Use automatic", (ignored, which) -> {
                    getSharedPreferences(PREFS, MODE_PRIVATE).edit().remove(SYNC_ADDRESS_PREF).apply();
                    if (changed != null) changed.run();
                }).setNegativeButton("Cancel", null).create();
        dialog.show();
        styleSyncDialog(dialog);
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
            String value = address.getText().toString().trim();
            if (!LibrarySyncClient.validAddress(value)) {
                address.setError("Enter a valid address, or leave it blank for automatic connection");
                return;
            }
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString(SYNC_ADDRESS_PREF, value).apply();
            if (changed != null) changed.run();
            dialog.dismiss();
        });
    }

    private boolean isAndroidEmulator() {
        return Build.FINGERPRINT.toLowerCase(Locale.ROOT).contains("generic") ||
                Build.HARDWARE.toLowerCase(Locale.ROOT).contains("ranchu") ||
                Build.MODEL.toLowerCase(Locale.ROOT).contains("emulator");
    }

    private void showLibrarySync() {
        LinearLayout form = column();
        form.setPadding(dp(20), dp(14), dp(20), dp(8));
        LinearLayout header = new LinearLayout(this);
        header.setGravity(android.view.Gravity.CENTER_VERTICAL);
        TextView title = label("Library synchronize", 18, TEXT);
        title.setTypeface(null, Typeface.BOLD);
        header.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
        form.addView(header);
        form.addView(label("On your computer, open Charter > Settings > Library synchronize. Keep both devices on the same Wi-Fi.", 13, TEXT));
        LinearLayout statusRow = new LinearLayout(this);
        statusRow.setGravity(android.view.Gravity.CENTER_VERTICAL);
        TextView state = label("Looking for your computer...", 14, MUTED);
        state.setMinHeight(dp(70));
        statusRow.addView(state, new LinearLayout.LayoutParams(0, -2, 1));
        android.widget.ProgressBar progress = new android.widget.ProgressBar(this);
        progress.setIndeterminateTintList(ColorStateList.valueOf(ACCENT));
        statusRow.addView(progress, new LinearLayout.LayoutParams(dp(28), dp(28)));
        form.addView(statusRow);
        Button connect = button("Find my computer", true);
        form.addView(connect, new LinearLayout.LayoutParams(-1, dp(44)));
        EditText code = new EditText(this);
        code.setSingleLine(true);
        code.setInputType(android.text.InputType.TYPE_CLASS_NUMBER);
        code.setFilters(new android.text.InputFilter[] {new android.text.InputFilter.LengthFilter(6)});
        code.setHint("6-digit code");
        code.setTextSize(28);
        code.setTypeface(Typeface.MONOSPACE);
        code.setGravity(android.view.Gravity.CENTER);
        code.setLetterSpacing(0.18f);
        code.setTextColor(TEXT);
        code.setHintTextColor(MUTED);
        code.setBackground(panel(BG, BORDER, 8));
        code.setVisibility(View.GONE);
        LinearLayout.LayoutParams codeParams = new LinearLayout.LayoutParams(-1, dp(62));
        codeParams.topMargin = dp(8);
        form.addView(code, codeParams);
        Button pair = button("Pair and copy my library", true);
        pair.setVisibility(View.GONE);
        LinearLayout.LayoutParams pairParams = new LinearLayout.LayoutParams(-1, dp(44));
        pairParams.topMargin = dp(10);
        form.addView(pair, pairParams);
        form.addView(label("Using a cable? Turn on USB tethering on your phone.", 12, MUTED));
        LibrarySyncClient.Session[] active = new LibrarySyncClient.Session[1];
        ScrollView scroll = new ScrollView(this);
        scroll.addView(form);
        AlertDialog dialog = new AlertDialog.Builder(this).setView(scroll)
                .setNegativeButton("Close", null).create();
        ImageButton gear = iconButton(R.drawable.icon_settings, "Connection settings", () ->
                showSyncConnectionSettings(() -> {
                    if (active[0] != null) active[0].cancel();
                    connect.setEnabled(true);
                    connect.setText("Find my computer");
                    connect.setVisibility(View.VISIBLE);
                    code.setVisibility(View.GONE);
                    pair.setVisibility(View.GONE);
                    progress.setVisibility(View.GONE);
                    state.setText("Connection settings saved. Tap Find my computer when you're ready.");
                }));
        gear.setBackgroundColor(Color.TRANSPARENT);
        header.addView(gear, new LinearLayout.LayoutParams(dp(44), dp(44)));
        dialog.setOnDismissListener(ignored -> {
            if (active[0] != null) active[0].cancel();
            if (librarySyncSession == active[0]) librarySyncSession = null;
        });
        connect.setOnClickListener(view -> {
            if (active[0] != null) active[0].cancel();
            LibrarySyncClient.Session session = new LibrarySyncClient.Session();
            active[0] = session;
            librarySyncSession = session;
            String manual = getSharedPreferences(PREFS, MODE_PRIVATE).getString(SYNC_ADDRESS_PREF, "").trim();
            boolean emulator = isAndroidEmulator();
            connect.setEnabled(false);
            connect.setVisibility(View.GONE);
            code.setEnabled(true);
            code.setText("");
            code.setVisibility(View.GONE);
            pair.setEnabled(true);
            pair.setVisibility(View.GONE);
            progress.setVisibility(View.VISIBLE);
            state.setText(manual.isEmpty() ? "Looking for your computer..." : "Connecting to your computer...");
            syncExecutor.execute(() -> {
                ArrayList<LibrarySyncClient.Received> received = new ArrayList<>();
                try {
                    String target = manual.isEmpty() ? LibrarySyncDiscovery.find(session.cancelled, emulator) : manual;
                    LibrarySyncClient.transfer(getFilesDir(), target, received, session,
                            new LibrarySyncClient.Events() {
                                @Override public void connected() {
                                    runOnUiThread(() -> {
                                        if (destroyed || session.cancelled.get()) return;
                                        progress.setVisibility(View.GONE);
                                        state.setText("Computer found. Enter the large code shown in Windows.");
                                        code.setVisibility(View.VISIBLE);
                                        pair.setVisibility(View.VISIBLE);
                                        code.requestFocus();
                                    });
                                }
                                @Override public void progress(int completed, int total) {
                                    runOnUiThread(() -> {
                                        if (destroyed || session.cancelled.get()) return;
                                        code.setVisibility(View.GONE);
                                        pair.setVisibility(View.GONE);
                                        state.setText("Copied " + completed + " of " + total + " files");
                                    });
                                }
                            });
                    runOnUiThread(() -> {
                        if (destroyed) return;
                        applySyncedMedia(received);
                        if (session.cancelled.get()) return;
                        progress.setVisibility(View.GONE);
                        code.setVisibility(View.GONE);
                        pair.setVisibility(View.GONE);
                        state.setText("Your library is ready. " + received.size() + " files copied.");
                        dialog.getButton(AlertDialog.BUTTON_NEGATIVE).setText("Done");
                    });
                } catch (Exception error) {
                    android.util.Log.w("CharterSync", "Library synchronize stopped", error);
                    runOnUiThread(() -> {
                        if (destroyed) return;
                        applySyncedMedia(received);
                        if (session.cancelled.get()) return;
                        String message = error instanceof LibrarySyncDiscovery.NotFoundException ? error.getMessage() :
                                "The pairing code did not match".equals(error.getMessage()) ?
                                "That code didn't match. Start again on your computer and try once more." :
                                "Couldn't finish connecting or copying. Keep both apps open, check the Wi-Fi connection, and try again.";
                        if (!received.isEmpty()) message += " Your " + received.size() + " copied files are still available.";
                        state.setText(message);
                        progress.setVisibility(View.GONE);
                        connect.setText("Try again");
                        connect.setEnabled(true);
                        connect.setVisibility(View.VISIBLE);
                        pair.setVisibility(View.GONE);
                        code.setVisibility(View.GONE);
                    });
                }
            });
        });
        pair.setOnClickListener(view -> {
            String value = code.getText().toString().trim();
            if (!value.matches("[0-9]{6}")) { code.setError("Enter all six digits"); return; }
            if (active[0] == null) return;
            pair.setEnabled(false);
            code.setEnabled(false);
            state.setText("Pairing with your computer...");
            progress.setVisibility(View.VISIBLE);
            active[0].submitCode(value);
            android.view.inputmethod.InputMethodManager keyboard =
                    (android.view.inputmethod.InputMethodManager)getSystemService(INPUT_METHOD_SERVICE);
            if (keyboard != null) keyboard.hideSoftInputFromWindow(code.getWindowToken(), 0);
        });
        dialog.show();
        styleSyncDialog(dialog);
        connect.performClick();
    }

    private void applySyncedMedia(List<LibrarySyncClient.Received> received) {
        if (received.isEmpty()) return;
        LinkedHashMap<String, Integer> flags = new LinkedHashMap<>();
        for (LibrarySyncClient.Received item : received) {
            Entry entry = new Entry(Uri.fromFile(item.file), item.title,
                    item.artist, item.size, item.video, item.starred);
            upsertMedia(entry);
            flags.put(entry.uri.toString(), (item.liked ? 1 : 0) |
                    (item.blacklisted ? 2 : 0));
        }
        playlists.applyLibrarySync(flags);
        artwork.clear();
        saveLibrary();
        refreshList();
        renderPlaylists();
    }

    private void upsertMedia(Entry entry) {
        for (int i = 0; i < media.size(); ++i) {
            if (media.get(i).uri.equals(entry.uri)) {
                media.set(i, entry);
                byUri.put(entry.uri.toString(), entry);
                return;
            }
        }
        addMedia(entry);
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
                    boolean starred = false;
                    if (record instanceof JSONObject) {
                        JSONObject object = (JSONObject) record;
                        uri = Uri.parse(object.getString("uri"));
                        title = object.optString("title", "Unknown media");
                        artist = object.optString("artist", "");
                        size = object.optLong("size", 0);
                        video = object.optBoolean("video", false);
                        starred = object.optBoolean("starred", false);
                    } else {
                        uri = Uri.parse((String) record);
                        title = titleOf(uri);
                        artist = "";
                        size = 0;
                        video = isVideo(uri, title, null);
                        changed = true;
                    }
                    if (hasLibraryAccess(uri))
                        saved.add(new Entry(uri, title, artist, size, video, starred));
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
        mediaCount.setText("Refreshing library...");
        Toast.makeText(this, "Refreshing library", Toast.LENGTH_SHORT).show();
        storage.execute(() -> {
            ArrayList<Entry> updated = new ArrayList<>();
            for (Entry entry : snapshot) {
                if (hasLibraryAccess(entry.uri))
                    updated.add("file".equals(entry.uri.getScheme()) ? entry
                            : inspect(entry.uri, titleOf(entry.uri), entry.video));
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
                object.put("starred", entry.starred);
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
        boolean resetOrder = !sameSource(source) || !samePlaylist(activePlaylist, playbackPlaylist);
        playbackSource.clear();
        playbackSource.addAll(source);
        playbackPlaylist = activePlaylist;
        if (!containsUri(playbackSource, media.get(index).uri)) playbackSource.add(media.get(index));
        buildQueue(media.get(index), 0, true, resetOrder);
    }

    private boolean samePlaylist(String left, String right) {
        return left == null ? right == null : left.equals(right);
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
                        entry.artist, entry.video,
                        !playlists.isBlacklisted(playbackPlaylist, entry.uri.toString())));
            playbackOrder.setTracks(tracks);
        }
        playbackOrder.select(selected.uri.toString());
        ArrayList<MediaItem> items = new ArrayList<>();
        queuedExcludedIds.clear();
        for (PlaybackOrder.Track track : playbackOrder.queueOrder()) {
            Entry entry = byUri.get(track.id);
            if (entry != null) {
                items.add(mediaItem(entry));
                if (!track.autoEligible) queuedExcludedIds.add(track.id);
            }
        }
        if (items.isEmpty()) items.add(mediaItem(selected));
        int start = Math.max(0, Math.min(items.size() - 1, playbackOrder.queueIndex()));
        controller.setShuffleModeEnabled(false);
        controller.setRepeatMode(playbackOrder.isRepeat() && queuedExcludedIds.isEmpty()
                ? Player.REPEAT_MODE_ALL : Player.REPEAT_MODE_OFF);
        controller.setMediaItems(items, start, position);
        controller.prepare();
        if (shouldPlay) controller.play();
    }

    private void prunePlayedBlacklist() {
        if (controller == null || queuedExcludedIds.isEmpty()) return;
        MediaItem current = controller.getCurrentMediaItem();
        if (current == null || queuedExcludedIds.contains(current.mediaId)) return;
        HashSet<String> excluded = new HashSet<>(queuedExcludedIds);
        queuedExcludedIds.clear();
        for (int i = controller.getMediaItemCount() - 1; i >= 0; i--) {
            if (excluded.contains(controller.getMediaItemAt(i).mediaId))
                controller.removeMediaItem(i);
        }
        controller.setRepeatMode(playbackOrder.isRepeat()
                ? Player.REPEAT_MODE_ALL : Player.REPEAT_MODE_OFF);
    }

    private void rebuildAfterBlacklistChange() {
        if (controller == null || !samePlaylist(activePlaylist, playbackPlaylist)) return;
        MediaItem current = controller.getCurrentMediaItem();
        if (current == null) return;
        Entry selected = byUri.get(current.mediaId);
        if (selected != null && containsUri(playbackSource, selected.uri))
            buildQueue(selected, controller.getCurrentPosition(), controller.isPlaying(), true);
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
            if (playbackSource.isEmpty()) {
                playbackSource.addAll(media);
                playbackPlaylist = null;
            }
            buildQueue(selected, controller.getCurrentPosition(), controller.isPlaying(), true);
        }
        updateModeButtons();
    }

    private void toggleRepeat() {
        boolean repeat = !playbackOrder.isRepeat();
        playbackOrder.setRepeat(repeat);
        getPreferences(MODE_PRIVATE).edit().putBoolean(REPEAT_PREF, repeat).apply();
        if (controller != null) controller.setRepeatMode(repeat && queuedExcludedIds.isEmpty()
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
            for (int i = 0; i < media.size(); i++) {
                Entry entry = media.get(i);
                if (!entry.video
                        && (activePlaylist == null
                        || playlists.contains(activePlaylist, entry.uri.toString()))
                        && !playlists.isBlacklisted(activePlaylist, entry.uri.toString())) {
                    play(i);
                    return;
                }
            }
            Toast.makeText(this, "No media available for automatic playback",
                    Toast.LENGTH_SHORT).show();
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
        choices.add(playlists.isBlacklisted(activePlaylist, entry.uri.toString())
                ? "Allow automatic playback" : "Blacklist automatic playback");
        if (activePlaylist != null) choices.add("Remove from this playlist");
        choices.add("Remove from library");
        new AlertDialog.Builder(this).setTitle(entry.title)
                .setItems(choices.toArray(new String[0]), (dialog, choice) -> {
                    String selected = choices.get(choice);
                    if (selected.equals("Remove from library")) {
                        media.remove(entry);
                        byUri.remove(entry.uri.toString());
                        playlists.removeMedia(entry.uri.toString());
                        if ("file".equals(entry.uri.getScheme()) && hasLibraryAccess(entry.uri))
                            storage.execute(() -> new File(entry.uri.getPath()).delete());
                        saveLibrary();
                        refreshList();
                    } else if (selected.equals("Add to playlist")) addToPlaylist(entry);
                    else if (selected.equals("Allow automatic playback")
                            || selected.equals("Blacklist automatic playback")) {
                        playlists.toggleBlacklisted(activePlaylist, entry.uri.toString());
                        rebuildAfterBlacklistChange();
                        refreshList();
                    }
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
        updateCountLabel();
        adapter.notifyDataSetChanged();
    }

    private void updateCountLabel() {
        if (mediaCount != null) mediaCount.setText(queueMode
                ? queueIndices.size() + " queued media items"
                : visibleIndices.size() + " media items  \u00b7  Pull down to refresh");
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
            miniArtwork.setPadding(dp(9), dp(9), dp(9), dp(9));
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
                miniArtwork.setPadding(dp(9), dp(9), dp(9), dp(9));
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
