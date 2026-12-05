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
/* item_id 0 = all items; date_from / date_to as YYYY-MM-DD, "" = no limit; rows are in date order */
int  db_list_movements(int item_id, const char *date_from, const char *date_to, move_cb cb, void *user);

/* NEW: reports */
int  db_get_report(struct Report *r);
int  db_top_items(int limit, item_cb cb, void *user);          /* most valuable stock first */

/* NEW: point of sale, sales history, receipts */
struct CartLine {
    int item_id;
    char name[50];
    int qty;
    float price;
};

struct Sale {
    int id;
    char created_at[24];
    double total;
    double paid;
    double change;
    int lines;
};

struct SaleLine {
    char name[50];
    int qty;
    float price;
};

struct SalesSummary {
    int count;
    double revenue;
};

/* db_complete_sale: 0 = OK (*sale_id = new sale number), -1 = database error,
   -4 = not enough stock (*sale_id = the item ID), -5 = payment below total, -6 = empty cart */
int  db_complete_sale(const struct CartLine *lines, int n, double paid, int *sale_id);

typedef void (*sale_cb)(const struct Sale *s, void *user);
int  db_list_sales(const char *date_from, const char *date_to, sale_cb cb, void *user);
int  db_get_sale(int id, struct Sale *out);

typedef void (*saleline_cb)(const struct SaleLine *l, void *user);
int  db_list_sale_lines(int sale_id, saleline_cb cb, void *user);

int  db_sales_summary(struct SalesSummary *s);

/* NEW: monthly report (date_from / date_to as YYYY-MM-DD) */
struct MonthSummary {
    int sales_count;
    double revenue;
    long units_sold;
    long stock_in;       /* units added by stock in and manual edits */
    long stock_out;      /* units removed (includes units sold) */
    int transactions;    /* number of stock movements */
};

struct SoldItem {
    char name[50];
    long qty;
    double amount;
};

int  db_month_summary(const char *date_from, const char *date_to, struct MonthSummary *out);

typedef void (*sold_cb)(const struct SoldItem *s, void *user);
int  db_list_items_sold(const char *date_from, const char *date_to, sold_cb cb, void *user);

#endif
