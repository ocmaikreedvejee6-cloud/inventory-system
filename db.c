#include "db.h"
#include <stdio.h>
#include <string.h>

static sqlite3 *db = NULL;

static int exec_sql(const char *sql) {
    return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK ? 0 : -1;
}

static void copy_text(char *dst, size_t size, const unsigned char *src) {
    snprintf(dst, size, "%s", src ? (const char *)src : "");
}

int db_open(const char *path) {
    const char *sql =
        "PRAGMA foreign_keys = ON;"
        "CREATE TABLE IF NOT EXISTS items ("
        " id INTEGER PRIMARY KEY,"
        " name TEXT NOT NULL,"
        " quantity INTEGER NOT NULL CHECK(quantity >= 0),"
        " price REAL NOT NULL CHECK(price >= 0));"
        "CREATE TABLE IF NOT EXISTS movements ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE,"
        " delta INTEGER NOT NULL,"
        " reason TEXT NOT NULL,"
        " created_at TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS sales ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " created_at TEXT NOT NULL,"
        " total REAL NOT NULL CHECK(total >= 0),"
        " paid REAL NOT NULL CHECK(paid >= 0),"
        " change_amt REAL NOT NULL CHECK(change_amt >= 0));"
        "CREATE TABLE IF NOT EXISTS sale_items ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " sale_id INTEGER NOT NULL REFERENCES sales(id) ON DELETE CASCADE,"
        " item_id INTEGER NOT NULL,"
        " name TEXT NOT NULL,"
        " quantity INTEGER NOT NULL CHECK(quantity > 0),"
        " price REAL NOT NULL CHECK(price >= 0));";

    if (sqlite3_open(path, &db) != SQLITE_OK) return -1;
    return exec_sql(sql);
}

void db_close(void) {
    if (db) { sqlite3_close(db); db = NULL; }
}

/* ---------- items ---------- */

int db_add_item(const struct Item *it) {
    sqlite3_stmt *st;
    int rc;

    if (sqlite3_prepare_v2(db,
            "INSERT INTO items(id, name, quantity, price) VALUES(?,?,?,?);",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, it->id);
    sqlite3_bind_text(st, 2, it->name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, it->quantity);
    sqlite3_bind_double(st, 4, it->price);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);

    if (rc == SQLITE_DONE) return 0;
    if (rc == SQLITE_CONSTRAINT) return -2;
    return -1;
}

static void fill_item(sqlite3_stmt *st, struct Item *it) {
    it->id = sqlite3_column_int(st, 0);
    copy_text(it->name, sizeof it->name, sqlite3_column_text(st, 1));
    it->quantity = sqlite3_column_int(st, 2);
    it->price = (float)sqlite3_column_double(st, 3);
}

int db_get_item(int id, struct Item *out) {
    sqlite3_stmt *st;
    int rc, result;

    if (sqlite3_prepare_v2(db,
            "SELECT id, name, quantity, price FROM items WHERE id=?;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, id);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) { fill_item(st, out); result = 0; }
    else if (rc == SQLITE_DONE) result = -3;
    else result = -1;
    sqlite3_finalize(st);
    return result;
}

/* Insert one row into the movements (history) table */
static int log_movement(int id, int delta, const char *reason) {
    sqlite3_stmt *st;
    int rc;

    if (sqlite3_prepare_v2(db,
            "INSERT INTO movements(item_id, delta, reason, created_at) "
            "VALUES(?,?,?,datetime('now','localtime'));",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, id);
    sqlite3_bind_int(st, 2, delta);
    sqlite3_bind_text(st, 3, reason, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? 0 : -1;
}

int db_update_item(const struct Item *it) {
    struct Item old;
    sqlite3_stmt *st;
    int rc, found;

    found = db_get_item(it->id, &old);
    if (found != 0) return found;           /* -3 not found, -1 error */

    if (exec_sql("BEGIN;") != 0) return -1;

    if (sqlite3_prepare_v2(db,
            "UPDATE items SET name=?, quantity=?, price=? WHERE id=?;",
            -1, &st, NULL) != SQLITE_OK) { exec_sql("ROLLBACK;"); return -1; }
    sqlite3_bind_text(st, 1, it->name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, it->quantity);
    sqlite3_bind_double(st, 3, it->price);
    sqlite3_bind_int(st, 4, it->id);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { exec_sql("ROLLBACK;"); return -1; }

    if (old.quantity != it->quantity &&
        log_movement(it->id, it->quantity - old.quantity, "Manual edit") != 0) {
        exec_sql("ROLLBACK;");
        return -1;
    }
    return exec_sql("COMMIT;") == 0 ? 0 : -1;
}

int db_delete_item(int id) {
    sqlite3_stmt *st;
    int rc;

    if (sqlite3_prepare_v2(db, "DELETE FROM items WHERE id=?;",
                           -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, id);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);

    if (rc != SQLITE_DONE) return -1;
    return sqlite3_changes(db) > 0 ? 0 : -3;   /* history rows are deleted by ON DELETE CASCADE */
}

int db_list_items(const char *filter, item_cb cb, void *user) {
    sqlite3_stmt *st;
    char pattern[128];
    struct Item it;

    if (sqlite3_prepare_v2(db,
            "SELECT id, name, quantity, price FROM items "
            "WHERE name LIKE ?1 OR CAST(id AS TEXT) LIKE ?1 ORDER BY id;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    snprintf(pattern, sizeof pattern, "%%%s%%", filter ? filter : "");
    sqlite3_bind_text(st, 1, pattern, -1, SQLITE_TRANSIENT);

    while (sqlite3_step(st) == SQLITE_ROW) {
        fill_item(st, &it);
        cb(&it, user);
    }
    sqlite3_finalize(st);
    return 0;
}

double db_total_value(void) {
    sqlite3_stmt *st;
    double total = 0.0;

    if (sqlite3_prepare_v2(db,
            "SELECT COALESCE(SUM(quantity * price), 0) FROM items;",
            -1, &st, NULL) != SQLITE_OK) return 0.0;
    if (sqlite3_step(st) == SQLITE_ROW) total = sqlite3_column_double(st, 0);
    sqlite3_finalize(st);
    return total;
}

static void csv_name(FILE *f, const char *name) {
    fputc('"', f);
    for (const char *p = name; *p; p++) {
        if (*p == '"') fputc('"', f);
        fputc(*p, f);
    }
    fputc('"', f);
}

int db_export_csv(const char *path) {
    FILE *f = fopen(path, "w");
    sqlite3_stmt *st;

    if (!f) return -1;
    fprintf(f, "ID,Name,Quantity,Price,Status\n");

    if (sqlite3_prepare_v2(db,
            "SELECT id, name, quantity, price FROM items ORDER BY id;",
            -1, &st, NULL) != SQLITE_OK) { fclose(f); return -1; }

    while (sqlite3_step(st) == SQLITE_ROW) {
        struct Item it;
        fill_item(st, &it);
        fprintf(f, "%d,", it.id);
        csv_name(f, it.name);
        fprintf(f, ",%d,%.2f,%s\n", it.quantity, it.price,
                it.quantity <= LOW_STOCK_THRESHOLD ? "LOW STOCK" : "OK");
    }
    sqlite3_finalize(st);
    fclose(f);
    return 0;
}

/* ---------- NEW: stock in / stock out with history ---------- */

int db_adjust_stock(int id, int delta, const char *reason) {
    sqlite3_stmt *st;
    struct Item tmp;
    int rc, changed;

    if (exec_sql("BEGIN;") != 0) return -1;

    /* the "quantity + ?1 >= 0" check blocks stock-out below zero */
    if (sqlite3_prepare_v2(db,
            "UPDATE items SET quantity = quantity + ?1 "
            "WHERE id = ?2 AND quantity + ?1 >= 0;",
            -1, &st, NULL) != SQLITE_OK) { exec_sql("ROLLBACK;"); return -1; }
    sqlite3_bind_int(st, 1, delta);
    sqlite3_bind_int(st, 2, id);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    changed = sqlite3_changes(db);

    if (rc != SQLITE_DONE) { exec_sql("ROLLBACK;"); return -1; }
    if (changed == 0) {
        exec_sql("ROLLBACK;");
        return db_get_item(id, &tmp) == 0 ? -4 : -3;
    }

    if (log_movement(id, delta, reason) != 0) { exec_sql("ROLLBACK;"); return -1; }
    return exec_sql("COMMIT;") == 0 ? 0 : -1;
}

int db_list_movements(int item_id, const char *date_from, const char *date_to,
                      move_cb cb, void *user) {
    sqlite3_stmt *st;
    struct Movement m;

    if (sqlite3_prepare_v2(db,
            "SELECT m.id, m.item_id, i.name, m.delta, m.reason, m.created_at "
            "FROM movements m JOIN items i ON i.id = m.item_id "
            "WHERE (?1 = 0 OR m.item_id = ?1) "
            "AND (?2 = '' OR date(m.created_at) >= ?2) "
            "AND (?3 = '' OR date(m.created_at) <= ?3) "
            "ORDER BY m.created_at ASC, m.id ASC;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, item_id);
    sqlite3_bind_text(st, 2, date_from ? date_from : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, date_to ? date_to : "", -1, SQLITE_TRANSIENT);

    while (sqlite3_step(st) == SQLITE_ROW) {
        m.id = sqlite3_column_int(st, 0);
        m.item_id = sqlite3_column_int(st, 1);
        copy_text(m.item_name, sizeof m.item_name, sqlite3_column_text(st, 2));
        m.delta = sqlite3_column_int(st, 3);
        copy_text(m.reason, sizeof m.reason, sqlite3_column_text(st, 4));
        copy_text(m.created_at, sizeof m.created_at, sqlite3_column_text(st, 5));
        cb(&m, user);
    }
    sqlite3_finalize(st);
    return 0;
}

/* ---------- NEW: reports ---------- */

int db_get_report(struct Report *r) {
    sqlite3_stmt *st;

    memset(r, 0, sizeof *r);
    if (sqlite3_prepare_v2(db,
            "SELECT COUNT(*), "
            "COALESCE(SUM(quantity <= ?1), 0), "
            "COALESCE(SUM(quantity), 0), "
            "COALESCE(SUM(quantity * price), 0) FROM items;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, LOW_STOCK_THRESHOLD);
    if (sqlite3_step(st) == SQLITE_ROW) {
        r->item_count = sqlite3_column_int(st, 0);
        r->low_stock_count = sqlite3_column_int(st, 1);
        r->total_units = (long)sqlite3_column_int64(st, 2);
        r->total_value = sqlite3_column_double(st, 3);
    }
    sqlite3_finalize(st);
    return 0;
}

int db_top_items(int limit, item_cb cb, void *user) {
    sqlite3_stmt *st;
    struct Item it;

    if (sqlite3_prepare_v2(db,
            "SELECT id, name, quantity, price FROM items "
            "ORDER BY quantity * price DESC LIMIT ?1;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, limit);
    while (sqlite3_step(st) == SQLITE_ROW) {
        fill_item(st, &it);
        cb(&it, user);
    }
    sqlite3_finalize(st);
    return 0;
}

/* ---------- NEW: point of sale ---------- */

static double round2(double v) {
    return (double)(long)(v * 100.0 + 0.5) / 100.0;
}

int db_complete_sale(const struct CartLine *lines, int n, double paid, int *sale_id) {
    sqlite3_stmt *st;
    double total = 0.0, change;
    int i, rc, changed, id;
    char reason[32];

    if (n <= 0) return -6;
    for (i = 0; i < n; i++) total += lines[i].qty * (double)lines[i].price;
    total = round2(total);
    if (paid + 0.005 < total) return -5;
    change = round2(paid - total);

    if (exec_sql("BEGIN;") != 0) return -1;

    if (sqlite3_prepare_v2(db,
            "INSERT INTO sales(created_at, total, paid, change_amt) "
            "VALUES(datetime('now','localtime'), ?1, ?2, ?3);",
            -1, &st, NULL) != SQLITE_OK) { exec_sql("ROLLBACK;"); return -1; }
    sqlite3_bind_double(st, 1, total);
    sqlite3_bind_double(st, 2, paid);
    sqlite3_bind_double(st, 3, change);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { exec_sql("ROLLBACK;"); return -1; }
    id = (int)sqlite3_last_insert_rowid(db);
    snprintf(reason, sizeof reason, "Sale #%d", id);

    for (i = 0; i < n; i++) {
        /* take the stock out; refused when there is not enough */
        if (sqlite3_prepare_v2(db,
                "UPDATE items SET quantity = quantity - ?1 "
                "WHERE id = ?2 AND quantity - ?1 >= 0;",
                -1, &st, NULL) != SQLITE_OK) { exec_sql("ROLLBACK;"); return -1; }
        sqlite3_bind_int(st, 1, lines[i].qty);
        sqlite3_bind_int(st, 2, lines[i].item_id);
        rc = sqlite3_step(st);
        sqlite3_finalize(st);
        changed = sqlite3_changes(db);
        if (rc != SQLITE_DONE) { exec_sql("ROLLBACK;"); return -1; }
        if (changed == 0) {
            exec_sql("ROLLBACK;");
            *sale_id = lines[i].item_id;
            return -4;
        }

        /* keep a copy of the sold line, so the receipt still exists if the item is deleted */
        if (sqlite3_prepare_v2(db,
                "INSERT INTO sale_items(sale_id, item_id, name, quantity, price) "
                "VALUES(?1, ?2, ?3, ?4, ?5);",
                -1, &st, NULL) != SQLITE_OK) { exec_sql("ROLLBACK;"); return -1; }
        sqlite3_bind_int(st, 1, id);
        sqlite3_bind_int(st, 2, lines[i].item_id);
        sqlite3_bind_text(st, 3, lines[i].name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 4, lines[i].qty);
        sqlite3_bind_double(st, 5, lines[i].price);
        rc = sqlite3_step(st);
        sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { exec_sql("ROLLBACK;"); return -1; }

        /* the sale also appears in the transaction (stock) history */
        if (log_movement(lines[i].item_id, -lines[i].qty, reason) != 0) {
            exec_sql("ROLLBACK;");
            return -1;
        }
    }

    if (exec_sql("COMMIT;") != 0) return -1;
    *sale_id = id;
    return 0;
}

static void fill_sale(sqlite3_stmt *st, struct Sale *s) {
    s->id = sqlite3_column_int(st, 0);
    copy_text(s->created_at, sizeof s->created_at, sqlite3_column_text(st, 1));
    s->total = sqlite3_column_double(st, 2);
    s->paid = sqlite3_column_double(st, 3);
    s->change = sqlite3_column_double(st, 4);
    s->lines = sqlite3_column_int(st, 5);
}

int db_list_sales(const char *date_from, const char *date_to, sale_cb cb, void *user) {
    sqlite3_stmt *st;
    struct Sale s;

    if (sqlite3_prepare_v2(db,
            "SELECT s.id, s.created_at, s.total, s.paid, s.change_amt, "
            "(SELECT COUNT(*) FROM sale_items i WHERE i.sale_id = s.id) "
            "FROM sales s "
            "WHERE (?1 = '' OR date(s.created_at) >= ?1) "
            "AND (?2 = '' OR date(s.created_at) <= ?2) "
            "ORDER BY s.created_at ASC, s.id ASC;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_text(st, 1, date_from ? date_from : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, date_to ? date_to : "", -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        fill_sale(st, &s);
        cb(&s, user);
    }
    sqlite3_finalize(st);
    return 0;
}

int db_get_sale(int id, struct Sale *out) {
    sqlite3_stmt *st;
    int rc, result;

    if (sqlite3_prepare_v2(db,
            "SELECT s.id, s.created_at, s.total, s.paid, s.change_amt, "
            "(SELECT COUNT(*) FROM sale_items i WHERE i.sale_id = s.id) "
            "FROM sales s WHERE s.id = ?1;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, id);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) { fill_sale(st, out); result = 0; }
    else if (rc == SQLITE_DONE) result = -3;
    else result = -1;
    sqlite3_finalize(st);
    return result;
}

int db_list_sale_lines(int sale_id, saleline_cb cb, void *user) {
    sqlite3_stmt *st;
    struct SaleLine l;

    if (sqlite3_prepare_v2(db,
            "SELECT name, quantity, price FROM sale_items WHERE sale_id = ?1 ORDER BY id;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, sale_id);
    while (sqlite3_step(st) == SQLITE_ROW) {
        copy_text(l.name, sizeof l.name, sqlite3_column_text(st, 0));
        l.qty = sqlite3_column_int(st, 1);
        l.price = (float)sqlite3_column_double(st, 2);
        cb(&l, user);
    }
    sqlite3_finalize(st);
    return 0;
}

int db_sales_summary(struct SalesSummary *s) {
    sqlite3_stmt *st;

    memset(s, 0, sizeof *s);
    if (sqlite3_prepare_v2(db,
            "SELECT COUNT(*), COALESCE(SUM(total), 0) FROM sales;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        s->count = sqlite3_column_int(st, 0);
        s->revenue = sqlite3_column_double(st, 1);
    }
    sqlite3_finalize(st);
    return 0;
}

/* ---------- NEW: monthly report ---------- */

static int prepare_range(const char *sql, const char *from, const char *to, sqlite3_stmt **st) {
    if (sqlite3_prepare_v2(db, sql, -1, st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_text(*st, 1, from, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(*st, 2, to, -1, SQLITE_TRANSIENT);
    return 0;
}

int db_month_summary(const char *date_from, const char *date_to, struct MonthSummary *out) {
    sqlite3_stmt *st;

    memset(out, 0, sizeof *out);

    if (prepare_range("SELECT COUNT(*), COALESCE(SUM(total), 0) FROM sales "
                      "WHERE date(created_at) >= ?1 AND date(created_at) <= ?2;",
                      date_from, date_to, &st) != 0) return -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out->sales_count = sqlite3_column_int(st, 0);
        out->revenue = sqlite3_column_double(st, 1);
    }
    sqlite3_finalize(st);

    if (prepare_range("SELECT COALESCE(SUM(i.quantity), 0) FROM sale_items i "
                      "JOIN sales s ON s.id = i.sale_id "
                      "WHERE date(s.created_at) >= ?1 AND date(s.created_at) <= ?2;",
                      date_from, date_to, &st) != 0) return -1;
    if (sqlite3_step(st) == SQLITE_ROW) out->units_sold = (long)sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);

    if (prepare_range("SELECT COUNT(*), "
                      "COALESCE(SUM(CASE WHEN delta > 0 THEN delta ELSE 0 END), 0), "
                      "COALESCE(SUM(CASE WHEN delta < 0 THEN -delta ELSE 0 END), 0) "
                      "FROM movements "
                      "WHERE date(created_at) >= ?1 AND date(created_at) <= ?2;",
                      date_from, date_to, &st) != 0) return -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out->transactions = sqlite3_column_int(st, 0);
        out->stock_in = (long)sqlite3_column_int64(st, 1);
        out->stock_out = (long)sqlite3_column_int64(st, 2);
    }
    sqlite3_finalize(st);
    return 0;
}

int db_list_items_sold(const char *date_from, const char *date_to, sold_cb cb, void *user) {
    sqlite3_stmt *st;
    struct SoldItem s;

    if (prepare_range("SELECT i.name, SUM(i.quantity), SUM(i.quantity * i.price) "
                      "FROM sale_items i JOIN sales sl ON sl.id = i.sale_id "
                      "WHERE date(sl.created_at) >= ?1 AND date(sl.created_at) <= ?2 "
                      "GROUP BY i.item_id, i.name "
                      "ORDER BY SUM(i.quantity * i.price) DESC;",
                      date_from, date_to, &st) != 0) return -1;
    while (sqlite3_step(st) == SQLITE_ROW) {
        copy_text(s.name, sizeof s.name, sqlite3_column_text(st, 0));
        s.qty = (long)sqlite3_column_int64(st, 1);
        s.amount = sqlite3_column_double(st, 2);
        cb(&s, user);
    }
    sqlite3_finalize(st);
    return 0;
}
