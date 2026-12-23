#pragma once
#include "Parameters.h"

namespace tele
{
struct QuickTarget
{
    enum Mode { outside, inside };
    enum Axis { harmonicity, sustained, peaks, combined };
    static constexpr Parameter fields[] { mode, analysis, positionX, positionY, width, height };

    QuickTarget(const char* title, Mode region, Axis axis, float lowHz, float highHz,
                float lowScore, float highScore) : name(title)
    {
        // Positions are fractions of the remaining travel. Scores increase upwards.
        const auto position = [](float start, float size)
        {
            return size >= 1 ? 0.f : start / (1-size);
        };
        const float left = frequencyX(lowHz), w = frequencyX(highHz)-left, h = highScore-lowScore;
        values = { float(region), float(axis), 100*position(left,w), 100*position(1-highScore,h),
                   100*w, 100*h };
    }

    enum Drawing { rectangle, comb, staircase, wave, eclipse, diamonds, drawingCount };
    Drawing drawing = rectangle;

    QuickTarget(const char* title, Axis axis, Drawing preset)
        : drawing(preset), name(title), values {float(inside),float(axis)} {}

    const Lasso::Bits& pattern() const
    {
        // Keep only the binary templates. Build the distance field on selection.
        static const auto patterns = []
        {
            std::array<Lasso::Bits,drawingCount-1> result {};
            for (int y = 0; y < Lasso::rows; ++y)
                for (int x = 0; x < Lasso::cols; ++x)
                {
                    const int i = y*Lasso::cols+x;
                    auto mark = [&](Drawing d) { result[d-1][i/8] |= 1 << (i%8); };
                    const int u = x-32, v = y-128;
                    if (u < 0 || u >= 448) continue;

                    // A solid spine with fourteen evenly spaced teeth.
                    if (y >= 36 && (y < 68 || (y < 220 && (u+24)%32 < 16))) mark(comb);
                    if (u%64 < 56 && std::abs(y-200+24*(u/64)) < 24) mark(staircase);
                    if (std::abs(v+68*std::sin(u*juce::MathConstants<double>::pi/112)) < 24) mark(wave);
                    const int radius = (u-224)*(u-224)+4*v*v;
                    if (radius >= 128*128 && radius <= 212*212) mark(eclipse);
                    if (2*std::abs(u%112-56)+std::abs(v) < 92) mark(diamonds);
                }
            return result;
        }();
        return patterns[drawing-1];
    }

    void apply(State& state,LassoStore& lassos) const
    {
        auto& tool = *state.getParameter(controls[shape].id);
        const bool lasso = drawing != rectangle;
        if (lasso)
        {
            lassos.publish(std::make_shared<Lasso>(pattern()));
            state.processor.updateHostDisplay(juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged(true));
        }
        if (tool.getValue() != float(lasso))
        {
            tool.beginChangeGesture();
            tool.setValueNotifyingHost(float(lasso));
            tool.endChangeGesture();
        }
        for (size_t i = 0; i < (lasso ? 2 : values.size()); ++i)
        {
            auto& p = *state.getParameter(controls[fields[i]].id);
            const auto value = p.convertTo0to1(values[i]);
            if (p.getValue() == value) continue;
            p.beginChangeGesture();
            p.setValueNotifyingHost(value);
            p.endChangeGesture();
        }
    }

    bool matches(const Settings& s) const
    {
        const bool lasso = drawing != rectangle;
        if ((s.v[shape] != 0) != lasso) return false;
        if (lasso && (!s.lasso || s.lasso->bits != pattern())) return false;
        for (size_t i = 0; i < (lasso ? 2 : values.size()); ++i)
        {
            const auto field = fields[i];
            // Geometry snaps to tenths of a percent. Ignore axes with no travel.
            if ((field == positionX && s.v[width] == 100) ||
                (field == positionY && s.v[height] == 100)) continue;
            if (std::abs(s.v[field]-values[i]) > .05001f) return false;
        }
        return true;
    }

    const char* name;
    std::array<float,std::size(fields)> values;
};

inline const QuickTarget quickTargets[] {
    { "Kick",           QuickTarget::inside,  QuickTarget::sustained,     30,   160, 0,    .45f },
    { "Bass Notes",     QuickTarget::inside,  QuickTarget::sustained,     35,   250, .45f, 1 },
    { "Snare Crack",    QuickTarget::inside,  QuickTarget::sustained,   1200,  5500, 0,    .3f },
    { "Hi-Hats",        QuickTarget::inside,  QuickTarget::sustained,   6500, 18000, 0,    .35f },
    { "Vocals",         QuickTarget::inside,  QuickTarget::combined,     120,  4500, .28f, 1 },
    { "Sibilance",      QuickTarget::inside,  QuickTarget::harmonicity, 4500, 10500, 0,    .15f },
    { "High Harmonics", QuickTarget::inside,  QuickTarget::harmonicity, 2500, 20000, .25f, 1 },
    { "Narrow Peaks",   QuickTarget::inside,  QuickTarget::peaks,         20, 20000, .65f, 1 },
    { "Keep Attacks",   QuickTarget::outside, QuickTarget::sustained,     20, 20000, 0,    .25f },
    { "Keep Tones",     QuickTarget::outside, QuickTarget::harmonicity,   20, 20000, .35f, 1 },
    { "Low Band",       QuickTarget::inside,  QuickTarget::combined,       20,   200, 0,    1 },
    { "Mid Band",       QuickTarget::inside,  QuickTarget::combined,      200,  4000, 0,    1 },
    { "High Band",      QuickTarget::inside,  QuickTarget::combined,     4000, 20000, 0,    1 },
    { "Keep Lows",      QuickTarget::outside, QuickTarget::combined,       20,   150, 0,    1 },
    { "Comb",           QuickTarget::sustained,     QuickTarget::comb },
    { "Staircase",      QuickTarget::harmonicity,   QuickTarget::staircase },
    { "Sine Wave",      QuickTarget::combined,      QuickTarget::wave },
    { "Eclipse",        QuickTarget::peaks,         QuickTarget::eclipse },
    { "Diamonds",       QuickTarget::sustained,     QuickTarget::diamonds }
};
}
