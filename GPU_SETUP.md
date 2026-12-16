# GPU Hardware Acceleration Setup (Mali & Adreno)

Hyprland on Termux relies on OpenGL ES 3.2 backed by Vulkan (`EGLWindowSurface`). Choose the setup matching your device's GPU below.

---

## 1. ARM Mali GPUs (Pipetto-crypto Vulkan Wrapper + ANGLE VirGL)

Mali GPUs do not have an open-source Mesa Turnip driver. To get full hardware acceleration without CPU fallback, bridge **Mesa VirPipe** to **ANGLE Vulkan** using **Pipetto-crypto's Vulkan Wrapper** (`libvulkan_wrapper.so`) which exposes native Android Vulkan extensions (`VK_ANDROID_external_memory_android_hardware_buffer`, etc.) to Termux.

### Step 1: Install Required Packages
```bash
pkg install -y x11-repo tur-repo
pkg install -y virglrenderer-android mesa-vulkan-icd-wrapper angle-android
```

### Step 2: Set Up Pipetto-crypto Vulkan Wrapper ICD
1. Download or build `libvulkan_wrapper.so` from [Pipetto-crypto/android-vulkan-wrapper](https://github.com/Pipetto-crypto/android-vulkan-wrapper) (or install the `mesa-vulkan-icd-wrapper` package if using Termux's packaged wrapper).
2. Place `libvulkan_wrapper.so` in `$PREFIX/lib/` and ensure the ICD manifest exists at `$PREFIX/share/vulkan/icd.d/wrapper_icd.aarch64.json`:

```bash
mkdir -p $PREFIX/share/vulkan/icd.d

cat << 'JSON' > $PREFIX/share/vulkan/icd.d/wrapper_icd.aarch64.json
{
    "file_format_version": "1.0.0",
    "ICD": {
        "library_path": "/data/data/com.termux/files/usr/lib/libvulkan_wrapper.so",
        "api_version": "1.3.0"
    }
}
JSON
```

### Step 3: Launch VirGL Server with ANGLE Vulkan & Wrapper ICD
Before starting Hyprland, export `VK_ICD_FILENAMES` and start `virgl_test_server_android` with `--angle-vulkan`:

```bash
export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/wrapper_icd.aarch64.json"
virgl_test_server_android --angle-vulkan &
```

### Step 4: Hyprland Environment Variables (Mali)
```bash
export DISPLAY=:0
export XDG_RUNTIME_DIR="$PREFIX/tmp/h"
export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/wrapper_icd.aarch64.json"
export GALLIUM_DRIVER=virpipe
export MESA_GL_VERSION_OVERRIDE=3.2
export MESA_GLES_VERSION_OVERRIDE=3.2
export WLR_RENDERER=gles2

exec start-hyprland
```

---

## 2. Qualcomm Adreno GPUs (Mesa Turnip + Zink / VirGL)

Adreno GPUs (Adreno 610+ / 7xx) benefit from **Mesa Turnip** (`freedreno`), an open-source native Vulkan driver that bypasses Android's proprietary driver limitations.

### Step 1: Install Turnip & Mesa Drivers
```bash
pkg install -y x11-repo tur-repo
pkg install -y mesa-vulkan-icd-freedreno mesa-zink virglrenderer-android
```

### Step 2: Choose Rendering Backend

#### Method A: Direct Zink (OpenGL-over-Vulkan via Turnip — Fastest)
Zink translates OpenGL ES calls directly into Turnip Vulkan commands without a VirGL socket server:

```bash
export DISPLAY=:0
export XDG_RUNTIME_DIR="$PREFIX/tmp/h"
export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/freedreno_icd.aarch64.json"
export MESA_LOADER_DRIVER_OVERRIDE=zink
export TU_DEBUG=noconform
export MESA_GL_VERSION_OVERRIDE=3.2
export MESA_GLES_VERSION_OVERRIDE=3.2

exec start-hyprland
```

#### Method B: VirPipe + Turnip (Fallback for Older Adreno / Compatibility)
If Zink exhibits rendering artifacts on your specific Adreno model, route VirPipe through Turnip Vulkan:

```bash
export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/freedreno_icd.aarch64.json"
virgl_test_server_android --use-egl-surfaceless --use-gles &

export DISPLAY=:0
export XDG_RUNTIME_DIR="$PREFIX/tmp/h"
export GALLIUM_DRIVER=virpipe
export MESA_GL_VERSION_OVERRIDE=3.2
export MESA_GLES_VERSION_OVERRIDE=3.2

exec start-hyprland
```

---

## Verifying GPU Acceleration

Once inside Hyprland, open `foot` or `alacritty` and check the active renderer:
```bash
pkg install -y mesa-demos
es2_info | grep -E "GL_VENDOR|GL_RENDERER|GL_VERSION"
```
* **Mali (Expected):** `GL_RENDERER: virgl (ANGLE (ARM, Mali-G615 ..., OpenGL ES 3.2 Vulkan ...))`
* **Adreno (Expected):** `GL_RENDERER: zink Vulkan 1.3(Turnip Adreno ...)` or `virgl (Adreno ...)`
