# Hyprland Native Termux (Bionic + X11 + ANGLE Vulkan) — Architecture

## 1. Tujuan & Filosofi Arsitektur
Proyek ini menjalankan compositor Wayland modern **Hyprland (`v0.57.0`)** secara **100% native di lingkungan Android/Termux (Bionic libc)** tanpa container `proot` maupun akses `root`.

Pada perangkat Android non-root, aplikasi pengguna tidak memiliki izin membuka node hardware DRM/KMS (`/dev/dri/card0`), daemon `udev`, maupun manajemen sesi `seatd`/`systemd`. Untuk mencapai akselerasi GPU penuh tanpa *CPU readback*, arsitektur ini menggabungkan **Zero-Copy Direct EGL Window Surface** di atas `Termux:X11` dengan **Mesa VirPipe + ANGLE Vulkan**:
1. **Jalur Presentasi Zero-Copy GPU (`EGLWindowSurface` + `eglSwapBuffers`):** `Aquamarine` (`CX11Output`) membuat `EGLDisplay` (`EGL_PLATFORM_XCB_EXT`) dan `EGLSurface` yang terikat langsung ke `xcb_window_t` milik `Termux:X11`. `CHyprOpenGLImpl` merender hasil akhir monitor langsung ke Default Framebuffer (`FBO 0`) milik jendela X11, lalu `CX11Output::commit()` mempresentasikan frame lewat `eglSwapBuffers()` tanpa pernah menyalin piksel ke CPU/SHM.
2. **Jalur Akselerasi Hardware GPU (Mesa VirPipe -> VirGL ANGLE Vulkan):** `GALLIUM_DRIVER=virpipe` berkomunikasi lewat Unix socket dengan `virgl_test_server_android --angle-vulkan`, lalu diterjemahkan oleh ANGLE ke Vulkan ICD (`wrapper_icd.aarch64.json`) milik GPU hardware Android (Mali-G615).

---

## 2. Diagram Alur Data End-to-End (Zero-Copy GPU)

```text
+-------------------------------------------------------------------+

|                        Wayland Clients                            |
|             (foot, swaybg, Firefox Wayland, GTK/Qt)               |
+---------------------------------+---------------------------------+
                                  | Protokol Wayland (\$XDG_RUNTIME_DIR/wayland-1)
                                  v
+-------------------------------------------------------------------+

|                     Hyprland Core (v0.57.0)                       |
|  - Window Manager, Tiling/Floating Layout, & Animation Engine     |
|  - Lua Configuration & Scripting Runtime (Lua 5.5 + hyprtoolkit)  |
|  - OpenGL ES 3.2 Renderer -> Render akhir ke FBO 0 (Y-flipped)    |
|  - PID-based Instance Signature (hindari batas 107-byte sun_path) |
+-----------------+---------------------------------+---------------+

                  |                                 |
 (Perintah Render OpenGL ES & FBO 0)     (Swapchain & Siklus Frame)
                  v                                 v
+---------------------------------+ +-------------------------------+

|    Mesa Gallium (virpipe)       | |      Aquamarine (v0.16.0)     |
|    GALLIUM_DRIVER=virpipe       | |  - CX11Backend (XCB + timerfd)|
+-----------------+---------------+ |  - CX11Output (EGLWindowSurf) |

                  | Unix Socket     |  - CX11Pointer & CX11Keyboard |
                  v                 +---------------+---------------+
+---------------------------------+                 |

|   virgl_test_server_android     |                 | eglSwapBuffers()
|        (--angle-vulkan)         |                 | & XCB Input Events
+-----------------+---------------+                 v
                  | Vulkan API      +-------------------------------+
                  v                 |       Termux:X11 Server       |
+---------------------------------+ |         (DISPLAY=:0)          |

|   Vulkan Wrapper ICD (Android)  | +---------------+---------------+
| (wrapper_icd.aarch64.json / GPU)|                 |
+---------------------------------+                 v
                                    +-------------------------------+

                                    |    Android SurfaceFlinger     |
                                    |      (Layar Fisik HP)         |
                                    +-------------------------------+
```

---

## 3. Rincian Teknis & Solusi Masalah Kritis

### A. Zero-Copy X11 Backend di `Aquamarine` (`v0.16.0`)
* **File Utama:** `aquamarine/include/aquamarine/backend/X11.hpp`, `aquamarine/src/backend/X11.cpp`.
* **Direct `EGLWindowSurface` (`CX11Backend::createOutput` & `CX11Output::commit`):**
  * Menggunakan `eglGetPlatformDisplayEXT(EGL_PLATFORM_XCB_EXT, m_pConnection, nullptr)` dan memilih `EGLConfig` dengan `EGL_NATIVE_VISUAL_ID = m_pScreen->root_visual` agar urutan kanal warna RGBA/BGRA selaras dengan layar X11.
  * Membuat `m_eglSurface = eglCreateWindowSurface(...)` langsung pada `m_window` (XCB).
  * `CX11Output::commit()` memanggil `eglSwapBuffers(m_eglDisplay, m_eglSurface)` dan langsung menguras antrean event XCB via `dispatchEvents()`.
* **Frame Pacing 60Hz (`timerfd`):**
  * `scheduleFrame()` hanya menyalakan flag `needsFrame = true` (menghindari *busy-loop* 0 ms pada `addIdleEvent` yang sempat membuat `hyprctl` IPC timeout).
  * `pollFDs()` mendaftarkan `timerfd` interval `16.666 ms` (60 FPS) yang memanggil `dispatchEvents()` lalu memancarkan `events.frame.emit()`.
* **Sub-sistem Input & Kursor (`CX11Pointer` & `CX11Keyboard`):**
  * **Anti-Stuck Key (`pressedKeys[256]` + `XCB_FOCUS_OUT`):** Memfilter duplikat `XCB_KEY_PRESS` akibat *X11 auto-repeat* (karena Wayland menangani *key repeat* sendiri), menguras antrean internal XCB di `commit()` & `timerfd` agar `XCB_KEY_RELEASE` tidak tertinggal, serta me-release seluruh tombol aktif saat `XCB_FOCUS_OUT`.
  * **Pointer & Scroll:** Mendukung `XCB_MOTION_NOTIFY` (ternormalisasi `[0.0, 1.0]`), klik mouse (`BTN_LEFT`/`MIDDLE`/`RIGHT`), serta scroll roda (`detail 4–7` -> `SAxisEvent`).
  * **Native Termux:X11 Cursor:** Kursor *software* Hyprland disembunyikan (`cursor.invisible = true`) dan `m_window` menggunakan kursor bawaan `Termux:X11` agar pergerakan kursor instan (0 ms latensi) tanpa membebani render pass Hyprland.

### B. Integrasi Compositor & Renderer di `Hyprland` (`v0.57.0`)
* **Render Akhir ke FBO 0 dengan Koreksi Y-Flip (`src/render/OpenGL.cpp`):**
  * `initEGL()` mengambil `m_eglDisplay` milik `CX11Output` sehingga `m_eglContext` dan `m_eglSurface` berbagi display yang sama.
  * `makeEGLCurrent()` mengikat `m_eglSurface` aktif selama siklus render.
  * Di akhir `CHyprOpenGLImpl::end()`, alih-alih menyalin ke FBO offscreen (`outFB`), renderer mengikat `glBindFramebuffer(GL_FRAMEBUFFER, 0)` dan menggambar `finalTexture` dengan `CBox` terbalik vertikal (`y = H, h = -H`, `glDisable(GL_CULL_FACE)`) untuk menyesuaikan koordinat *bottom-up* OpenGL ES FBO 0.
* **Pemendekan IPC Socket Signature (`src/Compositor.cpp`):**
  * Mengubah `m_instanceSignature` dari `<git_hash>_<timestamp>_<rand>` (~62 karakter) menjadi `std::to_string(getpid())` (~5 karakter) dan mengarahkan `XDG_RUNTIME_DIR="$PREFIX/tmp/h"` agar total panjang path `.socket2.sock` (~63 byte) berada jauh di bawah batas `sockaddr_un.sun_path` kernel Linux (107 byte).

### C. Lapisan Kompatibilitas Android Bionic (`$PREFIX`)

| Komponen / Masalah Bionic | Solusi Arsitektur | Lokasi Implementasi |
| :--- | :--- | :--- |
| **`shm_open` & `shm_unlink` absen di Bionic** | Emulasi berbasis file sementara di `/data/data/com.termux/files/usr/tmp` | `hyprutils/src/memory/SharedMemory.cpp` & `Hyprland/src/helpers/MiscFunctions.cpp` |
| **`<libinput.h>` tidak tersedia di Android** | Header stub `static inline` *no-op* mencakup enum & fungsi konfigurasi device | `$PREFIX/include/libinput.h` |
| **`<gbm.h>` & `CGBMAllocator` tidak tersedia** | Header stub `gbm.h` + dummy `CGBMAllocator::create` mengembalikan `nullptr` | `$PREFIX/include/gbm.h` & `aquamarine/src/allocator/SHM.cpp` |
| **`glob()` & `globfree()` absen di `libc.so`** | Ditautkan ke pustaka bawaan Termux `-landroid-glob` | `Hyprland/build/build.ninja` |
| **`std::string::subview()` (C++26) belum ada di libc++ 21** | Diganti menjadi `std::string::substr()` | `Hyprland/src/ipc/s1/S1.cpp` |
| **Batas `sun_path` 107 byte pada UNIX Socket** | `XDG_RUNTIME_DIR=$PREFIX/tmp/h` + `m_instanceSignature = getpid()` | `hypstart` & `Hyprland/src/Compositor.cpp` |

---

## 4. Peta Direktori Proyek (`~/project/hyperland`)
* `hypstart` — Skrip peluncur utama (membersihkan socket lama, menjalankan `virgl_test_server_android --angle-vulkan`, membuka `Termux:X11`, memulai `swaybg` & `foot`, serta mengeksekusi `start-hyprland`).
* `aquamarine/` — Sumber & hasil build `libaquamarine.so.0.16.0` dengan Zero-Copy `CX11Backend` & `CX11Output` (`EGLWindowSurface`).
* `Hyprland/` — Sumber & hasil build executable `Hyprland` (`v0.57.0`) dengan patch FBO 0 rendering & PID instance signature.
* `~/.config/hypr/hyprland.lua` — Konfigurasi Lua Hyprland (`scale = 1`, `use_fp16 = 0`, `cm_enabled = false`, `cursor.invisible = true`, `damage_tracking = 0`).
* `ARCHITECTURE.md` & `TODOLIST.md` — Dokumentasi arsitektur dan pelacakan progres pengembangan.
