CREATE TABLE IF NOT EXISTS items (
  id INTEGER PRIMARY KEY, name TEXT NOT NULL,
  quantity INTEGER NOT NULL CHECK(quantity >= 0),
  price REAL NOT NULL CHECK(price >= 0));
CREATE TABLE IF NOT EXISTS movements (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE,
  delta INTEGER NOT NULL, reason TEXT NOT NULL, created_at TEXT NOT NULL);
INSERT OR IGNORE INTO items VALUES
 (101,'Laptop',12,45999.00),(102,'Wireless Mouse',3,599.50),
 (103,'USB Keyboard',25,850.00),(104,'HDMI Cable',2,250.00),
 (105,'Monitor 24 inch',8,7999.00);
INSERT OR IGNORE INTO movements(id,item_id,delta,reason,created_at) VALUES
 (1,101,15,'Initial delivery','2026-11-20 09:00:00'),
 (2,101,-3,'Sold to customer','2026-11-22 14:30:00'),
 (3,102,10,'Supplier restock','2026-11-21 10:15:00'),
 (4,102,-7,'Sold to customer','2026-11-25 16:40:00'),
 (5,104,-3,'Damaged','2026-11-26 11:05:00');
