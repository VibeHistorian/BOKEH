#pragma once
#include "GainCompensation.h"
#include <complex>

namespace tele
{
// For packed L+iR spectra the positive and conjugated negative halves both
// advance in the same direction. Their dot product tracks phase even for
// anti-phase stereo, with one common rotation preserving the stereo image.
class SpectralCharacters
{
    using C = std::complex<float>;
    struct Partial
    {
        C rotation {1,0}, positive {}, negative {}, step {1,0};
        float hold = 0, boost = 0, floor = 0;
        int translation = 0;
        C factor {1,0};
    };
    std::vector<Partial> partials;
    std::vector<double> prefix;
    float phase = 0, secondPhase = 0, shiftPhase = 0;
    int last = -1;
    float seconds = 0;
    double livePower = 0, combinedPower = 0;
    float traceGain = 1, traceRate = 0;
    float floorDown = 0, floorUp = 0, boostDown = 0, boostUp = 0;
    static constexpr float pi = juce::MathConstants<float>::pi;

    static C advance(const std::vector<C>& now, const std::vector<C>& prior, int k, int m) noexcept
    {
        const auto z = now[k]*std::conj(prior[k]) + prior[m]*std::conj(now[m]);
        const float power = std::norm(z);
        if (power > 1.e-24f) return z/std::sqrt(power);
        constexpr C nominal[] {{1,0},{0,1},{-1,0},{0,-1}};
        return nominal[k%4];
    }

public:
    void prepare(int bins, float hopSeconds, float hopRatio = 1)
    {
        partials.resize(bins);
        prefix.resize(bins+1);
        seconds = hopSeconds;
        traceRate = 1-std::exp(-seconds/.35f);
        // Keep Night Vision's detector time constants across resolutions.
        const auto rate = [hopRatio](float a) { return hopRatio == 1 ? a : 1-std::pow(1-a,hopRatio); };
        floorDown = rate(.2f);
        floorUp = rate(.002f);
        boostDown = rate(.8f);
        boostUp = rate(.28f);
        reset();
    }
    void reset() noexcept { last = -1; }

    // Add only the change from dry into the common synthesis spectrum.
    void render(const Settings& s, const std::vector<C>& input, const std::vector<C>& prior,
                const std::vector<float>& power, const std::vector<float>& weights,
                std::vector<C>& out, float level, bool stereo) noexcept
    {
        const int style = int(s.v[character]), n = int(input.size());
        if (last != style)
        {
            std::fill(partials.begin(),partials.end(),Partial{});
            phase = secondPhase = shiftPhase = 0;
            livePower = combinedPower = 0;
            traceGain = 1;
        }
        last = style;
        if (style == ultraviolet) return translate(s,input,weights,out,level);
        if (style == floaters || style == negative) return sculpt(s,input,power,weights,out,level);
        if (style == tunnel)
        {
            transpose(s,input,prior,power,weights,out,level,stereo);
            return;
        }

        const float decayFactor = std::exp(-6907.755f*seconds/s.v[fadeTime]);
        const float replace = .02f+.0098f*s.v[renewal];
        const float scale = 8.f/(n*n);
        const float maximum = juce::Decibels::decibelsToGain(s.v[exposure])-1;
        const float quiet = std::pow(10.f,.1f*s.v[sensitivity]);
        const float minimum = std::pow(10.f,.1f*s.v[noiseFloor]);
        double live = 0, combined = 0;
        const float trim = s.v[gainCompensation] ? traceGain : 1.f;
        for (int k = 1; k < n/2; ++k)
        {
            const int m = n-k;
            auto& p = partials[k];
            const float w = weights[k];
            if (style == night)
            {
                const float energy = power[k]*scale;
                // Slow upward tracking prevents isolated events from setting
                // the floor. Keep the floor below the sensitivity threshold.
                p.floor += (energy < p.floor ? floorDown : floorUp)*(energy-p.floor);
                const float gate = std::max(minimum,std::min(.2f*quiet,.15f*p.floor));
                const float local = .5f*scale*(power[std::max(0,k-4)]+power[std::min(n/2,k+4)]);
                const float detail = local/(local+energy+minimum);
                const float target = maximum*(quiet/(quiet+energy))*(energy/(energy+gate))
                                   *(1-.01f*s.v[contrast]*(1-detail));
                p.boost += (target < p.boost ? boostDown : boostUp)*(target-p.boost);
                const float gain = w*level*std::min(target,p.boost);
                out[k] += input[k]*gain;
                out[m] += input[m]*gain;
                continue;
            }

            // Hold the complex stereo pair and keep advancing its phase.
            // Selection only affects new captures, never a decaying trace.
            p.positive *= p.step;
            p.negative *= std::conj(p.step);
            p.hold -= seconds;
            if (p.hold <= 0)
            {
                p.positive *= decayFactor;
                p.negative *= decayFactor;
            }
            const float stored = .5f*(std::norm(p.positive)+std::norm(p.negative));
            const float incoming = power[k]*w*w;
            if (incoming > 1.e-12f && incoming > stored*(1.15f-.6f*replace))
            {
                const float blend = incoming > 4*stored ? 1.f : replace;
                p.positive += blend*(input[k]*w-p.positive);
                p.negative += blend*(input[m]*w-p.negative);
                p.step = advance(input,prior,k,m);
                p.hold = .001f*s.v[persistence];
            }
            // Let the trace emerge as the live component recedes.
            const float memoryLevel = .01f*s.v[memory];
            const float denominator = stored+incoming*4+1.e-16f;
            const float trace = memoryLevel*stored/denominator;
            live += 2*incoming;
            combined += std::norm(w*input[k]+trace*p.positive)+std::norm(w*input[m]+trace*p.negative);
            const float gain = memoryLevel*level*stored/denominator*trim;
            out[k] += gain*p.positive;
            out[m] += gain*p.negative;
        }
        if (style == afterimage)
        {
            // Integrate successive captures and their decay. Use the previous
            // frame's trim above, smoothed by overlap-add. Since only the added
            // trace gets trimmed, give it twice the correction in dB.
            livePower += traceRate*(live-livePower);
            combinedPower += traceRate*(combined-combinedPower);
            if (live > 1.e-10)
            {
                const float gain = compensationGain(livePower,combinedPower);
                traceGain = gain*gain;
            }
        }
    }

private:
    void advancePhase(float& cycles, float hz) const noexcept
    {
        cycles += hz*seconds;
        cycles -= std::floor(cycles);
    }

    void translate(const Settings& s, const std::vector<C>& input, const std::vector<float>& weights,
                   std::vector<C>& out, float level) noexcept
    {
        // A common Hz offset breaks harmonic spacing. Advance phase at the
        // frame centre and blend adjacent translations across bin boundaries.
        const int n = int(input.size());
        const float hz = std::max(0.f,s.v[shiftHz]+s.v[shimmer]*std::sin(2*pi*phase));
        advancePhase(phase,s.v[flutter]);
        advancePhase(shiftPhase,hz);
        const float bins = 4*seconds*hz;
        const int whole = int(bins);
        const float t = bins-whole;
        const C rotation = std::polar(1.f,2*pi*shiftPhase);
        const C a = rotation*((whole%2 ? -1.f : 1.f)*(1+.72f*t*(1-t)));
        for (int k = 1; k < n/2; ++k)
        {
            const float w = level*weights[k];
            const C positive = w*input[k], mirror = w*input[n-k];
            out[k] -= positive;
            out[n-k] -= mirror;
            const int dst = k+whole;
            if (dst >= n/2) continue;
            out[dst] += (1-t)*a*positive;
            out[n-dst] += (1-t)*std::conj(a)*mirror;
            if (dst+1 >= n/2) continue;
            out[dst+1] -= t*a*positive;
            out[n-dst-1] -= t*std::conj(a)*mirror;
        }
    }

    void sculpt(const Settings& s, const std::vector<C>& input, const std::vector<float>& power,
                const std::vector<float>& weights, std::vector<C>& out, float level) noexcept
    {
        const int n = int(input.size());
        const bool moving = s.v[character] == floaters;
        if (moving)
        {
            advancePhase(phase,s.v[orbit]);
            advancePhase(secondPhase,.613f*s.v[orbit]);
        }
        else
        {
            prefix[0] = 0;
            for (int k = 0; k <= n/2; ++k) prefix[k+1] = prefix[k]+power[k];
        }
        const float span = std::exp2(s.v[neighbourhood]/24.f);
        const float maxLift = juce::Decibels::decibelsToGain(s.v[lift]);
        const float range = .018f*s.v[sweep];
        const float low = 460*std::exp2(range*std::sin(2*pi*phase));
        const float high = 2600*std::exp2(range*std::cos(2*pi*secondPhase));
        const float boost = juce::Decibels::decibelsToGain(s.v[resonance]);
        for (int k = 1; k < n/2; ++k)
        {
            float gain;
            if (moving)
            {
                const float hz = k/(4*seconds);
                const auto bell = [hz](float centre)
                {
                    const float distance = 9*(hz-centre)/centre;
                    return 1.f/(1+distance*distance);
                };
                gain = .32f+(boost-.32f)*std::max(bell(low),bell(high));
            }
            else
            {
                const int lo = std::max(1,std::min(k-2,int(k/span)));
                const int hi = std::min(n/2-1,std::max(k+2,int(k*span)));
                const float mean = float((prefix[hi+1]-prefix[lo])/(hi-lo+1));
                // A' = mean power / A inverts amplitude about the local RMS.
                // Bound both sides and avoid generating energy in empty bins.
                const float ratio = (mean+1.e-14f)/(power[k]+1.e-14f);
                gain = 1+.01f*s.v[inversion]*(std::clamp(ratio,.05f,maxLift)-1);
            }
            const float delta = level*weights[k]*(gain-1);
            out[k] += delta*input[k];
            out[n-k] += delta*input[n-k];
        }
    }

    void transpose(const Settings& s, const std::vector<C>& input, const std::vector<C>& prior,
                   const std::vector<float>& power, const std::vector<float>& weights,
                   std::vector<C>& out, float level, bool stereo) noexcept
    {
        const int n = int(input.size());
        const float shift = std::exp2(s.v[pitch]/12)-1;
        const float mixPitch = .01f*s.v[depth];
        const float cutoff = 20000*std::exp2(-.055f*s.v[darkness]);
        const float trim = juce::Decibels::decibelsToGain(-.16f*s.v[isolation]);
        // Blending half way to swapped L/R removes the side signal entirely.
        // The overlap-add windows smooth changes to the width between frames.
        const float crossfeed = stereo ? .005f*s.v[headiness] : 0.f;
        if (crossfeed != 0)
            for (int k : {0,n/2})
            {
                const float delta = crossfeed*level*weights[k]*(input[k].imag()-input[k].real());
                out[k] += C(delta,-delta);
            }
        constexpr C reference[] {{1,0},{0,-1},{-1,0},{0,1}};
        for (int k = 1; k < n/2; ++k)
        {
            auto& p = partials[k];
            auto& rotation = p.rotation;
            if (shift == 0) { p = Partial{}; continue; }
            if (power[k] < 1.e-12f) continue;
            const auto residual = advance(input,prior,k,n-k)*reference[k%4];
            // Analysis hop is N/4. Unwrap around the bin's expected phase.
            const float bins = shift*(k+std::arg(residual)*(2/pi));
            p.translation = juce::roundToInt(bins);
            const float fraction = bins-p.translation;
            rotation *= std::polar(1.f,((p.translation%4)+fraction)*(pi*.5f));
            rotation /= std::sqrt(std::norm(rotation));
            // The product of analysis and synthesis windows is a Hann.
            // Approximate its inverse response (1-d²)/sinc(d) within half
            // a bin to prevent pitch-dependent level scalloping.
            const float square = fraction*fraction;
            const float correction = 1+square*(.645f+.28f*square);
            p.factor = rotation*((p.translation%2) ? -correction : correction);
        }
        for (int k = 1; k < n/2; ++k)
        {
            const float w = level*weights[k];
            if (w == 0) continue;
            const int m = n-k;
            const float relative = k/(seconds*4*cutoff);
            const float gain = trim/std::sqrt(1+relative*relative);
            const float direct = w*((1-mixPitch)*gain-1);
            out[k] += direct*input[k];
            out[m] += direct*input[m];
            C positive = input[k], negative = input[m];
            if (crossfeed != 0)
            {
                // In a packed L+iR FFT, swapped[k] = i * conj(input[n-k]).
                // Apply the same width to both pitch paths, leaving the
                // subtracted dry reference and the phase tracker untouched.
                const C delta = crossfeed*(C(negative.imag(),negative.real())-positive);
                const C mirror(-delta.imag(),-delta.real());
                const float unshifted = w*gain*(1-mixPitch);
                out[k] += unshifted*delta;
                out[m] += unshifted*mirror;
                positive += delta;
                negative += mirror;
            }

            // Translate a peak's neighbourhood together, retaining the
            // original window lobe and phase relationships between bins.
            int peak = k;
            for (int j = std::max(1,k-2); j <= std::min(n/2-1,k+2); ++j)
                if (power[j] > power[peak]) peak = j;
            // Fold both halves across DC for sub-bin bass notes.
            const int dest = k+partials[peak].translation;
            const C factor = partials[peak].factor*(w*gain*mixPitch);
            out[dest & (n-1)] += positive*factor;
            out[(-dest) & (n-1)] += negative*std::conj(factor);
        }
    }
};
}
