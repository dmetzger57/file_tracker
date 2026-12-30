// Copyright (c) 2026 Dennis Metzger
// SPDX-License-Identifier: MIT
//
// Takes the screenshots in docs/screenshots from the real app. Built and run by take_screenshots.sh.
//
// It includes file_tracker_unified.c, opens the app's window, drives its widgets and renders the window
// off screen to PNG files. The scans and results are real; the drives, their files and their free space
// are made up. The window buttons are drawn on, because macOS draws the real ones outside GTK.

#include <pwd.h>
#include <string.h>
#include <unistd.h>
#include <sys/param.h>
#include <sys/mount.h>
static struct passwd *demo_pw(uid_t u) { static struct passwd p; (void)u; p.pw_name = "demo"; return &p; }
static int demo_host(char *b, size_t n) { strncpy(b, "demo-mac", n); return 0; }
// Sample images report the Mac's own free space: show each drive's made-up size instead
static const struct { const char *name; long long gb, free_gb; } sizes[] = {
    {"Photo Archive", 4000, 1210}, {"Photo Archive Backup", 4000, 1214}, {"Home Videos - Copy 1", 2000, 388},
    {"Home Videos - Copy 2", 2000, 388}, {"Music Library", 1000, 642}, {"Travel Laptop Backup", 1000, 517},
};
static int demo_statfs(const char *path, struct statfs *s) {
    int rc = (statfs)(path, s);
    for (size_t i = 0; rc == 0 && i < sizeof(sizes) / sizeof(sizes[0]); i++)
        if (strcmp(path, "/Volumes/") > 0 && strcmp(path + strlen("/Volumes/"), sizes[i].name) == 0) {
            s->f_blocks = sizes[i].gb * 1000000000LL / s->f_bsize;
            s->f_bavail = s->f_bfree = sizes[i].free_gb * 1000000000LL / s->f_bsize;
        }
    return rc;
}
#define getpwuid demo_pw
#define gethostname demo_host
#define statfs(path, s) demo_statfs(path, s)
#define main app_main
#include "file_tracker_unified.c"
#undef main

#define CORRUPT_FILE "IMG_1183.jpg"
#define SCALE 2
#define MARGIN 36

static AppWindow *w;

static void pump(int ms) {
    gint64 start = g_get_monotonic_time();
    while (g_get_monotonic_time() - start < ms * 1000) {
        while (g_main_context_iteration(NULL, FALSE));
        g_usleep(2000);
    }
}

static void dot(GtkSnapshot *s, double x, const char *color) {
    GskRoundedRect r;
    GdkRGBA c;
    gdk_rgba_parse(&c, color);
    gsk_rounded_rect_init_from_rect(&r, &GRAPHENE_RECT_INIT(x - 7, 19, 14, 14), 7);
    gtk_snapshot_push_rounded_clip(s, &r);
    gtk_snapshot_append_color(s, &c, &GRAPHENE_RECT_INIT(x - 7, 19, 14, 14));
    gtk_snapshot_pop(s);
}

static void shot(const char *name) {
    pump(500);
    GdkPaintable *window = gtk_widget_paintable_new(w->window);
    pump(150);
    int width = gdk_paintable_get_intrinsic_width(window), height = gdk_paintable_get_intrinsic_height(window);
    GtkSnapshot *s = gtk_snapshot_new();
    gtk_snapshot_scale(s, SCALE, SCALE);
    gtk_snapshot_translate(s, &GRAPHENE_POINT_INIT(MARGIN, MARGIN - 8));
    GskRoundedRect frame;
    gsk_rounded_rect_init_from_rect(&frame, &GRAPHENE_RECT_INIT(0, 0, width, height), 10);
    GdkRGBA shadow = {0, 0, 0, .35}, edge = {.4, .4, .42, 1};
    gtk_snapshot_append_outset_shadow(s, &frame, &shadow, 0, 6, 0, 20);
    gtk_snapshot_push_rounded_clip(s, &frame);
    gdk_paintable_snapshot(window, s, width, height);
    dot(s, 25, "#ff5f57"); dot(s, 48, "#febc2e"); dot(s, 71, "#28c840");
    gtk_snapshot_pop(s);
    gtk_snapshot_append_border(s, &frame, (float[]){.5, .5, .5, .5}, (GdkRGBA[]){edge, edge, edge, edge});
    GdkTexture *texture = gsk_renderer_render_texture(gtk_native_get_renderer(GTK_NATIVE(w->window)),
        gtk_snapshot_free_to_node(s), &GRAPHENE_RECT_INIT(0, 0, (width + 2 * MARGIN) * SCALE, (height + 2 * MARGIN) * SCALE));
    char *path = g_strdup_printf("%s/%s.png", g_getenv("OUT"), name);
    if (!gdk_texture_save_to_png(texture, path)) g_error("cannot save %s", path);
    g_print("%s %dx%d\n", name, width, height);
    g_free(path);
}

static GtkWidget *find(GtkWidget *root, const char *text) {
    const char *label = GTK_IS_LABEL(root) ? gtk_label_get_text(GTK_LABEL(root))
                      : GTK_IS_BUTTON(root) ? gtk_button_get_label(GTK_BUTTON(root)) : NULL;
    if (label && strcmp(label, text) == 0 && gtk_widget_get_mapped(root)) return root;
    for (GtkWidget *c = gtk_widget_get_first_child(root); c; c = gtk_widget_get_next_sibling(c)) {
        GtkWidget *found = find(c, text);
        if (found) return found;
    }
    return NULL;
}
static GtkWidget *need(GtkWidget *root, const char *text) {
    GtkWidget *found = find(root, text);
    if (!found) g_error("not found: %s", text);
    return found;
}
static GtkListBoxRow *list_row(GtkWidget *list, const char *text) {
    return GTK_LIST_BOX_ROW(gtk_widget_get_ancestor(need(list, text), GTK_TYPE_LIST_BOX_ROW));
}
static void page(const char *id) { app_window_show_page(w, id); pump(300); }

// Selects (and scrolls to) the first row whose column col contains text, opening folders on the way
static gboolean select_in(GtkWidget *tree, int col, const char *text, GtkTreeIter *parent) {
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(tree));
    GtkTreeIter i;
    for (gboolean ok = gtk_tree_model_iter_children(model, &i, parent); ok; ok = gtk_tree_model_iter_next(model, &i)) {
        char *value = NULL;
        gtk_tree_model_get(model, &i, col, &value, -1);
        gboolean match = value && strstr(value, text);
        g_free(value);
        if (!match) continue;
        gtk_tree_selection_select_iter(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), &i);
        return TRUE;
    }
    return FALSE;
}
static void open_folder(GtkTreeIter *parent, const char *name, GtkTreeIter *out) {
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(w->treeview_tree));
    for (gboolean ok = gtk_tree_model_iter_children(model, out, parent); ok; ok = gtk_tree_model_iter_next(model, out)) {
        char *value = NULL;
        gtk_tree_model_get(model, out, TV_COL_NAME, &value, -1);
        gboolean match = g_strcmp0(value, name) == 0;
        g_free(value);
        if (!match) continue;
        GtkTreePath *path = gtk_tree_model_get_path(model, out);
        gtk_tree_view_expand_row(GTK_TREE_VIEW(w->treeview_tree), path, FALSE);
        gtk_tree_path_free(path);
        pump(200);
        return;
    }
    g_error("no folder %s", name);
}

int main(void) {
    setlocale(LC_NUMERIC, "");
    snprintf(db_dir_path, sizeof(db_dir_path), "%s/db/FileTracker", g_getenv("HOME"));
    load_ignore_list();
    GtkApplication *app = gtk_application_new("com.filetracker.screenshots", G_APPLICATION_NON_UNIQUE);
    the_app = app;
    g_signal_connect(app, "startup", G_CALLBACK(startup), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    g_application_register(G_APPLICATION(app), NULL, NULL);
    g_application_activate(G_APPLICATION(app));
    w = app_windows->data;
    pump(1000);

    // File Scanner: a full check of the damaged drive. Only the sample drives are listed
    page("scanner");
    for (GtkWidget *row = gtk_widget_get_first_child(w->scanner_volumes_list), *next; row; row = next) {
        next = gtk_widget_get_next_sibling(row);
        const char *path = g_object_get_data(G_OBJECT(gtk_list_box_row_get_child(GTK_LIST_BOX_ROW(row))), "volume_path");
        gboolean sample = FALSE;
        for (size_t i = 0; i < G_N_ELEMENTS(sizes); i++) sample |= strcmp(path + strlen("/Volumes/"), sizes[i].name) == 0;
        if (!sample) gtk_list_box_remove(GTK_LIST_BOX(w->scanner_volumes_list), row);
    }
    GtkListBoxRow *volume = list_row(w->scanner_volumes_list, "Photo Archive");
    gtk_list_box_select_row(GTK_LIST_BOX(w->scanner_volumes_list), volume);
    g_signal_emit_by_name(w->scanner_volumes_list, "row-activated", volume);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_note_text)), "Quarterly full check", -1);
    g_signal_emit_by_name(w->scanner_start_button, "clicked");
    do pump(200); while (w->current_scanner_scan);
    shot("file-scanner");
    refresh_all_database_combos(w);

    // TreeView: the corrupt file selected
    page("treeview");
    gtk_paned_set_position(GTK_PANED(w->treeview_drives_paned), 215);
    gtk_list_box_unselect_all(GTK_LIST_BOX(w->treeview_drive_list));
    gtk_list_box_select_row(GTK_LIST_BOX(w->treeview_drive_list), list_row(w->treeview_drive_list, "Photo Archive"));
    pump(400);
    GtkTreeIter year, album;
    open_folder(NULL, "2024", &year);
    open_folder(&year, "Iceland", &album);
    if (!select_in(w->treeview_tree, TV_COL_NAME, CORRUPT_FILE, &album)) g_error("no corrupt file");
    shot("treeview");
    if (gtk_paned_get_position(GTK_PANED(w->treeview_drives_paned)) != 215) g_error("the drive column was squeezed");
    app_window_set_sidebar_collapsed(w, TRUE);
    shot("treeview-collapsed-sidebar");
    app_window_set_sidebar_collapsed(w, FALSE);

    page("summary");
    summary_refresh_databases(w);
    for (int i = 0; i < 10; i++) {
        gtk_combo_box_set_active(GTK_COMBO_BOX(w->summary_db_combo), i);
        char *name = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(w->summary_db_combo));
        gboolean match = g_strcmp0(name, "Photo Archive.db") == 0;
        g_free(name);
        if (match) break;
    }
    pump(300);
    gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->summary_tree)), gtk_tree_path_new_first());
    shot("summary");

    page("logs");
    gtk_paned_set_position(GTK_PANED(w->logs_drives_paned), 215);
    gtk_list_box_unselect_all(GTK_LIST_BOX(w->logs_drive_list));
    gtk_list_box_select_row(GTK_LIST_BOX(w->logs_drive_list), list_row(w->logs_drive_list, "Photo Archive"));
    pump(400);
    GtkListBoxRow *run = gtk_list_box_get_row_at_index(GTK_LIST_BOX(w->logs_runs_list), 0);
    gtk_list_box_select_row(GTK_LIST_BOX(w->logs_runs_list), run);
    g_signal_emit_by_name(w->logs_runs_list, "row-activated", run);
    shot("logs");

    page("drives");
    g_signal_emit_by_name(need(w->window, "Refresh"), "clicked");
    pump(300);
    if (!select_in(w->drives_tree, 1, "Photo Archive", NULL)) g_error("no drive");
    shot("drives");

    page("locator");
    gtk_editable_set_text(GTK_EDITABLE(w->locator_search_entry), CORRUPT_FILE);
    g_signal_emit_by_name(need(w->window, "Search"), "clicked");
    shot("file-locator");

    page("dupes");
    gtk_editable_set_text(GTK_EDITABLE(w->dupe_search_entry), "IMG_118*.jpg");
    g_signal_emit_by_name(need(w->window, "Find Duplicates"), "clicked");
    shot("dupefinder");

    page("about");
    shot("about");
    return 0;
}
