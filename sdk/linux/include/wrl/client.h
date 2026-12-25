#pragma once
// a counted reference with the names of the Windows SDK's
#include <cstddef>
#include <utility>

namespace Microsoft::WRL {
template <class T>
class ComPtr {
public:
    ComPtr() = default;
    ComPtr(std::nullptr_t) {}
    ComPtr(const ComPtr& o) : p_(o.p_) { Add(); }
    ComPtr(ComPtr&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    ~ComPtr() { Drop(); }
    ComPtr& operator=(ComPtr o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    T* Get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    void Attach(T* p) {
        Drop();
        p_ = p;
    }
    void Reset() {
        Drop();
        p_ = nullptr;
    }

private:
    void Add() {
        if (p_) p_->AddRef();
    }
    void Drop() {
        if (p_) p_->Release();
    }
    T* p_ = nullptr;
};
}  // namespace Microsoft::WRL
