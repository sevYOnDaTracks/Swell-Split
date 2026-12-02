/*
 * Swell Split - selective state-space scan (the recurrence inside every Mamba
 * layer of the voice isolator), in C. With MSVC and /arch:AVX2 the inner loop
 * uses AVX2 and the vector exp of the Microsoft runtime; everywhere else (clang,
 * gcc, Apple Silicon) it is a plain loop the compiler can vectorise. OpenMP is
 * used when the compiler provides it.
 *
 *   h[t] = exp(delta[t] * a) * h[t-1] + delta[t] * u[t] * b[t]
 *   y[t] = sum_n(h[t][n] * c[t][n]) + d * u[t]        (* silu(z[t]) if gated)
 *
 * Layouts (row-major, float32):
 *   u, delta, z, y : [batch, frames, channels]
 *   a              : [channels, states]
 *   b, c           : [batch, frames, states]
 *   d              : [channels]
 *   state          : [batch, channels, states]   read if carrying, always written
 *
 * No allocation: `state` is the working memory. Rows are independent, so they
 * run in parallel. Matches the reference recurrence to float32 rounding.
 */
#include <math.h>
#include <stddef.h>

#if defined(_MSC_VER) && defined(__AVX2__)
#define SWELL_SCAN_AVX2 1
#include <immintrin.h>
#else
#define SWELL_SCAN_AVX2 0
#endif
#include <string.h>

#ifdef _WIN32
#define SWELL_API __declspec(dllexport)
#else
#define SWELL_API __attribute__((visibility("default")))
#endif

SWELL_API void swell_selective_scan(
    float* y, float* state,
    const float* u, const float* delta, const float* a,
    const float* b, const float* c, const float* d, const float* z,
    int batch, int frames, int channels, int states, int carrying)
{
    const int vec = SWELL_SCAN_AVX2 ? (states & ~7) : 0;
    int row;
#pragma omp parallel for schedule(static)
    for (row = 0; row < batch; ++row) {
        float* h = state + (size_t)row * channels * states;
        if (!carrying)
            memset(h, 0, sizeof(float) * (size_t)channels * states);
        for (int t = 0; t < frames; ++t) {
            const size_t at = ((size_t)row * frames + t) * channels;
            const float* bt = b + ((size_t)row * frames + t) * states;
            const float* ct = c + ((size_t)row * frames + t) * states;
            for (int ch = 0; ch < channels; ++ch) {
                const float step = delta[at + ch];
                const float x = u[at + ch];
                const float drive = step * x;
                const float* rate = a + (size_t)ch * states;
                float* hc = h + (size_t)ch * states;
                float out = 0.0f;
                int n = 0;
#if SWELL_SCAN_AVX2
                if (vec) {
                    const __m256 vstep = _mm256_set1_ps(step);
                    const __m256 vdrive = _mm256_set1_ps(drive);
                    __m256 acc = _mm256_setzero_ps();
                    for (; n < vec; n += 8) {
                        const __m256 decay = _mm256_exp_ps(_mm256_mul_ps(vstep, _mm256_loadu_ps(rate + n)));
                        const __m256 hn = _mm256_add_ps(_mm256_mul_ps(decay, _mm256_loadu_ps(hc + n)),
                                                        _mm256_mul_ps(vdrive, _mm256_loadu_ps(bt + n)));
                        _mm256_storeu_ps(hc + n, hn);
                        acc = _mm256_add_ps(acc, _mm256_mul_ps(hn, _mm256_loadu_ps(ct + n)));
                    }
                    __m128 s = _mm_add_ps(_mm256_castps256_ps128(acc), _mm256_extractf128_ps(acc, 1));
                    s = _mm_hadd_ps(s, s);
                    s = _mm_hadd_ps(s, s);
                    out = _mm_cvtss_f32(s);
                }
#endif
                for (; n < states; ++n) {
                    hc[n] = expf(step * rate[n]) * hc[n] + drive * bt[n];
                    out += hc[n] * ct[n];
                }
                out += x * d[ch];
                if (z) {
                    const float g = z[at + ch];
                    out *= g / (1.0f + expf(-g));
                }
                y[at + ch] = out;
            }
        }
    }
}
