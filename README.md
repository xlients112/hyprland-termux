# Hyprland Native Termux (Bionic + X11 + ANGLE Vulkan)

A **100% native port of Hyprland (`v0.57.0`)** running directly on Android/Termux (Bionic `libc`) **without `proot`, `chroot`, or root access**.

By combining a custom **Zero-Copy Direct `EGLWindowSurface`** X11 backend in Aquamarine (`v0.16.0`) with **Mesa VirPipe + ANGLE Vulkan**, Hyprland achieves hardware-accelerated GPU rendering at 60 FPS inside **Termux:X11**.

> **Documentation:**
> * [GPU_SETUP.md](./GPU_SETUP.md) — Hardware acceleration guide for **Mali** (Pipetto-crypto Vulkan Wrapper + ANGLE VirGL) & **Adreno** (Turnip / Zink / VirGL).
> * [ARCHITECTURE.md](./ARCHITECTURE.md) — Technical details on Bionic compatibility patches, FBO 0 rendering, and IPC sockets.
> * [TODOLIST.md](./TODOLIST.md) — Development progress and roadmap.

---

## Showcase

![Hyprland Native Termux Showcase](./assets/Screenshot_2026-12-16_19-35-04.jpg)
> monochrome dark themes rice: using quickshells, alacritty, and hyprland.lua config.
---

## Key Features

* **Zero-Copy GPU Presentation:** Renders directly to the Termux:X11 `xcb_window_t` via `EGL_PLATFORM_XCB_EXT` and `eglSwapBuffers()` without CPU readback.
* **Hardware Acceleration:** Supports **Mali GPUs** via Pipetto-crypto Vulkan Wrapper + `virgl_test_server_android --angle-vulkan` and **Adreno GPUs** via Mesa Turnip / Zink.
* **Lua 5.5 Configuration Runtime:** Powered by `hyprtoolkit-lua` (`~/.config/hypr/hyprland.lua`).
* **Native Termux:X11 Cursor & Input:** Zero-latency hardware cursor passthrough, anti-stuck key repeat filtering, and mouse/scroll support.
* **XWayland Support:** Full X11 client compatibility via `xorg-xwayland` (`DISPLAY=:1`).
* **Bionic Native:** Custom `shm_open`/`shm_unlink` emulation, `libinput`/`gbm` stubs, and PID-based `sun_path` IPC socket naming.

---

## Prerequisites

1. **Termux** (F-Droid or GitHub release — avoid the outdated Google Play version).
2. **Termux:X11** Android companion app installed on your device.
3. **Android 10+ (`aarch64`)** device with Vulkan 1.1+ support.

---

## Quick Installation

### Option A: One-Line Automated Installer (`install.sh`)
```bash
curl -fsSL https://raw.githubusercontent.com/xlients112/hyprland-termux/main/install.sh | bash
```

### Option B: Manual `.deb` Installation
```bash
# 1. Enable repositories and install X11/GPU base packages
pkg update && pkg upgrade -y
pkg install -y x11-repo tur-repo
pkg install -y termux-x11-nightly xorg-xwayland virglrenderer-android mesa-vulkan-icd-wrapper foot swaybg

# 2. Download and install the .deb release
wget https://github.com/xlients112/hyprland-termux/releases/latest/download/hyprland-termux_0.57.0_aarch64.deb
pkg install -y ./hyprland-termux_0.57.0_aarch64.deb

# 3. Copy starter Lua configuration
mkdir -p ~/.config/hypr
cp $PREFIX/share/hypr/hyprland.lua ~/.config/hypr/hyprland.lua
```

---

## Usage & Starter Apps

### 1. Configure Your GPU Driver First
Before launching Hyprland, set up your Vulkan ICD driver according to your chipset (**Mali** or **Adreno**) by following **[GPU_SETUP.md](./GPU_SETUP.md)**.

### 2. Launch with `hypstart`
Run the built-in launcher script, then switch to the **Termux:X11** Android app:
```bash
hypstart
```

### 3. Essential Starter Apps (Wayland & XWayland)
Both native Wayland clients and X11 clients (via `xorg-xwayland` on `DISPLAY=:1`) are supported:
```bash
pkg install -y xorg-xwayland foot alacritty swaybg quickshell rofi firefox
```
* **Terminal:** `foot` or `alacritty` (recommended for low overhead)
* **Wallpaper:** `swaybg -i ~/Pictures/wallpaper.jpg -m fill`
* **Status Bar / Widgets:** `quickshell`
* **App Launcher:** `rofi -show drun` (runs via XWayland)

---

### 4. Starter Launcher Script (`hypstart`)
The package installs `hypstart` to `$PREFIX/bin/hypstart`. Below is the complete reference script showing how Termux:X11, `virgl_test_server_android`, and Mesa WSI variables are initialized:

```bash
#!/data/data/com.termux/files/usr/bin/bash

pkill -9 -f "Hyprland|termux-x11|virgl_test_server_android|swaybg|alacritty|foot" 2>/dev/null
sleep 1
rm -rf ~/.cache/hyprland/*

export XDG_RUNTIME_DIR="$PREFIX/tmp/h"
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"

rm -rf "$TMPDIR"/.X11-unix/X0 "$TMPDIR"/.X0-lock "$XDG_RUNTIME_DIR"/wayland-* "$XDG_RUNTIME_DIR"/hypr 2>/dev/null

unset GALLIUM_DRIVER PULSE_SERVER WAYLAND_DISPLAY

export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/wrapper_icd.aarch64.json"
export MESA_VK_WSI_PRESENT_MODE=mailbox
export MESA_VK_WSI_DEBUG=blit
export MESA_SHADER_CACHE=512MB
export MESA_SHADER_CACHE_DISABLE=false
export vblank_mode=0

MESA_NO_ERROR=1 virgl_test_server_android --angle-vulkan &
sleep 1

am start --user 0 -n com.termux.x11/com.termux.x11.MainActivity >/dev/null 2>&1
sleep 2

export DISPLAY=:0
export GALLIUM_DRIVER=virpipe

LOG_FILE="$PREFIX/tmp/hyprland.log"
termux-x11 :0 -xstartup "start-hyprland > \"$LOG_FILE\" 2>&1"
```

---

---

### 5. Running PRoot Distro GUI Apps (`hypr-proot`)

Hyprland itself runs **100% natively in Termux** as the host compositor. If you also want to run desktop Linux apps (e.g., Firefox, VS Code, GIMP) from inside a `proot-distro` container and display their windows directly inside the native Hyprland session, use the **`hypr-proot`** bridge helper (installed automatically by `install.sh` to `$PREFIX/bin/hypr-proot`).

It enters your PRoot shell (or launches a single app directly) while forwarding the host `WAYLAND_DISPLAY`, `DISPLAY`, `XDG_RUNTIME_DIR`, and VirGL/Zink GPU environment variables:

```bash
# Enter an interactive PRoot shell (defaults to root if user is omitted)
hypr-proot archlinux your-user
hypr-proot debian

# Or launch a PRoot GUI app directly into the native Hyprland session
hypr-proot archlinux your-user firefox
```
```bash
# inside proot-distro shell terminal
# just typed the binary to running application and window is automaticaly direct to termux x11 native
[root@localhost ~]$ firefox &

# or verify your gpu acceleration inside proot shell
[root@localhost ~]$ glxinfo -B
[root@localhost ~]$ glmark2
```

> **Note:** Make sure `mesa` (or `libgl1-mesa-dri`) is installed inside your PRoot distro so client apps can utilize `virpipe` / `zink` hardware acceleration.

## Credits & Upstream

* **Hyprland & Aquamarine:** [hyprwm](https://github.com/hyprwm)
* **Termux & Termux:X11:** [termux](https://github.com/termux)
* **Mali Vulkan Wrapper:** [Pipetto-crypto](https://github.com/Pipetto-crypto)
