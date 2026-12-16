#!/data/data/com.termux/files/usr/bin/bash
set -e

REPO="xlients112/hyprland-termux"
DEB_NAME="hyprland-termux_0.57.0_aarch64.deb"
DEB_URL="https://github.com{REPO}/releases/latest/download/${DEB_NAME}"

echo "==> [1/4] Updating Termux and enabling x11-repo & tur-repo..."
pkg update -y
pkg install -y x11-repo tur-repo

echo "==> [2/4] Installing X11, VirGL ANGLE Vulkan, and starter apps..."
pkg install -y \
    termux-x11-nightly \
    virglrenderer-android \
    mesa-vulkan-icd-wrapper \
    angle-android \
    foot \
    swaybg \
    curl

echo "==> [3/4] Downloading and installing Hyprland Termux (.deb)..."
TMP_DEB="$PREFIX/tmp/${DEB_NAME}"
curl -fL "$DEB_URL" -o "$TMP_DEB"
pkg install -y "$TMP_DEB"
rm -f "$TMP_DEB"

echo "==> [4/4] Setting up starter configuration..."
mkdir -p "$HOME/.config/hypr"
if [ ! -f "$HOME/.config/hypr/hyprland.lua" ]; then
    cp "$PREFIX/share/hypr/hyprland.lua" "$HOME/.config/hypr/hyprland.lua"
    echo "    Copied default hyprland.lua to ~/.config/hypr/hyprland.lua"
else
    echo "    Existing ~/.config/hypr/hyprland.lua preserved."
fi

echo ""
echo "Installation complete!"
echo "Read GPU_SETUP.md to verify your Mali/Adreno Vulkan ICD, open Termux:X11, and run 'hypstart'."
