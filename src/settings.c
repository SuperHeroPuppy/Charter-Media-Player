#include "charter.h"
#include <json-glib/json-glib.h>
#include <string.h>

static const char *keys[] = {"background", "sidebar", "surface", "text",
    "textDim", "border", "accent", "selected", "card", "cardAlt",
    "surfaceHover", "surfacePress", "borderSoft", "textFaint", "accentHover",
    "accentPress", "accentText", "header", "player", "playerTop", "blacklist",
    "blacklistDark", "sliderTrack"};
static const char *names[] = {"Page background", "Sidebar",
    "Buttons and text fields", "Primary text", "Secondary text",
    "Strong outlines", "Accent and active controls", "Selected media row",
    "Settings cards", "Download panels and row hover", "Hovered buttons", "Pressed buttons",
    "Subtle dividers", "Quiet text", "Hovered accent", "Pressed accent",
    "Text on accent", "Library header", "Player bar", "Player divider",
    "Blacklist action", "Blacklisted media row", "Unfilled slider track"};
static const char *defaults[] = {"#202020", "#181818", "#323232", "#F5F5F5",
    "#AEAEAE", "#464646", "#EF9F09", "#835C14", "#2B2B2B", "#2F2F2F",
    "#3A3A3A", "#404040", "#3A3A3A", "#848484", "#F7AE25", "#DC8F00",
    "#1C160C", "#262626", "#1A1A1A", "#343434", "#7E262D", "#4F1F23", "#464646"};

static char *theme_directory(CharterApp *app) {
    return g_build_filename(app->data_dir, "themes", NULL);
}
static char *theme_path(CharterApp *app, const char *name) {
    char *dir = theme_directory(app);
    char *file = g_strconcat(name, ".json", NULL);
    char *path = g_build_filename(dir, file, NULL);
    g_free(dir); g_free(file);
    return path;
}
static void theme_reset(CharterApp *app) {
    for (guint i = 0; i < G_N_ELEMENTS(keys); i++) {
        g_free(app->theme_colors[i]);
        app->theme_colors[i] = g_strdup(defaults[i]);
    }
    g_free(app->theme_font);
    app->theme_font = g_strdup("Sans");
}
static gboolean theme_read(CharterApp *app, const char *name) {
    if (g_strcmp0(name, "default") == 0) return TRUE;
    char *path = theme_path(app, name);
    JsonParser *parser = json_parser_new();
    gboolean okay = json_parser_load_from_file(parser, path, NULL);
    g_free(path);
    if (okay) {
        JsonNode *root = json_parser_get_root(parser);
        okay = root && JSON_NODE_HOLDS_OBJECT(root);
        if (okay) {
            JsonObject *object = json_node_get_object(root);
            JsonObject *colors = object;
            JsonNode *color_node = json_object_get_member(object, "colors");
            if (color_node && JSON_NODE_HOLDS_OBJECT(color_node))
                colors = json_node_get_object(color_node);
            for (guint i = 0; i < G_N_ELEMENTS(keys); i++) {
                if (!json_object_has_member(colors, keys[i])) continue;
                const char *value = json_object_get_string_member(colors, keys[i]);
                GdkRGBA rgba;
                if (!value || !gdk_rgba_parse(&rgba, value)) continue;
                g_free(app->theme_colors[i]);
                app->theme_colors[i] = g_strdup(value);
            }
            const char *font_key = json_object_has_member(object, "bodyFont") ? "bodyFont" : "font";
            if (json_object_has_member(object, font_key)) {
                const char *font = json_object_get_string_member(object, font_key);
                gboolean valid = font && *font && strlen(font) < 80;
                for (const char *p = font; valid && *p; p++)
                    valid = g_ascii_isalnum(*p) || *p == ' ' || *p == '-';
                if (valid) {
                    g_free(app->theme_font);
                    app->theme_font = g_strdup(font);
                }
            }
        }
    }
    g_object_unref(parser);
    return okay;
}
static void theme_save(CharterApp *app) {
    if (g_strcmp0(app->theme_name, "default") == 0) return;
    JsonBuilder *builder = json_builder_new();
    json_builder_begin_object(builder);
    json_builder_set_member_name(builder, "schema");
    json_builder_add_int_value(builder, 1);
    json_builder_set_member_name(builder, "name");
    json_builder_add_string_value(builder, app->theme_name);
    json_builder_set_member_name(builder, "base");
    json_builder_add_string_value(builder, "dark");
    json_builder_set_member_name(builder, "bodyFont");
    json_builder_add_string_value(builder, app->theme_font);
    json_builder_set_member_name(builder, "displayFont");
    json_builder_add_string_value(builder, app->theme_font);
    json_builder_set_member_name(builder, "colors");
    json_builder_begin_object(builder);
    for (guint i = 0; i < G_N_ELEMENTS(keys); i++) {
        json_builder_set_member_name(builder, keys[i]);
        GdkRGBA rgba;
        gdk_rgba_parse(&rgba, app->theme_colors[i]);
        char *hex = g_strdup_printf("#%02X%02X%02X", (int)(rgba.red * 255 + 0.5),
            (int)(rgba.green * 255 + 0.5), (int)(rgba.blue * 255 + 0.5));
        json_builder_add_string_value(builder, hex);
        g_free(hex);
    }
    json_builder_end_object(builder);
    json_builder_end_object(builder);
    JsonGenerator *generator = json_generator_new();
    JsonNode *root = json_builder_get_root(builder);
    json_generator_set_root(generator, root);
    json_generator_set_pretty(generator, TRUE);
    char *path = theme_path(app, app->theme_name);
    json_generator_to_file(generator, path, NULL);
    g_free(path); json_node_free(root);
    g_object_unref(generator); g_object_unref(builder);
}
static void theme_select(CharterApp *app, const char *name) {
    char *selected_name = g_strdup(name && *name ? name : "default");
    if (strlen(selected_name) > 80) {
        g_free(selected_name);
        selected_name = g_strdup("default");
    }
    for (const char *p = selected_name; *p; p++) {
        if (!g_ascii_isalnum(*p) && *p != '_' && *p != '-') {
            g_free(selected_name);
            selected_name = g_strdup("default");
            break;
        }
    }
    theme_reset(app);
    if (!theme_read(app, selected_name)) {
        theme_reset(app);
        g_free(selected_name);
        selected_name = g_strdup("default");
    }
    g_free(app->theme_name);
    app->theme_name = selected_name;
    char *dir = theme_directory(app);
    char *selected = g_build_filename(dir, "selected.txt", NULL);
    g_file_set_contents(selected, app->theme_name, -1, NULL);
    g_free(dir); g_free(selected);
    if (app->css_provider) app_apply_theme(app);
}
void app_theme_init(CharterApp *app) {
    char *dir = theme_directory(app);
    g_mkdir_with_parents(dir, 0700);
    char *selected = g_build_filename(dir, "selected.txt", NULL);
    char *name = NULL;
    g_file_get_contents(selected, &name, NULL, NULL);
    if (name) g_strstrip(name);
    theme_select(app, name);
    g_free(name); g_free(selected); g_free(dir);
}

static GtkWidget *card(const char *title, const char *description) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 9);
    gtk_widget_add_css_class(box, "settings-card");
    GtkWidget *heading = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(heading), 0);
    gtk_widget_add_css_class(heading, "card-title");
    gtk_box_append(GTK_BOX(box), heading);
    GtkWidget *note = gtk_label_new(description);
    gtk_label_set_xalign(GTK_LABEL(note), 0);
    gtk_label_set_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_add_css_class(note, "card-note");
    gtk_box_append(GTK_BOX(box), note);
    return box;
}
static void color_changed(GtkColorButton *button, gpointer data) {
    CharterApp *app = data;
    guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "index"));
    GdkRGBA rgba;
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(button), &rgba);
    g_free(app->theme_colors[index]);
    app->theme_colors[index] = gdk_rgba_to_string(&rgba);
    theme_save(app);
    app_apply_theme(app);
}
static void font_changed(GtkEditable *entry, gpointer data) {
    CharterApp *app = data;
    const char *font = gtk_editable_get_text(entry);
    if (!font || !*font || strlen(font) > 80) return;
    for (const char *p = font; *p; p++)
        if (!(g_ascii_isalnum(*p) || *p == ' ' || *p == '-')) return;
    g_free(app->theme_font);
    app->theme_font = g_strdup(font);
    theme_save(app);
    app_apply_theme(app);
}
static void rebuild_editor(CharterApp *app) {
    while (gtk_widget_get_first_child(app->theme_editor))
        gtk_box_remove(GTK_BOX(app->theme_editor), gtk_widget_get_first_child(app->theme_editor));
    gboolean editable = g_strcmp0(app->theme_name, "default") != 0;
    if (app->theme_delete) gtk_widget_set_sensitive(app->theme_delete, editable);
    if (app->theme_export) gtk_widget_set_sensitive(app->theme_export, editable);
    gtk_widget_set_visible(app->theme_editor, editable);
    if (!editable) return;
    GtkWidget *heading = gtk_label_new("Theme builder");
    gtk_label_set_xalign(GTK_LABEL(heading), 0);
    gtk_widget_add_css_class(heading, "card-title");
    gtk_box_append(GTK_BOX(app->theme_editor), heading);
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    for (guint i = 0; i < G_N_ELEMENTS(keys); i++) {
        GtkWidget *label = gtk_label_new(names[i]);
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_widget_set_hexpand(label, TRUE);
        gtk_grid_attach(GTK_GRID(grid), label, (i % 2) * 2, i / 2, 1, 1);
        GdkRGBA rgba;
        gdk_rgba_parse(&rgba, app->theme_colors[i]);
        GtkWidget *button = gtk_color_button_new_with_rgba(&rgba);
        g_object_set_data(G_OBJECT(button), "index", GUINT_TO_POINTER(i));
        g_signal_connect(button, "color-set", G_CALLBACK(color_changed), app);
        gtk_grid_attach(GTK_GRID(grid), button, (i % 2) * 2 + 1, i / 2, 1, 1);
    }
    gtk_box_append(GTK_BOX(app->theme_editor), grid);
    GtkWidget *font = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(font), "Interface font");
    gtk_editable_set_text(GTK_EDITABLE(font), app->theme_font);
    g_signal_connect(font, "changed", G_CALLBACK(font_changed), app);
    GtkWidget *font_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_append(GTK_BOX(font_row), gtk_label_new("Interface font"));
    gtk_widget_set_hexpand(font, TRUE);
    gtk_box_append(GTK_BOX(font_row), font);
    gtk_box_append(GTK_BOX(app->theme_editor), font_row);
}
static void refresh_themes(CharterApp *app) {
    GtkComboBoxText *list = GTK_COMBO_BOX_TEXT(app->theme_list);
    gtk_combo_box_text_remove_all(list);
    gtk_combo_box_text_append(list, "default", "Default (locked)");
    char *dir_path = theme_directory(app);
    GDir *dir = g_dir_open(dir_path, 0, NULL);
    if (dir) {
        const char *file;
        while ((file = g_dir_read_name(dir))) {
            if (!g_str_has_suffix(file, ".json")) continue;
            char *id = g_strndup(file, strlen(file) - 5);
            gtk_combo_box_text_append(list, id, id);
            g_free(id);
        }
        g_dir_close(dir);
    }
    g_free(dir_path);
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(list), app->theme_name);
    rebuild_editor(app);
}
static void theme_changed(GtkComboBox *combo, gpointer data) {
    CharterApp *app = data;
    const char *id = gtk_combo_box_get_active_id(combo);
    if (!id) return;
    theme_select(app, id);
    rebuild_editor(app);
}
static void create_response(GtkDialog *dialog, int response, gpointer data) {
    CharterApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GtkWidget *entry = g_object_get_data(G_OBJECT(dialog), "entry");
        const char *text = gtk_editable_get_text(GTK_EDITABLE(entry));
        GString *id = g_string_new(NULL);
        for (const char *p = text; *p && id->len < 60; p++) {
            if (g_ascii_isalnum(*p)) g_string_append_c(id, *p);
            else if (*p == ' ' || *p == '-' || *p == '_') g_string_append_c(id, '_');
        }
        if (id->len && g_strcmp0(id->str, "default") != 0) {
            char *path = theme_path(app, id->str);
            if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
                g_free(app->theme_name);
                app->theme_name = g_strdup(id->str);
                theme_save(app);
                theme_select(app, id->str);
                refresh_themes(app);
            }
            g_free(path);
        }
        g_string_free(id, TRUE);
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}
static void create_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    GtkWidget *dialog = gtk_dialog_new_with_buttons("Create theme",
        GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
        "Cancel", GTK_RESPONSE_CANCEL, "Create", GTK_RESPONSE_ACCEPT, NULL);
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Theme name");
    gtk_widget_set_margin_top(entry, 15);
    gtk_widget_set_margin_bottom(entry, 15);
    gtk_widget_set_margin_start(entry, 15);
    gtk_widget_set_margin_end(entry, 15);
    gtk_box_append(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), entry);
    g_object_set_data(G_OBJECT(dialog), "entry", entry);
    g_signal_connect(dialog, "response", G_CALLBACK(create_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}
static void delete_response(GtkDialog *dialog, int response, gpointer data) {
    CharterApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT && g_strcmp0(app->theme_name, "default") != 0) {
        char *path = theme_path(app, app->theme_name);
        GFile *file = g_file_new_for_path(path);
        g_file_delete(file, NULL, NULL);
        g_object_unref(file); g_free(path);
        theme_select(app, "default");
        refresh_themes(app);
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}
static void delete_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    if (g_strcmp0(app->theme_name, "default") == 0) return;
    GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(app->window),
        GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
        "Delete theme '%s'?", app->theme_name);
    gtk_dialog_add_buttons(GTK_DIALOG(dialog), "Cancel", GTK_RESPONSE_CANCEL,
                           "Delete", GTK_RESPONSE_ACCEPT, NULL);
    g_signal_connect(dialog, "response", G_CALLBACK(delete_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}
static void refresh_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    char *name = g_strdup(app->theme_name);
    theme_select(app, name);
    g_free(name);
    refresh_themes(app);
}
static void file_response(GtkNativeDialog *dialog, int response, gpointer data) {
    CharterApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GFile *file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
        if (file) {
            gboolean importing = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dialog), "import"));
            if (importing) {
                char *path = g_file_get_path(file);
                JsonParser *parser = json_parser_new();
                if (path && json_parser_load_from_file(parser, path, NULL) &&
                    JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser))) {
                    char *base = g_file_get_basename(file);
                    char *id = g_strndup(base, g_str_has_suffix(base, ".json")
                        ? strlen(base) - 5 : strlen(base));
                    for (char *p = id; *p; p++)
                        if (!g_ascii_isalnum(*p) && *p != '-' && *p != '_') *p = '_';
                    if (!*id || g_strcmp0(id, "default") == 0) {
                        g_free(id); id = g_strdup("imported_theme");
                    }
                    char *dest = theme_path(app, id);
                    GFile *target = g_file_new_for_path(dest);
                    if (g_file_copy(file, target, G_FILE_COPY_OVERWRITE, NULL,
                                    NULL, NULL, NULL)) {
                        theme_select(app, id);
                        refresh_themes(app);
                    }
                    g_object_unref(target);
                    g_free(dest); g_free(id); g_free(base);
                }
                g_object_unref(parser); g_free(path);
            } else if (g_strcmp0(app->theme_name, "default") != 0) {
                char *path = theme_path(app, app->theme_name);
                GFile *source = g_file_new_for_path(path);
                g_file_copy(source, file, G_FILE_COPY_OVERWRITE, NULL, NULL, NULL, NULL);
                g_object_unref(source); g_free(path);
            }
            g_object_unref(file);
        }
    }
    g_object_unref(dialog);
}
static void file_clicked(GtkButton *button, gpointer data) {
    CharterApp *app = data;
    gboolean importing = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "import"));
    if (!importing && g_strcmp0(app->theme_name, "default") == 0) return;
    GtkFileChooserNative *dialog = gtk_file_chooser_native_new(
        importing ? "Import theme" : "Export theme", GTK_WINDOW(app->window),
        importing ? GTK_FILE_CHOOSER_ACTION_OPEN : GTK_FILE_CHOOSER_ACTION_SAVE,
        importing ? "Import" : "Export", "Cancel");
    g_object_set_data(G_OBJECT(dialog), "import", GINT_TO_POINTER(importing));
    if (!importing) {
        char *name = g_strconcat(app->theme_name, ".json", NULL);
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), name);
        g_free(name);
    }
    g_signal_connect(dialog, "response", G_CALLBACK(file_response), app);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(dialog));
}
static GtkWidget *button(const char *text, GCallback callback, CharterApp *app) {
    GtkWidget *widget = gtk_button_new_with_label(text);
    g_signal_connect(widget, "clicked", callback, app);
    return widget;
}

static void download_setup_clicked(GtkButton *button, gpointer data) {
    (void)button;
    app_download_setup(data);
}

static void open_media_folder(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    char *uri = g_filename_to_uri(app->music_dir, NULL, NULL);
    if (uri) g_app_info_launch_default_for_uri(uri, NULL, NULL);
    g_free(uri);
}
static void sound_settings_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    const char *programs[] = {"gnome-control-center", "pavucontrol", "systemsettings"};
    const char *arguments[] = {"sound", NULL, "kcm_pulseaudio"};
    for (guint i = 0; i < G_N_ELEMENTS(programs); i++) {
        char *path = g_find_program_in_path(programs[i]);
        if (!path) continue;
        const char *argv[] = {path, arguments[i], NULL};
        GError *error = NULL;
        GSubprocess *process = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_NONE, &error);
        g_free(path);
        g_clear_error(&error);
        if (process) { g_object_unref(process); return; }
    }
    GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
        GTK_MESSAGE_INFO, GTK_BUTTONS_CLOSE,
        "Open your desktop's sound settings to choose Charter's audio output.");
    g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_window_present(GTK_WINDOW(dialog));
}
void app_build_settings(CharterApp *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(page, 28);
    gtk_widget_set_margin_end(page, 28);
    gtk_widget_set_margin_top(page, 22);
    gtk_widget_set_margin_bottom(page, 22);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), page);
    gtk_box_append(GTK_BOX(app->settings_page), scroll);
    GtkWidget *title = gtk_label_new("Settings");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_widget_add_css_class(title, "page-title");
    gtk_box_append(GTK_BOX(page), title);
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 14);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 14);
    gtk_box_append(GTK_BOX(page), grid);
    GtkWidget *themes = card("Themes", "Use the locked default, or create a theme and edit each color and font.");
    app->theme_list = gtk_combo_box_text_new();
    gtk_box_append(GTK_BOX(themes), app->theme_list);
    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *import = button("Import", G_CALLBACK(file_clicked), app);
    g_object_set_data(G_OBJECT(import), "import", GINT_TO_POINTER(TRUE));
    gtk_box_append(GTK_BOX(actions), import);
    app->theme_export = button("Export", G_CALLBACK(file_clicked), app);
    gtk_box_append(GTK_BOX(actions), app->theme_export);
    gtk_box_append(GTK_BOX(actions), button("Refresh", G_CALLBACK(refresh_clicked), app));
    gtk_box_append(GTK_BOX(themes), actions);
    GtkWidget *manage = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(manage), button("Create theme", G_CALLBACK(create_clicked), app));
    app->theme_delete = button("Delete", G_CALLBACK(delete_clicked), app);
    gtk_box_append(GTK_BOX(manage), app->theme_delete);
    gtk_box_append(GTK_BOX(themes), manage);
    app->theme_editor = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(app->theme_editor, "settings-card");
    gtk_grid_attach(GTK_GRID(grid), themes, 0, 0, 1, 1);
    gtk_box_append(GTK_BOX(page), app->theme_editor);
    refresh_themes(app);
    g_signal_connect(app->theme_list, "changed", G_CALLBACK(theme_changed), app);
    GtkWidget *library = card("Library", "Charter keeps imported media between restarts. Open its folder to see your files.");
    GtkWidget *folder = button("Open media folder", G_CALLBACK(open_media_folder), app);
    gtk_widget_set_halign(folder, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text(folder, app->music_dir);
    gtk_box_append(GTK_BOX(library), folder);
    gtk_grid_attach(GTK_GRID(grid), library, 0, 1, 1, 1);
    GtkWidget *audio = card("Audio output", "Choose where Charter plays audio using your desktop's sound settings.");
    GtkWidget *sound = button("Sound settings", G_CALLBACK(sound_settings_clicked), app);
    gtk_widget_set_halign(sound, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(audio), sound);
    gtk_grid_attach(GTK_GRID(grid), audio, 1, 0, 1, 1);
    GtkWidget *downloads = card("Downloads", "Set up download support once, or update it if a website changes.");
    app->settings_download_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app->settings_download_status), 0);
    gtk_label_set_wrap(GTK_LABEL(app->settings_download_status), TRUE);
    gtk_widget_add_css_class(app->settings_download_status, "card-note");
    gtk_box_append(GTK_BOX(downloads), app->settings_download_status);
    app->settings_download_setup = button("Set up downloads", G_CALLBACK(download_setup_clicked), app);
    gtk_widget_set_halign(app->settings_download_setup, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(downloads), app->settings_download_setup);
    gtk_grid_attach(GTK_GRID(grid), downloads, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), card("About Charter", "Version " CHARTER_LINUX_VERSION "  |  " CHARTER_LINUX_BUILD
        "\nVolume, repeat, and shuffle are saved automatically."), 0, 2, 2, 1);
    app_download_tools_refresh(app);
}
