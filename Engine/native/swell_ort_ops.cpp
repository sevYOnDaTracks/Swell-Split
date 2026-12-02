// Shared library form of the Swell custom operators, for
// SessionOptions.register_custom_ops_library() (Python checks and benchmarks).
#define ORT_API_MANUAL_INIT
#include "swell_ort_ops.h"
#undef ORT_API_MANUAL_INIT

extern "C" __declspec(dllexport) OrtStatus* ORT_API_CALL RegisterCustomOps(OrtSessionOptions* options,
                                                                          const OrtApiBase* api_base) {
    Ort::InitApi(api_base->GetApi(ORT_API_VERSION));
    static const swell::SelectiveScanOp op;
    static Ort::CustomOpDomain domain{swell::kDomain};
    static bool added = false;
    if (!added) {
        domain.Add(&op);
        added = true;
    }
    Ort::UnownedSessionOptions(options).Add(domain);
    return nullptr;
}
