#!/usr/bin/env bash
# Builds the relocatable folder that the Windows installer ships: dist/GTKibitz.
#
# The GTK runtime is copied from MSYS2 UCRT64 next to the exe. That layout is what the
# MSYS2 libraries expect: they derive their data prefix from the DLL's own location, so
# lib/gdk-pixbuf-2.0/.../loaders and share/glib-2.0/schemas resolve inside the bundle.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build-release}"
OUT="$ROOT/dist/GTKibitz"
PREFIX="${MSYS2_PREFIX:-${MSYSTEM_PREFIX:-/c/msys64/ucrt64}}"
PREFIX="${PREFIX%/}"
EXE="$BUILD_DIR/GtkmmApp.exe"

if [ ! -f "$EXE" ]; then
    printf 'error: %s not found — build it first:\n  cmake --build %s\n' "$EXE" "$BUILD_DIR" >&2
    exit 1
fi

if [ ! -d "$PREFIX" ]; then
    printf 'error: MSYS2 UCRT64 prefix not found at %s\n' "$PREFIX" >&2
    printf 'Set MSYS2_PREFIX if it lives somewhere else.\n' >&2
    exit 1
fi

rm -rf "$OUT"
mkdir -p "$OUT"

cp "$EXE" "$OUT/GTKibitz.exe"
if command -v strip >/dev/null 2>&1; then
    strip --strip-unneeded "$OUT/GTKibitz.exe"
fi
cp -r "$BUILD_DIR/static" "$OUT/static"

# ldd prints MSYS2 paths either as /c/msys64/ucrt64/bin/... or as /ucrt64/bin/...
resolve_dep() {
    local path="$1"
    if [ -f "$path" ]; then
        printf '%s\n' "$path"
        return 0
    fi
    case "$path" in
        /ucrt64/*) printf '%s\n' "$PREFIX/${path#/ucrt64/}" ;;
        /mingw64/*) printf '%s\n' "$PREFIX/${path#/mingw64/}" ;;
        *) return 1 ;;
    esac
}

collect_deps() {
    ldd "$1" 2>/dev/null | awk '/=>/ {print $3}' |
        { grep -E "^(${PREFIX}|/ucrt64|/mingw64|/c/msys64/ucrt64)/" || true; } | sort -u
}

copy_dep() {
    local resolved base
    resolved="$(resolve_dep "$1")" || return 0
    base="$(basename "$resolved")"
    [ -f "$OUT/$base" ] || cp "$resolved" "$OUT/"
}

while IFS= read -r dep; do
    copy_dep "$dep"
done < <(collect_deps "$EXE")

# gdk-pixbuf loads the SVG/PNG/GIF loaders by name from loaders.cache. Their dependency
# closure is not part of the exe's, so walk the loader DLLs too.
LOADER_SRC="$PREFIX/lib/gdk-pixbuf-2.0/2.10.0/loaders"
LOADER_DST="$OUT/lib/gdk-pixbuf-2.0/2.10.0/loaders"
mkdir -p "$LOADER_DST"
cp "$LOADER_SRC"/*.dll "$LOADER_DST/"
cp "$PREFIX/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache" "$OUT/lib/gdk-pixbuf-2.0/2.10.0/"

for loader in "$LOADER_DST"/*.dll; do
    while IFS= read -r dep; do
        copy_dep "$dep"
    done < <(collect_deps "$loader")
done

# Data the relocatable gdk-pixbuf/GLib/GTK runtime looks up under its prefix.
mkdir -p "$OUT/share/glib-2.0" "$OUT/share/icons" "$OUT/etc"
cp -r "$PREFIX/share/glib-2.0/schemas" "$OUT/share/glib-2.0/"
cp -r "$PREFIX/share/icons/Adwaita" "$OUT/share/icons/"
if [ -d "$PREFIX/share/icons/hicolor" ]; then
    cp -r "$PREFIX/share/icons/hicolor" "$OUT/share/icons/"
fi
if command -v gtk4-update-icon-cache >/dev/null 2>&1; then
    for theme in Adwaita hicolor; do
        if [ -d "$OUT/share/icons/$theme" ]; then
            gtk4-update-icon-cache -q -t -f "$OUT/share/icons/$theme" || true
        fi
    done
fi
cp -r "$PREFIX/etc/fonts" "$OUT/etc/"
if [ -d "$PREFIX/share/fontconfig" ]; then
    cp -r "$PREFIX/share/fontconfig" "$OUT/share/"
fi

# License texts for the bundled runtime, plus the notice that points at them.
cp "$ROOT/packaging/windows/THIRD-PARTY-NOTICES.txt" "$OUT/"
mkdir -p "$OUT/licenses"
for pkg in gtk4 gtkmm-4.0 glib2 glibmm-2.68 gdk-pixbuf2 cairo cairomm-1.16 pango \
           pangomm-2.48 harfbuzz freetype fontconfig librsvg libsigc++-3.0 \
           adwaita-icon-theme libxml2 libpng libjpeg-turbo libtiff libwebp zlib \
           libiconv gettext-runtime; do
    if [ -d "$PREFIX/share/licenses/$pkg" ]; then
        cp -r "$PREFIX/share/licenses/$pkg" "$OUT/licenses/"
    fi
done

if ! compgen -G "$OUT/libgtk-4-*.dll" >/dev/null; then
    printf 'error: no GTK4 DLLs copied into %s (check MSYS2_PREFIX=%s)\n' "$OUT" "$PREFIX" >&2
    exit 1
fi

printf 'bundle: %s\n' "$OUT"
du -sh "$OUT"
