// HLSL to SPIR-V for the Vulkan renderer, with DXC beside the executable; gpu/spirv.cpp is the Windows one
#include "gpu/spirv.h"

#include <cstring>
#include <vector>

#include "app/app.h"

using Microsoft::WRL::ComPtr;

namespace host {
bool RunDxc(const char* library, const std::string& src, const std::vector<const wchar_t*>& args, std::vector<uint8_t>& out, std::string& errors);
}

namespace gpu {

ComPtr<ID3DBlob> CompileSpirv(const std::string& src, const std::string& entry, const std::string& profile, std::string& errors) {
    static const std::string library = (app::ExeDir() / "libdxcompiler.so").string();
    std::wstring target(profile.begin(), profile.end()), main(entry.begin(), entry.end());
    std::wstring textures = std::to_wstring(kSpirvTextureBinding), samplers = std::to_wstring(kSpirvSamplerBinding);
    std::vector<uint8_t> out;
    // as gpu/spirv.cpp has them
    if (!host::RunDxc(library.c_str(), src,
                      {L"-spirv", L"-T", target.c_str(), L"-E", main.c_str(), L"-HV", L"2018", L"-fspv-target-env=vulkan1.1",
                       L"-fspv-entrypoint-name=main", L"-fvk-use-dx-position-w", L"-fvk-b-shift", L"0", L"0", L"-fvk-t-shift",
                       textures.c_str(), L"0", L"-fvk-s-shift", samplers.c_str(), L"0"},
                      out, errors))
        return nullptr;
    ComPtr<ID3DBlob> code;
    code.Attach(new ID3DBlob(out.size()));
    std::memcpy(code->GetBufferPointer(), out.data(), out.size());
    return code;
}

}  // namespace gpu
