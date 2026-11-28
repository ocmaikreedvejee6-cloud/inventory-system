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
        " created_at TEXT NOT NULL);";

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

int db_list_movements(int item_id, move_cb cb, void *user) {
    sqlite3_stmt *st;
    struct Movement m;

    if (sqlite3_prepare_v2(db,
            "SELECT m.id, m.item_id, i.name, m.delta, m.reason, m.created_at "
            "FROM movements m JOIN items i ON i.id = m.item_id "
            "WHERE (?1 = 0 OR m.item_id = ?1) ORDER BY m.id DESC;",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, item_id);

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
