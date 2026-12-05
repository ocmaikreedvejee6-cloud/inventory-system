#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "db.h"

#define DB_FILE  "inventory.db"
#define CSS_FILE "style.css"
#define CSV_FILE "inventory_export.csv"

static GtkWidget *main_window;
static GtkWidget *list_box, *search_entry;
static GtkWidget *e_id, *e_name, *e_qty, *e_price;
static GtkWidget *e_amount, *e_reason;
static GtkWidget *status_label, *total_label;

/* ---------- helpers ---------- */

static void add_class(GtkWidget *w, const char *cls) {
    gtk_style_context_add_class(gtk_widget_get_style_context(w), cls);
}

static void set_status(const char *msg, gboolean is_error) {
    GtkStyleContext *ctx = gtk_widget_get_style_context(status_label);
    gtk_label_set_text(GTK_LABEL(status_label), msg);
    if (is_error) gtk_style_context_add_class(ctx, "error");
    else          gtk_style_context_remove_class(ctx, "error");
}

static GtkWidget *make_cell(const char *text, int width_chars, float xalign) {
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_width_chars(GTK_LABEL(l), width_chars);
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    return l;
}

/* Reads the ID box. Returns TRUE and sets *id when it holds a valid ID. */
static gboolean form_id(int *id) {
    const char *s = gtk_entry_get_text(GTK_ENTRY(e_id));
    char *end;
    long v = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v <= 0) return FALSE;
    *id = (int)v;
    return TRUE;
}

/* Validate the form. Returns TRUE and fills *it when everything is valid. */
static gboolean read_form(struct Item *it) {
    const char *sid = gtk_entry_get_text(GTK_ENTRY(e_id));
    const char *sname = gtk_entry_get_text(GTK_ENTRY(e_name));
    const char *sqty = gtk_entry_get_text(GTK_ENTRY(e_qty));
    const char *sprice = gtk_entry_get_text(GTK_ENTRY(e_price));
    char *end;

    it->id = (int)strtol(sid, &end, 10);
    if (*sid == '\0' || *end != '\0' || it->id <= 0) {
        set_status("ID must be a positive whole number.", TRUE);
        return FALSE;
    }

    snprintf(it->name, sizeof it->name, "%s", sname);
    g_strstrip(it->name);
    if (it->name[0] == '\0') {
        set_status("Name cannot be empty.", TRUE);
        return FALSE;
    }

    it->quantity = (int)strtol(sqty, &end, 10);
    if (*sqty == '\0' || *end != '\0' || it->quantity < 0) {
        set_status("Quantity must be a whole number (0 or more).", TRUE);
        return FALSE;
    }

    it->price = strtof(sprice, &end);
    if (*sprice == '\0' || *end != '\0' || it->price < 0) {
        set_status("Price must be a number (0 or more).", TRUE);
        return FALSE;
    }
    return TRUE;
}

static void fill_form(const struct Item *it) {
    char buf[32];
    snprintf(buf, sizeof buf, "%d", it->id);
    gtk_entry_set_text(GTK_ENTRY(e_id), buf);
    gtk_entry_set_text(GTK_ENTRY(e_name), it->name);
    snprintf(buf, sizeof buf, "%d", it->quantity);
    gtk_entry_set_text(GTK_ENTRY(e_qty), buf);
    snprintf(buf, sizeof buf, "%.2f", it->price);
    gtk_entry_set_text(GTK_ENTRY(e_price), buf);
}

static void clear_form(void) {
    gtk_entry_set_text(GTK_ENTRY(e_id), "");
    gtk_entry_set_text(GTK_ENTRY(e_name), "");
    gtk_entry_set_text(GTK_ENTRY(e_qty), "");
    gtk_entry_set_text(GTK_ENTRY(e_price), "");
    gtk_entry_set_text(GTK_ENTRY(e_amount), "");
    gtk_entry_set_text(GTK_ENTRY(e_reason), "");
}

/* ---------- main list (original displayItems) ---------- */

static void add_row_cb(const struct Item *it, void *user) {
    GtkListBox *lb = GTK_LIST_BOX(user);
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    char buf[64];

    snprintf(buf, sizeof buf, "%d", it->id);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 6, 0.0f));
    gtk_container_add(GTK_CONTAINER(box), make_cell(it->name, 28, 0.0f));
    snprintf(buf, sizeof buf, "%d", it->quantity);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 10, 1.0f));
    snprintf(buf, sizeof buf, "%.2f", it->price);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 10, 1.0f));

    if (it->quantity <= LOW_STOCK_THRESHOLD) {
        gtk_container_add(GTK_CONTAINER(box), make_cell("LOW STOCK", 10, 0.5f));
        add_class(row, "low-stock");
    } else {
        gtk_container_add(GTK_CONTAINER(box), make_cell("OK", 10, 0.5f));
    }

    gtk_container_add(GTK_CONTAINER(row), box);
    g_object_set_data(G_OBJECT(row), "item-id", GINT_TO_POINTER(it->id));
    gtk_list_box_insert(lb, row, -1);
}

static void refresh_list(void) {
    char buf[96];

    gtk_container_foreach(GTK_CONTAINER(list_box),
                          (GtkCallback)gtk_widget_destroy, NULL);
    db_list_items(gtk_entry_get_text(GTK_ENTRY(search_entry)),
                  add_row_cb, list_box);
    gtk_widget_show_all(list_box);

    snprintf(buf, sizeof buf, "Total inventory value: %.2f", db_total_value());
    gtk_label_set_text(GTK_LABEL(total_label), buf);
}

/* ---------- add / update / delete ---------- */

static void on_add(GtkButton *b, gpointer d) {
    struct Item it;
    int rc;
    (void)b; (void)d;
    if (!read_form(&it)) return;

    rc = db_add_item(&it);
    if (rc == 0) {
        set_status("Item added successfully!", FALSE);
        clear_form();
        refresh_list();
    } else if (rc == -2) {
        char msg[64];
        snprintf(msg, sizeof msg, "Item with ID %d already exists.", it.id);
        set_status(msg, TRUE);
    } else {
        set_status("Database error while adding item.", TRUE);
    }
}

static void on_update(GtkButton *b, gpointer d) {
    struct Item it;
    int rc;
    (void)b; (void)d;
    if (!read_form(&it)) return;

    rc = db_update_item(&it);
    if (rc == 0) {
        set_status("Item updated successfully!", FALSE);
        refresh_list();
    } else if (rc == -3) {
        char msg[64];
        snprintf(msg, sizeof msg, "Item with ID %d not found.", it.id);
        set_status(msg, TRUE);
    } else {
        set_status("Database error while updating item.", TRUE);
    }
}

/* NEW: "Are you sure?" popup before deleting */
static gboolean confirm_delete(const struct Item *it) {
    GtkWidget *dlg = gtk_message_dialog_new(
        GTK_WINDOW(main_window), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
        GTK_BUTTONS_YES_NO, "Delete \"%s\" (ID %d)?", it->name, it->id);
    int resp;

    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s",
        "This also deletes its stock history and cannot be undone.");
    gtk_window_set_title(GTK_WINDOW(dlg), "Confirm delete");
    resp = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    return resp == GTK_RESPONSE_YES;
}

static void on_delete(GtkButton *b, gpointer d) {
    struct Item it;
    char msg[96];
    int id, rc;
    (void)b; (void)d;

    if (!form_id(&id)) {
        set_status("Select an item (or type a valid ID) to delete.", TRUE);
        return;
    }
    if (db_get_item(id, &it) != 0) {
        snprintf(msg, sizeof msg, "Item with ID %d not found.", id);
        set_status(msg, TRUE);
        return;
    }
    if (!confirm_delete(&it)) {
        set_status("Delete cancelled.", FALSE);
        return;
    }

    rc = db_delete_item(id);
    if (rc == 0) {
        snprintf(msg, sizeof msg, "Item with ID %d deleted successfully.", id);
        set_status(msg, FALSE);
        clear_form();
        refresh_list();
    } else {
        set_status("Database error while deleting item.", TRUE);
    }
}

/* ---------- NEW: stock in / stock out ---------- */

static void do_stock(int sign) {
    const char *samount = gtk_entry_get_text(GTK_ENTRY(e_amount));
    char reason[64], msg[128];
    struct Item it;
    char *end;
    int id, amount, rc;

    if (!form_id(&id)) {
        set_status("Select an item first (click a row).", TRUE);
        return;
    }
    amount = (int)strtol(samount, &end, 10);
    if (*samount == '\0' || *end != '\0' || amount <= 0) {
        set_status("Amount must be a whole number greater than 0.", TRUE);
        return;
    }

    snprintf(reason, sizeof reason, "%s", gtk_entry_get_text(GTK_ENTRY(e_reason)));
    g_strstrip(reason);
    if (reason[0] == '\0')
        snprintf(reason, sizeof reason, "%s", sign > 0 ? "Stock in" : "Stock out");

    rc = db_adjust_stock(id, sign * amount, reason);
    if (rc == 0) {
        refresh_list();
        if (db_get_item(id, &it) == 0) {
            fill_form(&it);
            snprintf(msg, sizeof msg, "%s %d. New quantity of %s: %d",
                     sign > 0 ? "Stock in +" : "Stock out -", amount,
                     it.name, it.quantity);
            set_status(msg, FALSE);
        }
        gtk_entry_set_text(GTK_ENTRY(e_amount), "");
        gtk_entry_set_text(GTK_ENTRY(e_reason), "");
    } else if (rc == -4) {
        set_status("Not enough stock for that stock out.", TRUE);
    } else if (rc == -3) {
        snprintf(msg, sizeof msg, "Item with ID %d not found.", id);
        set_status(msg, TRUE);
    } else {
        set_status("Database error while changing stock.", TRUE);
    }
}

static void on_stock_in(GtkButton *b, gpointer d)  { (void)b; (void)d; do_stock(+1); }
static void on_stock_out(GtkButton *b, gpointer d) { (void)b; (void)d; do_stock(-1); }

/* ---------- NEW: history window ---------- */

static void add_move_row_cb(const struct Movement *m, void *user) {
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *delta;
    char buf[32];

    gtk_container_add(GTK_CONTAINER(box), make_cell(m->created_at, 20, 0.0f));
    gtk_container_add(GTK_CONTAINER(box), make_cell(m->item_name, 22, 0.0f));
    snprintf(buf, sizeof buf, "%+d", m->delta);
    delta = make_cell(buf, 8, 1.0f);
    add_class(delta, m->delta > 0 ? "move-in" : "move-out");
    gtk_container_add(GTK_CONTAINER(box), delta);
    gtk_container_add(GTK_CONTAINER(box), make_cell(m->reason, 26, 0.0f));

    gtk_container_add(GTK_CONTAINER(row), box);
    gtk_list_box_insert(GTK_LIST_BOX(user), row, -1);
}

static GtkWidget *hist_win = NULL, *hist_list = NULL, *hist_status = NULL;
static GtkWidget *hist_from = NULL, *hist_to = NULL, *hist_month = NULL, *hist_year = NULL;
static int hist_item_id = 0;

static const char *MONTH_NAMES[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

static void destroy_child(GtkWidget *w, gpointer d) {
    (void)d;
    gtk_widget_destroy(w);
}

static int days_in_month(int y, int mo) {
    static const int dm[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (mo == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return dm[mo - 1];
}

static void year_text(char *buf, size_t size) {
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    snprintf(buf, size, "%d", tmv->tm_year + 1900);
}

/* month combo: entry 0 = "Any month", entries 1 to 12 = January to December */
static void fill_month_combo(GtkWidget *combo) {
    int i;
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), "Any month");
    for (i = 0; i < 12; i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), MONTH_NAMES[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
}

/* A date must look like 2026-11-25 (year-month-day) */
static gboolean date_ok(const char *s) {
    int i, y, mo, d;
    if (strlen(s) != 10 || s[4] != '-' || s[7] != '-') return FALSE;
    for (i = 0; i < 10; i++)
        if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return FALSE;
    y = atoi(s);
    mo = atoi(s + 5);
    d = atoi(s + 8);
    return y >= 2000 && y <= 2100 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31;
}

/* Reads a "from" box and a "to" box.  Empty = no limit.  One date alone = that day only. */
static gboolean read_dates(GtkWidget *e_from, GtkWidget *e_to, char *from, char *to,
                           size_t size, char *msg, size_t msgsize) {
    snprintf(from, size, "%s", gtk_entry_get_text(GTK_ENTRY(e_from)));
    snprintf(to, size, "%s", gtk_entry_get_text(GTK_ENTRY(e_to)));
    g_strstrip(from);
    g_strstrip(to);

    if ((from[0] && !date_ok(from)) || (to[0] && !date_ok(to))) {
        snprintf(msg, msgsize, "Type dates as year-month-day, for example 2026-11-25.");
        return FALSE;
    }
    if (from[0] && !to[0]) snprintf(to, size, "%s", from);
    else if (to[0] && !from[0]) snprintf(from, size, "%s", to);
    if (from[0] && strcmp(from, to) > 0) {
        snprintf(msg, msgsize, "The first date must not be later than the second date.");
        return FALSE;
    }
    return TRUE;
}

/* A chosen month (with its year) wins over the date boxes. */
static gboolean read_filter(GtkWidget *month_combo, GtkWidget *year_entry,
                            GtkWidget *e_from, GtkWidget *e_to,
                            char *from, char *to, size_t size,
                            char *label, size_t lsize, char *msg, size_t msgsize) {
    int mo = gtk_combo_box_get_active(GTK_COMBO_BOX(month_combo));
    label[0] = '\0';
    if (mo > 0) {
        const char *sy = gtk_entry_get_text(GTK_ENTRY(year_entry));
        char *end;
        long y = strtol(sy, &end, 10);
        if (*sy == '\0' || *end != '\0' || y < 2000 || y > 2100) {
            snprintf(msg, msgsize, "Type the year with 4 digits, for example 2026.");
            return FALSE;
        }
        snprintf(from, size, "%04ld-%02d-01", y, mo);
        snprintf(to, size, "%04ld-%02d-%02d", y, mo, days_in_month((int)y, mo));
        snprintf(label, lsize, "%s %ld", MONTH_NAMES[mo - 1], y);
        return TRUE;
    }
    return read_dates(e_from, e_to, from, to, size, msg, msgsize);
}

static void describe_filter(char *out, size_t size, int n, const char *what,
                            const char *from, const char *to, const char *label) {
    if (label[0]) snprintf(out, size, "Showing %d %s in %s.", n, what, label);
    else if (!from[0]) snprintf(out, size, "Showing %d %s for all dates.", n, what);
    else if (strcmp(from, to) == 0) snprintf(out, size, "Showing %d %s on %s.", n, what, from);
    else snprintf(out, size, "Showing %d %s from %s to %s.", n, what, from, to);
}

static void refresh_history(void) {
    char from[16], to[16], label[32], msg[128];
    GList *kids;
    int n;

    if (!read_filter(hist_month, hist_year, hist_from, hist_to, from, to, sizeof from,
                     label, sizeof label, msg, sizeof msg)) {
        gtk_label_set_text(GTK_LABEL(hist_status), msg);
        return;
    }
    gtk_container_foreach(GTK_CONTAINER(hist_list), destroy_child, NULL);
    db_list_movements(hist_item_id, from, to, add_move_row_cb, hist_list);
    gtk_widget_show_all(hist_list);

    kids = gtk_container_get_children(GTK_CONTAINER(hist_list));
    n = (int)g_list_length(kids);
    g_list_free(kids);
    describe_filter(msg, sizeof msg, n, "transaction(s)", from, to, label);
    gtk_label_set_text(GTK_LABEL(hist_status), msg);
}

/* month or year chosen: show that month */
static void on_hist_show(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    refresh_history();
}

/* "Show dates": the date boxes are used, so the month is set back to Any month */
static void on_hist_dates(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    gtk_combo_box_set_active(GTK_COMBO_BOX(hist_month), 0);
    refresh_history();
}

static void on_hist_all(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    gtk_entry_set_text(GTK_ENTRY(hist_from), "");
    gtk_entry_set_text(GTK_ENTRY(hist_to), "");
    gtk_combo_box_set_active(GTK_COMBO_BOX(hist_month), 0);
    refresh_history();
}

static void on_hist_destroyed(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    hist_win = NULL;
}

static void on_history(GtkButton *b, gpointer d) {
    GtkWidget *root, *title, *monthrow, *daterow, *header, *scroll, *show_btn, *all_btn;
    struct Item it;
    char text[96], ytext[16];
    int id = 0;
    (void)b; (void)d;

    if (hist_win) gtk_widget_destroy(hist_win);

    if (form_id(&id) && db_get_item(id, &it) == 0)
        snprintf(text, sizeof text, "History: %s", it.name);
    else {
        id = 0;
        snprintf(text, sizeof text, "History: all items");
    }
    hist_item_id = id;

    hist_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(hist_win), text);
    gtk_window_set_transient_for(GTK_WINDOW(hist_win), GTK_WINDOW(main_window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(hist_win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(hist_win), 800, 520);
    g_signal_connect(hist_win, "destroy", G_CALLBACK(on_hist_destroyed), NULL);

    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    add_class(root, "root");
    gtk_container_add(GTK_CONTAINER(hist_win), root);

    title = gtk_label_new(text);
    add_class(title, "title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_container_add(GTK_CONTAINER(root), title);

    /* sort by month: choose a month and a year */
    monthrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(monthrow), gtk_label_new("Month:"));
    hist_month = gtk_combo_box_text_new();
    fill_month_combo(hist_month);
    gtk_container_add(GTK_CONTAINER(monthrow), hist_month);
    gtk_container_add(GTK_CONTAINER(monthrow), gtk_label_new("Year:"));
    hist_year = gtk_entry_new();
    year_text(ytext, sizeof ytext);
    gtk_entry_set_text(GTK_ENTRY(hist_year), ytext);
    gtk_entry_set_width_chars(GTK_ENTRY(hist_year), 6);
    gtk_container_add(GTK_CONTAINER(monthrow), hist_year);
    gtk_container_add(GTK_CONTAINER(root), monthrow);

    /* or sort by date: type one date (that day) or two dates (a range) */
    daterow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(daterow), gtk_label_new("or Date from:"));
    hist_from = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(hist_from), "YYYY-MM-DD");
    gtk_entry_set_width_chars(GTK_ENTRY(hist_from), 12);
    g_signal_connect(hist_from, "activate", G_CALLBACK(on_hist_dates), NULL);
    gtk_container_add(GTK_CONTAINER(daterow), hist_from);
    gtk_container_add(GTK_CONTAINER(daterow), gtk_label_new("to:"));
    hist_to = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(hist_to), "YYYY-MM-DD");
    gtk_entry_set_width_chars(GTK_ENTRY(hist_to), 12);
    g_signal_connect(hist_to, "activate", G_CALLBACK(on_hist_dates), NULL);
    gtk_container_add(GTK_CONTAINER(daterow), hist_to);
    show_btn = gtk_button_new_with_label("Show dates");
    add_class(show_btn, "btn-update");
    g_signal_connect(show_btn, "clicked", G_CALLBACK(on_hist_dates), NULL);
    gtk_container_add(GTK_CONTAINER(daterow), show_btn);
    all_btn = gtk_button_new_with_label("Show all");
    add_class(all_btn, "btn-neutral");
    g_signal_connect(all_btn, "clicked", G_CALLBACK(on_hist_all), NULL);
    gtk_container_add(GTK_CONTAINER(daterow), all_btn);
    gtk_container_add(GTK_CONTAINER(root), daterow);

    /* connect the month controls after everything exists */
    g_signal_connect(hist_month, "changed", G_CALLBACK(on_hist_show), NULL);
    g_signal_connect(hist_year, "activate", G_CALLBACK(on_hist_show), NULL);

    header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    add_class(header, "list-header");
    gtk_container_add(GTK_CONTAINER(header), make_cell("Date", 20, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Item", 22, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Change", 8, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Reason", 26, 0.0f));
    gtk_container_add(GTK_CONTAINER(root), header);

    hist_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(hist_list), GTK_SELECTION_NONE);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), hist_list);
    gtk_container_add(GTK_CONTAINER(root), scroll);

    hist_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(hist_status), 0.0f);
    add_class(hist_status, "status");
    gtk_container_add(GTK_CONTAINER(root), hist_status);

    refresh_history();
    gtk_widget_show_all(hist_win);
}

/* ---------- NEW: reports window ---------- */

static GtkWidget *make_card(const char *number, const char *caption,
                            const char *extra_class) {
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *n = gtk_label_new(number);
    GtkWidget *c = gtk_label_new(caption);

    add_class(card, "card");
    add_class(n, "stat-number");
    add_class(c, "stat-caption");
    if (extra_class) add_class(n, extra_class);
    gtk_container_add(GTK_CONTAINER(card), n);
    gtk_container_add(GTK_CONTAINER(card), c);
    gtk_widget_set_hexpand(card, TRUE);
    return card;
}

static void add_top_row_cb(const struct Item *it, void *user) {
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    char buf[64];

    gtk_container_add(GTK_CONTAINER(box), make_cell(it->name, 28, 0.0f));
    snprintf(buf, sizeof buf, "%d", it->quantity);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 10, 1.0f));
    snprintf(buf, sizeof buf, "%.2f", it->price);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 12, 1.0f));
    snprintf(buf, sizeof buf, "%.2f", it->quantity * (double)it->price);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 14, 1.0f));

    gtk_container_add(GTK_CONTAINER(row), box);
    gtk_list_box_insert(GTK_LIST_BOX(user), row, -1);
}

static void on_reports(GtkButton *b, gpointer d) {
    GtkWidget *win, *root, *title, *cards, *section, *header, *lb;
    struct Report r;
    char buf[64];
    (void)b; (void)d;

    db_get_report(&r);

    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Reports");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(main_window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 760, 460);

    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    add_class(root, "root");
    gtk_container_add(GTK_CONTAINER(win), root);

    title = gtk_label_new("Inventory Report");
    add_class(title, "title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_container_add(GTK_CONTAINER(root), title);

    cards = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_set_homogeneous(GTK_BOX(cards), TRUE);
    snprintf(buf, sizeof buf, "%d", r.item_count);
    gtk_container_add(GTK_CONTAINER(cards), make_card(buf, "Items", NULL));
    snprintf(buf, sizeof buf, "%ld", r.total_units);
    gtk_container_add(GTK_CONTAINER(cards), make_card(buf, "Total units", NULL));
    snprintf(buf, sizeof buf, "%d", r.low_stock_count);
    gtk_container_add(GTK_CONTAINER(cards),
        make_card(buf, "Low stock items", r.low_stock_count > 0 ? "low" : NULL));
    snprintf(buf, sizeof buf, "%.2f", r.total_value);
    gtk_container_add(GTK_CONTAINER(cards), make_card(buf, "Total value", NULL));
    gtk_container_add(GTK_CONTAINER(root), cards);

    section = gtk_label_new("Top 5 most valuable stock");
    add_class(section, "section");
    gtk_label_set_xalign(GTK_LABEL(section), 0.0f);
    gtk_container_add(GTK_CONTAINER(root), section);

    header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    add_class(header, "list-header");
    gtk_container_add(GTK_CONTAINER(header), make_cell("Name", 28, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Quantity", 10, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Price", 12, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Stock value", 14, 1.0f));
    gtk_container_add(GTK_CONTAINER(root), header);

    lb = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(lb), GTK_SELECTION_NONE);
    db_top_items(5, add_top_row_cb, lb);
    gtk_container_add(GTK_CONTAINER(root), lb);

    gtk_widget_show_all(win);
}

/* ---------- other handlers ---------- */

static void on_export(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    if (db_export_csv(CSV_FILE) == 0)
        set_status("Exported to " CSV_FILE, FALSE);
    else
        set_status("Could not write " CSV_FILE, TRUE);
}

static void on_clear(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    clear_form();
    gtk_list_box_unselect_all(GTK_LIST_BOX(list_box));
    set_status("Form cleared.", FALSE);
}

static void on_search_changed(GtkSearchEntry *e, gpointer d) {
    (void)e; (void)d;
    refresh_list();
}

/* Clicking a row loads it into the form (original searchItem) */
static void on_row_selected(GtkListBox *lb, GtkListBoxRow *row, gpointer d) {
    struct Item it;
    int id;
    (void)lb; (void)d;
    if (!row) return;

    id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "item-id"));
    if (db_get_item(id, &it) == 0) fill_form(&it);
}

/* ---------- UI construction ---------- */

static GtkWidget *make_button(const char *label, const char *css_class,
                              GCallback cb) {
    GtkWidget *b = gtk_button_new_with_label(label);
    add_class(b, css_class);
    g_signal_connect(b, "clicked", cb, NULL);
    return b;
}

static GtkWidget *make_entry(const char *placeholder, int width_chars) {
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(e), placeholder);
    gtk_entry_set_width_chars(GTK_ENTRY(e), width_chars);
    return e;
}

/* ==================================================================
   NEW: PRINTABLE RECEIPT AND REPORT, POINT OF SALE, SALES HISTORY
   Receipts and reports are written as HTML files and opened in the
   browser, where they are printed (Ctrl+P) or saved as PDF.
   ================================================================== */

static const char *PRINT_CSS =
    "body{font-family:Arial,Helvetica,sans-serif;color:#1f2a44;margin:24px}"
    "h1{margin:0 0 4px 0;font-size:22px}"
    "h2{font-size:16px;margin:22px 0 8px 0;border-bottom:2px solid #1f2a44;padding-bottom:4px}"
    ".sub{color:#5c6785;margin:0 0 14px 0}"
    "table{border-collapse:collapse;width:100%;margin-bottom:8px;font-size:13px}"
    "th{background:#1f2a44;color:#fff;text-align:left;padding:6px 8px}"
    "td{padding:5px 8px;border-bottom:1px solid #dde1ec}"
    ".n{text-align:right}.low{background:#ffe9e9;color:#a61b1b}"
    ".cards{display:flex;gap:10px;flex-wrap:wrap}"
    ".card{border:1px solid #c8cfe0;border-radius:8px;padding:10px 14px;min-width:130px}"
    ".card b{display:block;font-size:20px}"
    ".receipt{max-width:420px;margin:0 auto}"
    ".total td{font-weight:bold;border-top:2px solid #1f2a44}"
    ".noprint{margin:16px 0;padding:8px 16px;font-size:14px}"
    "@media print{.noprint{display:none}body{margin:10mm}tr{page-break-inside:avoid}h2{page-break-after:avoid}}";

static void html_esc(FILE *f, const char *s) {
    for (; *s; s++) {
        switch (*s) {
            case '&': fputs("&amp;", f); break;
            case '<': fputs("&lt;", f); break;
            case '>': fputs("&gt;", f); break;
            case '"': fputs("&quot;", f); break;
            default:  fputc(*s, f);
        }
    }
}

static void now_text(char *buf, size_t size) {
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    strftime(buf, size, "%Y-%m-%d %H:%M:%S", tmv);
}

static gboolean open_file_in_browser(const char *path) {
    GError *err = NULL;
    gboolean ok = FALSE;
    char *abs = g_canonicalize_filename(path, NULL);
    char *uri = g_filename_to_uri(abs, NULL, &err);

    if (uri) ok = gtk_show_uri_on_window(GTK_WINDOW(main_window), uri, GDK_CURRENT_TIME, &err);
    if (!ok) {
        set_status("Could not open the file automatically. Open it from the program folder.", TRUE);
        if (err) g_error_free(err);
    }
    g_free(uri);
    g_free(abs);
    return ok;
}

/* ----- receipt ----- */

static void receipt_line_cb(const struct SaleLine *l, void *user) {
    FILE *f = (FILE *)user;
    fputs("<tr><td>", f);
    html_esc(f, l->name);
    fprintf(f, "</td><td class='n'>%d</td><td class='n'>%.2f</td><td class='n'>%.2f</td></tr>\n",
            l->qty, l->price, l->qty * (double)l->price);
}

static int write_receipt(int sale_id, const char *path) {
    struct Sale s;
    FILE *f;

    if (db_get_sale(sale_id, &s) != 0) return -1;
    f = fopen(path, "w");
    if (!f) return -1;

    fprintf(f, "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Receipt #%d</title>"
               "<style>%s</style></head><body><div class='receipt'>\n", s.id, PRINT_CSS);
    fputs("<h1>Inventory Management System</h1><p class='sub'>Sales receipt</p>\n", f);
    fprintf(f, "<p>Receipt no.: <b>%d</b><br>Date: %s</p>\n", s.id, s.created_at);
    fputs("<table><tr><th>Item</th><th class='n'>Qty</th><th class='n'>Price</th>"
          "<th class='n'>Amount</th></tr>\n", f);
    db_list_sale_lines(sale_id, receipt_line_cb, f);
    fprintf(f, "<tr class='total'><td colspan='3'>TOTAL</td><td class='n'>%.2f</td></tr>\n", s.total);
    fprintf(f, "<tr><td colspan='3'>Amount paid</td><td class='n'>%.2f</td></tr>\n", s.paid);
    fprintf(f, "<tr><td colspan='3'>Change</td><td class='n'>%.2f</td></tr></table>\n", s.change);
    fputs("<p class='sub'>Thank you for your purchase!</p>\n", f);
    fputs("<button class='noprint' onclick='window.print()'>Print receipt</button>"
          "</div></body></html>\n", f);
    fclose(f);
    return 0;
}

static void show_receipt(int sale_id) {
    char path[64];
    snprintf(path, sizeof path, "receipt_%d.html", sale_id);
    if (write_receipt(sale_id, path) == 0) open_file_in_browser(path);
    else set_status("Could not create the receipt file.", TRUE);
}

/* ----- overall printable report ----- */

struct LowCtx { FILE *f; int count; };

static void rep_item_cb(const struct Item *it, void *user) {
    FILE *f = (FILE *)user;
    int low = it->quantity <= LOW_STOCK_THRESHOLD;
    fprintf(f, "<tr%s><td>%d</td><td>", low ? " class='low'" : "", it->id);
    html_esc(f, it->name);
    fprintf(f, "</td><td class='n'>%d</td><td class='n'>%.2f</td><td class='n'>%.2f</td><td>%s</td></tr>\n",
            it->quantity, it->price, it->quantity * (double)it->price, low ? "LOW STOCK" : "OK");
}

static void rep_low_cb(const struct Item *it, void *user) {
    struct LowCtx *c = (struct LowCtx *)user;
    if (it->quantity > LOW_STOCK_THRESHOLD) return;
    fprintf(c->f, "<tr class='low'><td>%d</td><td>", it->id);
    html_esc(c->f, it->name);
    fprintf(c->f, "</td><td class='n'>%d</td></tr>\n", it->quantity);
    c->count++;
}

static void rep_sale_cb(const struct Sale *s, void *user) {
    fprintf((FILE *)user,
            "<tr><td>#%d</td><td>%s</td><td class='n'>%d</td><td class='n'>%.2f</td>"
            "<td class='n'>%.2f</td><td class='n'>%.2f</td></tr>\n",
            s->id, s->created_at, s->lines, s->total, s->paid, s->change);
}

static void rep_move_cb(const struct Movement *mv, void *user) {
    FILE *f = (FILE *)user;
    fprintf(f, "<tr><td>%s</td><td>", mv->created_at);
    html_esc(f, mv->item_name);
    fprintf(f, "</td><td class='n'>%+d</td><td>", mv->delta);
    html_esc(f, mv->reason);
    fputs("</td></tr>\n", f);
}

static void card(FILE *f, const char *value, const char *caption) {
    fprintf(f, "<div class='card'><b>%s</b>%s</div>\n", value, caption);
}

static int write_full_report(const char *path) {
    FILE *f = fopen(path, "w");
    struct Report r;
    struct SalesSummary ss;
    struct LowCtx low;
    char now[32], buf[48];

    if (!f) return -1;
    db_get_report(&r);
    db_sales_summary(&ss);
    now_text(now, sizeof now);

    fprintf(f, "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Inventory report</title>"
               "<style>%s</style></head><body>\n", PRINT_CSS);
    fputs("<h1>Inventory Management System</h1>\n", f);
    fprintf(f, "<p class='sub'>Overall report - generated %s</p>\n", now);
    fputs("<button class='noprint' onclick='window.print()'>Print this report</button>\n", f);

    fputs("<h2>Summary</h2><div class='cards'>\n", f);
    snprintf(buf, sizeof buf, "%d", r.item_count);          card(f, buf, "Items");
    snprintf(buf, sizeof buf, "%ld", r.total_units);        card(f, buf, "Total units");
    snprintf(buf, sizeof buf, "%d", r.low_stock_count);     card(f, buf, "Low stock items");
    snprintf(buf, sizeof buf, "%.2f", r.total_value);       card(f, buf, "Inventory value");
    snprintf(buf, sizeof buf, "%d", ss.count);              card(f, buf, "Sales made");
    snprintf(buf, sizeof buf, "%.2f", ss.revenue);          card(f, buf, "Total sales");
    fputs("</div>\n", f);

    fputs("<h2>Inventory</h2><table><tr><th>ID</th><th>Name</th><th class='n'>Quantity</th>"
          "<th class='n'>Price</th><th class='n'>Stock value</th><th>Status</th></tr>\n", f);
    db_list_items("", rep_item_cb, f);
    fprintf(f, "<tr class='total'><td colspan='4'>Total inventory value</td>"
               "<td class='n'>%.2f</td><td></td></tr></table>\n", r.total_value);

    fputs("<h2>Low-stock items</h2><table><tr><th>ID</th><th>Name</th><th class='n'>Quantity</th></tr>\n", f);
    low.f = f;
    low.count = 0;
    db_list_items("", rep_low_cb, &low);
    if (low.count == 0) fputs("<tr><td colspan='3'>No items are low on stock.</td></tr>\n", f);
    fputs("</table>\n", f);

    fputs("<h2>Sales history (by date)</h2><table><tr><th>Receipt</th><th>Date</th>"
          "<th class='n'>Items</th><th class='n'>Total</th><th class='n'>Paid</th>"
          "<th class='n'>Change</th></tr>\n", f);
    db_list_sales("", "", rep_sale_cb, f);
    if (ss.count == 0) fputs("<tr><td colspan='6'>No sales yet.</td></tr>\n", f);
    fprintf(f, "<tr class='total'><td colspan='3'>%d sale(s)</td><td class='n'>%.2f</td>"
               "<td></td><td></td></tr></table>\n", ss.count, ss.revenue);

    fputs("<h2>Transaction (stock movement) history, by date</h2><table><tr><th>Date</th>"
          "<th>Item</th><th class='n'>Change</th><th>Reason</th></tr>\n", f);
    db_list_movements(0, "", "", rep_move_cb, f);
    fputs("</table></body></html>\n", f);
    fclose(f);
    return 0;
}

static void on_print_report(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    if (write_full_report("inventory_report.html") != 0) {
        set_status("Could not create inventory_report.html", TRUE);
        return;
    }
    if (open_file_in_browser("inventory_report.html"))
        set_status("Report opened in your browser. Press Ctrl+P to print it or save it as PDF.", FALSE);
}


/* ----- monthly report ----- */

static void rep_sold_cb(const struct SoldItem *s, void *user) {
    FILE *f = (FILE *)user;
    fputs("<tr><td>", f);
    html_esc(f, s->name);
    fprintf(f, "</td><td class='n'>%ld</td><td class='n'>%.2f</td></tr>\n", s->qty, s->amount);
}

static int write_monthly_report(const char *path, int year, int mo,
                                const char *from, const char *to) {
    FILE *f = fopen(path, "w");
    struct MonthSummary ms;
    char now[32], buf[48];

    if (!f) return -1;
    db_month_summary(from, to, &ms);
    now_text(now, sizeof now);

    fprintf(f, "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Monthly report %s %d</title>"
               "<style>%s</style></head><body>\n", MONTH_NAMES[mo - 1], year, PRINT_CSS);
    fputs("<h1>Inventory Management System</h1>\n", f);
    fprintf(f, "<p class='sub'>Monthly report - <b>%s %d</b> (%s to %s). Generated %s</p>\n",
            MONTH_NAMES[mo - 1], year, from, to, now);
    fputs("<button class='noprint' onclick='window.print()'>Print this report</button>\n", f);

    fputs("<h2>Summary of the month</h2><div class='cards'>\n", f);
    snprintf(buf, sizeof buf, "%d", ms.sales_count);    card(f, buf, "Sales made");
    snprintf(buf, sizeof buf, "%.2f", ms.revenue);      card(f, buf, "Total sales");
    snprintf(buf, sizeof buf, "%ld", ms.units_sold);    card(f, buf, "Units sold");
    snprintf(buf, sizeof buf, "%ld", ms.stock_in);      card(f, buf, "Units stocked in");
    snprintf(buf, sizeof buf, "%ld", ms.stock_out);     card(f, buf, "Units stocked out (incl. sales)");
    snprintf(buf, sizeof buf, "%d", ms.transactions);   card(f, buf, "Transactions");
    fputs("</div>\n", f);

    fputs("<h2>Sales of the month</h2><table><tr><th>Receipt</th><th>Date</th>"
          "<th class='n'>Items</th><th class='n'>Total</th><th class='n'>Paid</th>"
          "<th class='n'>Change</th></tr>\n", f);
    db_list_sales(from, to, rep_sale_cb, f);
    if (ms.sales_count == 0) fputs("<tr><td colspan='6'>No sales in this month.</td></tr>\n", f);
    fprintf(f, "<tr class='total'><td colspan='3'>%d sale(s)</td><td class='n'>%.2f</td>"
               "<td></td><td></td></tr></table>\n", ms.sales_count, ms.revenue);

    fputs("<h2>Items sold (highest amount first)</h2><table><tr><th>Item</th>"
          "<th class='n'>Units sold</th><th class='n'>Amount</th></tr>\n", f);
    db_list_items_sold(from, to, rep_sold_cb, f);
    if (ms.units_sold == 0) fputs("<tr><td colspan='3'>No items were sold in this month.</td></tr>\n", f);
    fputs("</table>\n", f);

    fputs("<h2>Transaction (stock movement) history of the month</h2><table><tr><th>Date</th>"
          "<th>Item</th><th class='n'>Change</th><th>Reason</th></tr>\n", f);
    db_list_movements(0, from, to, rep_move_cb, f);
    if (ms.transactions == 0) fputs("<tr><td colspan='4'>No transactions in this month.</td></tr>\n", f);
    fputs("</table></body></html>\n", f);
    fclose(f);
    return 0;
}

static void on_monthly_report(GtkButton *b, gpointer d) {
    GtkWidget *dlg, *area, *row, *combo, *year_entry;
    char ytext[16], from[16], to[16], path[64];
    const char *sy;
    char *end;
    long y;
    int resp, mo, i;
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    (void)b; (void)d;

    dlg = gtk_dialog_new_with_buttons("Monthly report", GTK_WINDOW(main_window), GTK_DIALOG_MODAL,
                                      "Create report", GTK_RESPONSE_OK,
                                      "Cancel", GTK_RESPONSE_CANCEL, NULL);
    area = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(area), 14);
    gtk_box_set_spacing(GTK_BOX(area), 10);

    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(row), gtk_label_new("Month:"));
    combo = gtk_combo_box_text_new();
    for (i = 0; i < 12; i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), MONTH_NAMES[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), tmv->tm_mon);
    gtk_container_add(GTK_CONTAINER(row), combo);
    gtk_container_add(GTK_CONTAINER(row), gtk_label_new("Year:"));
    year_entry = gtk_entry_new();
    year_text(ytext, sizeof ytext);
    gtk_entry_set_text(GTK_ENTRY(year_entry), ytext);
    gtk_entry_set_width_chars(GTK_ENTRY(year_entry), 6);
    gtk_container_add(GTK_CONTAINER(row), year_entry);
    gtk_container_add(GTK_CONTAINER(area), row);
    gtk_widget_show_all(dlg);

    resp = gtk_dialog_run(GTK_DIALOG(dlg));
    mo = gtk_combo_box_get_active(GTK_COMBO_BOX(combo)) + 1;
    sy = gtk_entry_get_text(GTK_ENTRY(year_entry));
    y = strtol(sy, &end, 10);
    if (*sy == '\0' || *end != '\0') y = 0;
    gtk_widget_destroy(dlg);

    if (resp != GTK_RESPONSE_OK) return;
    if (y < 2000 || y > 2100) {
        set_status("Type the year with 4 digits, for example 2026.", TRUE);
        return;
    }
    snprintf(from, sizeof from, "%04ld-%02d-01", y, mo);
    snprintf(to, sizeof to, "%04ld-%02d-%02d", y, mo, days_in_month((int)y, mo));
    snprintf(path, sizeof path, "monthly_report_%04ld-%02d.html", y, mo);
    if (write_monthly_report(path, (int)y, mo, from, to) != 0) {
        set_status("Could not create the monthly report file.", TRUE);
        return;
    }
    if (open_file_in_browser(path)) {
        char msg[128];
        snprintf(msg, sizeof msg, "Monthly report for %s %ld opened in your browser. Press Ctrl+P to print it.",
                 MONTH_NAMES[mo - 1], y);
        set_status(msg, FALSE);
    }
}

/* ----- point of sale ----- */

#define MAX_CART 50
#define POS_MAX_QTY 1000000

static struct CartLine cart[MAX_CART];
static int cart_count = 0;
static GtkWidget *pos_win = NULL, *pos_combo, *pos_qty, *pos_cart_list;
static GtkWidget *pos_total_label, *pos_paid, *pos_change_label, *pos_status;

static double round2(double v) {
    return (double)(long)(v * 100.0 + 0.5) / 100.0;
}

static double cart_total(void) {
    double t = 0.0;
    int i;
    for (i = 0; i < cart_count; i++) t += cart[i].qty * (double)cart[i].price;
    return round2(t);
}

static void pos_set_status(const char *msg, gboolean is_error) {
    GtkStyleContext *ctx = gtk_widget_get_style_context(pos_status);
    gtk_label_set_text(GTK_LABEL(pos_status), msg);
    if (is_error) gtk_style_context_add_class(ctx, "error");
    else          gtk_style_context_remove_class(ctx, "error");
}

static gboolean pos_read_paid(double *paid) {
    const char *s = gtk_entry_get_text(GTK_ENTRY(pos_paid));
    char *end;
    double v = strtod(s, &end);
    if (*s == '\0' || *end != '\0' || v < 0) return FALSE;
    *paid = v;
    return TRUE;
}

static void pos_update_totals(void) {
    char buf[96];
    double total = cart_total(), paid = 0.0;

    snprintf(buf, sizeof buf, "Total: %.2f", total);
    gtk_label_set_text(GTK_LABEL(pos_total_label), buf);
    if (cart_count > 0 && pos_read_paid(&paid) && paid + 0.005 >= total)
        snprintf(buf, sizeof buf, "Change: %.2f", round2(paid - total));
    else
        snprintf(buf, sizeof buf, "Change: -");
    gtk_label_set_text(GTK_LABEL(pos_change_label), buf);
}

static void pos_refresh_cart(void) {
    int i;
    char buf[64];

    gtk_container_foreach(GTK_CONTAINER(pos_cart_list), destroy_child, NULL);
    for (i = 0; i < cart_count; i++) {
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);

        gtk_container_add(GTK_CONTAINER(box), make_cell(cart[i].name, 28, 0.0f));
        snprintf(buf, sizeof buf, "%d", cart[i].qty);
        gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 8, 1.0f));
        snprintf(buf, sizeof buf, "%.2f", cart[i].price);
        gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 12, 1.0f));
        snprintf(buf, sizeof buf, "%.2f", cart[i].qty * (double)cart[i].price);
        gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 14, 1.0f));

        gtk_container_add(GTK_CONTAINER(row), box);
        g_object_set_data(G_OBJECT(row), "line", GINT_TO_POINTER(i + 1));
        gtk_list_box_insert(GTK_LIST_BOX(pos_cart_list), row, -1);
    }
    gtk_widget_show_all(pos_cart_list);
    pos_update_totals();
}

static void pos_item_cb(const struct Item *it, void *user) {
    char id[16], text[128];
    snprintf(id, sizeof id, "%d", it->id);
    snprintf(text, sizeof text, "%d - %s   (stock %d, price %.2f)",
             it->id, it->name, it->quantity, it->price);
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(user), id, text);
}

static void pos_fill_combo(void) {
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(pos_combo));
    db_list_items("", pos_item_cb, pos_combo);
    gtk_combo_box_set_active(GTK_COMBO_BOX(pos_combo), 0);
}

static void on_pos_add(GtkButton *b, gpointer d) {
    const char *sid = gtk_combo_box_get_active_id(GTK_COMBO_BOX(pos_combo));
    const char *sq = gtk_entry_get_text(GTK_ENTRY(pos_qty));
    struct Item it;
    char *end, msg[160];
    long qty;
    int id, i, in_cart = 0, found = -1;
    (void)b; (void)d;

    if (!sid) { pos_set_status("Choose an item first.", TRUE); return; }
    id = atoi(sid);
    qty = strtol(sq, &end, 10);
    if (*sq == '\0' || *end != '\0' || qty < 1 || qty > POS_MAX_QTY) {
        pos_set_status("Quantity must be a whole number of 1 or more.", TRUE);
        return;
    }
    if (db_get_item(id, &it) != 0) {
        pos_set_status("That item no longer exists.", TRUE);
        return;
    }
    for (i = 0; i < cart_count; i++)
        if (cart[i].item_id == id) { found = i; in_cart = cart[i].qty; }
    if (in_cart + qty > it.quantity) {
        snprintf(msg, sizeof msg, "Not enough stock. %s has %d in stock (%d already in the cart).",
                 it.name, it.quantity, in_cart);
        pos_set_status(msg, TRUE);
        return;
    }
    if (found >= 0) {
        cart[found].qty += (int)qty;
    } else {
        if (cart_count >= MAX_CART) { pos_set_status("The cart is full.", TRUE); return; }
        cart[cart_count].item_id = it.id;
        snprintf(cart[cart_count].name, sizeof cart[cart_count].name, "%s", it.name);
        cart[cart_count].qty = (int)qty;
        cart[cart_count].price = it.price;
        cart_count++;
    }
    pos_refresh_cart();
    gtk_entry_set_text(GTK_ENTRY(pos_qty), "1");
    snprintf(msg, sizeof msg, "Added %ld x %s.", qty, it.name);
    pos_set_status(msg, FALSE);
}

static void on_pos_remove(GtkButton *b, gpointer d) {
    GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(pos_cart_list));
    int i;
    (void)b; (void)d;

    if (!row) { pos_set_status("Select a line of the cart to remove.", TRUE); return; }
    i = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "line")) - 1;
    if (i < 0 || i >= cart_count) return;
    for (; i < cart_count - 1; i++) cart[i] = cart[i + 1];
    cart_count--;
    pos_refresh_cart();
    pos_set_status("Line removed.", FALSE);
}

static void on_pos_clear(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    cart_count = 0;
    gtk_entry_set_text(GTK_ENTRY(pos_paid), "");
    pos_refresh_cart();
    pos_set_status("Cart cleared.", FALSE);
}

static void on_pos_paid_changed(GtkEditable *e, gpointer d) {
    (void)e; (void)d;
    pos_update_totals();
}

static void on_pos_complete(GtkButton *b, gpointer d) {
    double paid, total, change;
    int sale_id = 0, rc, resp;
    char msg[200];
    GtkWidget *dlg;
    (void)b; (void)d;

    if (cart_count == 0) { pos_set_status("The cart is empty.", TRUE); return; }
    if (!pos_read_paid(&paid)) { pos_set_status("Enter the amount paid (a number).", TRUE); return; }
    total = cart_total();

    rc = db_complete_sale(cart, cart_count, paid, &sale_id);
    if (rc == -5) {
        pos_set_status("The amount paid is less than the total.", TRUE);
    } else if (rc == -4) {
        snprintf(msg, sizeof msg, "Not enough stock for item ID %d. Remove it or reduce its quantity.", sale_id);
        pos_set_status(msg, TRUE);
    } else if (rc != 0) {
        pos_set_status("Database error. The sale was not saved.", TRUE);
    } else {
        change = round2(paid - total);
        cart_count = 0;
        gtk_entry_set_text(GTK_ENTRY(pos_paid), "");
        pos_refresh_cart();
        pos_fill_combo();
        refresh_list();
        snprintf(msg, sizeof msg, "Sale #%d completed. Total %.2f, paid %.2f, change %.2f.",
                 sale_id, total, paid, change);
        pos_set_status(msg, FALSE);
        set_status(msg, FALSE);

        dlg = gtk_message_dialog_new(GTK_WINDOW(pos_win), GTK_DIALOG_MODAL,
                                     GTK_MESSAGE_QUESTION, GTK_BUTTONS_YES_NO,
                                     "Sale #%d completed. Change: %.2f", sale_id, change);
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s",
                                                 "Open the printable receipt?");
        gtk_window_set_title(GTK_WINDOW(dlg), "Sale completed");
        resp = gtk_dialog_run(GTK_DIALOG(dlg));
        gtk_widget_destroy(dlg);
        if (resp == GTK_RESPONSE_YES) show_receipt(sale_id);
    }
}

static void on_pos_close(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    if (pos_win) gtk_widget_destroy(pos_win);
}

static void on_pos_destroyed(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    pos_win = NULL;
    cart_count = 0;
}

/* ----- sales history window (sort by date) ----- */

static GtkWidget *sales_win = NULL, *sales_list = NULL, *sales_status = NULL;
static GtkWidget *sales_from = NULL, *sales_to = NULL, *sales_month = NULL, *sales_year = NULL;

static void add_sale_row_cb(const struct Sale *s, void *user) {
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    char buf[48];

    snprintf(buf, sizeof buf, "#%d", s->id);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 8, 0.0f));
    gtk_container_add(GTK_CONTAINER(box), make_cell(s->created_at, 20, 0.0f));
    snprintf(buf, sizeof buf, "%d", s->lines);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 7, 1.0f));
    snprintf(buf, sizeof buf, "%.2f", s->total);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 12, 1.0f));
    snprintf(buf, sizeof buf, "%.2f", s->paid);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 12, 1.0f));
    snprintf(buf, sizeof buf, "%.2f", s->change);
    gtk_container_add(GTK_CONTAINER(box), make_cell(buf, 12, 1.0f));

    gtk_container_add(GTK_CONTAINER(row), box);
    g_object_set_data(G_OBJECT(row), "sale-id", GINT_TO_POINTER(s->id));
    gtk_list_box_insert(GTK_LIST_BOX(user), row, -1);
}

static void refresh_sales(void) {
    char from[16], to[16], label[32], msg[128];
    GList *kids;
    int n;

    if (!read_filter(sales_month, sales_year, sales_from, sales_to, from, to, sizeof from,
                     label, sizeof label, msg, sizeof msg)) {
        gtk_label_set_text(GTK_LABEL(sales_status), msg);
        return;
    }
    gtk_container_foreach(GTK_CONTAINER(sales_list), destroy_child, NULL);
    db_list_sales(from, to, add_sale_row_cb, sales_list);
    gtk_widget_show_all(sales_list);

    kids = gtk_container_get_children(GTK_CONTAINER(sales_list));
    n = (int)g_list_length(kids);
    g_list_free(kids);
    describe_filter(msg, sizeof msg, n, "sale(s)", from, to, label);
    gtk_label_set_text(GTK_LABEL(sales_status), msg);
}

static void on_sales_show(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    refresh_sales();
}

static void on_sales_dates(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    gtk_combo_box_set_active(GTK_COMBO_BOX(sales_month), 0);
    refresh_sales();
}

static void on_sales_all(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    gtk_entry_set_text(GTK_ENTRY(sales_from), "");
    gtk_entry_set_text(GTK_ENTRY(sales_to), "");
    gtk_combo_box_set_active(GTK_COMBO_BOX(sales_month), 0);
    refresh_sales();
}

static void on_sales_destroyed(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    sales_win = NULL;
}

static void on_sales_receipt(GtkButton *b, gpointer d) {
    GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(sales_list));
    (void)b; (void)d;
    if (!row) {
        gtk_label_set_text(GTK_LABEL(sales_status), "Select a sale first, then click Print receipt.");
        return;
    }
    show_receipt(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "sale-id")));
    gtk_label_set_text(GTK_LABEL(sales_status), "Receipt opened in your browser.");
}

static void on_pos(GtkButton *b, gpointer d) {
    GtkWidget *root, *title, *pick, *header, *scroll, *cartbtns, *payrow, *totals, *actions;
    (void)b; (void)d;

    if (pos_win) { gtk_window_present(GTK_WINDOW(pos_win)); return; }
    cart_count = 0;

    pos_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(pos_win), "Point of Sale");
    gtk_window_set_transient_for(GTK_WINDOW(pos_win), GTK_WINDOW(main_window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(pos_win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(pos_win), 800, 660);
    g_signal_connect(pos_win, "destroy", G_CALLBACK(on_pos_destroyed), NULL);

    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    add_class(root, "root");
    gtk_container_add(GTK_CONTAINER(pos_win), root);

    title = gtk_label_new("Point of Sale");
    add_class(title, "title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_container_add(GTK_CONTAINER(root), title);

    pick = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    pos_combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(pos_combo, TRUE);
    pos_qty = make_entry("Qty", 5);
    gtk_entry_set_text(GTK_ENTRY(pos_qty), "1");
    gtk_box_pack_start(GTK_BOX(pick), pos_combo, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(pick), pos_qty, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pick), make_button("Add to cart", "btn-add", G_CALLBACK(on_pos_add)), FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(root), pick);

    header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    add_class(header, "list-header");
    gtk_container_add(GTK_CONTAINER(header), make_cell("Item", 28, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Qty", 8, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Price", 12, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Amount", 14, 1.0f));
    gtk_container_add(GTK_CONTAINER(root), header);

    pos_cart_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(pos_cart_list), GTK_SELECTION_SINGLE);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), pos_cart_list);
    gtk_container_add(GTK_CONTAINER(root), scroll);

    cartbtns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(cartbtns), make_button("Remove selected line", "btn-delete", G_CALLBACK(on_pos_remove)));
    gtk_container_add(GTK_CONTAINER(cartbtns), make_button("Clear cart", "btn-neutral", G_CALLBACK(on_pos_clear)));
    gtk_container_add(GTK_CONTAINER(root), cartbtns);

    pos_total_label = gtk_label_new("Total: 0.00");
    add_class(pos_total_label, "pos-total");
    pos_change_label = gtk_label_new("Change: -");
    add_class(pos_change_label, "pos-total");
    pos_paid = make_entry("Amount paid", 14);
    g_signal_connect(pos_paid, "changed", G_CALLBACK(on_pos_paid_changed), NULL);

    totals = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 24);
    gtk_box_pack_start(GTK_BOX(totals), pos_total_label, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(totals), pos_change_label, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(root), totals);

    payrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(payrow), gtk_label_new("Amount paid:"));
    gtk_container_add(GTK_CONTAINER(payrow), pos_paid);
    gtk_container_add(GTK_CONTAINER(root), payrow);

    actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(actions), make_button("Complete sale", "btn-in", G_CALLBACK(on_pos_complete)));
    gtk_container_add(GTK_CONTAINER(actions), make_button("Close", "btn-neutral", G_CALLBACK(on_pos_close)));
    gtk_container_add(GTK_CONTAINER(root), actions);

    pos_status = gtk_label_new("Choose an item, enter the quantity and click Add to cart.");
    gtk_label_set_xalign(GTK_LABEL(pos_status), 0.0f);
    add_class(pos_status, "status");
    gtk_container_add(GTK_CONTAINER(root), pos_status);

    pos_fill_combo();
    pos_refresh_cart();
    gtk_widget_show_all(pos_win);
}

static void on_sales(GtkButton *b, gpointer d) {
    GtkWidget *root, *title, *monthrow, *sortrow, *header, *scroll, *actions;
    char ytext[16];
    (void)b; (void)d;

    if (sales_win) gtk_widget_destroy(sales_win);

    sales_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(sales_win), "Sales History");
    gtk_window_set_transient_for(GTK_WINDOW(sales_win), GTK_WINDOW(main_window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(sales_win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(sales_win), 780, 480);
    g_signal_connect(sales_win, "destroy", G_CALLBACK(on_sales_destroyed), NULL);

    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    add_class(root, "root");
    gtk_container_add(GTK_CONTAINER(sales_win), root);

    title = gtk_label_new("Sales History");
    add_class(title, "title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_container_add(GTK_CONTAINER(root), title);

    /* sort by month: choose a month and a year */
    monthrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(monthrow), gtk_label_new("Month:"));
    sales_month = gtk_combo_box_text_new();
    fill_month_combo(sales_month);
    gtk_container_add(GTK_CONTAINER(monthrow), sales_month);
    gtk_container_add(GTK_CONTAINER(monthrow), gtk_label_new("Year:"));
    year_text(ytext, sizeof ytext);
    sales_year = make_entry("YYYY", 6);
    gtk_entry_set_text(GTK_ENTRY(sales_year), ytext);
    gtk_container_add(GTK_CONTAINER(monthrow), sales_year);
    gtk_container_add(GTK_CONTAINER(root), monthrow);

    /* or sort by date: type one date (that day) or two dates (a range) */
    sortrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(sortrow), gtk_label_new("or Date from:"));
    sales_from = make_entry("YYYY-MM-DD", 12);
    g_signal_connect(sales_from, "activate", G_CALLBACK(on_sales_dates), NULL);
    gtk_container_add(GTK_CONTAINER(sortrow), sales_from);
    gtk_container_add(GTK_CONTAINER(sortrow), gtk_label_new("to:"));
    sales_to = make_entry("YYYY-MM-DD", 12);
    g_signal_connect(sales_to, "activate", G_CALLBACK(on_sales_dates), NULL);
    gtk_container_add(GTK_CONTAINER(sortrow), sales_to);
    gtk_container_add(GTK_CONTAINER(sortrow), make_button("Show dates", "btn-update", G_CALLBACK(on_sales_dates)));
    gtk_container_add(GTK_CONTAINER(sortrow), make_button("Show all", "btn-neutral", G_CALLBACK(on_sales_all)));
    gtk_container_add(GTK_CONTAINER(root), sortrow);

    g_signal_connect(sales_month, "changed", G_CALLBACK(on_sales_show), NULL);
    g_signal_connect(sales_year, "activate", G_CALLBACK(on_sales_show), NULL);

    header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    add_class(header, "list-header");
    gtk_container_add(GTK_CONTAINER(header), make_cell("Receipt", 8, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Date", 20, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Items", 7, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Total", 12, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Paid", 12, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Change", 12, 1.0f));
    gtk_container_add(GTK_CONTAINER(root), header);

    sales_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(sales_list), GTK_SELECTION_SINGLE);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), sales_list);
    gtk_container_add(GTK_CONTAINER(root), scroll);

    actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(actions), make_button("Print receipt", "btn-info", G_CALLBACK(on_sales_receipt)));
    gtk_container_add(GTK_CONTAINER(root), actions);

    sales_status = gtk_label_new("Select a sale to print its receipt.");
    gtk_label_set_xalign(GTK_LABEL(sales_status), 0.0f);
    add_class(sales_status, "status");
    gtk_container_add(GTK_CONTAINER(root), sales_status);

    refresh_sales();
    gtk_widget_show_all(sales_win);
}

static void load_css(void) {
    GtkCssProvider *p = gtk_css_provider_new();
    GError *err = NULL;
    if (!gtk_css_provider_load_from_path(p, CSS_FILE, &err)) {
        g_warning("Could not load %s: %s", CSS_FILE, err->message);
        g_error_free(err);
    }
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(), GTK_STYLE_PROVIDER(p),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(p);
}

static void activate(GtkApplication *app, gpointer d) {
    GtkWidget *root, *title, *header, *scroll, *form, *buttons, *stockrow, *salesrow, *footer;
    (void)d;

    load_css();

    main_window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(main_window), "Inventory Management System");
    gtk_window_set_default_size(GTK_WINDOW(main_window), 900, 740);

    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    add_class(root, "root");
    gtk_container_add(GTK_CONTAINER(main_window), root);

    title = gtk_label_new("Inventory Management System");
    add_class(title, "title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_container_add(GTK_CONTAINER(root), title);

    search_entry = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(search_entry),
                                   "Search by name or ID...");
    g_signal_connect(search_entry, "search-changed",
                     G_CALLBACK(on_search_changed), NULL);
    gtk_container_add(GTK_CONTAINER(root), search_entry);

    header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    add_class(header, "list-header");
    gtk_container_add(GTK_CONTAINER(header), make_cell("ID", 6, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Name", 28, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Quantity", 10, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Price", 10, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Status", 10, 0.5f));
    gtk_container_add(GTK_CONTAINER(root), header);

    list_box = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list_box), GTK_SELECTION_SINGLE);
    g_signal_connect(list_box, "row-selected", G_CALLBACK(on_row_selected), NULL);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), list_box);
    gtk_container_add(GTK_CONTAINER(root), scroll);

    form = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    e_id    = make_entry("ID", 6);
    e_name  = make_entry("Item name", 24);
    e_qty   = make_entry("Quantity", 8);
    e_price = make_entry("Price", 8);
    gtk_box_pack_start(GTK_BOX(form), e_id, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(form), e_name, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(form), e_qty, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(form), e_price, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(root), form);

    buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(buttons), make_button("Add", "btn-add", G_CALLBACK(on_add)));
    gtk_container_add(GTK_CONTAINER(buttons), make_button("Update", "btn-update", G_CALLBACK(on_update)));
    gtk_container_add(GTK_CONTAINER(buttons), make_button("Delete", "btn-delete", G_CALLBACK(on_delete)));
    gtk_container_add(GTK_CONTAINER(buttons), make_button("Clear", "btn-neutral", G_CALLBACK(on_clear)));
    gtk_container_add(GTK_CONTAINER(buttons), make_button("Export CSV", "btn-neutral", G_CALLBACK(on_export)));
    gtk_container_add(GTK_CONTAINER(root), buttons);

    /* NEW: stock in / out row */
    stockrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    e_amount = make_entry("Amount", 8);
    e_reason = make_entry("Reason (optional)", 20);
    gtk_box_pack_start(GTK_BOX(stockrow), e_amount, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(stockrow), e_reason, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(stockrow), make_button("Stock In", "btn-in", G_CALLBACK(on_stock_in)), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(stockrow), make_button("Stock Out", "btn-out", G_CALLBACK(on_stock_out)), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(stockrow), make_button("History", "btn-info", G_CALLBACK(on_history)), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(stockrow), make_button("Reports", "btn-info", G_CALLBACK(on_reports)), FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(root), stockrow);

    /* NEW: point of sale, sales history, printable report */
    salesrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(salesrow), make_button("Point of Sale", "btn-pos", G_CALLBACK(on_pos)));
    gtk_container_add(GTK_CONTAINER(salesrow), make_button("Sales History", "btn-info", G_CALLBACK(on_sales)));
    gtk_container_add(GTK_CONTAINER(salesrow), make_button("Print Report", "btn-print", G_CALLBACK(on_print_report)));
    gtk_container_add(GTK_CONTAINER(salesrow), make_button("Monthly Report", "btn-print", G_CALLBACK(on_monthly_report)));
    gtk_container_add(GTK_CONTAINER(root), salesrow);

    footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    status_label = gtk_label_new("Ready.");
    gtk_label_set_xalign(GTK_LABEL(status_label), 0.0f);
    add_class(status_label, "status");
    total_label = gtk_label_new("");
    add_class(total_label, "total");
    gtk_box_pack_start(GTK_BOX(footer), status_label, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(footer), total_label, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(root), footer);

    refresh_list();
    gtk_widget_show_all(main_window);
}

int main(int argc, char **argv) {
    GtkApplication *app;
    int status;

    if (db_open(DB_FILE) != 0) {
        fprintf(stderr, "Failed to open database %s\n", DB_FILE);
        return 1;
    }

    app = gtk_application_new("edu.school.inventory", G_APPLICATION_FLAGS_NONE);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);

    db_close();
    return status;
}
