#pragma once
#include "Parameters.h"
#include <complex>

namespace tele
{
// Remove three quarters of an increase in dB. Keep a little emphasis for
// intentional boosts, and never turn up cuts, noise floors or gaps.
inline float compensationGain(double before, double after) noexcept
{
    return after > before && before > 0 ? float(std::pow(before/after,.375)) : 1.f;
}

// BS.1770 K-weighting for the detector only. Use the same response for
// streaming stereo samples and for precomputed FFT bin power weights.
struct KWeighting
{
    using Pair = std::complex<double>;
    struct Biquad
    {
        double b0, b1, b2, a1, a2;
        double power(Pair z) const noexcept
        {
            return std::norm(b0+z*(b1+z*b2))/std::norm(1.+z*(a1+z*a2));
        }
    };
    struct State
    {
        Pair u {}, v {};
        Pair tick(Pair x, const Biquad& b) noexcept
        {
            const auto y = b.b0*x+u;
            u = b.b1*x-b.a1*y+v;
            v = b.b2*x-b.a2*y;
            return y;
        }
    };
    struct Filter { State shelf, highpass; };
    Biquad shelf {}, highpass {};

    void prepare(double rate) noexcept
    {
        const auto warp = [rate](double hz)
        {
            return std::tan(juce::MathConstants<double>::pi*std::min(.45,hz/rate));
        };
        const double k = warp(1681.974450955533), q = k/.7071752369554196;
        const double h = std::pow(10.,3.999843853973347/20.), m = std::pow(h,.4996667741545416);
        const double a = 1+q+k*k;
        shelf = {(h+m*q+k*k)/a,2*(k*k-h)/a,(h-m*q+k*k)/a,2*(k*k-1)/a,(1-q+k*k)/a};
        const double r = warp(38.13547087602444), t = r/.5003270373238773, d = 1+t+r*r;
        highpass = {1,-2,1,2*(r*r-1)/d,(1-t+r*r)/d};
    }

    float binPower(double radians) const noexcept
    {
        const auto z = std::polar(1.,-radians);
        return float(shelf.power(z)*highpass.power(z));
    }

    double power(std::complex<float> x, Filter& state) const noexcept
    {
        return std::norm(state.highpass.tick(state.shelf.tick(x,shelf),highpass));
    }
};

// Stereo-linked return trim. Integrate small groups before computing the
// ratio and smooth the gain at sample rate, including switch changes.
class ReturnTrim
{
public:
    void prepare(double rate, double seconds) noexcept
    {
        meter = 1-std::exp(-interval/(seconds*rate));
        attack = 1-std::exp(-1/(.012*rate));
        release = 1-std::exp(-1/(.12*rate));
        mix.reset(rate,.02);
        reset();
    }

    void reset() noexcept
    {
        before = after = input = output = cross = correlation = 0;
        samples = 0;
        target = gain = 1;
        first = true;
    }

    void enable(float on) noexcept
    {
        if (first) mix.setCurrentAndTargetValue(on);
        else mix.setTargetValue(on);
        first = false;
    }

    float tick(double dry, double wet, double dot = 0) noexcept
    {
        input += dry;
        output += wet;
        cross += dot;
        if (++samples == interval)
        {
            before += meter*(input-before);
            after += meter*(output-after);
            correlation += meter*(cross-correlation);
            // Hold through silence so a ringing return cannot mute itself.
            if (input > 1.e-10)
            {
                target = 1;
                if (after+2*correlation > before)
                {
                    // Power added to a coherent path is g²*after + 2*g*correlation.
                    // Solve for unity, then apply the usual partial correction.
                    // With no coherent path this reduces to the power ratio.
                    const double root = std::sqrt(correlation*correlation+before*after);
                    const double g = correlation < 0 ? (root-correlation)/after : before/(root+correlation);
                    target = compensationGain(g*g,1);
                }
            }
            samples = 0;
            input = output = cross = 0;
        }
        gain += (target < gain ? attack : release)*(target-gain);
        return 1+mix.getNextValue()*float(gain-1);
    }

private:
    static constexpr int interval = 32;
    juce::SmoothedValue<float> mix;
    double before = 0, after = 0, input = 0, output = 0, target = 1, gain = 1;
    double cross = 0, correlation = 0;
    double meter = 0, attack = 0, release = 0;
    int samples = 0;
    bool first = true;
};
}
