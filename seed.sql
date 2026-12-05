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
CREATE TABLE IF NOT EXISTS sales (
  id INTEGER PRIMARY KEY AUTOINCREMENT, created_at TEXT NOT NULL,
  total REAL NOT NULL CHECK(total >= 0), paid REAL NOT NULL CHECK(paid >= 0),
  change_amt REAL NOT NULL CHECK(change_amt >= 0));
CREATE TABLE IF NOT EXISTS sale_items (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  sale_id INTEGER NOT NULL REFERENCES sales(id) ON DELETE CASCADE,
  item_id INTEGER NOT NULL, name TEXT NOT NULL,
  quantity INTEGER NOT NULL CHECK(quantity > 0), price REAL NOT NULL CHECK(price >= 0));
INSERT OR IGNORE INTO sales(id, created_at, total, paid, change_amt) VALUES
 (1,'2026-11-24 15:20:00',46598.50,47000.00,401.50),
 (2,'2026-11-27 11:05:00',1700.00,2000.00,300.00);
INSERT OR IGNORE INTO sale_items(id, sale_id, item_id, name, quantity, price) VALUES
 (1,1,101,'Laptop',1,45999.00),
 (2,1,102,'Wireless Mouse',1,599.50),
 (3,2,103,'USB Keyboard',2,850.00);
