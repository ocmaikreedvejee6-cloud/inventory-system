# Inventory Management System (C + GTK3 + SQLite)

## Install (Ubuntu / Debian / WSL2)
    sudo apt install build-essential pkg-config libgtk-3-dev libsqlite3-dev sqlite3

## Build and run (run from this folder so style.css is found)
    make
    sqlite3 inventory.db < seed.sql     # optional demo data
    ./inventory

## Files
- inventory_original.c : the original CLI program (untouched, for comparison)
- db.h / db.c          : SQLite layer (replaces the in-memory array)
- main.c               : GTK3 GUI
- style.css            : GTK CSS theme
- seed.sql             : demo data
