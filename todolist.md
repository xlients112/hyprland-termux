# To-Do List: Porting Backend `X11` ke Aquamarine (Termux:X11 GPU)

Dokumen ini disusun mengikuti arsitektur dan kontrak *interface* asli **Aquamarine** (`IBackendImplementation`, `IOutput`, `CSwapchain`, `IAllocator`).

> **Prinsip Arsitektur Penting:**
> * **Aquamarine** tidak memiliki konteks OpenGL/EGL sendiri. Aquamarine hanya bertugas mengelola *display server*, alokasi buffer (`CSwapchain` / `IBuffer`), sinkronisasi frame, dan *event* input (`IPointer`, `IKeyboard`).
> * **Hyprland (`CHyprOpenGLImpl`)** yang membuat `EGLDisplay`, `EGLContext` (GLES 3.0), dan mengeksekusi *shader* (termasuk *Kawase blur* & animasi) di atas buffer yang disuplai oleh Aquamarine melalui **ANGLE Vulkan** (Mali) atau **Mesa Zink** (Adreno).

---

## Fase 1: Penyesuaian Build System & Registrasi Backend

- [ ] **Tambah Dependensi XCB di `CMakeLists.txt`**
  - Tambahkan modul `xcb`, `xcb-shm`, `xcb-icccm`, `xcb-xfixes`, dan tautkan `android-shmem` (khusus Termux Bionic) pada `target_link_libraries(aquamarine ...)`.
- [ ] **Daftarkan Tipe Backend di `include/aquamarine/backend/Backend.hpp`**
  - Tambahkan `AQ_BACKEND_X11` ke dalam `enum eBackendType`.
- [ ] **Daftarkan Inisialisasi di `src/backend/Backend.cpp`**
  - Pada `CBackend::create()`, tambahkan pemeriksaan `getenv("DISPLAY")` untuk memanggil `CX11Backend` (prioritaskan jika `AQ_BACKEND=x11` atau saat `WAYLAND_DISPLAY` tidak ada).
  - Modifikasi pengecekan *allocator*: jika `AQ_BACKEND_X11` aktif dan `/dev/dri` tidak tersedia, jangan lakukan `abort()`, melainkan arahkan *primary allocator* ke `CSHMAllocator` atau *EGL/Vulkan buffer allocator*.

---

## Fase 2: Alokator Buffer Non-DRM (`src/allocator/`)

Karena Termux:X11 berjalan di *userspace* Android tanpa akses kernel DRM/GBM (`/dev/dri`), alokator wajib meniru pola `CGBMAllocator` namun berbasis memori bersama (`SHM`) atau `AHardwareBuffer`:

- [ ] **Buat `include/aquamarine/allocator/SHM.hpp` & `src/allocator/SHM.cpp`**
  - Implementasikan `CSHMAllocator` (turunan `IAllocator`) dan `CSHMBuffer` (turunan `IBuffer`).
  - Alokasikan piksel menggunakan `shmget` / `shmat` (via `libandroid-shmem`) dengan format `DRM_FORMAT_ARGB8888` / `DRM_FORMAT_XRGB8888` dan kembalikan `SDMABUFAttrs` / `SSHMAttrs` yang valid agar `CSwapchain` dapat berotasi (*double/triple buffering*).
  - *(Opsional - Zero-Copy Lanjutan)*: Tambahkan jalur `AHardwareBuffer` (`EGL_ANDROID_get_native_client_buffer`) agar Hyprland bisa merender tekstur langsung di GPU Mali/Adreno tanpa salinan CPU.

---

## Fase 3: Header Backend (`include/aquamarine/backend/X11.hpp`)

Meniru struktur kelas pada `include/aquamarine/backend/Wayland.hpp` dan `Null.hpp`:

- [ ] **Definisikan `CX11Backend` (turunan `IBackendImplementation`)**
  - Menyimpan `xcb_connection_t*`, `xcb_screen_t*`, `xcb_window_t`, `wl_event_source*` (untuk *polling* FD XCB), serta daftar `SP<CX11Output>`, `SP<CX11Pointer>`, dan `SP<CX11Keyboard>`.
  - Implementasikan metode virtual wajib: `start()`, `type()`, `pollableFDs()`, `getPreferredAllocator()`, dan `createOutput()`.
- [ ] **Definisikan `CX11Output` (turunan `IOutput`)**
  - Menyimpan resolusi layar (`Vector2D pixelSize`), *refresh rate*, `SP<CSwapchain>`, serta `xcb_shm_seg_t` / `xcb_gcontext_t` untuk mempresentasikan buffer ke jendela Termux:X11.
  - Implementasikan `commit()`, `test()`, `setMode()`, dan `scheduleFrame()`.
- [ ] **Definisikan `CX11Pointer` & `CX11Keyboard` (turunan `IPointer` & `IKeyboard`)**
  - Meniru struktur *input device* di `Wayland.hpp` untuk meneruskan *event* pointer dan keyboard ke *signal* Aquamarine (`events.move`, `events.button`, `events.key`).

---

## Fase 4: Implementasi Inti (`src/backend/X11.cpp`)

Meniru alur siklus hidup (*lifecycle*) pada `src/backend/Wayland.cpp` dan `src/backend/Null.cpp`:

- [ ] **Inisialisasi Koneksi & Jendela X11 (`CX11Backend::start()`)**
  - Panggil `xcb_connect(nullptr, nullptr)` dan verifikasi `xcb_connection_has_error()`.
  - Buat satu jendela `XCB_WINDOW_CLASS_INPUT_OUTPUT` seukuran layar Termux:X11 dengan *event mask* lengkap (`EXPOSURE`, `STRUCTURE_NOTIFY`, `KEY_PRESS/RELEASE`, `BUTTON_PRESS/RELEASE`, `POINTER_MOTION`).
  - Petakan jendela (`xcb_map_window`), inisialisasi ekstensi `xcb_shm_query_version`, dan daftarkan `xcb_get_file_descriptor()` ke `wl_event_loop_add_fd()`.
- [ ] **Siklus Presentasi Frame (`CX11Output::commit()`)**
  - Ambil buffer terbaru yang sudah dirender oleh Hyprland dari `state->buffer` (milik `CSwapchain`).
  - Jika memakai `SHM`: dorong piksel buffer ke jendela Termux:X11 menggunakan `xcb_shm_put_image()` + `xcb_flush()`.
  - Jika memakai *EGL Window Surface* langsung: panggil `eglSwapBuffers()` pada permukaan X11 yang terikat dengan ANGLE Vulkan / Zink.
  - Panggil `events.frame.emit()` (diatur via `wl_event_loop_add_timer` sesuai *refresh rate*, misal 60Hz/120Hz) agar Hyprland menjadwalkan render frame berikutnya.
- [ ] **Translasi Event Input & Resize (`CX11Backend::dispatchEvents()`)**
  - `XCB_CONFIGURE_NOTIFY`: Perbarui ukuran `CX11Output`, picu pembuatan ulang `CSwapchain`, dan pancarkan `events.modeChanged`.
  - `XCB_MOTION_NOTIFY`: Normalisasi posisi `(x / width, y / height)` dan pancarkan `IPointer::SMotionEvent` (atau `SWarpEvent`).
  - `XCB_BUTTON_PRESS` / `RELEASE`: Petakan tombol X11 (`1, 2, 3, 4, 5`) ke kode tombol Linux (`BTN_LEFT`, `BTN_MIDDLE`, `BTN_RIGHT`) dan *axis scroll*.
  - `XCB_KEY_PRESS` / `RELEASE`: Konversi *keycode* X11 ke *evdev* (`keycode - 8`) lalu pancarkan `IKeyboard::SKeyEvent`.

---

## Fase 5: Penyelarasan di Sisi Hyprland

Agar renderer GLES 3.0 Hyprland berjalan mulus tanpa *fallback* CPU saat menggunakan backend `X11` Aquamarine:

- [ ] **Inisialisasi Renderer GLES 3.0 (`src/render/OpenGL.cpp`)**
  - Pastikan `CHyprOpenGLImpl` menginisialisasi konteks **EGL + OpenGL ES 3.0** (lewat ANGLE Vulkan di Mali atau Mesa Zink di Adreno) tanpa mensyaratkan ekstensi `EGL_MESA_platform_gbm` / `DRM`.
- [ ] **Manajemen Buffer Klien (`src/protocols/LinuxDMABUF.cpp`)**
  - Nonaktifkan pendaftaran global `zwp_linux_dmabuf_v1` apabila `aqBackend->hasSession()` bernilai `false` (tidak ada DRM/GBM), sehingga aplikasi klien Wayland otomatis memakai protokol `wl_shm` tanpa *protocol error*.

---

## Fase 6: Kompilasi & Eksekusi di Termux

- [ ] **Kompilasi Aquamarine & Hyprland**
  ```bash
  cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$PREFIX
  cmake --build build -j$(nproc)
  cmake --install build
  ```
- [ ] **Jalankan dengan Akselerasi GPU Penuh**
  - **GPU Mali (via ANGLE Vulkan):**
    ```bash
    env -u MESA_GL_VERSION_OVERRIDE -u MESA_GLSL_VERSION_OVERRIDE     AQ_BACKEND=x11 Hyprland
    ```
  - **GPU Adreno (via Mesa Zink + Turnip):**
    ```bash
    env -u MESA_GL_VERSION_OVERRIDE -u MESA_GLSL_VERSION_OVERRIDE     GALLIUM_DRIVER=zink MESA_LOADER_DRIVER_OVERRIDE=zink     AQ_BACKEND=x11 Hyprland
    ```
