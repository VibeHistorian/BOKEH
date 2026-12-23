#pragma once
#include "GainCompensation.h"
#include <complex>

namespace tele
{
// The input is the reconstructed, latency-aligned selection. Each voice
// returns a delta so the engine owns Intensity, layer gains and Dry/Wet.
class ModulatedCharacters
{
    using C = std::complex<float>;
    static constexpr int voices = underexposure-doubleVision+1;
    static constexpr float tau = juce::MathConstants<float>::twoPi;
    struct Controls
    {
        float delay, excursion, speed, colour, release;
        float pulse, open, edge, variation, chance, floor, recovery, lowpass;
    };

public:
    static bool accepts(int style) noexcept { return style >= doubleVision && style <= underexposure; }

    void prepare(double rate)
    {
        sampleRate = float(rate);
        weighting.prepare(rate);
        snowTrim.prepare(rate,.25);
        line.resize(size_t(rate*.1)+2);
        for (auto& f : fades) f.reset(rate,.04);
        smooth = coefficient(.015f);
        attack = coefficient(.002f);
        reset();
    }

    void reset() noexcept
    {
        first = true;
        running = false;
        for (auto& f : fades) f.setCurrentAndTargetValue(0);
        for (int i = 0; i < voices; ++i) clear(i+doubleVision);
    }

    void update(const Settings& s, bool active) noexcept
    {
        const int style = int(s.v[character]);
        if (!running && (!active || !accepts(style)))
        {
            first = false;
            return;
        }
        const bool start = !running;
        snowTrim.enable(s.v[gainCompensation]);
        running = false;
        for (int i = 0; i < voices; ++i)
        {
            auto& fade = fades[i];
            const float target = float(active && style == doubleVision+i);
            if (first) fade.setCurrentAndTargetValue(target);
            else fade.setTargetValue(target);
            running |= target > 0 || fade.isSmoothing();
        }
        first = false;
        const auto low = [&](float hz) { return 1-std::exp(-tau*hz/sampleRate); };
        targetValues = { s.v[separation]*.001f*sampleRate,s.v[wanderDepth]*.001f*sampleRate,
                         s.v[wanderRate]/sampleRate,low(1000*s.v[snowColour]),
                         coefficient(.001f*s.v[snowRelease]),
                         s.v[pulseRate]/sampleRate,s.v[duty]*.01f,s.v[softness]*.01f,
                         s.v[flicker]*.01f,s.v[flickerRate]*.01f,
                         juce::Decibels::decibelsToGain(s.v[shadowThreshold]),
                         coefficient(.001f*s.v[shadowRelease]),low(18000*std::exp2(-.06f*s.v[shade])) };
        if (start) values = targetValues;
        if (!bar && cycle == 0) leak = shutterLeak(0,targetValues.chance);
    }

    C tick(C x) noexcept
    {
        if (!running) return {};
        C delta {};
        for (int i = 0; i < voices; ++i)
        {
            auto& fade = fades[i];
            if (fade.getCurrentValue() == 0 && !fade.isSmoothing()) continue;
            const float gain = fade.getNextValue();
            const int style = i+doubleVision;
            if (gain == 0) { clear(style); continue; }
            switch (style)
            {
                case doubleVision: delta += gain*doubleVoice(x); break;
                case visualSnow: delta += gain*grainVoice(x); break;
                case strobe: delta += gain*pulseVoice(x); break;
                case underexposure: delta += gain*shadowVoice(x); break;
            }
        }
        return delta;
    }

private:
    float coefficient(float seconds) const noexcept { return 1-std::exp(-1.f/(seconds*sampleRate)); }
    float follow(float& value, float target) const noexcept { return value += smooth*(target-value); }

    void clear(int style) noexcept
    {
        switch (style)
        {
            case doubleVision: write = filled = 0; phase = 0; break;
            case visualSnow:
                noise = envelope = {};
                seed = 0x6daa91e3u;
                original = replacement = {};
                snowTrim.reset();
                break;
            case strobe: cycle = leak = 0; bar = 0; break;
            case underexposure: peak = 0; filtered = {}; break;
        }
    }

    C doubleVoice(C x) noexcept
    {
        const float centre = follow(values.delay,targetValues.delay);
        const float swing = follow(values.excursion,targetValues.excursion);
        phase += follow(values.speed,targetValues.speed);
        if (phase >= 1) phase -= 1;
        const float offset = swing*std::sin(tau*phase);
        const auto read = [&](int age)
        {
            if (age > filled) return C{};
            const int pos = write-age;
            return line[size_t(pos < 0 ? pos+int(line.size()) : pos)];
        };
        const auto tap = [&](float lag)
        {
            const int age = int(lag);
            const C a = read(age);
            return a+(lag-age)*(read(age+1)-a);
        };
        const C second {tap(centre+offset).real(),tap(centre-offset).imag()};
        line[size_t(write)] = x;
        if (++write == int(line.size())) write = 0;
        filled = std::min(int(line.size()),filled+1);
        return .72f*second-.31f*x;
    }

    float randomSample() noexcept
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return float(seed >> 8)*(1.f/8388608.f)-1.f;
    }

    C grainVoice(C x) noexcept
    {
        const float colour = follow(values.colour,targetValues.colour);
        const float release = follow(values.release,targetValues.release);
        const auto track = [&](float v, float e)
        {
            const float magnitude = std::abs(v);
            return e+(magnitude > e ? attack : release)*(magnitude-e);
        };
        envelope = {track(x.real(),envelope.real()),track(x.imag(),envelope.imag())};
        noise += colour*(C{randomSample(),randomSample()}-noise);
        // Compensate for the change in noise power as the cutoff moves.
        const float scale = std::sqrt((2-colour)/colour);
        const auto delta = snowBlend*(scale*C{noise.real()*envelope.real(),noise.imag()*envelope.imag()}-x);
        const auto wet = x+delta;
        const float gain = snowTrim.tick(weighting.power(x,original),weighting.power(wet,replacement));
        return delta+(gain-1)*wet;
    }

    C pulseVoice(C x) noexcept
    {
        const float step = follow(values.pulse,targetValues.pulse);
        const float open = follow(values.open,targetValues.open);
        const float softness = follow(values.edge,targetValues.edge);
        const float edge = std::max(step*sampleRate*.0015f,softness*std::min(open,1-open));
        const float t = std::clamp(.5f+(.5f*open-std::abs(cycle-.5f))/edge,0.f,1.f);
        const float variation = follow(values.variation,targetValues.variation);
        // Change the next closed interval at the fully open centre.
        if (cycle < .5f && cycle+step >= .5f) leak = shutterLeak(++bar,targetValues.chance);
        cycle += step;
        if (cycle >= 1) cycle -= 1;
        return (t*t*(3-2*t)-1)*(1-variation*leak)*x;
    }

    C shadowVoice(C x) noexcept
    {
        const float floor = follow(values.floor,targetValues.floor);
        const float release = follow(values.recovery,targetValues.recovery);
        const float cutoff = follow(values.lowpass,targetValues.lowpass);
        const float level = std::max(std::abs(x.real()),std::abs(x.imag()));
        peak += (level > peak ? attack : release)*(level-peak);
        const float ratio = std::min(1.f,peak/floor);
        filtered += cutoff*(x-filtered);
        return ratio*ratio*filtered-x;
    }

    std::array<juce::SmoothedValue<float>,voices> fades;
    std::vector<C> line;
    Controls values {}, targetValues {};
    KWeighting weighting;
    KWeighting::Filter original, replacement;
    ReturnTrim snowTrim;
    C envelope {}, noise {}, filtered {};
    int write = 0, filled = 0;
    uint32_t seed = 1, bar = 0;
    float leak = 0;
    float phase = 0, cycle = 0, peak = 0, sampleRate = 0, smooth = 0, attack = 0;
    bool first = true, running = false;
};
}
