#!/data/data/com.termux/files/usr/bin/bash
set -Eeuo pipefail

REPO="xlients112/hyprland-termux"
VERSION="0.57.0"
DEB_NAME="hyprland-termux_${VERSION}_aarch64.deb"
DEB_URL="https://github.com/${REPO}/releases/download/v${VERSION}/${DEB_NAME}"
HELPER_URL="https://raw.githubusercontent.com/${REPO}/main/hypr-proot"

log()  { printf "\n\033[1;36m==> %s\033[0m\n" "$*"; }
warn() { printf "\033[1;33m[WARN] %s\033[0m\n" "$*" >&2; }
die()  { printf "\033[1;31m[ERROR] %s\033[0m\n" "$*" >&2; exit 1; }

trap 'rc=$?; if [ "$rc" -ne 0 ]; then echo "[ERROR] Installer failed at line $LINENO (exit $rc)."; fi' ERR

[ -n "${PREFIX:-}" ] || die "Not running inside Termux."
[ -d "$PREFIX/etc/apt" ] || die "Termux package environment not found."

ARCH="$(uname -m)"
[ "$ARCH" = "aarch64" ] || die "This release only provides aarch64 binaries. Detected: $ARCH"

log "1/6 - Preparing Termux repositories"
pkg update -y
pkg install -y x11-repo tur-repo
pkg update -y

log "2/6 - Installing base dependencies"
pkg install -y curl ca-certificates termux-x11-nightly virglrenderer-android foot swaybg

pkg install -y xorg-xwayland || warn "XWayland unavailable; optional."

has_pkg() {
    apt-cache show "$1" >/dev/null 2>&1
}

install_optional() {
    local p
    for p in "$@"; do
        if has_pkg "$p"; then
            echo "Installing $p..."
            pkg install -y "$p" || warn "Failed to install $p"
        else
            warn "Package unavailable: $p"
        fi
    done
}

log "3/6 - Detecting GPU"

GPU_INFO="$(
    {
        getprop ro.hardware.egl 2>/dev/null || true
        getprop ro.hardware.vulkan 2>/dev/null || true
        getprop ro.board.platform 2>/dev/null || true
        getprop ro.hardware 2>/dev/null || true
        dumpsys SurfaceFlinger 2>/dev/null | grep -i -m3 -E "GLES:|Vulkan|GPU" || true
    } | tr "[:upper:]" "[:lower:]"
)"

GPU="generic"

if echo "$GPU_INFO" | grep -q "adreno" || [ -e /dev/kgsl-3d0 ]; then
    GPU="adreno"
elif echo "$GPU_INFO" | grep -q "mali" || [ -e /dev/mali0 ]; then
    GPU="mali"
elif echo "$GPU_INFO" | grep -qE "xclipse|samsung"; then
    GPU="generic"
fi

echo "GPU profile: $GPU"
echo "$GPU_INFO"

mkdir -p "$PREFIX/share/vulkan/icd.d"

case "$GPU" in
    mali)
        log "Preparing Mali / ANGLE / Vulkan wrapper"

        install_optional angle-android vulkan-loader-generic

        WRAPPER_OK=0

        for p in pipetto-crypto-vulkan-icd-wrapper vulkan-wrapper-android mesa-vulkan-icd-wrapper; do
            if has_pkg "$p"; then
                if pkg install -y "$p"; then
                    WRAPPER_OK=1
                    break
                fi
            fi
        done

        if [ -f "$PREFIX/lib/libvulkan_wrapper.so" ]; then
            cat > "$PREFIX/share/vulkan/icd.d/wrapper_icd.aarch64.json" <<EOF
{
  "file_format_version": "1.0.0",
  "ICD": {
    "library_path": "$PREFIX/lib/libvulkan_wrapper.so",
    "api_version": "1.3.0"
  }
}
EOF
            WRAPPER_OK=1
            echo "Vulkan wrapper library and ICD manifest found."
        elif [ -f "$PREFIX/share/vulkan/icd.d/wrapper_icd.aarch64.json" ]; then
            echo "Existing wrapper ICD manifest found."
            WRAPPER_OK=1
        fi

        if [ "$WRAPPER_OK" -eq 0 ]; then
            warn "No compatible Mali Vulkan wrapper package/library found."
            warn "Pipetto-crypto wrapper must be installed separately."
            warn "Mali hardware acceleration is NOT configured yet."
        fi
        ;;

    adreno)
        log "Preparing Adreno / Turnip / Zink"

        install_optional vulkan-loader-generic mesa-vulkan-icd-freedreno

        if ! has_pkg mesa-zink-vulkan-icd-freedreno; then
            install_optional mesa-zink
        else
            install_optional mesa-zink-vulkan-icd-freedreno
        fi

        if [ -f "$PREFIX/share/vulkan/icd.d/freedreno_icd.aarch64.json" ]; then
            echo "Freedreno Vulkan ICD found."
        else
            warn "Freedreno ICD manifest not found. Turnip is not ready."
        fi
        ;;

    *)
        log "Preparing generic Android GPU / ANGLE / VirGL"
        install_optional angle-android vulkan-loader-generic
        warn "Unknown GPU vendor. Hardware acceleration requires manual driver verification."
        ;;
esac

log "4/6 - Installing Hyprland"

TMP_DEB="$PREFIX/tmp/$DEB_NAME"
mkdir -p "$PREFIX/tmp"

curl --retry 3 --retry-all-errors -fL "$DEB_URL" -o "$TMP_DEB"
[ -s "$TMP_DEB" ] || die "Downloaded DEB is empty."

dpkg-deb --info "$TMP_DEB" >/dev/null || die "Invalid DEB package."
pkg install -y "$TMP_DEB"
rm -f "$TMP_DEB"

command -v hypstart >/dev/null || warn "hypstart command not found."
command -v start-hyprland >/dev/null || warn "start-hyprland command not found."

log "5/6 - Installing hypr-proot helper"

if curl --retry 2 -fsSL "$HELPER_URL" -o "$PREFIX/bin/hypr-proot"; then
    chmod +x "$PREFIX/bin/hypr-proot"
    echo "hypr-proot installed."
else
    warn "hypr-proot download failed; skipping."
fi

log "6/6 - Installing default Lua configuration"

mkdir -p "$HOME/.config/hypr"

DEFAULT_LUA="$PREFIX/share/hypr/hyprland.lua"
USER_LUA="$HOME/.config/hypr/hyprland.lua"

if [ ! -f "$USER_LUA" ]; then
    if [ -f "$DEFAULT_LUA" ]; then
        cp "$DEFAULT_LUA" "$USER_LUA"
    else
        warn "Default Lua configuration not found."
    fi
else
    echo "Existing Lua configuration preserved."
fi

log "Checking installed package state"
dpkg --audit || true

echo
echo "========================================"
echo " Installation process completed"
echo " GPU profile: $GPU"
echo "========================================"

case "$GPU" in
    mali)
        if [ -f "$PREFIX/lib/libvulkan_wrapper.so" ]; then
            echo "Mali wrapper library: FOUND"
        else
            echo "Mali wrapper library: MISSING"
        fi
        echo "Expected rendering: VirPipe -> ANGLE Vulkan -> Mali"
        ;;
    adreno)
        echo "Expected rendering: Zink -> Turnip -> Adreno"
        ;;
    *)
        echo "Expected rendering: Generic VirGL / ANGLE"
        ;;
esac

echo
echo "Next: verify Vulkan ICD, EGL renderer and GPU acceleration."
echo "Read GPU_SETUP.md before launching hypstart."
