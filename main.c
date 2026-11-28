#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

static void on_history(GtkButton *b, gpointer d) {
    GtkWidget *win, *root, *title, *header, *scroll, *lb;
    struct Item it;
    char text[96];
    int id = 0;
    (void)b; (void)d;

    if (form_id(&id) && db_get_item(id, &it) == 0)
        snprintf(text, sizeof text, "History: %s", it.name);
    else {
        id = 0;
        snprintf(text, sizeof text, "History: all items");
    }

    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), text);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(main_window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 760, 440);

    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    add_class(root, "root");
    gtk_container_add(GTK_CONTAINER(win), root);

    title = gtk_label_new(text);
    add_class(title, "title");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_container_add(GTK_CONTAINER(root), title);

    header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    add_class(header, "list-header");
    gtk_container_add(GTK_CONTAINER(header), make_cell("Date", 20, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Item", 22, 0.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Change", 8, 1.0f));
    gtk_container_add(GTK_CONTAINER(header), make_cell("Reason", 26, 0.0f));
    gtk_container_add(GTK_CONTAINER(root), header);

    lb = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(lb), GTK_SELECTION_NONE);
    db_list_movements(id, add_move_row_cb, lb);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), lb);
    gtk_container_add(GTK_CONTAINER(root), scroll);

    gtk_widget_show_all(win);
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
    GtkWidget *root, *title, *header, *scroll, *form, *buttons, *stockrow, *footer;
    (void)d;

    load_css();

    main_window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(main_window), "Inventory Management System");
    gtk_window_set_default_size(GTK_WINDOW(main_window), 900, 680);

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
