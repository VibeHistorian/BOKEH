#pragma once
#include "GainCompensation.h"
#include <complex>
#include <array>

namespace tele
{
// Real and imaginary parts are independent L and R samples throughout.
// Identical coefficients and delay modulation preserve polarity and mono sums.
class Diffusion
{
    using Stereo = std::complex<float>;
    using Ramp = juce::SmoothedValue<float>;
    static constexpr float tau = juce::MathConstants<float>::twoPi;

public:
    struct Delay
    {
        std::vector<Stereo> samples;
        int pos = 0, filled = 0;

        void prepare(double rate, float ms)
        {
            samples.resize(std::max(1,juce::roundToInt(rate*.001*ms)));
            reset();
        }
        // Invalidate in constant time when a character finishes fading out.
        void reset() noexcept { pos = filled = 0; }
        Stereo read() const noexcept { return filled == int(samples.size()) ? samples[pos] : Stereo{}; }
        void push(Stereo v) noexcept
        {
            samples[pos] = v;
            if (++pos == int(samples.size())) pos = 0;
            if (filled < int(samples.size())) ++filled;
        }
        Stereo allpass(Stereo x, float g) noexcept
        {
            const Stereo y = read()-g*x;
            push(x+g*y);
            return y;
        }
    };

    // An orthonormal Hadamard matrix redistributes the delayed energy.
    // The line gains are strictly below unity, even before low-pass damping.
    struct Network
    {
        struct Line
        {
            Delay delay;
            Stereo filtered {};
            float seconds = 0, gain = 0, input = 0, high = 0;
            float targetGain = 0, targetInput = 0, targetHigh = 0;
        };
        std::array<Line,8> lines;
        float smoothing = 0, damping = 0, lastTime = -1;
        float lastCutoff = -1;
        Stereo previousLow {};
        bool running = false;

        void prepare(double rate, std::array<float,8> times)
        {
            for (int i = 0; i < 8; ++i)
            {
                lines[i].delay.prepare(rate,times[i]);
                lines[i].seconds = float(lines[i].delay.samples.size()/rate);
            }
            smoothing = 1-std::exp(-1.f/float(.025*rate));
            reset();
        }

        void reset() noexcept
        {
            running = false;
            lastTime = -1;
            previousLow = {};
            for (auto& line : lines)
            {
                line.delay.reset();
                line.filtered = {};
            }
        }

        void setDecay(float milliseconds, float cutoff) noexcept
        {
            if (milliseconds == lastTime && cutoff == lastCutoff) return;
            lastCutoff = cutoff;
            lastTime = milliseconds;
            for (auto& line : lines)
            {
                // -20 dB amplitude after the displayed time. Normalise
                // injection for the accumulated energy in each delay line.
                line.targetGain = std::exp(-2302.585093f*line.seconds/milliseconds);
                const float dc = std::sqrt(1-line.targetGain*line.targetGain);
                line.targetInput = dc*.35355339f;
                // Complement the damping filter at injection. Factoring
                // 1 - |gain * lowpass|^2 gives a one-pole high shelf with
                // DC gain dc and this leading coefficient. This keeps short
                // bright reflections present even with a long dark tail.
                const float a = dc*cutoff;
                line.targetHigh = .5f*(a+std::sqrt(a*a+4*(1-cutoff)))*.35355339f;
            }
        }

        Stereo tick(Stereo x, float cutoff) noexcept
        {
            if (!running)
            {
                for (auto& line : lines)
                {
                    line.gain = line.targetGain;
                    line.input = line.targetInput;
                    line.high = line.targetHigh;
                }
                damping = cutoff;
                running = true;
            }
            damping += smoothing*(cutoff-damping);
            Stereo v[8];
            for (int i = 0; i < 8; ++i)
                v[i] = lines[i].delay.read();
            const auto result = (v[0]-v[1]+v[2]+v[3]-v[4]+v[5]-v[6]-v[7]);
            for (int stride : {1,2,4})
                for (int i = 0; i < 8; i += stride*2)
                    for (int j = i; j < i+stride; ++j)
                    {
                        const Stereo a = v[j], b = v[j+stride];
                        v[j] = a+b;
                        v[j+stride] = a-b;
                    }
            for (int i = 0; i < 8; ++i)
            {
                auto& line = lines[i];
                line.gain += smoothing*(line.targetGain-line.gain);
                line.input += smoothing*(line.targetInput-line.input);
                line.high += smoothing*(line.targetHigh-line.high);
                line.filtered += damping*(v[i]-line.filtered);
                const auto excitation = previousLow*line.input + (x-previousLow)*line.high;
                line.delay.push(excitation + line.filtered*(.35355339f*line.gain));
            }
            previousLow += damping*(x-previousLow);
            return result;
        }
    };

    void prepare(double sampleRate)
    {
        rate = float(sampleRate);
        resonance.prepare(sampleRate,.2);
        constexpr float times[] { .337f,.719f,1.103f,1.709f,2.411f };
        for (int i = 0; i < 5; ++i) early[i].prepare(rate,times[i]);
        constexpr float extra[] { 1.313f,1.973f,2.773f,3.613f };
        for (int i = 0; i < 4; ++i) spread[i].prepare(rate,extra[i]);
        radius.reset(rate,.025);
        shortField.prepare(rate,{3.73f,5.23f,6.17f,7.61f,9.19f,10.63f,12.79f,14.87f});
        longField.prepare(rate,{19.39f,23.53f,28.27f,31.43f,36.73f,41.11f,47.87f,53.27f});
        pitchDelay.prepare(rate,6.f);
        for (auto& r : blend) r.reset(rate,.04);
        speed.reset(rate,.05);
        reset();
    }

    void reset() noexcept
    {
        first = true;
        resonance.reset();
        removed = 1;
        coherent = 0;
        phase = 0;
        for (auto& d : early) d.reset();
        for (auto& d : spread) d.reset();
        spreading = false;
        shortField.reset();
        longField.reset();
        pitchDelay.reset();
    }

    void update(const Settings& s) noexcept
    {
        const int style = int(s.v[character]);
        resonance.enable(s.v[gainCompensation]);
        // Crossfade fixed diffusion paths. Moving a delay tap would bend pitch.
        const float extent = s.v[amount]*.01f*(.5f+.5f*(s.v[attack]-5.f)/35.f);
        if (first) radius.setCurrentAndTargetValue(extent);
        else radius.setTargetValue(extent);
        for (int i = 0; i < 4; ++i)
        {
            const float target = i == 3 ? (style == caustics ? .006f*s.v[waterGlow] : 0.f)
                                       : i == style ? 1.f : 0.f;
            if (first) blend[i].setCurrentAndTargetValue(target);
            else blend[i].setTargetValue(target);
        }
        // Vary sweep speed, keeping excursion fixed. Automating the cents
        // control cannot jump the read head. The modulation is outside feedback.
        const float angularSpeed = (std::exp2(s.v[drift]/1200.f)-1)/(.002f*rate);
        if (first) speed.setCurrentAndTargetValue(angularSpeed);
        else speed.setTargetValue(angularSpeed);
        first = false;
        shortCutoff = coefficient(style == 2 ? 14.f : s.v[motionDamping]);
        longCutoff = coefficient(style == caustics ? 4.5f : s.v[dreamDamping]);
        shortField.setDecay(style == 2 ? 85.f : s.v[trail],shortCutoff);
        longField.setDecay(style == caustics ? 480.f : s.v[bloom],longCutoff);
    }

    bool silent() const noexcept
    {
        for (const auto& ramp : blend)
            if (ramp.getCurrentValue() != 0 || ramp.isSmoothing()) return false;
        return true;
    }

    // Estimate the coherent component from the same weighted send. The two
    // ratios are exact for a single steady partial and avoid an extra IFFT.
    void setBalance(double removedRatio, double coherentRatio) noexcept
    {
        removed = float(removedRatio);
        coherent = float(coherentRatio);
    }

    Stereo tick(Stereo send) noexcept
    {
        const auto input = send;
        // Dense early reflections without any regularly repeated frame taps.
        constexpr float gains[] { .59f,-.61f,.63f,.56f,-.58f };
        for (int i = 0; i < 5; ++i) send = early[i].allpass(send,gains[i]);
        const float optical = blend[0].getNextValue();
        const float motion = blend[1].getNextValue();
        const float dream = blend[2].getNextValue();
        Stereo out {};
        const float r = radius.getNextValue();
        if (optical > 0)
        {
            Stereo wide = send;
            constexpr float coefficients[] { -.53f,.57f,.51f,-.55f };
            for (int i = 0; i < 4; ++i) wide = spread[i].allpass(wide,coefficients[i]);
            spreading = true;
            // The two paths share a small zero-lag component (product of
            // the four coefficients). Account for it in the power crossfade.
            constexpr float shared = coefficients[0]*coefficients[1]*coefficients[2]*coefficients[3];
            const float norm = 1.f/std::sqrt(1.f-2*(1-shared)*r*(1-r));
            out = optical*norm*((1-r)*send+r*wide);
        }
        else if (spreading)
        {
            for (auto& d : spread) d.reset();
            spreading = false;
        }
        const float water = blend[3].getNextValue();
        if (motion+dream > 0)
        {
            const auto trailSample = shortField.tick(send,shortCutoff);
            auto field = motion*trailSample;
            if (dream > 0)
            {
                const auto cloud = longField.tick(wander(trailSample),longCutoff);
                field += dream*cloud;
                out += water*cloud;
            }
            // Account for cancellation with the live sound before trimming.
            const auto reference = input*(motion+dream);
            const float dot = reference.real()*field.real()+reference.imag()*field.imag();
            out += field*resonance.tick(removed*std::norm(reference),std::norm(field),coherent*dot);
        }
        else if (shortField.running)
        {
            shortField.reset();
            resonance.reset();
        }
        if (water > 0 && dream == 0)
            out += water*longField.tick(send,longCutoff);
        if (dream == 0 && water == 0 && longField.running)
        {
            longField.reset();
            pitchDelay.reset();
        }
        return out;
    }

private:
    float coefficient(float khz) const noexcept
    {
        // One-pole filter with its -3 dB point at the requested frequency.
        const float a = 1-std::cos(tau*std::min(.49f,khz*1000/rate));
        return std::sqrt(a*a+2*a)-a;
    }

    Stereo wander(Stereo x) noexcept
    {
        phase += speed.getNextValue();
        if (phase > tau) phase -= tau;
        const float lag = rate*(.003f+.002f*std::sin(phase));
        const int integer = int(lag);
        const auto read = [&](int age)
        {
            if (age <= 0) return x;
            if (pitchDelay.filled < age) return Stereo{};
            int index = pitchDelay.pos-age;
            if (index < 0) index += int(pitchDelay.samples.size());
            return pitchDelay.samples[index];
        };
        // Cubic interpolation reduces brightness changes as the fractional
        // read position moves through each sample.
        const Stereo a = read(integer-1), b = read(integer);
        const Stereo c = read(integer+1), d = read(integer+2);
        pitchDelay.push(x);
        const float t = lag-integer;
        return b+.5f*t*((c-a)+t*((2.f*a-5.f*b+4.f*c-d)+t*(3.f*(b-c)+d-a)));
    }

    Network shortField, longField;
    ReturnTrim resonance;
    float removed = 1, coherent = 0;
    Delay early[5], spread[4], pitchDelay;
    Ramp blend[4], speed, radius;
    float rate = 48000, phase = 0, shortCutoff = 0, longCutoff = 0;
    bool first = true, spreading = false;
};
}
