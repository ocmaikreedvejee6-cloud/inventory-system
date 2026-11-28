#!/bin/bash
# Run inside the MSYS2 UCRT64 terminal, from the project folder:  bash package.sh
set -e

PREFIX=/ucrt64
OUT=dist/Inventory
BIN=$OUT/bin

rm -rf dist
mkdir -p "$BIN" "$OUT/share" "$OUT/lib"

echo "== 1. Building inventory.exe (no console window) =="
gcc -std=c11 -Wall -Wextra main.c db.c -o "$BIN/inventory.exe" \
    $(pkg-config --cflags --libs gtk+-3.0 sqlite3) -mwindows

echo "== 2. Copying GTK data files =="
cp -r $PREFIX/lib/gdk-pixbuf-2.0 "$OUT/lib/"
mkdir -p "$OUT/share/glib-2.0"
cp -r $PREFIX/share/glib-2.0/schemas "$OUT/share/glib-2.0/"
mkdir -p "$OUT/share/icons"
cp -r $PREFIX/share/icons/Adwaita "$OUT/share/icons/"
cp -r $PREFIX/share/icons/hicolor "$OUT/share/icons/"

echo "== 3. Copying required DLLs =="
{
  ldd "$BIN/inventory.exe"
  find "$OUT/lib/gdk-pixbuf-2.0" -name '*.dll' -exec ldd {} \;
} | grep -i "$PREFIX" | awk '{print $3}' | sort -u | while read -r dll; do
  cp -n "$dll" "$BIN/"
done

echo "== 4. Copying app files =="
cp style.css "$BIN/"
sqlite3 "$BIN/inventory.db" < seed.sql

echo
echo "DONE. Double-click:  dist/Inventory/bin/inventory.exe"
echo "To share: zip the dist/Inventory folder."