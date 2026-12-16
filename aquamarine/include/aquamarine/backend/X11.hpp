#pragma once

#include "Backend.hpp"
#include "../output/Output.hpp"
#include "../input/Input.hpp"
#include <xcb/xcb.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <xcb/shm.h>
#include <hyprutils/math/Vector2D.hpp>
#include <hyprutils/memory/SharedPtr.hpp>
#include <hyprutils/memory/WeakPtr.hpp>

namespace Aquamarine {

    template <typename T>
    using SP = Hyprutils::Memory::CSharedPointer<T>;

    class CX11Backend;

    class CX11Pointer : public IPointer {
      public:
        CX11Pointer(SP<CX11Backend> backend);
        virtual ~CX11Pointer() = default;
        virtual const std::string& getName() override;

        SP<CX11Backend> m_pBackend;
        std::string     m_sName = "X11-Pointer";
    };

    class CX11Keyboard : public IKeyboard {
      public:
        CX11Keyboard(SP<CX11Backend> backend);
        virtual ~CX11Keyboard() = default;
        virtual const std::string& getName() override;

        SP<CX11Backend> m_pBackend;
        std::string     m_sName = "X11-Keyboard";
    };

    class CX11Output : public IOutput {
      public:
        CX11Output(SP<CX11Backend> backend, const std::string& name);
        virtual ~CX11Output();

        virtual bool                                                      commit() override;
        virtual bool                                                      test() override;
        virtual Hyprutils::Memory::CSharedPointer<IBackendImplementation> getBackend() override;
        virtual std::vector<SDRMFormat>                                   getRenderFormats() override;
        virtual void                                                      scheduleFrame(const scheduleFrameReason reason = AQ_SCHEDULE_UNKNOWN) override;
        virtual bool                                                      pendingPageFlip() override;
        virtual bool                                                      pendingIdleFrame() override;

        SP<CX11Backend>                                                   m_pBackend;
        Hyprutils::Math::Vector2D                                         m_vSize = {1280, 720};

        // XCB / SHM Presentation resources
        xcb_window_t                                                      m_window        = XCB_NONE;
        xcb_gcontext_t                                                    m_gc            = XCB_NONE;
        xcb_shm_seg_t                                                     m_shmSeg        = XCB_NONE;
        int                                                               m_shmID         = -1;
        void*                                                             m_pShmAddress   = nullptr;
        bool                                                              m_bShmSupported = false;

        struct wl_event_source*                                           m_pFrameTimer = nullptr;
        EGLDisplay                                                        m_eglDisplay  = EGL_NO_DISPLAY;
        EGLSurface                                                        m_eglSurface  = EGL_NO_SURFACE;
    };

    class CX11Backend : public IBackendImplementation {
      public:
        CX11Backend(SP<CBackend> backend);
        virtual ~CX11Backend();

        virtual eBackendType                                            type() override;
        virtual bool                                                    start() override;
        virtual std::vector<SP<SPollFD>>                                pollFDs() override;
        virtual int                                                     drmFD() override;
        virtual bool                                                    dispatchEvents() override;
        virtual uint32_t                                                capabilities() override;
        virtual void                                                    onReady() override;
        virtual std::vector<SDRMFormat>                                 getRenderFormats() override;
        virtual std::vector<SDRMFormat>                                 getCursorFormats() override;
        virtual bool                                                    createOutput(const std::string& name = "") override;
        virtual SP<IAllocator>                                          preferredAllocator() override;
        virtual std::vector<SP<IAllocator>>                             getAllocators() override;
        virtual Hyprutils::Memory::CWeakPointer<IBackendImplementation> getPrimary() override;
        virtual int                                                     drmRenderNodeFD() override;

        bool                                                            handleXCBEvent(xcb_generic_event_t* event);

        SP<CBackend>                                                    m_pParent;
        Hyprutils::Memory::CWeakPointer<CX11Backend>                    self;
        xcb_connection_t*                                               m_pConnection = nullptr;
        xcb_screen_t*                                                   m_pScreen     = nullptr;
        int                                                             m_iXCBConnFD  = -1;
        SP<SPollFD>                                                     m_pPollFD;

        std::vector<SP<CX11Output>>                                     m_vOutputs;
        SP<CX11Pointer>                                                 m_pPointer;
        SP<CX11Keyboard>                                                m_pKeyboard;
        SP<IAllocator>                                                  m_pAllocator;

        bool                                                            m_bRunning = false;

        friend class CX11Output;
    };
}
