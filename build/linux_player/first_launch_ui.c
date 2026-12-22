// GTK 3 front end for the optional compiler kit. The launcher owns the
// compiler and its lifetime. The progress reader exits on its parent's EOF.
#include <gtk/gtk.h>
#include <stdio.h>

static GtkWidget *window, *stage, *percentage, *bar, *background, *everything;
static int result = 2; // Cancel. Exit 3 requests the non-GTK fallback.

static const char light[] =
    "@define-color paper #d3ceb8; @define-color panel #d8d3bd; @define-color ink #3a372f;"
    "@define-color command #1e1c18; @define-color inverse #e4dfc8;";
static const char dark[] =
    "@define-color paper #191813; @define-color panel #201f19; @define-color ink #d9d3ba;"
    "@define-color command #d9d3ba; @define-color inverse #16150f;";
static const char style[] =
    "* {font-family: 'Segoe UI', 'Noto Sans', sans-serif; font-size: 14px; color: @ink;}"
    "window {background: @paper;}"
    "#header {border-bottom: 1px solid @ink; padding: 15px 30px;}"
    "#mark, #platform {font: 11px monospace; letter-spacing: 1.5px;}"
    "#platform {border: 1px solid @ink; padding: 8px 11px;}"
    "#brand {font-size: 20px; font-weight: bold; letter-spacing: 5px;}"
    "#main {padding: 20px 30px 28px;}"
    "#title {font-size: 28px; font-weight: bold; letter-spacing: 1px;}"
    "#sub {font-size: 15px; margin-top: 4px;}"
    "#section {margin: 21px 0 12px;}"
    "#section label, #action label {font-size: 13px; font-weight: bold; letter-spacing: 2px;}"
    "separator {background: @ink; min-height: 1px;}"
    "#panel {background: @panel; border: 2px solid @ink; padding: 16px;}"
    "button {background: @panel; border: 2px solid @ink; border-radius: 0;"
    " box-shadow: none; text-shadow: none; padding: 0; min-height: 0; min-width: 0;}"
    "button:checked, button#start {background: @command; border-color: @command;}"
    "button:checked label, button#start label {color: @inverse;}"
    "button:hover {box-shadow: inset 0 0 0 2px @ink;}"
    "button:checked:hover, button#start:hover {box-shadow: inset 0 0 0 2px @inverse;}"
    "button:focus {outline: 1px dashed currentColor; outline-offset: -6px;}"
    "button:checked:focus, button#start:focus {outline-color: @inverse;}"
    "#option {padding: 14px;}"
    "#option-title {font-size: 13px; font-weight: bold; letter-spacing: 0.6px;}"
    "#action {margin-top: 18px;}"
    "#action button {padding: 12px 22px;}"
    "#action #cancel {background: transparent;}"
    "#stage {font-size: 16px; font-weight: bold;}"
    "#percent {font: bold 24px monospace;}"
    "progressbar trough, progressbar progress {border-radius: 0; min-height: 16px; box-shadow: none;}"
    "progressbar trough {background: @panel; border: 2px solid @ink; padding: 3px;}"
    "progressbar progress {border: 0; background: @command;}";

static GtkWidget *add(GtkWidget *parent, GtkWidget *child, const char *name, gboolean expand) {
    if (name) gtk_widget_set_name(child, name);
    gtk_box_pack_start(GTK_BOX(parent), child, expand, TRUE, 0);
    return child;
}

static GtkWidget *box(GtkWidget *parent, const char *name, GtkOrientation orientation, int gap) {
    return add(parent, gtk_box_new(orientation, gap), name, FALSE);
}

static GtkWidget *label(GtkWidget *parent, const char *name, const char *text) {
    GtkWidget *w = add(parent, gtk_label_new(text), name, FALSE);
    gtk_label_set_xalign(GTK_LABEL(w), 0);
    return w;
}

static void spacer(GtkWidget *parent) {
    add(parent, gtk_label_new(NULL), NULL, TRUE);
}

static gboolean grid(GtkWidget *widget, cairo_t *cr, gpointer data) {
    GdkRGBA ink;
    gtk_style_context_get_color(gtk_widget_get_style_context(widget), GTK_STATE_FLAG_NORMAL, &ink);
    cairo_set_source_rgba(cr, ink.red, ink.green, ink.blue, .07);
    int w = gtk_widget_get_allocated_width(widget), h = gtk_widget_get_allocated_height(widget);
    for (int x = 0; x < w; x += 4) cairo_rectangle(cr, x, 0, 1, h);
    for (int y = 0; y < h; y += 4) cairo_rectangle(cr, 0, y, w, 1);
    cairo_fill(cr);
    return FALSE;
}

static gboolean corners(GtkWidget *widget, cairo_t *cr, gpointer panel) {
    GtkAllocation a;
    gtk_widget_get_allocation(panel, &a);
    int x, y;
    gtk_widget_translate_coordinates(panel, widget, 0, 0, &x, &y);
    GdkRGBA ink;
    gtk_style_context_get_color(gtk_widget_get_style_context(widget), GTK_STATE_FLAG_NORMAL, &ink);
    gdk_cairo_set_source_rgba(cr, &ink);
    for (int i = 0; i < 2; ++i) {
        cairo_save(cr);
        cairo_translate(cr, i ? x + a.width : x, i ? y + a.height : y);
        if (i) cairo_scale(cr, -1, -1);
        cairo_rectangle(cr, -5, -5, 15, 3);
        cairo_rectangle(cr, -5, -5, 3, 15);
        cairo_fill(cr);
        cairo_restore(cr);
    }
    return FALSE;
}

static void indicator(GtkToggleButton *button, gpointer dot) {
    gtk_label_set_text(dot, gtk_toggle_button_get_active(button) ? "◉" : "○");
}

static GtkWidget *option(GtkWidget *row, GtkWidget *group, const char *title, const char *detail) {
    GtkWidget *button = gtk_radio_button_new_from_widget(group ? GTK_RADIO_BUTTON(group) : NULL);
    gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(button), FALSE);
    add(row, button, NULL, TRUE);
    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 9);
    gtk_widget_set_name(body, "option");
    gtk_container_add(GTK_CONTAINER(button), body);
    GtkWidget *heading = box(body, NULL, GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *dot = label(heading, NULL, "");
    indicator(GTK_TOGGLE_BUTTON(button), dot);
    g_signal_connect(button, "toggled", G_CALLBACK(indicator), dot);
    label(heading, "option-title", title);
    GtkWidget *desc = label(body, NULL, detail);
    gtk_label_set_line_wrap(GTK_LABEL(desc), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(desc), 30);
    atk_object_set_name(gtk_widget_get_accessible(button), title);
    atk_object_set_description(gtk_widget_get_accessible(button), detail);
    return button;
}

static void start(void) {
    result = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(background)) ? 10 : 11;
    gtk_main_quit();
}

static gboolean key(GtkWidget *w, GdkEventKey *event, gpointer data) {
    if (event->keyval == GDK_KEY_Escape) gtk_main_quit();
    else if (GTK_IS_RADIO_BUTTON(gtk_window_get_focus(GTK_WINDOW(w))) &&
             (event->keyval == GDK_KEY_Left || event->keyval == GDK_KEY_Right ||
              event->keyval == GDK_KEY_Up || event->keyval == GDK_KEY_Down)) {
        GtkWidget *next = gtk_window_get_focus(GTK_WINDOW(w)) == background ? everything : background;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(next), TRUE);
        gtk_widget_grab_focus(next);
    }
    else if ((event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) &&
             GTK_IS_RADIO_BUTTON(gtk_window_get_focus(GTK_WINDOW(w)))) start();
    else return FALSE;
    return TRUE;
}

static gboolean read_progress(GIOChannel *input, GIOCondition condition, gpointer data) {
    char *line = NULL;
    GIOStatus status = g_io_channel_read_line(input, &line, NULL, NULL, NULL);
    if (status == G_IO_STATUS_AGAIN) return G_SOURCE_CONTINUE;
    if (status != G_IO_STATUS_NORMAL) {
        gtk_main_quit();
        return G_SOURCE_REMOVE;
    }
    char *text;
    long n = strtol(line, &text, 10);
    if (text != line && *text == ' ' && n >= 0 && n <= 100) {
        char number[8];
        snprintf(number, sizeof number, "%ld%%", n);
        gtk_label_set_text(GTK_LABEL(stage), g_strchomp(text + 1));
        gtk_label_set_text(GTK_LABEL(percentage), number);
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), n / 100.);
    }
    g_free(line);
    return G_SOURCE_CONTINUE;
}

int main(int argc, char **argv) {
    gboolean choose = argc == 2 && !strcmp(argv[1], "choice");
    if (!choose && (argc != 2 || strcmp(argv[1], "progress"))) return 3;
    if (!gtk_init_check(NULL, NULL)) return 3;
    gboolean night;
    char *theme;
    g_object_get(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", &night,
                 "gtk-theme-name", &theme, NULL);
    night |= theme && (strstr(theme, "dark") || strstr(theme, "Dark"));
    g_free(theme);
    GtkCssProvider *css = gtk_css_provider_new();
    char *rules = g_strconcat(night ? dark : light, style, NULL);
    gtk_css_provider_load_from_data(css, rules, -1, NULL);
    g_free(rules);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), choose ? "First launch" : "Preparing NieR Re[in]carnation");
    gtk_window_set_position(GTK_WINDOW(window), GTK_WIN_POS_CENTER);
    gtk_window_set_resizable(GTK_WINDOW(window), FALSE);
    gtk_window_set_default_size(GTK_WINDOW(window), 700, -1);
    gtk_window_set_deletable(GTK_WINDOW(window), choose);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(window), page);
    g_signal_connect(page, "draw", G_CALLBACK(grid), NULL);
    GtkWidget *head = box(page, "header", GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *brand = box(head, NULL, GTK_ORIENTATION_VERTICAL, 2);
    label(brand, "mark", "LUNAR TEAR // BUILD TERMINAL");
    label(brand, "brand", "BUNKER");
    spacer(head);
    gtk_widget_set_valign(label(head, "platform", "LINUX / X86-64"), GTK_ALIGN_CENTER);
    GtkWidget *body = box(page, "main", GTK_ORIENTATION_VERTICAL, 0);
    label(body, "title", "NieR Re[in]carnation");
    label(body, "sub", choose ? "Choose how to compile the game on first launch."
                               : "Preparing game files on this PC. You can minimize this window.");
    GtkWidget *section = box(body, "section", GTK_ORIENTATION_HORIZONTAL, 12);
    label(section, NULL, choose ? "[  01  COMPILATION" : "[  02  BUILD PROGRESS");
    gtk_widget_set_valign(add(section, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), NULL, TRUE),
                          GTK_ALIGN_CENTER);
    label(section, NULL, "]");
    GtkWidget *panel = box(body, "panel", GTK_ORIENTATION_VERTICAL, 12);
    g_signal_connect_after(page, "draw", G_CALLBACK(corners), panel);
    if (choose) {
        GtkWidget *row = box(panel, NULL, GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
        background = option(row, NULL, "COMPILE IN BACKGROUND",
            "Start sooner. Work resumes next time you play. New areas may pause while they load.");
        everything = option(row, background, "COMPILE EVERYTHING FIRST",
            "Setup can take tens of minutes. No background compilation runs while you play.");
        GtkWidget *actions = box(body, "action", GTK_ORIENTATION_HORIZONTAL, 12);
        GtkWidget *cancel = add(actions, gtk_button_new_with_label("CANCEL"), "cancel", FALSE);
        GtkWidget *go = add(actions, gtk_button_new_with_label("START COMPILATION  ▶"), "start", TRUE);
        g_signal_connect(cancel, "clicked", G_CALLBACK(gtk_main_quit), NULL);
        g_signal_connect(go, "clicked", G_CALLBACK(start), NULL);
        g_signal_connect(window, "key-press-event", G_CALLBACK(key), NULL);
        gtk_widget_grab_focus(background);
    } else {
        GtkWidget *row = box(panel, NULL, GTK_ORIENTATION_HORIZONTAL, 10);
        stage = label(row, "stage", "Preparing game files");
        spacer(row);
        percentage = label(row, "percent", "0%");
        bar = add(panel, gtk_progress_bar_new(), NULL, FALSE);
        GIOChannel *input = g_io_channel_unix_new(0);
        g_io_channel_set_flags(input, G_IO_FLAG_NONBLOCK, NULL);
        g_io_add_watch(input, G_IO_IN | G_IO_HUP | G_IO_ERR, read_progress, NULL);
        g_io_channel_unref(input);
        result = 0;
    }
    gtk_widget_show_all(window);
    gtk_main();
    return result;
}
