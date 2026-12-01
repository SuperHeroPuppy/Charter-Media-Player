#include "charter.h"

/* CSS parsing needs no GTK initialization, display, or application window. */
static void parsing_error(GtkCssProvider *provider, GtkCssSection *section,
                          const GError *error, gpointer data) {
    (void)provider; (void)section;
    guint *errors = data;
    (*errors)++;
    g_printerr("Stylesheet: %s\n", error->message);
}
int main(void) {
    CharterApp app = {0};
    app.theme_font = "Sans";
    guint errors = 0;
    GtkCssProvider *provider = gtk_css_provider_new();
    g_signal_connect(provider, "parsing-error", G_CALLBACK(parsing_error), &errors);
    for (guint pass = 0; pass < 2; pass++) {
        for (guint i = 0; i < G_N_ELEMENTS(app.theme_colors); i++)
            app.theme_colors[i] = pass ? "rgb(240,240,240)" : "#202020";
        char *css = app_theme_stylesheet(&app);
        gtk_css_provider_load_from_string(provider, css);
        g_free(css);
    }
    g_object_unref(provider);
    g_assert_cmpuint(errors, ==, 0);
    g_print("Passed: complete default/custom-color stylesheets parse without errors or a display.\n");
    return 0;
}
