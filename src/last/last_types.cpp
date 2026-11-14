#include "last_types.hpp"

#include <utility>

ScopedEvtHandle::ScopedEvtHandle(EVT_HANDLE handle) noexcept : handle_(handle) {}

ScopedEvtHandle::~ScopedEvtHandle() {
    if (handle_) EvtClose(handle_);
}

ScopedEvtHandle::ScopedEvtHandle(ScopedEvtHandle&& other) noexcept : handle_(other.handle_) {
    other.handle_ = nullptr;
}

ScopedEvtHandle& ScopedEvtHandle::operator=(ScopedEvtHandle&& other) noexcept {
    if (this != &other) {
        if (handle_) EvtClose(handle_);
        handle_ = other.handle_;
        other.handle_ = nullptr;
    }
    return *this;
}

EVT_HANDLE ScopedEvtHandle::get() const noexcept {
    return handle_;
}
