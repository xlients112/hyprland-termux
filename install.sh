#!/data/data/com.termux/files/usr/bin/bash
set -e

REPO="xlients112/hyprland-termux"
DEB_NAME="hyprland-termux_0.57.0_aarch64.deb"
DEB_URL="https://github.com{REPO}/releases/latest/download/${DEB_NAME}"
PROOT_SCRIPT_URL="https://githubusercontent.com{REPO}/main/hypr-proot"

echo "==> [1/5] Updating Termux and enabling x11-repo & tur-repo..."
pkg update -y
pkg install -y x11-repo tur-repo

echo "==> [2/5] Detecting GPU & installing graphics dependencies..."
GPU_HW=$(getprop ro.hardware.egl 2>/dev/null || true)
[ -z "$GPU_HW" ] && GPU_HW=$(dumpsys SurfaceFlinger 2>/dev/null | grep -m1 "GLES:" || true)

if echo "$GPU_HW" | grep -qi "adreno"; then
    echo "    Detected Adreno GPU -> installing Turnip/Zink & Vulkan loader..."
    GPU_PKGS="mesa-zink vulkan-loader-android"
else
    echo "    Detected Mali / Generic GPU -> installing ANGLE & Vulkan ICD wrapper..."
    GPU_PKGS="angle-android mesa-vulkan-icd-wrapper"
fi

pkg install -y \
    termux-x11-nightly \
    virglrenderer-android \
    $GPU_PKGS \
    foot \
    swaybg \
    curl

echo "==> [3/5] Downloading and installing Hyprland Termux (.deb)..."
TMP_DEB="$PREFIX/tmp/${DEB_NAME}"
curl -fL "$DEB_URL" -o "$TMP_DEB"
pkg install -y "$TMP_DEB"
rm -f "$TMP_DEB"

echo "==> [4/5] Installing hypr-proot bridge helper..."
if curl -fsSL "$PROOT_SCRIPT_URL" -o "$PREFIX/bin/hypr-proot"; then
    chmod +x "$PREFIX/bin/hypr-proot"
    echo "    Installed 'hypr-proot' to $PREFIX/bin/hypr-proot"
else
    echo "    Warning: Could not download hypr-proot (skipping)."
fi

echo "==> [5/5] Setting up starter configuration..."
mkdir -p "$HOME/.config/hypr"
if [ ! -f "$HOME/.config/hypr/hyprland.lua" ]; then
    cp "$PREFIX/share/hypr/hyprland.lua" "$HOME/.config/hypr/hyprland.lua"
    echo "    Copied default hyprland.lua to ~/.config/hypr/hyprland.lua"
else
    echo "    Existing ~/.config/hypr/hyprland.lua preserved."
fi

echo ""
echo "Installation complete!"
echo "Read GPU_SETUP.md to verify your GPU setup, open Termux:X11, and run 'hypstart'."
