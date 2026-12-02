// Swell Split - small radix-2 FFT (power-of-two sizes), no dependency.
// The neural network dominates the cost by orders of magnitude, so clarity
// wins over speed here.
#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace swell {

template <typename T>
class Fft {
public:
    explicit Fft(std::size_t size) : n_(size), rev_(size), twiddle_(size / 2) {
        std::size_t bits = 0;
        while ((std::size_t{1} << bits) < n_) ++bits;
        for (std::size_t i = 0; i < n_; ++i) {
            std::size_t r = 0;
            for (std::size_t b = 0; b < bits; ++b)
                if (i & (std::size_t{1} << b)) r |= std::size_t{1} << (bits - 1 - b);
            rev_[i] = r;
        }
        const double pi = 3.14159265358979323846;
        for (std::size_t k = 0; k < n_ / 2; ++k)
            twiddle_[k] = std::complex<T>(static_cast<T>(std::cos(-2.0 * pi * k / n_)),
                                          static_cast<T>(std::sin(-2.0 * pi * k / n_)));
    }

    std::size_t size() const { return n_; }

    /// In-place forward transform (no scaling).
    void forward(std::complex<T>* data) const { transform(data, false); }

    /// In-place inverse transform, scaled by 1/N.
    void inverse(std::complex<T>* data) const {
        transform(data, true);
        const T scale = T(1) / static_cast<T>(n_);
        for (std::size_t i = 0; i < n_; ++i) data[i] *= scale;
    }

private:
    void transform(std::complex<T>* data, bool inverse) const {
        for (std::size_t i = 0; i < n_; ++i)
            if (i < rev_[i]) std::swap(data[i], data[rev_[i]]);
        for (std::size_t len = 2; len <= n_; len <<= 1) {
            const std::size_t half = len / 2, step = n_ / len;
            for (std::size_t start = 0; start < n_; start += len) {
                for (std::size_t k = 0; k < half; ++k) {
                    std::complex<T> w = twiddle_[k * step];
                    if (inverse) w = std::conj(w);
                    const std::complex<T> odd = data[start + k + half] * w;
                    const std::complex<T> even = data[start + k];
                    data[start + k] = even + odd;
                    data[start + k + half] = even - odd;
                }
            }
        }
    }

    std::size_t n_;
    std::vector<std::size_t> rev_;
    std::vector<std::complex<T>> twiddle_;
};

/// Periodic Hann window (the one torch.hann_window and scipy 'hann' return).
template <typename T>
std::vector<T> hannPeriodic(std::size_t size) {
    std::vector<T> w(size);
    const double pi = 3.14159265358979323846;
    for (std::size_t i = 0; i < size; ++i)
        w[i] = static_cast<T>(0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(i) / static_cast<double>(size)));
    return w;
}

}  // namespace swell
