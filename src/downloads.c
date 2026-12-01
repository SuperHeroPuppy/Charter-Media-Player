#include "charter.h"
#include <string.h>

typedef struct {
    CharterApp *app;
    char *url;
    gboolean video;
    GtkWidget *row;
    GtkWidget *status;
} DownloadJob;

typedef struct {
    CharterApp *app;
    guint generation;
} SearchJob;

static GtkWidget *download_label(const char *text, const char *style) {
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    if (style) gtk_widget_add_css_class(label, style);
    return label;
}

static void remove_placeholder(GtkWidget *box) {
    GtkWidget *child = gtk_widget_get_first_child(box);
    if (child && g_object_get_data(G_OBJECT(child), "empty-placeholder"))
        gtk_box_remove(GTK_BOX(box), child);
}

static void add_placeholder(GtkWidget *box, const char *text) {
    GtkWidget *note = download_label(text, "card-note");
    gtk_label_set_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_set_margin_top(note, 10);
    g_object_set_data(G_OBJECT(note), "empty-placeholder", GINT_TO_POINTER(1));
    gtk_box_append(GTK_BOX(box), note);
}

static char *download_program(CharterApp *app, const char *name) {
    char *path = g_build_filename(app->data_dir, "tools", "bin", name, NULL);
    if (g_file_test(path, G_FILE_TEST_IS_EXECUTABLE)) return path;
    g_free(path);
    return g_find_program_in_path(name);
}

static gboolean download_tools_ready(CharterApp *app) {
    const char *tools[] = {"yt-dlp", "deno", "ffmpeg", "curl"};
    gboolean ready = TRUE;
    for (guint i = 0; i < G_N_ELEMENTS(tools); i++) {
        char *path = download_program(app, tools[i]);
        if (!path) ready = FALSE;
        g_free(path);
    }
    return ready;
}

void app_download_tools_refresh(CharterApp *app) {
    gboolean ready = download_tools_ready(app), busy = app->setup_process != NULL;
    if (app->download_button) gtk_widget_set_sensitive(app->download_button, ready && !busy);
    if (app->download_tools_row) gtk_widget_set_visible(app->download_tools_row, !ready || busy);
    GtkWidget *buttons[] = {app->download_setup_button, app->settings_download_setup};
    for (guint i = 0; i < G_N_ELEMENTS(buttons); i++) {
        if (!buttons[i]) continue;
        gtk_button_set_label(GTK_BUTTON(buttons[i]), busy ? "Setting up..." :
            ready ? "Update download support" : "Set up downloads");
        if (ready) gtk_widget_remove_css_class(buttons[i], "suggested-action");
        else gtk_widget_add_css_class(buttons[i], "suggested-action");
        gtk_widget_set_sensitive(buttons[i], !busy && !app->download_busy && !app->search_process);
    }
    if (app->settings_download_status)
        gtk_label_set_text(GTK_LABEL(app->settings_download_status), busy ? "Setting up download support. This may take a few minutes." :
            ready ? "Download support is ready." : "Download support needs a one-time setup.");
}

static void setup_finished(GObject *source, GAsyncResult *result, gpointer data) {
    CharterApp *app = data;
    GError *error = NULL;
    g_subprocess_wait_finish(G_SUBPROCESS(source), result, &error);
    gboolean success = !error && g_subprocess_get_successful(G_SUBPROCESS(source));
    g_clear_error(&error);
    g_clear_object(&app->setup_process);
    app_download_tools_refresh(app);
    gboolean ready = download_tools_ready(app);
    const char *message = success && ready ? "Download support is ready. You can download or search now." :
        ready ? "The update wasn't completed. Your existing download support is still available." :
        "Setup wasn't completed. You can try again from Set up downloads.";
    app_set_download_status(app, message);
    if (app->settings_download_status)
        gtk_label_set_text(GTK_LABEL(app->settings_download_status), message);
}

void app_download_setup(CharterApp *app) {
    if (app->setup_process || app->download_busy || app->search_process) return;
    GBytes *resource = g_resources_lookup_data("/network/supers/charter/setup-downloads.sh",
                                               G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    if (!resource) { app_set_download_status(app, "Download setup is unavailable in this build."); return; }
    gsize length;
    const char *data = g_bytes_get_data(resource, &length);
    char *script = g_strndup(data, length);
    g_bytes_unref(resource);
    char *directory = g_build_filename(app->data_dir, "tools", "bin", NULL);
    g_mkdir_with_parents(directory, 0700);
    char *script_path = g_build_filename(app->data_dir, "tools", "setup-downloads.sh", NULL);
    char *log_path = g_build_filename(app->data_dir, "tools", "setup.log", NULL);
    GError *error = NULL;
    if (g_file_set_contents(script_path, script, -1, &error)) {
        GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDERR_MERGE);
        g_subprocess_launcher_set_stdout_file_path(launcher, log_path);
        app->setup_process = g_subprocess_launcher_spawn(launcher, &error,
            "/bin/sh", script_path, directory, NULL);
        g_object_unref(launcher);
    }
    g_free(directory); g_free(script_path); g_free(log_path); g_free(script);
    if (!app->setup_process) {
        g_clear_error(&error);
        app_set_download_status(app, "Couldn't open download setup. Please try again.");
        return;
    }
    app_set_download_status(app, "Setting up download support. Your desktop may ask to install media support.");
    app_download_tools_refresh(app);
    g_subprocess_wait_async(app->setup_process, NULL, setup_finished, app);
}

void app_set_download_status(CharterApp *app, const char *text) {
    if (app->download_status) gtk_label_set_text(GTK_LABEL(app->download_status), text);
}

static void download_job_free(DownloadJob *job) {
    g_free(job->url);
    g_free(job);
}

static gboolean playlist_url(const char *url) {
    GUri *uri = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    if (!uri) return FALSE;
    const char *path = g_uri_get_path(uri);
    const char *query = g_uri_get_query(uri);
    gboolean playlist = g_strcmp0(path, "/playlist") == 0 &&
        query && strstr(query, "list=");
    g_uri_unref(uri);
    return playlist;
}

static void run_next_download(CharterApp *app);

static void download_finished(GObject *source, GAsyncResult *result, gpointer data) {
    GSubprocess *process = G_SUBPROCESS(source);
    DownloadJob *job = data;
    CharterApp *app = job->app;
    char *output = NULL;
    GError *error = NULL;
    g_subprocess_communicate_utf8_finish(process, result, &output, NULL, &error);
    gboolean good = !error && g_subprocess_get_successful(process);
    gtk_label_set_text(GTK_LABEL(job->status), good ? "Finished" : "Failed");
    app_set_download_status(app, good ? "Download complete. Library refreshed."
        : "Couldn't download this item. Try another link, or update download support in Settings.");
    if (!good) {
        char *folder = g_build_filename(app->data_dir, "tools", NULL);
        g_mkdir_with_parents(folder, 0700);
        char *log = g_build_filename(folder, "last-download.log", NULL);
        g_file_set_contents(log, output ? output : error ? error->message : "Download stopped.", -1, NULL);
        g_free(log); g_free(folder);
    }
    g_clear_error(&error);
    g_free(output);
    app->download_busy = FALSE;
    g_clear_object(&app->download_process);
    app_download_tools_refresh(app);
    app_refresh_library(app);
    download_job_free(job);
    run_next_download(app);
}

static void run_next_download(CharterApp *app) {
    if (app->download_busy || g_queue_is_empty(app->download_pending)) return;
    DownloadJob *job = g_queue_pop_head(app->download_pending);
    app->download_busy = TRUE;
    gtk_label_set_text(GTK_LABEL(job->status), "Downloading...");
    char *yt_dlp = download_program(app, "yt-dlp");
    char *deno = download_program(app, "deno");
    char *runtime = deno ? g_strconcat("deno:", deno, NULL) : NULL;
    g_free(deno);
    if (!yt_dlp || !runtime) {
        g_free(yt_dlp); g_free(runtime);
        app_set_download_status(app, "Set up download support to continue.");
        gtk_label_set_text(GTK_LABEL(job->status), "Setup needed");
        app->download_busy = FALSE;
        download_job_free(job);
        run_next_download(app);
        return;
    }
    gboolean playlist = playlist_url(job->url);
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE);
    g_subprocess_launcher_set_cwd(launcher, app->music_dir);
    const char *template = "%(title).180B [%(id)s].%(ext)s";
    GError *error = NULL;
    GSubprocess *process;
    if (job->video) {
        process = g_subprocess_launcher_spawn(launcher, &error, yt_dlp,
            "--js-runtimes", runtime,
            playlist ? "--yes-playlist" : "--no-playlist",
            "--newline", "--add-metadata", "--embed-thumbnail",
            "-f", "bv*[ext=mp4]+ba[ext=m4a]/b[ext=mp4]/bv*+ba/b",
            "--merge-output-format", "mp4", "-o", template, job->url, NULL);
    } else {
        process = g_subprocess_launcher_spawn(launcher, &error, yt_dlp,
            "--js-runtimes", runtime,
            playlist ? "--yes-playlist" : "--no-playlist",
            "--newline", "-x", "--audio-format", "mp3",
            "--embed-thumbnail", "--add-metadata", "-o", template,
            job->url, NULL);
    }
    g_object_unref(launcher);
    g_free(yt_dlp);
    g_free(runtime);
    if (!process) {
        gtk_label_set_text(GTK_LABEL(job->status), "Could not start");
        app_set_download_status(app, "Couldn't start download support. Please run Set up downloads again.");
        g_clear_error(&error);
        app->download_busy = FALSE;
        download_job_free(job);
        run_next_download(app);
        return;
    }
    app_set_download_status(app, "Downloading media into Charter...");
    app->download_process = g_object_ref(process);
    app_download_tools_refresh(app);
    g_subprocess_communicate_utf8_async(process, NULL, NULL,
                                        download_finished, job);
    g_object_unref(process);
}

static void queue_url(CharterApp *app, const char *url, gboolean video) {
    if (!url || !*url) return;
    if (!download_tools_ready(app) || app->setup_process) {
        app_set_download_status(app, "Set up download support to continue.");
        app_download_tools_refresh(app);
        return;
    }
    remove_placeholder(app->download_jobs);
    DownloadJob *job = g_new0(DownloadJob, 1);
    job->app = app; job->url = g_strdup(url); job->video = video;
    job->row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(job->row, "download-card");
    GtkWidget *title = download_label(url, "media-title");
    gtk_widget_set_hexpand(title, TRUE);
    gtk_box_append(GTK_BOX(job->row), title);
    job->status = download_label("Queued", "card-note");
    gtk_box_append(GTK_BOX(job->row), job->status);
    gtk_box_append(GTK_BOX(app->download_jobs), job->row);
    g_queue_push_tail(app->download_pending, job);
    run_next_download(app);
}

typedef struct { CharterApp *app; char *url; } MatchButton;

static void match_button_free(gpointer data, GClosure *closure) {
    (void)closure;
    MatchButton *match = data;
    g_free(match->url);
    g_free(match);
}

static void match_download_clicked(GtkButton *button, gpointer data) {
    (void)button;
    MatchButton *match = data;
    const char *format = gtk_combo_box_get_active_id(GTK_COMBO_BOX(match->app->download_format));
    queue_url(match->app, match->url, g_strcmp0(format, "mp4") == 0);
}

static void thumbnail_ready(GObject *source, GAsyncResult *result, gpointer data) {
    GtkWidget *picture = data;
    GBytes *bytes = NULL;
    if (g_subprocess_communicate_finish(G_SUBPROCESS(source), result,
                                         &bytes, NULL, NULL) && bytes) {
        GdkTexture *texture = gdk_texture_new_from_bytes(bytes, NULL);
        if (texture) {
            app_artwork_set(picture, texture);
            g_object_unref(texture);
        }
    }
    if (bytes) g_bytes_unref(bytes);
    g_object_unref(picture);
}

static void load_thumbnail(GtkWidget *picture, const char *id) {
    for (const char *p = id; *p; p++)
        if (!g_ascii_isalnum(*p) && *p != '_' && *p != '-') return;
    char *curl = g_find_program_in_path("curl");
    if (!curl) return;
    char *url = g_strdup_printf("https://i.ytimg.com/vi/%s/mqdefault.jpg", id);
    GSubprocess *process = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
        G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, curl, "--silent", "--location",
        "--max-time", "8", url, NULL);
    if (process) {
        g_subprocess_communicate_async(process, NULL, NULL, thumbnail_ready,
                                       g_object_ref(picture));
        g_object_unref(process);
    }
    g_free(url); g_free(curl);
}

static void add_match(CharterApp *app, const char *id, const char *title,
                      const char *creator) {
    if (!id || !*id) return;
    remove_placeholder(app->download_matches);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(row, "search-result");
    GtkWidget *thumbnail = app_artwork_widget(app, 92, 52, 28);
    app_artwork_placeholder(app, thumbnail, TRUE);
    gtk_box_append(GTK_BOX(row), thumbnail);
    load_thumbnail(thumbnail, id);
    GtkWidget *details = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_hexpand(details, TRUE);
    gtk_widget_set_valign(details, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(details), download_label(title, "media-title"));
    gtk_box_append(GTK_BOX(details), download_label(creator, "card-note"));
    gtk_box_append(GTK_BOX(row), details);
    GtkWidget *button = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(button), app_icon_widget(app, "downloads.png", 17));
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(button, "suggested-action");
    gtk_widget_set_tooltip_text(button, "Download this match");
    gtk_box_append(GTK_BOX(row), button);
    MatchButton *match = g_new0(MatchButton, 1);
    match->app = app;
    match->url = g_strdup_printf("https://www.youtube.com/watch?v=%s", id);
    g_signal_connect_data(button, "clicked", G_CALLBACK(match_download_clicked), match,
                          match_button_free, 0);
    gtk_box_append(GTK_BOX(app->download_matches), row);
}

static void clear_results(CharterApp *app) {
    GtkWidget *child = gtk_widget_get_first_child(app->download_matches);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(app->download_matches), child);
        child = next;
    }
    add_placeholder(app->download_matches, "Choose Search by name to find music and see song previews here.");
}

static void search_finished(GObject *source, GAsyncResult *result, gpointer data) {
    GSubprocess *process = G_SUBPROCESS(source);
    SearchJob *job = data;
    CharterApp *app = job->app;
    char *output = NULL;
    GError *error = NULL;
    g_subprocess_communicate_utf8_finish(process, result, &output, NULL, &error);
    if (job->generation != job->app->search_generation) {
        g_clear_error(&error); g_free(output); g_free(job); return;
    }
    if (error || !g_subprocess_get_successful(process)) {
        app_set_download_status(job->app, "Search couldn't finish. Check your connection, or update download support in Settings.");
    } else {
        clear_results(job->app);
        char **lines = g_strsplit(output ? output : "", "\n", -1);
        int count = 0;
        for (char **line = lines; *line; line++) {
            char **parts = g_strsplit(*line, "\t", 3);
            if (parts[0] && parts[1] && *parts[0] && *parts[1]) {
                add_match(job->app, parts[0], parts[1], parts[2] ? parts[2] : "Unknown creator");
                count++;
            }
            g_strfreev(parts);
        }
        g_strfreev(lines);
        char *message = g_strdup_printf("%d YouTube matches found.", count);
        app_set_download_status(job->app, message);
        g_free(message);
    }
    g_clear_error(&error); g_free(output);
    g_clear_object(&app->search_process);
    app_download_tools_refresh(app);
    g_free(job);
}

void app_download_search(CharterApp *app, const char *query) {
    if (!download_tools_ready(app) || app->setup_process) {
        app_set_download_status(app, "Set up download support to search for music.");
        app_download_tools_refresh(app);
        return;
    }
    if (app->search_process) {
        g_subprocess_force_exit(app->search_process);
        g_clear_object(&app->search_process);
    }
    app->search_generation++;
    clear_results(app);
    if (!query || !*query) { app_set_download_status(app, "Enter a song and creator to search."); return; }
    char *yt_dlp = download_program(app, "yt-dlp");
    char *deno = download_program(app, "deno");
    if (!yt_dlp || !deno) {
        g_free(yt_dlp); g_free(deno);
        app_set_download_status(app, "Set up download support to continue.");
        app_download_tools_refresh(app);
        return;
    }
    char *runtime = g_strconcat("deno:", deno, NULL);
    char *search = g_strconcat("ytsearch5:", query, NULL);
    GError *error = NULL;
    app->search_process = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                           G_SUBPROCESS_FLAGS_STDERR_SILENCE,
        &error, yt_dlp, "--js-runtimes", runtime, "--flat-playlist", "--skip-download", "--print",
        "%(id)s\t%(title)s\t%(uploader)s", search, NULL);
    g_free(search); g_free(yt_dlp); g_free(deno); g_free(runtime);
    if (!app->search_process) {
        app_set_download_status(app, "Couldn't start the search. Please run Set up downloads again.");
        g_clear_error(&error);
        return;
    }
    app_set_download_status(app, "Searching YouTube for matches...");
    app_download_tools_refresh(app);
    SearchJob *job = g_new0(SearchJob, 1);
    job->app = app; job->generation = app->search_generation;
    g_subprocess_communicate_utf8_async(app->search_process, NULL, NULL,
                                        search_finished, job);
}

void app_download_start(CharterApp *app) {
    if (!download_tools_ready(app) || app->setup_process) {
        app_set_download_status(app, "Set up download support to continue.");
        app_download_tools_refresh(app);
        return;
    }
    const char *input = gtk_editable_get_text(GTK_EDITABLE(app->download_input));
    const char *source = gtk_combo_box_get_active_id(GTK_COMBO_BOX(app->download_source));
    if (g_strcmp0(source, "search") == 0) {
        app_download_search(app, input);
        return;
    }
    if (!g_str_has_prefix(input, "https://") && !g_str_has_prefix(input, "http://")) {
        app_set_download_status(app, "Paste a media or playlist URL first.");
        return;
    }
    if (strstr(input, "/channel/") || strstr(input, "/artist/") ||
        strstr(input, "/browse/") || strstr(input, "/user/") ||
        strstr(input, "/@") || strstr(input, "/c/")) {
        app_set_download_status(app,
            "Use a song/video link or an explicit playlist link. Search by song name for an artist.");
        return;
    }
    const char *format = gtk_combo_box_get_active_id(GTK_COMBO_BOX(app->download_format));
    queue_url(app, input, g_strcmp0(format, "mp4") == 0);
    gtk_editable_set_text(GTK_EDITABLE(app->download_input), "");
}

static void action_clicked(GtkButton *button, gpointer data) {
    (void)button; app_download_start(data);
}

static void source_changed(GtkComboBox *combo, gpointer data) {
    CharterApp *app = data;
    app->search_generation++;
    if (app->search_process) {
        g_subprocess_force_exit(app->search_process);
        g_clear_object(&app->search_process);
    }
    const char *id = gtk_combo_box_get_active_id(combo);
    gboolean search = g_strcmp0(id, "search") == 0;
    gtk_editable_set_text(GTK_EDITABLE(app->download_input), "");
    gtk_entry_set_placeholder_text(GTK_ENTRY(app->download_input),
        search ? "Song title and creator" : "Paste a YouTube video or playlist URL");
    app_button_text(app, app->download_button, search ? "search.png" : "downloads.png",
                    search ? "Find match" : "Download");
    clear_results(app);
    app_set_download_status(app, search ? "Search for a Spotify, Amazon, or other song by name."
                                         : "Downloader ready.");
    app_download_tools_refresh(app);
}

static void clear_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    app->search_generation++;
    if (app->search_process) {
        g_subprocess_force_exit(app->search_process);
        g_clear_object(&app->search_process);
    }
    gtk_editable_set_text(GTK_EDITABLE(app->download_input), "");
    clear_results(app);
    app_set_download_status(app, "Search cleared.");
    app_download_tools_refresh(app);
    gtk_widget_grab_focus(app->download_input);
}

static GtkWidget *download_panel(const char *title, GtkWidget **content, GtkWidget *action) {
    GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(panel, "download-card");
    gtk_widget_set_hexpand(panel, TRUE);
    GtkWidget *heading = download_label(title, "card-title");
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_hexpand(heading, TRUE);
    gtk_box_append(GTK_BOX(header), heading);
    if (action) gtk_box_append(GTK_BOX(header), action);
    gtk_box_append(GTK_BOX(panel), header);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 7);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), *content);
    gtk_box_append(GTK_BOX(panel), scroll);
    return panel;
}

static void setup_clicked(GtkButton *button, gpointer data) {
    (void)button;
    app_download_setup(data);
}

void app_build_downloads(CharterApp *app) {
    GtkWidget *page = app->downloads_page;
    gtk_widget_add_css_class(page, "main-page");
    gtk_widget_set_margin_start(page, 28);
    gtk_widget_set_margin_end(page, 28);
    gtk_widget_set_margin_top(page, 22);
    gtk_widget_set_margin_bottom(page, 16);
    gtk_box_append(GTK_BOX(page), download_label("Add music", "page-title"));
    gtk_box_append(GTK_BOX(page), download_label(
        "Download audio or MP4 video directly into your library", "page-subtitle"));
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(card, "download-card");
    gtk_widget_set_margin_top(card, 20);
    gtk_box_append(GTK_BOX(card), download_label("Download into Charter", "card-title"));
    gtk_box_append(GTK_BOX(card), download_label(
        "Use a supported link, or find a Spotify/Amazon song on YouTube by name.",
        "card-note"));
    GtkWidget *form = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    app->download_source = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(app->download_source), "youtube", "YouTube");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(app->download_source), "search", "Search by name");
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(app->download_source), "youtube");
    gtk_box_append(GTK_BOX(form), app->download_source);
    app->download_input = gtk_entry_new();
    gtk_widget_set_hexpand(app->download_input, TRUE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(app->download_input),
                                   "Paste a YouTube video or playlist URL");
    gtk_box_append(GTK_BOX(form), app->download_input);
    app->download_format = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(app->download_format), "mp3", "MP3");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(app->download_format), "mp4", "MP4");
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(app->download_format), "mp3");
    gtk_box_append(GTK_BOX(form), app->download_format);
    app->download_button = gtk_button_new();
    app_button_text(app, app->download_button, "downloads.png", "Download");
    gtk_widget_add_css_class(app->download_button, "suggested-action");
    gtk_box_append(GTK_BOX(form), app->download_button);
    GtkWidget *clear = gtk_button_new_with_label("Clear search");
    g_signal_connect(app->download_source, "changed", G_CALLBACK(source_changed), app);
    g_signal_connect(app->download_button, "clicked", G_CALLBACK(action_clicked), app);
    g_signal_connect(clear, "clicked", G_CALLBACK(clear_clicked), app);
    gtk_box_append(GTK_BOX(card), form);
    app->download_tools_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *support = download_label("Download support needs a one-time setup.", "card-note");
    gtk_widget_set_hexpand(support, TRUE);
    gtk_box_append(GTK_BOX(app->download_tools_row), support);
    app->download_setup_button = gtk_button_new_with_label("Set up downloads");
    g_signal_connect(app->download_setup_button, "clicked", G_CALLBACK(setup_clicked), app);
    gtk_box_append(GTK_BOX(app->download_tools_row), app->download_setup_button);
    gtk_box_append(GTK_BOX(card), app->download_tools_row);
    app->download_status = download_label("Downloader ready.", "card-note");
    gtk_box_append(GTK_BOX(card), app->download_status);
    gtk_box_append(GTK_BOX(page), card);
    GtkWidget *panels = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_set_homogeneous(GTK_BOX(panels), TRUE);
    gtk_widget_set_vexpand(panels, TRUE);
    gtk_widget_set_margin_top(panels, 12);
    gtk_box_append(GTK_BOX(panels), download_panel("Download queue", &app->download_jobs, NULL));
    gtk_box_append(GTK_BOX(panels), download_panel("Search results", &app->download_matches, clear));
    gtk_box_append(GTK_BOX(page), panels);
    add_placeholder(app->download_jobs, "Your downloads will appear here.");
    clear_results(app);
    app_download_tools_refresh(app);
}
