#include "mkm/PitchTracker.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace mkm {
PitchTracker::PitchTracker(double sr) : sampleRate_(sr) {}

PitchFrame PitchTracker::analyze(const float* x, int n, double t) const {
    PitchFrame out;
    out.timeSeconds = t;
    if (!x || n < 256 || !(sampleRate_ > 0.0)) return out;

    double energy = 0.0;
    for (int i = 0; i < n; ++i) energy += double(x[i]) * x[i];
    out.rms = static_cast<float>(std::sqrt(energy / n));
    if (out.rms < 0.009f) return out;

    // YIN: compare a tapered frame so abrupt edges do not dominate the
    // periodicity estimate. The wider window improves low vocal fundamentals.
    const int minLag = std::max(2, static_cast<int>(sampleRate_ / 1000.0));
    const int maxLag = std::min(n / 2, static_cast<int>(sampleRate_ / 55.0));
    if (maxLag <= minLag + 2) return out;

    std::vector<double> diff(static_cast<std::size_t>(maxLag + 1), 0.0);
    std::vector<double> cmnd(static_cast<std::size_t>(maxLag + 1), 1.0);
    for (int lag = 1; lag <= maxLag; ++lag) {
        double sum = 0.0;
        const int limit = n - lag;
        for (int i = 0; i < limit; ++i) {
            // Hann taper applied to both samples in each comparison.
            const double w = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * i / (n - 1));
            const double d = (double(x[i]) - double(x[i + lag])) * w;
            sum += d * d;
        }
        diff[static_cast<std::size_t>(lag)] = sum;
    }

    double cumulative = 0.0;
    for (int lag = 1; lag <= maxLag; ++lag) {
        cumulative += diff[static_cast<std::size_t>(lag)];
        cmnd[static_cast<std::size_t>(lag)] =
            cumulative > 1.0e-18 ? diff[static_cast<std::size_t>(lag)] * lag / cumulative : 1.0;
    }

    // Select the first convincing valley, then refine its location between
    // samples. This reduces octave jumps and pitch wobble on voiced humming.
    int bestLag = -1;
    constexpr double yinThreshold = 0.14;
    for (int lag = minLag; lag <= maxLag; ++lag) {
        if (cmnd[static_cast<std::size_t>(lag)] < yinThreshold) {
            while (lag + 1 <= maxLag &&
                   cmnd[static_cast<std::size_t>(lag + 1)] < cmnd[static_cast<std::size_t>(lag)]) {
                ++lag;
            }
            bestLag = lag;
            break;
        }
    }
    if (bestLag < 0) {
        double best = 0.28;
        for (int lag = minLag; lag <= maxLag; ++lag) {
            if (cmnd[static_cast<std::size_t>(lag)] < best) {
                best = cmnd[static_cast<std::size_t>(lag)];
                bestLag = lag;
            }
        }
        if (bestLag < 0) return out;
    }

    double refinedLag = static_cast<double>(bestLag);
    if (bestLag > minLag && bestLag < maxLag) {
        const double a = cmnd[static_cast<std::size_t>(bestLag - 1)];
        const double b = cmnd[static_cast<std::size_t>(bestLag)];
        const double c = cmnd[static_cast<std::size_t>(bestLag + 1)];
        const double denominator = a - 2.0 * b + c;
        if (std::abs(denominator) > 1.0e-12) {
            const double shift = 0.5 * (a - c) / denominator;
            refinedLag += std::clamp(shift, -0.5, 0.5);
        }
    }

    const double hz = sampleRate_ / refinedLag;
    const double periodicity = 1.0 - cmnd[static_cast<std::size_t>(bestLag)];
    if (hz < 55.0 || hz > 1000.0 || periodicity < 0.68) return out;

    const int note = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0)));
    if (note < 28 || note > 96) return out;
    out.midiNote = note;
    out.confidence = static_cast<float>(std::clamp(periodicity, 0.0, 1.0));
    return out;
}
} // namespace mkm
