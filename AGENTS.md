# AGENTS.md — Strict Engineering & Porting Rules (Aquamarine & Hyprland on Termux:X11)

Dokumen ini adalah aturan wajib (*guardrails*) bagi AI Coding Agent (OpenCode, Aider, Cline, Claude Code, dll.) saat memodifikasi atau menambahkan kode pada repositori **`aquamarine`** dan **`Hyprland`** untuk target **Termux:X11 (Android Non-Root / Bionic)** menggunakan akselerasi GPU **ANGLE Vulkan (Mali)** atau **Mesa Zink (Adreno)**.

---

## 1. ATURAN ANTI-HALUSINASI (ZERO-GUESSING POLICY)

1. **Wajib Baca File Kontrak Sebelum Menulis Kode:**
   - **DILARANG** mengarang nama kelas, *namespace*, *method signature*, atau *struct* milik `aquamarine`, `hyprutils`, atau `Hyprland`.
   - Sebelum menulis satu baris pun di `X11.hpp` / `X11.cpp` / `SHM.cpp`, AI Agent **WAJIB** membaca header kontrak berikut secara langsung di repositori lokal:
     - `include/aquamarine/backend/Backend.hpp`
     - `include/aquamarine/backend/Null.hpp` & `src/backend/Null.cpp`
     - `include/aquamarine/backend/Wayland.hpp` & `src/backend/Wayland.cpp`
     - `include/aquamarine/output/Output.hpp`
     - `include/aquamarine/allocator/Allocator.hpp` & `include/aquamarine/allocator/GBM.hpp`
     - `include/aquamarine/buffer/Buffer.hpp`
     - `include/aquamarine/input/Input.hpp`
2. **Jangan Mencampuradukkan Arsitektur `wlroots` atau `picom`:**
   - Aquamarine **BUKAN** `wlroots` (tidak ada `wlr_renderer`, `wlr_output`, atau `struct wl_listener` gaya C). Aquamarine menggunakan **C++23**, smart pointer `Hyprutils::Memory::CSharedPointer` (`SP<T>`), dan sistem sinyal `Hyprutils::Signal::CSignalT`.
   - Aquamarine **BUKAN** kompositor X11 seperti `picom`. Backend `X11.cpp` di Aquamarine **TIDAK** menangkap jendela X11 eksternal (`XComposite` / `XDamage` pada window klien). Backend `X11.cpp` hanya membuat **1 buah jendela X11 host** di Termux:X11 sebagai layar monitor virtual, menampilkan hasil render akhir Hyprland ke jendela tersebut, dan meneruskan input XCB ke Aquamarine.
3. **Verifikasi Tipe & Header Eksternal:**
   - Pastikan setiap simbol dari `hyprutils` (seperti `Hyprutils::Math::Vector2D`, `Hyprutils::Signal::CSignalT`) diverifikasi dari file header yang terpasang di `$PREFIX/include/hyprutils/` sebelum digunakan.

---

## 2. BATASAN LINGKUNGAN ANDROID NON-ROOT & TERMUX (BIONIC)

1. **Dilarang Mengandalkan Antarmuka Kernel Linux Desktop:**
   - **TIDAK ADA** `/dev/dri/card*` atau `/dev/dri/renderD*` (DRM/KMS).
   - **TIDAK ADA** `libgbm` dengan alokasi DMA-BUF kernel, `libudev`, `libinput`, atau `systemd-logind` / `libseat`.
   - Setiap jalur kode pada backend `X11` yang gagal membuka DRM/GBM **TIDAK BOLEH** memanggil `abort()`, `ASSERT(false)`, atau melempar exception fatal; wajib *fallback* dengan aman.
2. **Aturan Shared Memory di Bionic (`libandroid-shmem`):**
   - Android Bionic tidak memiliki System V IPC (`shmget`/`shmat`) di kernel secara native. Setiap penggunaan XShm (`xcb_shm_*`) **WAJIB** menggunakan fungsi standar yang di-intercept oleh **`libandroid-shmem`** dan ditautkan dengan `-landroid-shmem` di `CMakeLists.txt`.
   - Bersihkan segmen `xcb_shm_detach` dan `shmdt`/`shmctl(..., IPC_RMID, ...)` pada destruktor (`~CX11Backend` / `~CX11Output`) agar tidak terjadi kebocoran memori.
3. **Aturan Jalur GPU (GLES 3.0 Murni — Tanpa Desktop GL):**
   - Driver GPU Android (khususnya **ARM Mali** via ANGLE Vulkan dan **Adreno** via Mesa Zink) menjalankan **OpenGL ES 3.0 (`#version 300 es`)**.
   - **DILARANG** menyuntikkan atau memaksa versi OpenGL desktop (`#version 330` / `MESA_GL_VERSION_OVERRIDE`) di dalam kode.
   - Jangan mensyaratkan ekstensi GLX atau `EGL_MESA_platform_gbm` / `EGL_KHR_image_pixmap`. Gunakan jalur EGL standar (`EGL_DEFAULT_DISPLAY` atau X11 window surface) yang didukung ANGLE dan Zink.

---

## 3. ATURAN ARSITEKTUR PEMBELOKAN KODE (*REROUTING RULES*)

### A. Pada Repositori `aquamarine`
1. **Identitas Kode (`100% Native Aquamarine Style`):**
   - Gunakan konvensi penamaan Aquamarine: prefix `C` untuk class (`CX11Backend`, `CX11Output`, `CX11Pointer`, `CX11Keyboard`, `CSHMAllocator`, `CSHMBuffer`), prefix `S` untuk struct (`SX11Event`, `SSHMAttrs`), dan prefix `m_` untuk member variable.
   - Jangan gunakan `std::shared_ptr` jika kontrak interface Aquamarine menggunakan `Hyprutils::Memory::CSharedPointer`. Ikuti persis tipe kembalian (*return type*) pada file header induknya.
2. **Kontrak `CX11Backend` (`src/backend/X11.cpp`):**
   - `drmFD()` **WAJIB** mengembalikan `-1`.
   - `pollFD()` **WAJIB** mengembalikan `xcb_get_file_descriptor(m_conn)` agar terintegrasi mulus dengan `wl_event_loop` milik Aquamarine.
   - Input `XCB_KEY_PRESS` / `XCB_KEY_RELEASE` **WAJIB** mengonversi keycode X11 ke evdev dengan rumus `keycode - 8` sebelum dipancarkan ke `IKeyboard`.
   - Input `XCB_MOTION_NOTIFY` **WAJIB** menormalisasi koordinat pointer ke rentang `[0.0, 1.0]` (`x / width`, `y / height`) sesuai standar `IPointer` Aquamarine.
3. **Kontrak `CX11Output::commit()` & Frame Pacing:**
   - Ambil `IBuffer` dari `state->state().buffer`.
   - Kirim buffer ke jendela Termux:X11 menggunakan `xcb_shm_put_image` (diikuti `xcb_flush`) atau `eglSwapBuffers` jika memakai direct EGL window surface.
   - Jadwalkan pemancaran sinyal `events.frame` menggunakan `wl_event_loop_add_timer` sesuai interval *refresh rate* (misal 16666 µs untuk 60Hz) — **JANGAN** memancarkan `events.frame` secara sinkron di dalam `commit()` karena akan menyebabkan *infinite busy-loop* 100% CPU.

### B. Pada Repositori `Hyprland` (Minimal Patch Only)
1. **Prinsip Minimalisme:**
   - **DILARANG** memodifikasi subsistem layout, animasi, shader Kawase blur, window rules, atau plugin API Hyprland. Seluruh komponen tersebut sudah mendukung GLES 3.0 secara bawaan.
2. **Titik Patch yang Diizinkan:**
   - `src/render/OpenGL.cpp`: Jika `aqBackend->drmFD() < 0`, inisialisasi `EGLDisplay` menggunakan `eglGetDisplay(EGL_DEFAULT_DISPLAY)` tanpa mengecek `EGL_PLATFORM_GBM_KHR`.
   - `src/protocols/LinuxDMABUF.cpp`: Jika `aqBackend->drmFD() < 0` atau backend tidak memiliki format DMA-BUF, lewati pendaftaran protokol global `zwp_linux_dmabuf_v1` agar klien Wayland otomatis menggunakan `wl_shm` tanpa *protocol error*.

---

## 4. ALUR KERJA & VERIFIKASI WAJIB SETIAP PERUBAHAN

1. **Perubahan Bertahap (*Atomic Edits*):**
   - Kerjakan satu komponen pada satu waktu dengan urutan ketat:
     1. `CSHMAllocator` & `CSHMBuffer` (`src/allocator/SHM.*`)
     2. `CX11Backend`, `CX11Output`, `CX11Pointer`, `CX11Keyboard` (`src/backend/X11.*`)
     3. Registrasi di `Backend.hpp`, `Backend.cpp`, dan `CMakeLists.txt`
     4. Kompilasi dan verifikasi `libaquamarine.so` hingga 0 error sebelum menyentuh repositori `Hyprland`.
2. **Aturan Build di Termux:**
   - Selalu gunakan `cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$PREFIX`.
   - Batasi paralelisme kompilasi dengan **`-j2` atau `-j3`** (`ninja -C build -j3`) untuk mencegah Android *Low Memory Killer (LMK / OOM)* mematikan proses `clang++`.
3. **Verifikasi Compiler Error:**
   - Jika terjadi error kompilasi, baca baris error persis dari output `clang++` dan periksa file header yang bersangkutan. **JANGAN** menebak perbaikan dengan menambah *macro hack* atau mematikan warning/error secara membabi buta.
