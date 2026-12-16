#pragma once

#include "Allocator.hpp"
#include <hyprutils/memory/SharedPtr.hpp>
#include <sys/shm.h>

namespace Aquamarine {

    class CSHMBuffer : public IBuffer {
      public:
        SDMABUFAttrs dmabuf() override;
        CSHMBuffer(const SAllocatorBufferParams& params, int shmID, void* address, size_t size);
        virtual ~CSHMBuffer();

        virtual eBufferCapability                      caps() override;
        virtual eBufferType                            type() override;
        virtual void                                   update(const Hyprutils::Math::CRegion& damage) override;
        virtual bool                                   isSynchronous() override;
        virtual bool                                   good() override;
        virtual SSHMAttrs                              shm() override;
        virtual std::tuple<uint8_t*, uint32_t, size_t> beginDataPtr(uint32_t flags) override;
        virtual void                                   endDataPtr() override;

        int                                            m_shmID    = -1;
        void*                                          m_pAddress = nullptr;
        size_t                                         m_size     = 0;
        SSHMAttrs                                      m_shmAttrs;
    };

    class CSHMAllocator : public IAllocator {
      public:
        static Hyprutils::Memory::CSharedPointer<CSHMAllocator> create(Hyprutils::Memory::CWeakPointer<CBackend> backend);
        CSHMAllocator(Hyprutils::Memory::CWeakPointer<CBackend> backend);
        virtual ~CSHMAllocator() = default;

        virtual Hyprutils::Memory::CSharedPointer<IBuffer>  acquire(const SAllocatorBufferParams& params, Hyprutils::Memory::CSharedPointer<CSwapchain> swapchain) override;
        virtual Hyprutils::Memory::CSharedPointer<CBackend> getBackend() override;
        virtual int                                         drmFD() override;
        virtual eAllocatorType                              type() override;

      private:
        Hyprutils::Memory::CWeakPointer<CBackend> m_pBackend;
    };
}
