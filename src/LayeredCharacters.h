#pragma once
#include "Diffusion.h"

namespace tele
{
class LayeredCharacters
{
    using C = std::complex<float>;
    struct Line : Diffusion::Delay
    {
        // The current sample has already been pushed. Invalidated history
        // reads as silence until enough new samples have arrived.
        C tap(float delay) const noexcept
        {
            const int i = int(delay);
            const auto at = [&](int age)
            {
                if (age >= filled) return C{};
                const int j = pos-1-age;
                return samples[j < 0 ? j+int(samples.size()) : j];
            };
            const C a = at(i);
            return a+(delay-i)*(at(i+1)-a);
        }
    };
    struct Voice
    {
        float phase = 0;
        C shift(const Line& line, float delay, float slope, float span) noexcept
        {
            // Two overlapping read heads with complementary smoothstep
            // windows. Each wraps at zero weight, including during bends.
            phase += slope/span;
            phase -= std::floor(phase);
            const float other = phase < .5f ? phase+.5f : phase-.5f;
            const float t = 1-std::abs(2*phase-1);
            const float w = t*t*(3-2*t);
            return w*line.tap(delay+phase*span)+(1-w)*line.tap(delay+other*span);
        }
    };
    struct Bands
    {
        Line mid, high;
        C low {}, top {};
        void reset() noexcept { mid.reset(); high.reset(); low = top = {}; }
        C split(C x, float a, float b) noexcept
        {
            low += a*(x-low);
            top += b*(x-top);
            mid.push(top-low);
            high.push(x-top);
            return low;
        }
    };
    static constexpr int styles[] {myopia,chromatic,prism,kaleidoscope};

public:
    static bool accepts(int style) noexcept
    {
        for (auto id : styles) if (style == id) return true;
        return false;
    }

    void prepare(double rate)
    {
        ms = float(rate*.001);
        grain = 40*ms;
        for (auto& f : fades) f.reset(rate,.04);
        for (int i = 0; i < 3; ++i) scatterers[i].prepare(rate,1.3f+i*i*.78f);
        fringeBands.mid.prepare(rate,21);
        fringeBands.high.prepare(rate,41);
        colours.mid.prepare(rate,151);
        colours.high.prepare(rate,261);
        reflections.prepare(rate,541);
        smoothing = 1-std::exp(-1/(ms*18));
        fast = 1-std::exp(-1/ms);
        slow = 1-std::exp(-1/(ms*26));
        splitLow = pole(.32f);
        splitHigh = pole(3.2f);
        reset();
    }

    void reset() noexcept
    {
        first = true;
        running = false;
        for (int i = 0; i < 4; ++i)
        {
            fades[i].setCurrentAndTargetValue(0);
            clear(styles[i]);
        }
    }

    void update(const Settings& s, bool active, bool stereo) noexcept
    {
        const int style = int(s.v[character]);
        const bool start = !running;
        running = false;
        for (int i = 0; i < 4; ++i)
        {
            const float target = float(active && style == styles[i]);
            if (first) fades[i].setCurrentAndTargetValue(target);
            else fades[i].setTargetValue(target);
            running |= target > 0 || fades[i].isSmoothing();
        }
        first = false;
        if (!running) return;
        const float side = stereo ? .01f : 0;
        const float ratio = std::exp2(s.v[interval]/12);
        targets = {pole(s.v[nearCut]),s.v[scatter]*.01f,s.v[rounding]*.01f,
                   ms*s.v[fringe],pole(.32f*s.v[crossover]),pole(3.2f*s.v[crossover]),side*s.v[colourWidth],
                   1-std::exp2(s.v[refraction]/12),ms*s.v[dispersion],side*s.v[fan],
                   1-ratio,1-1/ratio,ms*s.v[spacing],side*s.v[panorama]};
        if (start) values = targets;
    }

    C tick(C x) noexcept
    {
        if (!running) return {};
        for (size_t j = 0; j < values.size(); ++j)
            values[j] += smoothing*(targets[j]-values[j]);
        const auto& [cut,diffuse,soft,lag,a,b,width,bend,time,spread,up,down,gap,pan] = values;
        C result {};
        for (int i = 0; i < 4; ++i)
        {
            auto& fade = fades[i];
            if (fade.getCurrentValue() == 0 && !fade.isSmoothing()) continue;
            const float gain = fade.getNextValue();
            if (gain == 0) { clear(styles[i]); continue; }
            C y {};
            switch (styles[i])
            {
                case myopia:
                {
                    const float peak = std::max(std::abs(x.real()),std::abs(x.imag()));
                    follower += (peak-follower)*(peak > follower ? fast : slow);
                    body += slow*(follower-body);
                    const float onset = std::max(0.f,follower-body)/(follower+1.e-8f);
                    muffled += cut*(x*(1-soft*onset)-muffled);
                    y = muffled;
                    for (auto& d : scatterers) y = d.allpass(y,.56f);
                    y = muffled+diffuse*(y-muffled);
                    break;
                }
                case chromatic:
                    y = balance(fringeBands.split(x,a,b),-width);
                    y += fringeBands.mid.tap(lag)
                      + balance(fringeBands.high.tap(2*lag),width);
                    break;
                case prism:
                    y = colours.split(filtered(x),splitLow,splitHigh);
                    y += balance(midVoice.shift(colours.mid,time,bend,grain),-spread)
                      + balance(highVoice.shift(colours.high,2*time,-1,grain),spread);
                    break;
                case kaleidoscope:
                    reflections.push(filteredEcho(x));
                    y = .43f*x;
                    for (int j = 0; j < 4; ++j)
                    {
                        const bool rising = j == 0 || j == 3;
                        const C tap = voices[j].shift(reflections,(j+1)*gap,rising ? up : down,grain);
                        y += (.48f-.07f*j)*balance(tap,j%2 ? pan : -pan);
                    }
                    break;
            }
            result += gain*(y-x);
        }
        return result;
    }

private:
    float pole(float khz) const noexcept { return 1-std::exp(-6.2831853f*khz/ms); }
    static C balance(C x, float pan) noexcept
    {
        return {x.real()*(1-std::max(0.f,pan)),x.imag()*(1+std::min(0.f,pan))};
    }

    // Before upward transposition (at most one octave), roll off above
    // a quarter of the sample rate with a fourth-order Butterworth filter.
    struct Filter
    {
        C z[2][2] {};
        C operator()(C x) noexcept
        {
            constexpr float gain[] {.25989153f,.36161567f};
            for (int i = 0; i < 2; ++i)
            {
                const C v = x*gain[i];
                const C y = v+z[i][0];
                z[i][0] = 2.f*v+z[i][1];
                z[i][1] = v-(4*gain[i]-1)*y;
                x = y;
            }
            return x;
        }
    } filtered, filteredEcho;

    void clear(int style) noexcept
    {
        switch (style)
        {
            case myopia:
                for (auto& d : scatterers) d.reset();
                muffled = {};
                follower = body = 0;
                break;
            case chromatic: fringeBands.reset(); break;
            case prism:
                filtered = {};
                colours.reset();
                midVoice = highVoice = {};
                break;
            case kaleidoscope:
                reflections.reset();
                filteredEcho = {};
                voices = {};
                break;
        }
    }

    float ms = 48, grain = 0, smoothing = 0, fast = 0, slow = 0, splitLow = 0, splitHigh = 0;
    float follower = 0, body = 0;
    C muffled {};
    Diffusion::Delay scatterers[3];
    Bands fringeBands, colours;
    Line reflections;
    Voice midVoice, highVoice;
    std::array<Voice,4> voices {};
    std::array<float,14> values {}, targets {};
    std::array<juce::SmoothedValue<float>,4> fades;
    bool first = true, running = false;
};
}
