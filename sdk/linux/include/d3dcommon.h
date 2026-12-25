#pragma once
// a compiled shader and the primitive topologies, for the shared renderer code
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <windows.h>

enum D3D_PRIMITIVE_TOPOLOGY {
    D3D_PRIMITIVE_TOPOLOGY_UNDEFINED = 0,
    D3D_PRIMITIVE_TOPOLOGY_POINTLIST = 1,
    D3D_PRIMITIVE_TOPOLOGY_LINELIST = 2,
    D3D_PRIMITIVE_TOPOLOGY_LINESTRIP = 3,
    D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST = 4,
    D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP = 5,
};

struct ID3DBlob {
    explicit ID3DBlob(size_t size) : bytes_(size) {}
    void* GetBufferPointer() { return bytes_.data(); }
    size_t GetBufferSize() const { return bytes_.size(); }
    uint32_t AddRef() { return ++refs_; }
    uint32_t Release() {
        uint32_t left = --refs_;
        if (!left) delete this;
        return left;
    }

private:
    std::vector<uint8_t> bytes_;
    std::atomic<uint32_t> refs_{1};
};
