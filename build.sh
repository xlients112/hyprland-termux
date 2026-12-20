#!/data/data/com.termux/files/usr/bin/bash
set -Eeuo pipefail

SRC="$HOME/hyprland"
PACK="$HOME/hyprland-pack"
PREFIX="${PREFIX:-/data/data/com.termux/files/usr/bin/..}"
PREFIX="$(cd "$PREFIX" && pwd)"
USR="$PACK/data/data/com.termux/files/usr"
LIB="$PREFIX/lib"
PRIV="$USR/lib/hyprland-termux"
TERMUX_PRIV="$PREFIX/lib/hyprland-termux"

command -v readelf >/dev/null || { echo "readelf tidak tersedia"; exit 1; }
command -v dpkg-deb >/dev/null || { echo "dpkg-deb tidak tersedia"; exit 1; }
command -v patchelf >/dev/null || { echo "patchelf tidak tersedia (pkg install patchelf)"; exit 1; }

[[ -d "$SRC/bin" && -d "$SRC/lib" ]] || exit 1
[[ -f "$PACK/DEBIAN/control" ]] || exit 1

VERSION="$(sed -n 's/^Version: *//p' "$PACK/DEBIAN/control" | head -1)"
ARCH="$(sed -n 's/^Architecture: *//p' "$PACK/DEBIAN/control" | head -1)"
[[ -n "$VERSION" && -n "$ARCH" ]] || exit 1

OUT="$HOME/hyprland-termux_${VERSION}_${ARCH}_newsync.deb"

log() { printf '\n==> %s\n' "$*"; }
die() { echo "ERROR: $*" >&2; exit 1; }

# Library sistem/platform yang tidak boleh dibundel (pastikan terdaftar di DEBIAN/control)
is_system() {
    case "$1" in
        libc.so|libm.so|libdl.so|liblog.so|libandroid.so|\
        libc++_shared.so|libc++abi.so|\
        libEGL.so*|libGLESv*.so*|libGLX.so*|libOpenGL.so*|\
        libvulkan.so*|libgbm.so*|libdrm.so*)
            return 0 ;;
    esac
    return 1
}

# Salin symlink dan target final dari PREFIX/lib
copy_chain() {
    local name="$1"
    local src="$LIB/$name"
    local dest_dir
    local target

    [[ -e "$src" || -L "$src" ]] || die "Dependency tidak ditemukan: $name"

    dest_dir="$(dirname "$PRIV/$name")"
    mkdir -p "$dest_dir"

    while [[ -L "$src" ]]; do
        cp -a "$src" "$dest_dir/"
        target="$(readlink "$src")"

        if [[ "$target" = /* ]]; then
            src="$target"
        else
            src="$(dirname "$src")/$target"
        fi
    done

    [[ -f "$src" ]] || die "Target library tidak valid: $src"
    cp -a "$src" "$dest_dir/"
}

declare -A SEEN=()
QUEUE=()

add_needed() {
    local name="$1"
    [[ "$name" == *.so* ]] || return 0
    is_system "$name" && return 0
    # Lewati jika merupakan library internal hasil build sendiri
    [[ -e "$USR/lib/$name" || -L "$USR/lib/$name" ]] && return 0
    [[ -n "${SEEN[$name]:-}" ]] && return 0

    SEEN["$name"]=1
    QUEUE+=("$name")
}

log "Sinkronisasi build"

for dir in bin lib share config; do
    if [[ -d "$SRC/$dir" ]]; then
        rm -rf "$USR/$dir"
        cp -a "$SRC/$dir" "$USR/"
    fi
done

[[ ! -f "$SRC/deps.txt" ]] || cp -f "$SRC/deps.txt" "$USR/deps.txt"

log "Membaca DT_NEEDED dari hasil build"

while IFS= read -r -d '' file; do
    if readelf -h "$file" >/dev/null 2>&1; then
        while IFS= read -r name; do
            add_needed "$name"
        done < <(
            readelf -d "$file" 2>/dev/null |
            sed -n 's/.*Shared library: \[\(.*\)\].*/\1/p'
        )
    fi
done < <(find "$USR/bin" "$USR/lib" -type f -print0)

log "Menyelesaikan dependency secara rekursif"

rm -rf "$PRIV"
mkdir -p "$PRIV"

index=0
while (( index < ${#QUEUE[@]} )); do
    name="${QUEUE[$index]}"
    ((index += 1))

    copy_chain "$name"

    real="$(readlink -f "$LIB/$name")"

    while IFS= read -r needed; do
        add_needed "$needed"
    done < <(
        readelf -d "$real" 2>/dev/null |
        sed -n 's/.*Shared library: \[\(.*\)\].*/\1/p'
    )
done

log "Memeriksa dependency yang belum terselesaikan"

missing=0
for name in "${!SEEN[@]}"; do
    [[ -e "$PRIV/$name" || -L "$PRIV/$name" ]] || {
        echo "MISSING: $name"
        missing=1
    }
done
(( missing == 0 )) || die "Ada dependency yang belum tersalin"

log "Menghindari duplikasi library privat/global"

for file in "$PRIV"/*.so*; do
    [[ -e "$file" || -L "$file" ]] || continue
    name="$(basename "$file")"
    rm -f "$USR/lib/$name"
done

log "Membersihkan symlink .so unversioned yang bentrok dengan paket Termux"

for sym in libmuparser.so libpugixml.so libre2.so; do
    rm -f "$USR/lib/$sym" "$PRIV/$sym"
done

log "Mengatur RUNPATH ke $TERMUX_PRIV dan \$ORIGIN"
while IFS= read -r -d '' bin; do
    if readelf -h "$bin" >/dev/null 2>&1; then
        patchelf --set-rpath "$TERMUX_PRIV:$LIB" "$bin" || die "Gagal patchelf: $bin"
    fi
done < <(find "$USR/bin" -type f -print0)

while IFS= read -r -d '' so; do
    if readelf -h "$so" >/dev/null 2>&1; then
        patchelf --set-rpath "$TERMUX_PRIV:\$ORIGIN:$LIB" "$so" || die "Gagal patchelf: $so"
    fi
done < <(find "$USR/lib" -maxdepth 1 -type f -print0)

log "Mengatur permission & membangun paket"

chmod -R u+rwX,go+rX,go-w "$PACK"
chmod 0755 "$PACK/DEBIAN"

rm -f "$OUT"
dpkg-deb -Zzstd -z3 --build "$PACK" "$OUT"

log "Verifikasi paket"

dpkg-deb --info "$OUT"
echo
echo "Conflicting unversioned symlinks check:"
dpkg-deb -c "$OUT" | grep -E '/lib/lib(muparser|pugixml|re2)\.so$' || echo "OK (tidak ada)"
echo
echo "Private libraries:"
find "$PRIV" -maxdepth 2 \( -type f -o -type l \) | sort
echo
ls -lh "$OUT"

echo
echo "BUILD SELESAI"
