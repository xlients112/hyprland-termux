# Hyprland Native Termux — Riwayat Progres & Todolist Lengkap

## 1. Yang Sudah Selesai Dilakukan (Completed)

### Fase 1: Kompilasi Ekosistem Pustaka Pendukung ke `$PREFIX`
- [x] **`hyprwayland-scanner`:** Terpasang ke `$PREFIX/bin` beserta pembuatan file versi manual `$PREFIX/lib/cmake/hyprwayland-scanner/hyprwayland-scanner-config-version.cmake` (`0.4.6`).
- [x] **`hyprutils` (`0.14.5`), `hyprlang`, `hyprcursor` (`0.1.14`), & `hyprgraphics` (`0.8.0`):** Di-patch untuk emulasi `shm_open`/`shm_unlink` di `$PREFIX/tmp` dan ter-install ke `$PREFIX/lib`.
- [x] **`pugixml` (`1.14`), `hyprwire` (`0.3.1`), `hyprtoolkit` (`0.8.0`), & `hyprtoolkit-lua` (`0.1.0`):** Dikompilasi dengan stub `gbm.h` dan `Lua 5.5` lalu ter-install ke `$PREFIX/lib`.
- [x] **`muparser`, `re2`, `libcanberra`, `libei`, & `hyprland-protocols` (`0.8.0`):** Seluruhnya terpasang ke `$PREFIX`.

### Fase 2: Kompilasi Binary `Hyprland` (`v0.57.0`) & Kompatibilitas Bionic
- [x] **Submodule & Konfigurasi Build:** Mengisi `subprojects/udis86`, mengunduh `glaze v7.2.0`, menghapus cek `libinput`, dan membangun dengan `-DNO_UWSM=ON -DNO_SYSTEMD=ON -DNO_XWAYLAND=ON -g0`.
- [x] **Patch Bionic & IPC Socket:**
  - Membuat stub `$PREFIX/include/libinput.h`, shim `shm_open`/`shm_unlink`, menautkan `-landroid-glob`, dan mengganti `std::string::subview()` ke `substr()`.
  - Mem-patch `m_instanceSignature` di `src/Compositor.cpp` menjadi `std::to_string(getpid())` dan menggunakan `XDG_RUNTIME_DIR="$PREFIX/tmp/h"` agar path socket `.socket2.sock` (~63 karakter) tidak melewati batas kernel Linux `sun_path` (107 karakter) dan `hyprctl` berjalan normal.

### Fase 3: Migrasi ke Zero-Copy Full GPU (`EGLWindowSurface` + `eglSwapBuffers`)
- [x] **Direct `EGLWindowSurface` di `Aquamarine` (`X11.hpp` & `X11.cpp`):**
  - Mengganti copy buffer CPU (`beginDataPtr` + `xcb_put_image`) menjadi `EGLDisplay` (`EGL_PLATFORM_XCB_EXT`) + `eglCreateWindowSurface` langsung pada `xcb_window_t` milik `Termux:X11`, lalu memanggil `eglSwapBuffers()` pada `CX11Output::commit()`.
  - Menyelaraskan urutan kanal warna RGBA/BGRA melalui `EGL_NATIVE_VISUAL_ID = m_pScreen->root_visual`.
- [x] **Render Akhir ke FBO 0 dengan Koreksi Y-Flip (`src/render/OpenGL.cpp`):**
  - Menghubungkan `CHyprOpenGLImpl` ke `m_eglDisplay` dan `m_eglSurface` milik `CX11Output`.
  - Mengarahkan render akhir di `CHyprOpenGLImpl::end()` ke Default Framebuffer (`glBindFramebuffer(GL_FRAMEBUFFER, 0)`) dengan `CBox` terbalik vertikal (`y = H, h = -H`, `glDisable(GL_CULL_FACE)`) agar orientasi layar tegak normal.
- [x] **Frame Pacing 60Hz (`timerfd`) & Sinkronisasi Antrean XCB:**
  - Menghapus `addIdleEvent` 0ms yang memicu *busy-loop* 100% CPU, menggantinya dengan `timerfd` 60 FPS (`16.666 ms`) dan memanggil `dispatchEvents()` di `commit()` maupun `timerfd` agar antrean internal XCB tidak menahan event.

### Fase 4: Perbaikan Input, Kursor Native, & Skala Layar
- [x] **Anti-Stuck Keyboard & Mouse/Scroll (`X11.cpp`):**
  - Menambahkan array `pressedKeys[256]` untuk menyaring *X11 auto-repeat* (`Enter` tidak lagi keteken berulang-ulang) serta handler `XCB_FOCUS_OUT` untuk me-release seluruh tombol aktif saat fokus berpindah.
  - Menambahkan klik mouse (`BTN_LEFT`/`MIDDLE`/`RIGHT`) dan scroll roda (`detail 4–7` -> `SAxisEvent`).
- [x] **Kursor Native Termux:X11 & Konfigurasi `hyprland.lua`:**
  - Mengatur `cursor.invisible = true` di `hyprland.lua` dan memakai kursor bawaan `Termux:X11` (0 ms latensi).
  - Menyetel `scale = 1` (resolusi logis penuh `1280x720`), `damage_tracking = 0` (bebas *triple-buffer glitch*), dan wallpaper statis `~/Pictures/alam.jpg` di `hypstart`.

---

## 2. Kondisi & Status Saat Ini (Current Status)
- **Status Utama:** **BERHASIL JALAN FULL GPU!** Hyprland `v0.57.0` berjalan native di Termux:X11 dengan akselerasi Mali-G615 via ANGLE Vulkan (`EGLWindowSurface` + `eglSwapBuffers`), IPC `hyprctl` aktif, tiling window (`foot`, `Firefox Wayland`) tampil normal dengan warna & orientasi akurat, dan kursor mengikuti sentuhan/mouse secara instan.
- **Catatan / Hal Kecil yang Perlu Dipantau:**
  1. **Resize Dinamis (`XCB_CONFIGURE_NOTIFY`):** Jika ukuran jendela Termux:X11 berubah saat rotasi layar portrait/landscape atau split-screen Android, `CX11Backend::handleXCBEvent` belum memperbarui `m_vSize` dan `modes[0]->pixelSize` secara otomatis.
  2. **Efek Visual GPU (`blur`, `shadow`, `rounding`):** Sebelumnya dimatikan sementara saat debugging SHM/FP16; kini setelah pipeline render sudah full GPU di FBO 0, efek-efek tersebut bisa diuji untuk diaktifkan kembali.
  3. **Kompatibilitas Keycode Virtual Keyboard Android:** Beberapa tombol kombinasi tertentu pada keyboard virtual Android kadang mengirim urutan *modifier* berbeda dibanding keyboard fisik; perlu diverifikasi lebih lanjut saat pemakaian harian.

---

## 3. Langkah Selanjutnya (Next Steps)
1. **Dukungan Rotasi & Resize Layar Dinamis (`XCB_CONFIGURE_NOTIFY`):**
   - Tambahkan handler `XCB_CONFIGURE_NOTIFY` di `aquamarine/src/backend/X11.cpp` untuk memperbarui `m_vSize` dan memancarkan `events.modeChanged` saat orientasi layar HP berubah.
2. **Aktifkan Kembali Efek Visual & Lengkapi Ekosistem Desktop:**
   - Uji mengaktifkan kembali `decoration.rounding`, `decoration.shadow`, dan `decoration.blur` di `~/.config/hypr/hyprland.lua`.
   - Pasang dan konfigurasi status bar (seperti `waybar`) serta app launcher (`wofi` / `fuzzel` / `hyprlauncher`) untuk alur kerja desktop yang lengkap.
3. **Dukungan XWayland (Opsional):**
   - Jika dibutuhkan untuk menjalankan aplikasi X11 lama di dalam sesi Hyprland, kompilasi ulang dengan `-DNO_XWAYLAND=OFF` dan hubungkan ke binary `Xwayland` Termux.
