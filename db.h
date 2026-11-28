#ifndef DB_H
#define DB_H

#include <sqlite3.h>

/* Items at or below this quantity are flagged as "low stock" */
#define LOW_STOCK_THRESHOLD 5

/* Same structure as the original project */
struct Item {
    int id;
    char name[50];
    int quantity;
    float price;
};

/* One row of the stock history (joined with the item name) */
struct Movement {
    int id;
    int item_id;
    char item_name[50];
    int delta;              /* +N = stock in, -N = stock out */
    char reason[64];
    char created_at[24];
};

/* Summary numbers for the reports screen */
struct Report {
    int item_count;
    int low_stock_count;
    long total_units;
    double total_value;
};

/* Return codes: 0 = OK, -1 = database error, -2 = duplicate ID,
   -3 = not found, -4 = not enough stock */
int  db_open(const char *path);
void db_close(void);

int  db_add_item(const struct Item *it);      /* original addItem()    */
int  db_update_item(const struct Item *it);   /* edit item (logs qty change) */
int  db_delete_item(int id);                  /* original deleteItem() */
int  db_get_item(int id, struct Item *out);   /* original searchItem() */

typedef void (*item_cb)(const struct Item *it, void *user);
int  db_list_items(const char *filter, item_cb cb, void *user);  /* displayItems + search */

double db_total_value(void);
int  db_export_csv(const char *path);

/* NEW: stock in / stock out with history */
int  db_adjust_stock(int id, int delta, const char *reason);
typedef void (*move_cb)(const struct Movement *m, void *user);
int  db_list_movements(int item_id, move_cb cb, void *user);   /* item_id 0 = all items */

/* NEW: reports */
int  db_get_report(struct Report *r);
int  db_top_items(int limit, item_cb cb, void *user);          /* most valuable stock first */

#endif
