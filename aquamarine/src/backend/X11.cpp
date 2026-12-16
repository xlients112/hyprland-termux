#include <sys/timerfd.h>
#include <aquamarine/backend/X11.hpp>
#include <aquamarine/allocator/SHM.hpp>
#include <hyprutils/os/FileDescriptor.hpp>
#include <sys/shm.h>
#include <sys/ipc.h>
#include <unistd.h>
#include <cstring>
#include <format>
#include <fcntl.h>
#include <drm_fourcc.h>

using namespace Aquamarine;

// --- CX11Pointer & CX11Keyboard ---

CX11Pointer::CX11Pointer(SP<CX11Backend> backend) : m_pBackend(backend) {}
const std::string& CX11Pointer::getName() {
    return m_sName;
}

CX11Keyboard::CX11Keyboard(SP<CX11Backend> backend) : m_pBackend(backend) {}
const std::string& CX11Keyboard::getName() {
    return m_sName;
}

// --- CX11Output ---

CX11Output::CX11Output(SP<CX11Backend> backend, const std::string& name) : m_pBackend(backend) {
    this->name        = name.empty() ? "X11-1" : name;
    auto mode         = Hyprutils::Memory::makeShared<SOutputMode>();
    mode->pixelSize   = m_vSize;
    mode->refreshRate = 60000;
    mode->preferred   = true;
    modes.emplace_back(mode);
    state->setMode(mode);
    state->setEnabled(true);
}

CX11Output::~CX11Output() {
    if (m_pBackend && m_pBackend->m_pConnection) {
        if (m_window != XCB_NONE) {
            xcb_destroy_window(m_pBackend->m_pConnection, m_window);
        }
        if (m_gc != XCB_NONE) {
            xcb_free_gc(m_pBackend->m_pConnection, m_gc);
        }
    }
}

Hyprutils::Memory::CSharedPointer<IBackendImplementation> CX11Output::getBackend() {
    return m_pBackend;
}

std::vector<SDRMFormat> CX11Output::getRenderFormats() {
    return m_pBackend ? m_pBackend->getRenderFormats() : std::vector<SDRMFormat>{};
}

bool CX11Output::pendingPageFlip() {
    return false;
}

bool CX11Output::pendingIdleFrame() {
    return false;
}

void CX11Output::scheduleFrame(const scheduleFrameReason reason) {
    (void)reason;
    needsFrame = true;
}

bool CX11Output::commit() {
    const auto snapshot = state->snapshot();
    state->consume(snapshot);
    if (m_eglDisplay != EGL_NO_DISPLAY && m_eglSurface != EGL_NO_SURFACE) {
        eglSwapBuffers(m_eglDisplay, m_eglSurface);
    }
    if (m_pBackend) {
        m_pBackend->dispatchEvents();
    }
    needsFrame = false;
    events.commit.emit();
    events.present.emit(IOutput::SPresentEvent{.presented = true});
    return true;
}

bool CX11Output::test() {
    return true;
}

// --- CX11Backend ---

CX11Backend::CX11Backend(SP<CBackend> backend) : m_pParent(backend) {}

CX11Backend::~CX11Backend() {
    m_vOutputs.clear();
    if (m_pConnection) {
        xcb_disconnect(m_pConnection);
    }
}

eBackendType CX11Backend::type() {
    return AQ_BACKEND_X11;
}

bool CX11Backend::start() {
    int screenNum = 0;
    m_pConnection = xcb_connect(nullptr, &screenNum);
    if (!m_pConnection || xcb_connection_has_error(m_pConnection)) {
        return false;
    }

    const xcb_setup_t*    setup = xcb_get_setup(m_pConnection);
    xcb_screen_iterator_t iter  = xcb_setup_roots_iterator(setup);
    for (int i = 0; i < screenNum; ++i) {
        xcb_screen_next(&iter);
    }
    m_pScreen = iter.data;
    if (!m_pScreen) {
        xcb_disconnect(m_pConnection);
        m_pConnection = nullptr;
        return false;
    }

    auto selfRef = Hyprutils::Memory::reinterpretPointerCast<CX11Backend>(self.lock());

    m_iXCBConnFD = xcb_get_file_descriptor(m_pConnection);
    m_pAllocator = CSHMAllocator::create(m_pParent);
    m_pPointer   = Hyprutils::Memory::makeShared<CX11Pointer>(selfRef);
    m_pKeyboard  = Hyprutils::Memory::makeShared<CX11Keyboard>(selfRef);

    createOutput("X11-1");

    m_bRunning = true;
    return true;
}

std::vector<SP<SPollFD>> CX11Backend::pollFDs() {
    std::vector<SP<SPollFD>> fds;
    if (m_iXCBConnFD >= 0) {
        auto pollFD      = Hyprutils::Memory::makeShared<SPollFD>();
        pollFD->fd       = m_iXCBConnFD;
        pollFD->onSignal = [this]() { dispatchEvents(); };
        fds.emplace_back(pollFD);
    }
    static int tfd = -1;
    if (tfd < 0) {
        tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
        if (tfd >= 0) {
            itimerspec ts{};
            ts.it_interval.tv_nsec = 16666666; // 60 FPS
            ts.it_value.tv_nsec    = 16666666;
            timerfd_settime(tfd, 0, &ts, nullptr);
        }
    }
    if (tfd >= 0) {
        auto timerPoll      = Hyprutils::Memory::makeShared<SPollFD>();
        timerPoll->fd       = tfd;
        timerPoll->onSignal = [this]() {
            uint64_t exp = 0;
            if (read(tfd, &exp, sizeof(exp)) > 0) {
                dispatchEvents();
                if (!m_vOutputs.empty()) {
                    m_vOutputs[0]->events.frame.emit();
                }
            }
        };
        fds.emplace_back(timerPoll);
    }
    return fds;
}

int CX11Backend::drmFD() {
    return -1;
}

int CX11Backend::drmRenderNodeFD() {
    return -1;
}

bool CX11Backend::dispatchEvents() {
    if (!m_pConnection)
        return false;

    xcb_generic_event_t* event = nullptr;
    while ((event = xcb_poll_for_event(m_pConnection))) {
        handleXCBEvent(event);
        free(event);
    }
    xcb_flush(m_pConnection);
    return true;
}

bool CX11Backend::handleXCBEvent(xcb_generic_event_t* event) {
    static bool pressedKeys[256] = {false};
    uint8_t responseType = event->response_type & ~0x80;
    switch (responseType) {
        case XCB_MOTION_NOTIFY: {
            auto* ev = (xcb_motion_notify_event_t*)event;
            if (!m_vOutputs.empty()) {
                auto                 outSize = m_vOutputs[0]->m_vSize;
                double               normX   = (outSize.x > 0) ? (double)ev->event_x / outSize.x : 0.0;
                double               normY   = (outSize.y > 0) ? (double)ev->event_y / outSize.y : 0.0;
                IPointer::SWarpEvent warp{
                    .timeMs   = static_cast<uint32_t>(ev->time),
                    .absolute = {normX, normY},
                    .output   = m_vOutputs[0],
                };
                m_pPointer->events.warp.emit(warp);
                m_vOutputs[0]->needsFrame = true;
            }
            break;
        }
        case XCB_KEY_PRESS:
        case XCB_KEY_RELEASE: {
            auto*    ev           = (xcb_key_press_event_t*)event;
            uint32_t evdevKeycode = ev->detail - 8;
            bool     isPressed    = (responseType == XCB_KEY_PRESS);
            if (evdevKeycode < 256) {
                if (isPressed && pressedKeys[evdevKeycode]) {
                    break; // Abaikan duplicate press / X11 auto-repeat
                }
                if (!isPressed && !pressedKeys[evdevKeycode]) {
                    break; // Abaikan release yatim
                }
                pressedKeys[evdevKeycode] = isPressed;
            }
            IKeyboard::SKeyEvent keyEvent{
                .timeMs  = static_cast<uint32_t>(ev->time),
                .key     = evdevKeycode,
                .pressed = isPressed,
            };
            m_pKeyboard->events.key.emit(keyEvent);
            break;
        }
        case XCB_FOCUS_OUT: {
            for (uint32_t k = 0; k < 256; ++k) {
                if (pressedKeys[k]) {
                    pressedKeys[k] = false;
                    IKeyboard::SKeyEvent relEv{
                        .timeMs  = 0,
                        .key     = k,
                        .pressed = false,
                    };
                    m_pKeyboard->events.key.emit(relEv);
                }
            }
            break;
        }
        case XCB_BUTTON_PRESS:
        case XCB_BUTTON_RELEASE: {
            auto* ev = (xcb_button_press_event_t*)event;
            if (ev->detail >= 4 && ev->detail <= 7) {
                if (responseType == XCB_BUTTON_PRESS && m_pPointer) {
                    double dir   = (ev->detail == 4 || ev->detail == 6) ? -1.0 : 1.0;
                    uint32_t axis = (ev->detail == 6 || ev->detail == 7) ? 1 : 0;
                    IPointer::SAxisEvent axisEv{
                        .timeMs   = static_cast<uint32_t>(ev->time),
                        .axis     = static_cast<IPointer::ePointerAxis>(axis),
                        .source   = IPointer::AQ_POINTER_AXIS_SOURCE_WHEEL,
                        .delta    = dir * 15.0,
                        .discrete = dir * 1.0,
                    };
                    m_pPointer->events.axis.emit(axisEv);
                    m_pPointer->events.frame.emit();
                }
                break;
            }
            uint32_t linuxBtn = 272; // BTN_LEFT
            if (ev->detail == 2) linuxBtn = 274; // BTN_MIDDLE
            else if (ev->detail == 3) linuxBtn = 273; // BTN_RIGHT
            if (ev->detail >= 1 && ev->detail <= 3 && m_pPointer) {
                IPointer::SButtonEvent btnEv{
                    .timeMs  = static_cast<uint32_t>(ev->time),
                    .button  = linuxBtn,
                    .pressed = (responseType == XCB_BUTTON_PRESS),
                };
                m_pPointer->events.button.emit(btnEv);
            }
            break;
        }
        case XCB_EXPOSE:
        case XCB_MAP_NOTIFY: {
            if (!m_vOutputs.empty()) {
                m_vOutputs[0]->needsFrame = true;
            }
            break;
        }
        default: break;
    }
    return true;
}

uint32_t CX11Backend::capabilities() {
    return IBackendImplementation::AQ_BACKEND_CAPABILITY_POINTER;
}

void CX11Backend::onReady() {
    if (!m_vOutputs.empty() && m_pParent) {
        if (!m_vOutputs[0]->swapchain)
            m_vOutputs[0]->swapchain = CSwapchain::create(m_pAllocator, self.lock());
        m_pParent->events.newOutput.emit(m_vOutputs[0]);
    }
    if (m_pPointer && m_pParent) {
        m_pParent->events.newPointer.emit(m_pPointer);
    }
    if (m_pKeyboard && m_pParent) {
        m_pParent->events.newKeyboard.emit(m_pKeyboard);
    }
}

std::vector<SDRMFormat> CX11Backend::getRenderFormats() {
    return {{.drmFormat = DRM_FORMAT_ARGB8888, .modifiers = {DRM_FORMAT_MOD_LINEAR}}, {.drmFormat = DRM_FORMAT_XRGB8888, .modifiers = {DRM_FORMAT_MOD_LINEAR}}};
}

std::vector<SDRMFormat> CX11Backend::getCursorFormats() {
    return getRenderFormats();
}

bool CX11Backend::createOutput(const std::string& name) {
    auto selfRef = Hyprutils::Memory::reinterpretPointerCast<CX11Backend>(self.lock());
    auto output       = Hyprutils::Memory::makeShared<CX11Output>(selfRef, name);
    if (m_pScreen && m_pScreen->width_in_pixels > 0 && m_pScreen->height_in_pixels > 0) {
        output->m_vSize = {static_cast<double>(m_pScreen->width_in_pixels), static_cast<double>(m_pScreen->height_in_pixels)};
        if (!output->modes.empty()) {
            output->modes[0]->pixelSize = output->m_vSize;
            output->state->setMode(output->modes[0]);
        }
    }
    output->swapchain = CSwapchain::create(m_pAllocator, selfRef);
    m_vOutputs.emplace_back(output);

    output->m_window   = xcb_generate_id(m_pConnection);
    uint32_t mask      = XCB_CW_BACK_PIXEL | XCB_CW_BACKING_STORE | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK;
    uint32_t values[4] = {m_pScreen->black_pixel, XCB_BACKING_STORE_ALWAYS, 1, XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE | XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_FOCUS_CHANGE};

    xcb_create_window(m_pConnection, XCB_COPY_FROM_PARENT, output->m_window, m_pScreen->root,
                      0, 0, static_cast<uint16_t>(output->m_vSize.x), static_cast<uint16_t>(output->m_vSize.y),
                      0, XCB_WINDOW_CLASS_INPUT_OUTPUT, m_pScreen->root_visual,
                      mask, values);

    output->m_gc = xcb_generate_id(m_pConnection);
    xcb_create_gc(m_pConnection, output->m_gc, output->m_window, 0, nullptr);

    xcb_font_t cursorFont = xcb_generate_id(m_pConnection);
    xcb_open_font(m_pConnection, cursorFont, 6, "cursor");
    xcb_cursor_t arrowCursor = xcb_generate_id(m_pConnection);
    xcb_create_glyph_cursor(m_pConnection, arrowCursor, cursorFont, cursorFont,
                            68, 69, 0, 0, 0, 65535, 65535, 65535);
    xcb_change_window_attributes(m_pConnection, output->m_window, XCB_CW_CURSOR, &arrowCursor);
    xcb_close_font(m_pConnection, cursorFont);

    xcb_map_window(m_pConnection, output->m_window);
    xcb_flush(m_pConnection);
    free(xcb_get_input_focus_reply(m_pConnection, xcb_get_input_focus(m_pConnection), nullptr));

    auto getPlatformDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay eglDpy = getPlatformDisplay
        ? getPlatformDisplay(EGL_PLATFORM_XCB_EXT, m_pConnection, nullptr)
        : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (eglDpy != EGL_NO_DISPLAY && eglInitialize(eglDpy, nullptr, nullptr)) {
        EGLint cfgAttribs[] = {
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_NATIVE_VISUAL_ID, (EGLint)m_pScreen->root_visual,
            EGL_NONE
        };
        EGLConfig cfg = nullptr;
        EGLint numCfg = 0;
        if ((!eglChooseConfig(eglDpy, cfgAttribs, &cfg, 1, &numCfg) || numCfg == 0)) {
            EGLint fallbackAttribs[] = {
                EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                EGL_RED_SIZE, 8,
                EGL_GREEN_SIZE, 8,
                EGL_BLUE_SIZE, 8,
                EGL_NONE
            };
            eglChooseConfig(eglDpy, fallbackAttribs, &cfg, 1, &numCfg);
        }
        if (numCfg > 0 && cfg) {
            EGLSurface eglSurf = eglCreateWindowSurface(eglDpy, cfg, (EGLNativeWindowType)(uintptr_t)output->m_window, nullptr);
            if (eglSurf != EGL_NO_SURFACE) {
                output->m_eglDisplay = eglDpy;
                output->m_eglSurface = eglSurf;
                fprintf(stderr, "[CX11Output] Direct EGLWindowSurface created: dpy=%p surf=%p\n", eglDpy, eglSurf);
            } else {
                fprintf(stderr, "[CX11Output] eglCreateWindowSurface failed: 0x%x\n", eglGetError());
            }
        }
    }

    return true;
}

SP<IAllocator> CX11Backend::preferredAllocator() {
    return m_pAllocator;
}

std::vector<SP<IAllocator>> CX11Backend::getAllocators() {
    return {m_pAllocator};
}

Hyprutils::Memory::CWeakPointer<IBackendImplementation> CX11Backend::getPrimary() {
    return self;
}
