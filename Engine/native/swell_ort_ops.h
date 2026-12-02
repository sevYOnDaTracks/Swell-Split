// Swell Split - ONNX Runtime custom operator "swell::SelectiveScan".
// Wraps swell_selective_scan (swell_scan.c). Header-only: include it in the
// plugin and add the domain to the session options, or build
// swell_ort_ops.cpp as a DLL to load it from Python.
#pragma once

#include <cstdint>
#include <vector>

#include "onnxruntime_cxx_api.h"

extern "C" void swell_selective_scan(float* y, float* state, const float* u, const float* delta,
                                     const float* a, const float* b, const float* c, const float* d,
                                     const float* z, int batch, int frames, int channels, int states,
                                     int carrying);

namespace swell {

struct SelectiveScanKernel {
    void Compute(OrtKernelContext* context) {
        Ort::KernelContext ctx(context);
        const auto u = ctx.GetInput(0);
        const auto delta = ctx.GetInput(1);
        const auto a = ctx.GetInput(2);
        const auto b = ctx.GetInput(3);
        const auto c = ctx.GetInput(4);
        const auto d = ctx.GetInput(5);
        const auto z = ctx.GetInput(6);
        const std::vector<int64_t> shape = u.GetTensorTypeAndShapeInfo().GetShape();   // [batch, frames, channels]
        const std::vector<int64_t> aShape = a.GetTensorTypeAndShapeInfo().GetShape();  // [channels, states]
        auto y = ctx.GetOutput(0, shape);
        const int batch = static_cast<int>(shape[0]);
        const int frames = static_cast<int>(shape[1]);
        const int channels = static_cast<int>(shape[2]);
        const int states = static_cast<int>(aShape[1]);
        if (batch == 0 || frames == 0 || channels == 0)
            return;
        // Runs on the inference thread, never on the audio thread.
        state_.resize(static_cast<size_t>(batch) * channels * states);
        swell_selective_scan(y.GetTensorMutableData<float>(), state_.data(),
                             u.GetTensorData<float>(), delta.GetTensorData<float>(), a.GetTensorData<float>(),
                             b.GetTensorData<float>(), c.GetTensorData<float>(), d.GetTensorData<float>(),
                             z.GetTensorData<float>(), batch, frames, channels, states, 0);
    }

private:
    std::vector<float> state_;
};

struct SelectiveScanOp : Ort::CustomOpBase<SelectiveScanOp, SelectiveScanKernel> {
    void* CreateKernel(const OrtApi&, const OrtKernelInfo*) const { return new SelectiveScanKernel(); }
    const char* GetName() const { return "SelectiveScan"; }
    const char* GetExecutionProviderType() const { return "CPUExecutionProvider"; }
    size_t GetInputTypeCount() const { return 7; }
    ONNXTensorElementDataType GetInputType(size_t) const { return ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT; }
    size_t GetOutputTypeCount() const { return 1; }
    ONNXTensorElementDataType GetOutputType(size_t) const { return ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT; }
};

inline constexpr const char* kDomain = "swell";

}  // namespace swell
