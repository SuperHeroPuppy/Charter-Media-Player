#include "charter.h"
#include "layout.h"

/* Raster controls keep their logical size even when their button is taller.
   Retain the source resolution so fractional/HiDPI scaling happens only once. */
typedef struct {
    GtkWidget parent;
    GdkTexture *texture, *fallback;
    int width, height, fallback_size;
    int glyph;
    gboolean tinted;
} CharterImage;
typedef GtkWidgetClass CharterImageClass;
G_DEFINE_TYPE(CharterImage, charter_image, GTK_TYPE_WIDGET)

static void image_measure(GtkWidget *widget, GtkOrientation orientation, int for_size,
                          int *min, int *natural, int *min_baseline, int *nat_baseline) {
    (void)for_size;
    CharterImage *image = (CharterImage *)widget;
    *min = *natural = orientation == GTK_ORIENTATION_HORIZONTAL ? image->width : image->height;
    *min_baseline = *nat_baseline = -1;
}

static void image_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
    CharterImage *image = (CharterImage *)widget;
    int width = gtk_widget_get_width(widget), height = gtk_widget_get_height(widget);
    GtkStyleContext *style = gtk_widget_get_style_context(widget);
    gtk_snapshot_render_background(snapshot, style, 0, 0, width, height);
    if (image->glyph) {
        GdkRGBA color;
        gtk_style_context_get_color(style, &color);
        cairo_t *cr = gtk_snapshot_append_cairo(snapshot, &GRAPHENE_RECT_INIT(0, 0, width, height));
        cairo_set_source_rgba(cr, color.red, color.green, color.blue, color.alpha);
        cairo_translate(cr, width / 2.0, height / 2.0);
        if (image->glyph == 2) {
            cairo_rectangle(cr, -6, -7, 4, 14);
            cairo_rectangle(cr, 2, -7, 4, 14);
        } else if (image->glyph == 1) {
            cairo_move_to(cr, -4, -7); cairo_line_to(cr, 7, 0); cairo_line_to(cr, -4, 7);
            cairo_close_path(cr);
        } else {
            if (image->glyph == 3) cairo_scale(cr, -1, 1);
            cairo_rectangle(cr, 4, -7, 3, 14);
            cairo_move_to(cr, -7, -7); cairo_line_to(cr, -7, 7); cairo_line_to(cr, 3, 0);
            cairo_close_path(cr);
        }
        cairo_fill(cr);
        cairo_destroy(cr);
        return;
    }
    GdkTexture *texture = image->texture ? image->texture : image->fallback;
    if (!texture) return;
    gboolean tinted = image->tinted || !image->texture;
    if (tinted) {
        GdkRGBA color;
        gtk_style_context_get_color(style, &color);
        graphene_matrix_t matrix;
        graphene_matrix_init_from_float(&matrix, (float[16]){
            0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,1});
        graphene_vec4_t offset;
        graphene_vec4_init(&offset, color.red, color.green, color.blue, 0);
        gtk_snapshot_push_color_matrix(snapshot, &matrix, &offset);
    }
    CharterRect r = charter_image_fit(width, height, gdk_texture_get_width(texture),
        gdk_texture_get_height(texture), image->texture && !image->tinted ? 0 : image->fallback_size);
    gtk_snapshot_append_texture(snapshot, texture, &GRAPHENE_RECT_INIT(r.x, r.y, r.width, r.height));
    if (tinted) gtk_snapshot_pop(snapshot);
    gtk_snapshot_render_frame(snapshot, style, 0, 0, width, height);
}

static void image_dispose(GObject *object) {
    CharterImage *image = (CharterImage *)object;
    g_clear_object(&image->texture);
    g_clear_object(&image->fallback);
    G_OBJECT_CLASS(charter_image_parent_class)->dispose(object);
}
static void charter_image_class_init(CharterImageClass *klass) {
    klass->measure = image_measure;
    klass->snapshot = image_snapshot;
    G_OBJECT_CLASS(klass)->dispose = image_dispose;
    gtk_widget_class_set_css_name(klass, "charterimage");
    gtk_widget_class_set_accessible_role(klass, GTK_ACCESSIBLE_ROLE_PRESENTATION);
}
static void charter_image_init(CharterImage *image) {
    gtk_widget_set_can_target(GTK_WIDGET(image), FALSE);
    gtk_widget_set_overflow(GTK_WIDGET(image), GTK_OVERFLOW_HIDDEN);
}

GtkWidget *app_icon_widget(CharterApp *app, const char *name, int size) {
    CharterImage *image = g_object_new(charter_image_get_type(), NULL);
    image->width = image->height = image->fallback_size = size;
    /* Branding is full-color; control assets use the current theme text color. */
    image->tinted = !g_str_equal(name, "charter.png");
    app_icon_set(app, GTK_WIDGET(image), name);
    gtk_widget_set_halign(GTK_WIDGET(image), GTK_ALIGN_CENTER);
    gtk_widget_set_valign(GTK_WIDGET(image), GTK_ALIGN_CENTER);
    return GTK_WIDGET(image);
}
void app_icon_set(CharterApp *app, GtkWidget *widget, const char *name) {
    CharterImage *image = (CharterImage *)widget;
    image->glyph = g_str_equal(name, "play") ? 1 : g_str_equal(name, "pause") ? 2 :
        g_str_equal(name, "previous") ? 3 : g_str_equal(name, "next") ? 4 : 0;
    GdkTexture *texture = image->glyph ? NULL : app_load_icon(app, name, 256);
    g_set_object(&image->texture, texture);
    gtk_widget_queue_draw(widget);
}
GtkWidget *app_artwork_widget(CharterApp *app, int width, int height, int placeholder_size) {
    CharterImage *image = g_object_new(charter_image_get_type(), NULL);
    image->width = width; image->height = height;
    image->fallback_size = placeholder_size;
    GdkTexture *texture = app_load_icon(app, "musical.png", 256);
    if (texture) image->fallback = g_object_ref(texture);
    gtk_widget_add_css_class(GTK_WIDGET(image), "cover-placeholder");
    gtk_widget_set_valign(GTK_WIDGET(image), GTK_ALIGN_CENTER);
    return GTK_WIDGET(image);
}
void app_artwork_set(GtkWidget *widget, GdkTexture *texture) {
    CharterImage *image = (CharterImage *)widget;
    if (image->texture == texture) return;
    g_set_object(&image->texture, texture);
    gtk_widget_queue_draw(widget);
}
void app_artwork_placeholder(CharterApp *app, GtkWidget *widget, gboolean video) {
    CharterImage *image = (CharterImage *)widget;
    GdkTexture *texture = app_load_icon(app, video ? "youtube.png" : "musical.png", 256);
    if (image->fallback == texture) return;
    g_set_object(&image->fallback, texture);
    gtk_widget_queue_draw(widget);
}
void app_button_text(CharterApp *app, GtkWidget *button, const char *icon, const char *text) {
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(content), app_icon_widget(app, icon, 17));
    GtkWidget *caption = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(caption), 0);
    gtk_box_append(GTK_BOX(content), caption);
    gtk_button_set_child(GTK_BUTTON(button), content);
}

typedef struct { GtkWidget parent; GtkWidget *parts[PLAYER_PARTS]; } CharterPlayerBar;
typedef GtkWidgetClass CharterPlayerBarClass;
G_DEFINE_TYPE(CharterPlayerBar, charter_player_bar, GTK_TYPE_WIDGET)

static void player_measure(GtkWidget *widget, GtkOrientation orientation, int for_size,
                           int *min, int *natural, int *min_base, int *nat_base) {
    CharterPlayerBar *bar = (CharterPlayerBar *)widget;
    for (int i = 0; i < PLAYER_PARTS; i++) {
        int child_min, child_natural;
        gtk_widget_measure(bar->parts[i], orientation, for_size,
            &child_min, &child_natural, NULL, NULL);
    }
    *min = orientation == GTK_ORIENTATION_HORIZONTAL ? 860 : 104;
    *natural = orientation == GTK_ORIENTATION_HORIZONTAL ? 1380 : 104;
    *min_base = *nat_base = -1;
}
static void player_allocate(GtkWidget *widget, int width, int height, int baseline) {
    (void)baseline;
    CharterPlayerBar *bar = (CharterPlayerBar *)widget;
    CharterRect rects[PLAYER_PARTS];
    charter_player_layout(width, height, rects);
    for (int i = 0; i < PLAYER_PARTS; i++) {
        GtkWidget *child = bar->parts[i];
        CharterRect r = rects[i];
        gtk_widget_set_child_visible(child, r.width > 0);
        if (r.width <= 0) continue;
        GskTransform *transform = gsk_transform_translate(NULL, &GRAPHENE_POINT_INIT(r.x, r.y));
        gtk_widget_allocate(child, r.width, r.height, -1, transform);
    }
}
static void player_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
    CharterPlayerBar *bar = (CharterPlayerBar *)widget;
    GtkStyleContext *style = gtk_widget_get_style_context(widget);
    gtk_snapshot_render_background(snapshot, style, 0, 0,
        gtk_widget_get_width(widget), gtk_widget_get_height(widget));
    gtk_snapshot_render_frame(snapshot, style, 0, 0,
        gtk_widget_get_width(widget), gtk_widget_get_height(widget));
    for (int i = 0; i < PLAYER_PARTS; i++)
        if (gtk_widget_get_child_visible(bar->parts[i]))
            gtk_widget_snapshot_child(widget, bar->parts[i], snapshot);
}
static void player_dispose(GObject *object) {
    CharterPlayerBar *bar = (CharterPlayerBar *)object;
    for (int i = 0; i < PLAYER_PARTS; i++) {
        if (bar->parts[i]) gtk_widget_unparent(bar->parts[i]);
        bar->parts[i] = NULL;
    }
    G_OBJECT_CLASS(charter_player_bar_parent_class)->dispose(object);
}
static void charter_player_bar_class_init(CharterPlayerBarClass *klass) {
    klass->measure = player_measure;
    klass->size_allocate = player_allocate;
    klass->snapshot = player_snapshot;
    G_OBJECT_CLASS(klass)->dispose = player_dispose;
    gtk_widget_class_set_css_name(klass, "charterplayer");
}
static void charter_player_bar_init(CharterPlayerBar *bar) {
    gtk_widget_add_css_class(GTK_WIDGET(bar), "player-bar");
}
GtkWidget *app_player_bar_widget(GtkWidget **parts) {
    CharterPlayerBar *bar = g_object_new(charter_player_bar_get_type(), NULL);
    for (int i = 0; i < PLAYER_PARTS; i++) {
        bar->parts[i] = parts[i];
        gtk_widget_set_parent(parts[i], GTK_WIDGET(bar));
    }
    return GTK_WIDGET(bar);
}

typedef struct {
    GtkWidget parent;
    CharterApp *app;
    GtkWidget *parts[4];
    gboolean header;
} CharterTableRow;
typedef GtkWidgetClass CharterTableRowClass;
G_DEFINE_TYPE(CharterTableRow, charter_table_row, GTK_TYPE_WIDGET)

static void table_measure(GtkWidget *widget, GtkOrientation orientation, int for_size,
                          int *min, int *natural, int *min_base, int *nat_base) {
    CharterTableRow *row = (CharterTableRow *)widget;
    for (int i = 0; i < 4; i++) {
        int child_min, child_natural;
        gtk_widget_measure(row->parts[i], orientation, for_size,
            &child_min, &child_natural, NULL, NULL);
    }
    *min = orientation == GTK_ORIENTATION_HORIZONTAL ? 640 : row->header ? 24 : 56;
    *natural = orientation == GTK_ORIENTATION_HORIZONTAL ? 1100 : *min;
    *min_base = *nat_base = -1;
}
static void table_allocate(GtkWidget *widget, int width, int height, int baseline) {
    (void)baseline;
    CharterTableRow *row = (CharterTableRow *)widget;
    CharterRect rects[4];
    charter_library_layout(width, height, row->header, row->app->page == PAGE_PLAYLIST, rects);
    for (int i = 0; i < 4; i++) {
        CharterRect r = rects[i];
        gtk_widget_allocate(row->parts[i], r.width, r.height, -1,
            gsk_transform_translate(NULL, &GRAPHENE_POINT_INIT(r.x, r.y)));
    }
}
static void table_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
    CharterTableRow *row = (CharterTableRow *)widget;
    GtkStyleContext *style = gtk_widget_get_style_context(widget);
    gtk_snapshot_render_background(snapshot, style, 0, 0,
        gtk_widget_get_width(widget), gtk_widget_get_height(widget));
    for (int i = 0; i < 4; i++) gtk_widget_snapshot_child(widget, row->parts[i], snapshot);
}
static void table_dispose(GObject *object) {
    CharterTableRow *row = (CharterTableRow *)object;
    for (int i = 0; i < 4; i++) {
        if (row->parts[i]) gtk_widget_unparent(row->parts[i]);
        row->parts[i] = NULL;
    }
    G_OBJECT_CLASS(charter_table_row_parent_class)->dispose(object);
}
static void charter_table_row_class_init(CharterTableRowClass *klass) {
    klass->measure = table_measure;
    klass->size_allocate = table_allocate;
    klass->snapshot = table_snapshot;
    G_OBJECT_CLASS(klass)->dispose = table_dispose;
    gtk_widget_class_set_css_name(klass, "charterrow");
}
static void charter_table_row_init(CharterTableRow *row) {
    gtk_widget_set_overflow(GTK_WIDGET(row), GTK_OVERFLOW_HIDDEN);
}
GtkWidget *app_table_row_widget(CharterApp *app, GtkWidget **parts, gboolean header) {
    CharterTableRow *row = g_object_new(charter_table_row_get_type(), NULL);
    row->app = app; row->header = header;
    for (int i = 0; i < 4; i++) {
        row->parts[i] = parts[i];
        gtk_widget_set_parent(parts[i], GTK_WIDGET(row));
    }
    gtk_widget_add_css_class(GTK_WIDGET(row), header ? "list-header" : "media-row");
    return GTK_WIDGET(row);
}
