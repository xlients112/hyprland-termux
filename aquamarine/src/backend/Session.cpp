#include <aquamarine/backend/Session.hpp>
#include <aquamarine/backend/Backend.hpp>

using namespace Aquamarine;

CSession::~CSession() = default;

Hyprutils::Memory::CSharedPointer<CSession> CSession::attempt(Hyprutils::Memory::CSharedPointer<CBackend> backend_) {
    return nullptr;
}

std::vector<Hyprutils::Memory::CSharedPointer<SPollFD>> CSession::pollFDs() {
    return {};
}

void CSession::dispatchPendingEventsAsync() {}

bool CSession::switchVT(uint32_t vt) {
    return false;
}

void CSession::onReady() {}

void CSession::dispatchUdevEvents() {}
void CSession::dispatchLibinputEvents() {}
void CSession::dispatchLibseatEvents() {}
