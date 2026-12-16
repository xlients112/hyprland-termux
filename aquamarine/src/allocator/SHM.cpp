#include <aquamarine/allocator/SHM.hpp>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <cstring>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif

static int aq_memfd_create(const char* name, unsigned int flags) {
    return static_cast<int>(syscall(SYS_memfd_create, name, flags));
}

using namespace Aquamarine;

// --- CSHMBuffer ---

CSHMBuffer::CSHMBuffer(const SAllocatorBufferParams& params, int shmID, void* address, size_t size)
    : m_shmID(shmID), m_pAddress(address), m_size(size) {
    this->size          = params.size;
    m_shmAttrs.success  = good();
    m_shmAttrs.fd       = shmID;
    m_shmAttrs.format   = params.format;
    m_shmAttrs.size     = params.size;
    m_shmAttrs.stride   = static_cast<int>(params.size.x * 4); // ARGB8888 (4 bytes/pixel)
    m_shmAttrs.offset   = 0;
}

CSHMBuffer::~CSHMBuffer() {
    if (m_pAddress && m_pAddress != MAP_FAILED) {
        munmap(m_pAddress, m_size);
    }
    if (m_shmID >= 0) {
        close(m_shmID);
    }
}

eBufferCapability CSHMBuffer::caps() {
    return BUFFER_CAPABILITY_DATAPTR;
}

eBufferType CSHMBuffer::type() {
    return BUFFER_TYPE_SHM;
}

void CSHMBuffer::update(const Hyprutils::Math::CRegion& damage) {
    // Sinkronisasi damage ditangani oleh backend X11
}

bool CSHMBuffer::isSynchronous() {
    return true;
}

bool CSHMBuffer::good() {
    return m_pAddress != nullptr && m_pAddress != (void*)-1 && m_shmID != -1;
}

SSHMAttrs CSHMBuffer::shm() {
    return m_shmAttrs;
}

SDMABUFAttrs CSHMBuffer::dmabuf() {
    SDMABUFAttrs attrs{};
    attrs.success = false;
    attrs.format  = m_shmAttrs.format;
    attrs.size    = m_shmAttrs.size;
    return attrs;
}

std::tuple<uint8_t*, uint32_t, size_t> CSHMBuffer::beginDataPtr(uint32_t flags) {
    return {static_cast<uint8_t*>(m_pAddress), m_shmAttrs.format, static_cast<size_t>(m_shmAttrs.stride)};
}

void CSHMBuffer::endDataPtr() {
    // Tidak ada unmap sementara karena SHM tetap ter-attach selama buffer hidup
}

// --- CSHMAllocator ---

CSHMAllocator::CSHMAllocator(Hyprutils::Memory::CWeakPointer<CBackend> backend) : m_pBackend(backend) {}

Hyprutils::Memory::CSharedPointer<CSHMAllocator> CSHMAllocator::create(Hyprutils::Memory::CWeakPointer<CBackend> backend) {
    return Hyprutils::Memory::makeShared<CSHMAllocator>(backend);
}

Hyprutils::Memory::CSharedPointer<IBuffer> CSHMAllocator::acquire(const SAllocatorBufferParams& params, Hyprutils::Memory::CSharedPointer<CSwapchain> swapchain) {
    size_t size = static_cast<size_t>(params.size.x) * static_cast<size_t>(params.size.y) * 4;
    if (size == 0)
        return nullptr;

    int shmID = aq_memfd_create("aq-x11-shm", MFD_CLOEXEC);
    if (shmID < 0)
        return nullptr;

    if (ftruncate(shmID, static_cast<off_t>(size)) < 0) {
        close(shmID);
        return nullptr;
    }

    void* address = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, shmID, 0);
    if (address == MAP_FAILED) {
        close(shmID);
        return nullptr;
    }

    return Hyprutils::Memory::makeShared<CSHMBuffer>(params, shmID, address, size);
}

Hyprutils::Memory::CSharedPointer<CBackend> CSHMAllocator::getBackend() {
    return m_pBackend.lock();
}

int CSHMAllocator::drmFD() {
    return -1;
}

eAllocatorType CSHMAllocator::type() {
    return (eAllocatorType)99;
}

#include <aquamarine/allocator/GBM.hpp>
Hyprutils::Memory::CSharedPointer<CGBMAllocator> CGBMAllocator::create(int drmFD, Hyprutils::Memory::CWeakPointer<CBackend> backend) {
    return nullptr;
}
