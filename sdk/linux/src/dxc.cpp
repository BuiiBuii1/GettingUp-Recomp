// DXC's library beside the executable: HLSL in, SPIR-V out. Apart from the other files, since its headers bring their own
// stand-ins for Windows' types.
#include <dlfcn.h>

#include <dxc/dxcapi.h>

#include <string>
#include <vector>

namespace host {

bool RunDxc(const char* library, const std::string& src, const std::vector<const wchar_t*>& args, std::vector<uint8_t>& out, std::string& errors) {
    static DxcCreateInstanceProc create = [&] {
        void* m = dlopen(library, RTLD_NOW | RTLD_LOCAL);
        return m ? reinterpret_cast<DxcCreateInstanceProc>(dlsym(m, "DxcCreateInstance")) : nullptr;
    }();
    // a compiler is not to be shared between threads: one per build thread
    thread_local CComPtr<IDxcCompiler3> compiler;
    if (!compiler && (!create || FAILED(create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))) {
        errors = "libdxcompiler.so could not be loaded";
        return false;
    }
    DxcBuffer buf{src.data(), src.size(), DXC_CP_UTF8};
    CComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    std::vector<LPCWSTR> list(args.begin(), args.end());
    HRESULT hr = compiler->Compile(&buf, list.data(), UINT32(list.size()), nullptr, IID_PPV_ARGS(&result));
    if (SUCCEEDED(hr) && result) result->GetStatus(&status);
    if (FAILED(status)) {
        CComPtr<IDxcBlobUtf8> err;
        if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&err), nullptr);
        errors = err && err->GetStringLength() ? err->GetStringPointer() : "no compiler output";
        return false;
    }
    CComPtr<IDxcBlob> spirv;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&spirv), nullptr);
    if (!spirv) {
        errors = "no SPIR-V out";
        return false;
    }
    const uint8_t* p = static_cast<const uint8_t*>(spirv->GetBufferPointer());
    out.assign(p, p + spirv->GetBufferSize());
    return true;
}

}  // namespace host
