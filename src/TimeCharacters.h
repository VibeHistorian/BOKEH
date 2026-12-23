#pragma once
#include "LayeredCharacters.h"
#include "ModulatedCharacters.h"

namespace tele
{
// Process the reconstructed selection. Replacement effects return their
// difference from the aligned original. Bloom returns only generated sound.
class TimeCharacters
{
    using C = std::complex<float>;
    static constexpr int factor = 4;
public:
    // Two 49-tap linear-phase filters at 4x, 6 base-rate samples each.
    static constexpr int latency = 12;
    struct Frame { C dry, direct, eligible; };

    void prepare(double rate)
    {
        layered.prepare(rate);
        modulation.prepare(rate);
        constexpr float pi = juce::MathConstants<float>::pi;
        for (int i = 0; i <= taps; ++i)
        {
            const float x = float(i-taps/2)/factor;
            const float window = .42f+.5f*std::cos(pi*x/6)+.08f*std::cos(pi*x/3);
            kernel[i] = i == taps/2 ? 1.f : window*std::sin(pi*x)/(pi*x);
        }
        room.prepare(rate,{11.39f,13.53f,17.27f,19.43f,23.11f,27.87f,31.43f,37.27f});
        for (auto& ramp : blend) ramp.reset(rate,.04);
        smooth = 1-std::exp(-1.f/float(rate*.015));
        dcRate = 1-std::exp(-2*pi*12/float(rate));
        sampleRate = float(rate);
        meterRate = 1-std::exp(-1.f/float(rate*.03));
        attackRate = 1-std::exp(-1.f/float(rate*.004));
        releaseRate = 1-std::exp(-1.f/float(rate*.12));
        compensationMix.reset(rate,.02);
        reset();
    }

    void reset() noexcept
    {
        layered.reset();
        modulation.reset();
        first = true;
        index = 0;
        frames = {};
        clearEffect();
    }

    static bool accepts(int style) noexcept
    {
        return (style >= bloodshot && style <= glow) || style == glare
            || ModulatedCharacters::accepts(style) || LayeredCharacters::accepts(style);
    }

    void update(const Settings& s, bool active, bool stereo) noexcept
    {
        layered.update(s,active,stereo);
        modulation.update(s,active);
        const int style = int(s.v[character]);
        running = false;
        for (int i = 0; i < 4; ++i)
        {
            const float target = float(active && style == (i == 3 ? glare : bloodshot+i));
            if (first) blend[i].setCurrentAndTargetValue(target);
            else blend[i].setTargetValue(target);
            running |= target != 0 || blend[i].isSmoothing();
        }
        if (!running)
        {
            if (wasRunning) clearEffect();
            wasRunning = first = false;
            return;
        }

        const auto low = [&](float hz) { return 1-std::exp(-6.2831853f*hz/sampleRate); };
        targetValues = {s.v[grit]*.01f,juce::Decibels::decibelsToGain(s.v[drive]),
                        s.v[strain]*.006f,s.v[bleed]*.01f,
                        low(18000*std::exp2(-s.v[cloudiness]*.047f)),s.v[warmth]*.01f,
                        s.v[saturation]*.01f,s.v[haze]*.01f,
                        juce::Decibels::decibelsToGain(s.v[threshold]),s.v[radiance]*.01f,
                        s.v[roomSize]*.01f,s.exciteDrive(),
                        std::tan(juce::MathConstants<float>::pi/sampleRate*std::min(.4f*sampleRate,1000*s.v[brilliance])),
                        s.v[dazzle]*.01f};
        compensationMix.setTargetValue(s.v[gainCompensation]);
        if (!wasRunning)
        {
            values = targetValues;
            compensationMix.setCurrentAndTargetValue(s.v[gainCompensation]);
        }
        first = false;
        wasRunning = true;
        cutoff = low(style == glare ? 14000 : style == glow ? 4500+90*s.v[roomSize] : 3800);
        room.setDecay(style == glare ? 540.f : style == glow ? s.v[decay] : style == cataracts ? 410.f : 95.f,cutoff);
    }

    Frame tick(Frame incoming) noexcept
    {
        auto result = frames[index];
        frames[index] = incoming;
        if (++index == latency) index = 0;
        effect = modulation.tick(result.eligible)+layered.tick(result.eligible);
        if (!running) return result;
        for (size_t i = 0; i < values.size(); ++i)
            values[i] += smooth*(targetValues[i]-values[i]);
        const float red = blend[0].getNextValue(), amber = blend[1].getNextValue();
        const float light = blend[2].getNextValue(), bright = blend[3].getNextValue();
        const auto& [hard,pre,bias,spill,damp,warm,sat,fog,limit,shine,size,spark,g,space] = values;
        const C x = result.eligible;
        C send {};
        const float total = red+amber+bright;
        C colourDelta {};
        if (total > 0)
        {
            shaping = true;
            lowpass += damp*(incoming.eligible-lowpass);
            const auto shaped = oversample((incoming.eligible*(red+bright)+lowpass*amber)/total,
                                           red/total,amber/total,bright/total);
            dc += dcRate*(shaped-dc);
            const auto colour = shaped-dc;
            colourDelta = (colour-x)*(red+amber);
            if (bright > 0)
            {
                // A resonant state-variable band on the excited signal.
                const C band = (bandState+g*(colour-lowState))/(1+g*(g+.55f));
                bandState = 2.f*band-bandState;
                lowState += 2*g*band;
                const C shineBand = bright*(.65f*band+.35f*(colour-x));
                colourDelta += shineBand;
                send += shineBand*space;
            }
            else bandState = lowState = {};
            send += colour*(red*spill*.55f+amber*fog*.82f);
        }
        else if (shaping) clearShaper();
        if (light > 0)
        {
            const float peak = std::max(std::abs(x.real()),std::abs(x.imag()));
            envelope += (peak-envelope)*smooth*(peak > envelope ? 4.f : .12f);
            const float open = envelope/(envelope+limit);
            send += x*(light*shine*open*(.7f+size));
        }
        else envelope = 0;
        const float blendAmount = std::min(1.f,total+light);
        colourDelta += room.tick(send,cutoff)*blendAmount;
        // Match only the reconstructed selection, before Intensity and the
        // layer fader. Keep both channels on the same gain during fades.
        const C selected = x*blendAmount;
        const C coloured = selected+colourDelta;
        inputPower += meterRate*(std::norm(selected)-inputPower);
        outputPower += meterRate*(std::norm(coloured)-outputPower);
        signalPresent |= std::norm(selected) > 1.e-10f;
        if (++meterSamples == 32)
        {
            meterSamples = 0;
            // Hold the last trim through room tails instead of chasing silence.
            if (signalPresent) trimTarget = compensationGain(inputPower,outputPower);
            signalPresent = false;
        }
        trim += (trimTarget < trim ? attackRate : releaseRate)*(trimTarget-trim);
        effect += colourDelta+compensationMix.getNextValue()*float(trim-1)*coloured;
        return result;
    }

    C effect {};

private:
    static constexpr int taps = latency*factor;
    void clearEffect() noexcept
    {
        running = wasRunning = false;
        inputPower = outputPower = 0;
        meterSamples = 0;
        signalPresent = false;
        trim = trimTarget = 1;
        clearShaper();
        envelope = 0;
        room.reset();
    }

    void clearShaper() noexcept
    {
        shaping = false;
        input = {};
        history = {};
        lowpass = dc = bandState = lowState = {};
    }

    C oversample(C x, float red, float amber, float bright) noexcept
    {
        // Polyphase interpolation and decimation. Both channels share the
        // coefficients, but the nonlinear transfer never mixes L with R.
        for (int j = latency; j > 0; --j) input[j] = input[j-1];
        input[0] = x;
        const float hard = values[0], pre = values[1], bias = values[2];
        const float warm = values[5], sat = values[6];
        const auto soft = [](float t) { return t/std::sqrt(1+t*t); };
        // Reduce level jumps at high drive without limiting the mix.
        const float compensation = 1.f/(1.f+.26f*(pre-1.f));
        const auto shape = [&](float v)
        {
            float y = 0;
            if (red > 0)
            {
                const float t = v*pre+bias;
                const float clipped = std::clamp(t,-1.f,1.f)-bias;
                y = red*compensation*((1-hard)*(soft(t)-soft(bias))+hard*clipped);
            }
            if (amber > 0)
            {
                const float gain = 1+sat*8, shift = warm*.38f;
                const float smoothClip = (soft(v*gain+shift)-soft(shift))/(1+sat*1.6f);
                y += amber*(v+sat*(smoothClip-v));
            }
            if (bright > 0)
            {
                const float drive = 1+12*values[11];
                y += bright*soft(v*drive)/(1+2*values[11]);
            }
            return y;
        };
        for (int i = taps; i >= factor; --i) history[i] = history[i-factor];
        // Evaluate the phases ending at this base-rate sample.
        for (int phase = 0; phase < factor; ++phase)
        {
            C up {};
            for (int j = phase == 0 ? 0 : 1; j <= latency; ++j)
                up += input[j]*kernel[j*factor-phase];
            history[phase] = {shape(up.real()),shape(up.imag())};
        }
        C down {};
        for (int j = 0; j <= taps; ++j) down += history[j]*kernel[j];
        return down/float(factor);
    }

    LayeredCharacters layered;
    ModulatedCharacters modulation;
    Diffusion::Network room;
    std::array<juce::SmoothedValue<float>,4> blend;
    std::array<float,14> values {}, targetValues {};
    std::array<Frame,latency> frames {};
    std::array<C,latency+1> input {};
    std::array<C,taps+1> history {};
    float kernel[taps+1] {};
    C lowpass {}, dc {}, bandState {}, lowState {};
    float smooth = 0, dcRate = 0, sampleRate = 48000, cutoff = 0, envelope = 0;
    float meterRate = 0, attackRate = 0, releaseRate = 0;
    float inputPower = 0, outputPower = 0, trimTarget = 1;
    double trim = 1;
    juce::SmoothedValue<float> compensationMix;
    int meterSamples = 0;
    bool signalPresent = false;
    int index = 0;
    bool shaping = false, running = false, first = true, wasRunning = false;
};
}
