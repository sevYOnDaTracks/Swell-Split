#include "PhaseMatch.h"

#include <algorithm>
#include <cmath>

namespace swell {

namespace {

/// Solves the symmetric Toeplitz system T x = y, T[i][j] = r[|i - j|] (Levinson recursion).
std::vector<double> solveToeplitz(const std::vector<double>& r, const std::vector<double>& y) {
    const std::size_t n = y.size();
    std::vector<double> x(n, 0.0), a(n + 1, 0.0), next(n + 1, 0.0);
    if (n == 0 || r[0] == 0.0) return x;
    double error = r[0];
    x[0] = y[0] / r[0];
    for (std::size_t m = 1; m < n; ++m) {
        double acc = r[m];
        for (std::size_t i = 1; i < m; ++i) acc += a[i] * r[m - i];
        const double k = -acc / error;
        for (std::size_t i = 1; i < m; ++i) next[i] = a[i] + k * a[m - i];
        next[m] = k;
        for (std::size_t i = 1; i <= m; ++i) a[i] = next[i];
        error *= 1.0 - k * k;
        if (error <= 0.0) break;  // numerically singular: keep the lower-order solution
        double rhs = y[m];
        for (std::size_t i = 0; i < m; ++i) rhs -= x[i] * r[m - i];
        const double q = rhs / error;
        for (std::size_t i = 0; i < m; ++i) x[i] += q * a[m - i];
        x[m] = q;
    }
    return x;
}

}  // namespace

std::vector<double> phaseMatchVoice(const float* input, const float* voice, std::size_t numSamples,
                                    std::vector<float>& matched, const PhaseMatchSettings& s) {
    const int taps = s.pre + s.post;
    const std::ptrdiff_t n = static_cast<std::ptrdiff_t>(numSamples);
    std::vector<double> r(static_cast<std::size_t>(taps), 0.0), rhs(static_cast<std::size_t>(taps), 0.0);

    // r[k] = sum_n voice[n] voice[n - k]; rhs[i] = sum_n input[n] voice[n - (i - pre)]
#pragma omp parallel for schedule(static)
    for (int k = 0; k < taps; ++k) {
        double acc = 0.0;
        for (std::ptrdiff_t i = k; i < n; ++i) acc += static_cast<double>(voice[i]) * voice[i - k];
        r[static_cast<std::size_t>(k)] = acc;

        const std::ptrdiff_t lag = k - s.pre;
        const std::ptrdiff_t begin = std::max<std::ptrdiff_t>(0, lag), end = std::min(n, n + lag);
        double cross = 0.0;
        for (std::ptrdiff_t i = begin; i < end; ++i) cross += static_cast<double>(input[i]) * voice[i - lag];
        rhs[static_cast<std::size_t>(k)] = cross;
    }
    r[0] *= 1.0 + s.regularisation;
    const std::vector<double> h = solveToeplitz(r, rhs);

    matched.assign(numSamples, 0.0f);
    std::vector<float> hf(h.size());
    for (std::size_t j = 0; j < h.size(); ++j) hf[j] = static_cast<float>(h[j]);
#pragma omp parallel for schedule(static)
    for (std::ptrdiff_t i = 0; i < n; ++i) {
        // matched[i] = sum_j h[j] * voice[i + pre - j]
        const std::ptrdiff_t jLo = std::max<std::ptrdiff_t>(0, i + s.pre - (n - 1));
        const std::ptrdiff_t jHi = std::min<std::ptrdiff_t>(taps - 1, i + s.pre);
        double acc = 0.0;
        for (std::ptrdiff_t j = jLo; j <= jHi; ++j) acc += static_cast<double>(hf[static_cast<std::size_t>(j)]) * voice[i + s.pre - j];
        matched[static_cast<std::size_t>(i)] = static_cast<float>(acc);
    }
    return h;
}

}  // namespace swell
