#pragma once
#include "Lasso.h"

namespace tele
{
using State = juce::AudioProcessorValueTreeState;
struct Resolution
{
    const char* name;
    int size, ahead;
    static int scale(double rate) { return rate > 128000 ? 4 : rate > 64000 ? 2 : 1; }
};

inline constexpr Resolution resolutions[] {
    {"Precise",2048,2048}, {"Balanced",2048,1024}, {"Responsive",1024,512},
    {"Fast",512,256}, {"Live",512,0}, {"Ultrafine",4096,2048}
};

enum Parameter
{
    focusGain, bokehGain, amount, edgeX, edgeY, mix, output,
    positionX, positionY, width, height,
    attack, opticalWidth, rolloff, trail, motionWidth, motionDamping, bloom, drift, dreamDamping,
    reach, falloff, offset, aspect, direction,
    darkness, depth, pitch, isolation,
    grit, drive, strain, bleed,
    cloudiness, warmth, saturation, haze,
    threshold, radiance, roomSize, decay,
    persistence, memory, fadeTime, renewal,
    sensitivity, exposure, contrast, noiseFloor,
    separation, wanderDepth, wanderRate,
    snowColour, snowRelease, snowMix,
    pulseRate, duty, softness,
    shadowThreshold, shadowRelease, shade,
    orbit, sweep, resonance,
    shiftHz, shimmer, flutter,
    neighbourhood, inversion, lift,
    nearCut, scatter, rounding,
    fringe, crossover, colourWidth,
    magnify, lensRadius, periphery,
    spotOffset, spotSize, spotDepth,
    refraction, dispersion, fan,
    excite, brilliance, dazzle,
    interval, spacing, panorama,
    mode, analysis, character, profile, shape, noteC, gainCompensation = noteC+12,
    headiness, capture, pull, tuning, discovery, harmony, concentration, sustain,
    flow, tremble, movement, waterGlow, flicker, flickerRate,
    depthsRarity, depthsLevel, currentsRarity, currentsLevel, glintsRarity, glintsLevel,
    gridC, count = gridC+12
};

constexpr bool isContinuous(int id) { return id < mode || (id >= headiness && id < gridC); }

constexpr float snowBlend = .4f;
constexpr int pitchAxis = 5;
enum Character { optical, motion, dream, tunnel, bloodshot, cataracts, glow, afterimage, night,
                 doubleVision, visualSnow, strobe, underexposure, floaters, ultraviolet, negative,
                 myopia, chromatic, fisheye, blindSpot, prism, glare, kaleidoscope, diffraction, caustics, characterCount };
enum Profile { uniform, gradient, halo, remote, core, directional };

// Display order is independent of host parameter order. A linked control
// and its immediate successor share a tighter spacing and a chain symbol.
struct CharacterControls
{
    int indices[14];
    int size;
    int linked = -1;
    int legacy = -1;

    int total() const { return size + (legacy >= 0); }
    int operator[](int i) const { return i == size ? legacy : indices[i]; }
};
constexpr CharacterControls characterControls[] {
    {{attack,opticalWidth,rolloff},3},
    {{trail,motionWidth,motionDamping},3},
    {{bloom,drift,dreamDamping},3},
    {{darkness,pitch,depth,headiness},4,pitch,isolation},
    {{grit,drive,strain,bleed},4},
    {{cloudiness,saturation,warmth,haze},4,saturation},
    {{threshold,radiance,roomSize,decay},4},
    {{persistence,memory,fadeTime,renewal},4},
    {{sensitivity,exposure,contrast,noiseFloor},4},
    {{separation,wanderDepth,wanderRate},3,wanderDepth},
    {{snowColour,snowRelease},2},
    {{pulseRate,duty,softness,flicker,flickerRate},5,flicker},
    {{shadowThreshold,shadowRelease,shade},3},
    {{sweep,orbit,resonance},3,sweep},
    {{shiftHz,shimmer,flutter},3,shimmer},
    {{neighbourhood,lift},2,-1,inversion},
    {{nearCut,scatter,rounding},3},
    {{fringe,crossover,colourWidth},3},
    {{magnify,lensRadius,periphery},3},
    {{spotOffset,spotSize,spotDepth},3},
    {{refraction,dispersion,fan},3},
    {{excite,brilliance,dazzle},3},
    {{interval,spacing,panorama},3},
    {{capture,pull,tuning},3},
    {{discovery,harmony,concentration,sustain,flow,tremble,movement,waterGlow,
      depthsRarity,depthsLevel,currentsRarity,currentsLevel,glintsRarity,glintsLevel},14}
};
static_assert(std::size(characterControls) == characterCount);

// Sample once per closed interval. Rate is the probability of a lighter bar.
inline float shutterLeak(uint32_t bar, float rate) noexcept
{
    auto hash = (bar+1)*0x9e3779b9u;
    hash = (hash^(hash >> 16))*0x85ebca6bu;
    return float(hash >> 16) < rate*65536.f ? .25f+.70f*float(hash & 65535)/65535.f : 0.f;
}

constexpr float registerEdges[] {450.f, 1260.f};

struct ProfileControls
{
    int indices[4];
    int size;
};
constexpr ProfileControls profileControls[] {
    {{}, 0}, {{reach,falloff,aspect}, 3}, {{reach,falloff,offset,aspect}, 4},
    {{reach,falloff,offset,aspect}, 4}, {{reach,falloff,aspect}, 3}, {{reach,falloff,aspect,direction}, 4}
};

struct Definition
{
    const char* id;
    const char* name;
    float initial;
    const char* unit = "";
    float low = 0, high = 100, interval = .1f;
};
constexpr Definition controls[count] {
    { "focusGain", "Focus level", 0, "dB", -60, 12 },
    { "bokehGain", "Bokeh level", 0, "dB", -60, 12 },
    { "amount", "Amount", 0, "%" },
    { "edgeX", "Pitch edge", 6.5f, "st", 0, 36 },
    { "edgeY", "Score edge", .054f, "", 0, .3f, .001f },
    { "mix", "Dry/Wet", 100, "%" }, { "output", "Output", 0, "dB", -60, 12 },
    { "positionX", "Horizontal position", 48, "%" }, { "positionY", "Vertical position", 32, "%" },
    { "width", "Width", 42, "%", 1 }, { "height", "Height", 58, "%", 1 },
    { "attack", "Attack", 18, "ms", 5, 40 },
    { "opticalWidth", "Optical envelope", 1, "st", .5f, 2, .01f },
    { "rolloff", "Rolloff", 14, "kHz", 4, 20 },
    { "trail", "Trail", 125, "ms", 20, 250, 1 },
    { "motionWidth", "Motion envelope", 3, "st", 1, 8 },
    { "motionDamping", "Motion damping", 8, "kHz", 2, 20 },
    { "bloom", "Bloom", 850, "ms", 100, 1500, 1 },
    { "drift", "Drift", .8f, "ct", 0, 5 },
    { "dreamDamping", "Dream damping", 6, "kHz", 2, 20 },
    { "reach", "Reach", 25, "%", 1 }, { "falloff", "Falloff", 1, "x", .25f, 4, .01f },
    { "offset", "Offset", 8, "%" }, { "aspect", "Aspect", 1, "x", .25f, 4, .01f },
    { "direction", "Direction", 0, "deg", 0, 360, 1 },
    { "darkness", "Darkness", 60, "%" }, { "depth", "Pitch Dry/Wet", 75, "%" },
    { "pitch", "Pitch", -12, "st", -24, 0, 1 }, { "isolation", "Isolation", 0, "%" },
    { "grit", "Grit", 50, "%" }, { "drive", "Drive", 9, "dB", 0, 36 },
    { "strain", "Strain", 32, "%" }, { "bleed", "Bleed", 20, "%" },
    { "cloudiness", "Cloudiness", 52, "%" }, { "warmth", "Warmth", 65, "%" },
    { "saturation", "Saturation", 45, "%" }, { "haze", "Haze", 32, "%" },
    { "threshold", "Threshold", -30, "dB", -72, 0 }, { "radiance", "Radiance", 65, "%" },
    { "roomSize", "Size", 60, "%" }, { "decay", "Decay", 850, "ms", 100, 2000, 1 },
    { "persistence", "Persistence", 300, "ms", 0, 2000, 1 }, { "memory", "Memory", 70, "%" },
    { "fadeTime", "Memory decay", 1800, "ms", 100, 6000, 1 }, { "renewal", "Renewal", 55, "%" },
    { "sensitivity", "Sensitivity", -30, "dB", -72, 0 }, { "exposure", "Exposure", 8, "dB", 0, 30 },
    { "contrast", "Contrast", 50, "%" }, { "noiseFloor", "Noise floor", -78, "dB", -108, -30 },
    { "separation", "Separation", 33, "ms", 8, 85 },
    { "wanderDepth", "Wander", 5, "ms", 0, 7 },
    { "wanderRate", "Wander rate", .65f, "Hz", .05f, 3, .01f },
    { "snowColour", "Colour", 6, "kHz", .4f, 18 },
    { "snowRelease", "Snow release", 95, "ms", 5, 600, 1 },
    { "snowMix", "Grain (legacy)", 40, "%" }, // Retain the host slot for saved sessions.
    { "pulseRate", "Pulse rate", 7, "Hz", .5f, 24 },
    { "duty", "Duty", 45, "%", 10, 90 },
    { "softness", "Softness", 18, "%" },
    { "shadowThreshold", "Shadow floor", -20, "dB", -60, 0 },
    { "shadowRelease", "Recovery", 70, "ms", 5, 700, 1 },
    { "shade", "Shade", 68, "%" },
    { "orbit", "Orbit", .42f, "Hz", .03f, 2, .01f },
    { "sweep", "Sweep", 80, "%" },
    { "resonance", "Resonance", 8, "dB", 0, 18 },
    { "shiftHz", "Shift", 127, "Hz", 10, 1200, 1 },
    { "shimmer", "Shimmer", 26, "Hz", 0, 120, 1 },
    { "flutter", "Flutter", 3, "Hz", .1f, 10 },
    { "neighbourhood", "Span", 8, "st", 1, 24 },
    { "inversion", "Inversion", 100, "%" },
    { "lift", "Lift", 14, "dB", 0, 20 },
    { "nearCut", "Low-pass", 3.2f, "kHz", 0.4f, 16 },
    { "scatter", "Scatter", 60, "%" },
    { "rounding", "Rounding", 68, "%" },
    { "fringe", "Fringe", 7, "ms", 0, 20 },
    { "crossover", "Split", 1, "kHz", 0.3f, 3 },
    { "colourWidth", "Colour width", 65, "%" },
    { "magnify", "Magnify", 8.5f, "dB", 0, 15 },
    { "lensRadius", "Radius", 10, "st", 1, 36 },
    { "periphery", "Periphery", 58, "%" },
    { "spotOffset", "Displace", 0, "st", -48, 48 },
    { "spotSize", "Diameter", 22, "st", 2, 96 },
    { "spotDepth", "Removal", 100, "%" },
    { "refraction", "Refraction", 7, "st", 1, 12, 1 },
    { "dispersion", "Dispersion", 49, "ms", 0, 110 },
    { "fan", "Fan", 80, "%" },
    { "excite", "Excite", 10, "%" },
    { "brilliance", "Brilliance", 3.5f, "kHz", 0.6f, 10 },
    { "dazzle", "Dazzle", 10, "%" },
    { "interval", "Interval", 7, "st", 1, 12, 1 },
    { "spacing", "Spacing", 74, "ms", 15, 125 },
    { "panorama", "Panorama", 90, "%" },
    { "mode", "Mode", 0 }, { "analysis", "Analysis", 3 }, { "character", "Character", 0 },
    { "profile", "Profile", 0 }, { "shape", "Selection shape", 0 },
    { "noteC", "Note C", 1 },
    { "noteCSharp", "Note C#", 1 },
    { "noteD", "Note D", 1 },
    { "noteDSharp", "Note D#", 1 },
    { "noteE", "Note E", 1 },
    { "noteF", "Note F", 1 },
    { "noteFSharp", "Note F#", 1 },
    { "noteG", "Note G", 1 },
    { "noteGSharp", "Note G#", 1 },
    { "noteA", "Note A", 1 },
    { "noteASharp", "Note A#", 1 },
    { "noteB", "Note B", 1 },
    { "gainCompensation", "Gain compensation", 1 },
    { "headiness", "Headiness", 0, "%", -100, 100 },
    { "capture", "Capture", 3, "st", 0, 6, .01f },
    { "pull", "Pull", 100, "%" },
    { "tuning", "Grid tuning", 440, "Hz", 400, 480 },
    { "discovery", "Discovery", 89, "%" },
    { "harmony", "Harmony", 78, "%" },
    { "concentration", "Concentration", 60, "%" },
    { "waterPersistence", "Voice persistence", 55, "%" },
    { "flow", "Flow", 45, "%" },
    { "tremble", "Tremble", 30, "%" },
    { "movement", "Depth", 25, "%" },
    { "waterGlow", "Glow", 40, "%" },
    { "flicker", "Flicker", 0, "%" },
    { "flickerRate", "Flicker rate", 40, "%" },
    { "depthsRarity", "Depths rarity", 0, "%" },
    { "depthsLevel", "Depths level", 100, "%" },
    { "currentsRarity", "Currents rarity", 0, "%" },
    { "currentsLevel", "Currents level", 100, "%" },
    { "glintsRarity", "Glints rarity", 0, "%" },
    { "glintsLevel", "Glints level", 100, "%" },
    { "gridC", "Grid C", 1 },
    { "gridCSharp", "Grid C#", 0 },
    { "gridD", "Grid D", 0 },
    { "gridDSharp", "Grid D#", 0 },
    { "gridE", "Grid E", 1 },
    { "gridF", "Grid F", 0 },
    { "gridFSharp", "Grid F#", 0 },
    { "gridG", "Grid G", 1 },
    { "gridGSharp", "Grid G#", 0 },
    { "gridA", "Grid A", 0 },
    { "gridASharp", "Grid A#", 0 },
    { "gridB", "Grid B", 0 }
};

inline juce::StringArray choices(int index)
{
    if (index == mode) return { "Outside", "Inside" };
    if (index == analysis) return { "Harmonicity", "Sustained", "Peaks", "Combined", "Level", "Pitch classes" };
    if (index == shape) return { "Rectangle", "Lasso" };
    if (index == profile) return { "Uniform", "Gradient", "Halo", "Remote", "Core", "Directional" };
    return { "Optical", "Motion", "Dream", "Tunnel Vision", "Bloodshot", "Cataracts",
             "Bloom", "Afterimage", "Night Vision", "Double Vision", "Visual Snow", "Strobe",
             "Underexposure", "Floaters", "Ultraviolet", "Negative", "Myopia", "Chromatic Aberration",
             "Fisheye", "Blind Spot", "Prism", "Glare", "Kaleidoscope", "Diffraction", "Caustics" };
}

inline State::ParameterLayout createParameters()
{
    State::ParameterLayout layout;
    for (int i = 0; i < count; ++i)
    {
        const auto& d = controls[i];
        const juce::ParameterID id(d.id, i > headiness ? 3 : i == headiness ? 2 : 1);
        if ((i >= noteC && i <= gainCompensation) || i >= gridC)
        {
            layout.add(std::make_unique<juce::AudioParameterBool>(id,d.name,d.initial != 0));
            continue;
        }
        if (!isContinuous(i))
        {
            layout.add(std::make_unique<juce::AudioParameterChoice>(id, d.name, choices(i), (int) d.initial));
            continue;
        }
        const bool gain = i == focusGain || i == bokehGain || i == output;
        const juce::NormalisableRange<float> range(d.low, d.high, d.interval, gain ? 2.f : 1.f);
        const int digits = d.interval == 1 ? 0 : d.interval == .1f ? 1 : d.interval == .01f ? 2 : 3;
        const auto attributes = juce::AudioParameterFloatAttributes().withLabel(d.unit).withAutomatable(i != snowMix)
            .withStringFromValueFunction([gain,digits,unit=d.unit](float v, int)
            {
                if (gain && v <= -60) return juce::String("Mute");
                return juce::String(v,digits) + (*unit ? " " : "") + unit;
            })
            .withValueFromStringFunction([gain](const juce::String& s)
            {
                return gain && s.trim().equalsIgnoreCase("Mute") ? -60.f : s.getFloatValue();
            });
        layout.add(std::make_unique<juce::AudioParameterFloat>(id, d.name, range, d.initial, attributes));
    }
    return layout;
}

struct Settings
{
    float v[count] {};
    float exciteDrive() const noexcept
    {
        const float dial = .01f*v[excite];
        return dial*dial;
    }
    const Lasso* lasso = nullptr;
    juce::Rectangle<float> box() const noexcept
    {
        if (v[shape] != 0)
            return lasso && !lasso->bounds.isEmpty() ? lasso->bounds : juce::Rectangle<float>(.5f,.5f,0,0);
        const float w = v[width] * .01f, h = v[height] * .01f;
        return { v[positionX] * .01f * (1-w), v[positionY] * .01f * (1-h), w, h };
    }
    float spotRemoval(float x) const noexcept
    {
        const float distance = std::abs((x-box().getCentreX())*119.58941f-v[spotOffset]);
        const float edge = std::clamp(2.5f-4*distance/v[spotSize],0.f,1.f);
        return .01f*v[spotDepth]*edge*edge*(3-2*edge);
    }
    float focused(float x, float y, juce::Rectangle<float> r) const noexcept
    {
        // Full transition width in semitones on the log axis and score units vertically.
        const auto edge = [](float pos, float lo, float hi, float span)
        {
            const float distance = std::min(lo <= 0 ? 1.f : pos-lo, hi >= .99999f ? 1.f : hi-pos);
            return span > 0 ? std::clamp(.5f+distance/span, 0.f, 1.f) : float(distance >= 0);
        };
        constexpr float semitones = 119.58941f; // 12 log2(20000/20)
        if (v[shape] != 0)
        {
            const float selected = lasso ? lasso->inside(x,y,v[edgeX]/semitones,v[edgeY]) : 0;
            return v[mode] == 0 ? selected : 1-selected;
        }
        const float u = std::min(edge(x,r.getX(),r.getRight(),v[edgeX]/semitones),
                                 edge(y,r.getY(),r.getBottom(),v[edgeY]));
        const float inside = u*u*(3-2*u);
        return v[mode] == 0 ? inside : 1-inside;
    }
};

// The unprofiled mask owns the layer gains. The profile only weights the
// transformation, so moving Reach with zero intensity never moves audio.
struct Selection
{
    explicit Selection(const Settings& settings) noexcept
        : lasso(settings.lasso), box(settings.box()), type(int(settings.v[profile])),
          scale(settings.v[aspect]), radius(std::max(.01f,settings.v[reach]*.01f)),
          start(settings.v[offset]*.01f), exponent(settings.v[falloff])
    {
        // An empty lasso has no boundary for a profile to follow.
        if (box.isEmpty()) type = uniform;
        const float angle = juce::degreesToRadians(settings.v[direction]);
        dx = std::cos(angle);
        dy = -std::sin(angle);
    }

    float weight(float x, float y, float eligible) const noexcept
    {
        if (type == uniform || eligible <= 0) return eligible;
        const float u = (x-box.getCentreX())*scale, v = y-box.getCentreY();
        const float a = std::abs(u)-box.getWidth()*.5f*scale;
        const float b = std::abs(v)-box.getHeight()*.5f;
        const float distance = lasso ? lasso->distance(x,y,scale)
                             : a > 0 && b > 0 ? std::sqrt(a*a+b*b) : std::abs(std::max(a,b));
        float t = distance/radius;
        switch (type)
        {
            case halo: t = 1-std::abs(distance-start)/radius; break;
            case remote: t = (distance-start)/radius; break;
            case core: t = 1-std::sqrt(u*u+v*v)/radius; break;
            case directional: t = .5f+.5f*(u*dx+v*dy)/radius; break;
            default: break;
        }
        t = std::clamp(t,0.f,1.f);
        return eligible*(exponent == 1 ? t : std::pow(t,exponent));
    }

    const Lasso* lasso;
    juce::Rectangle<float> box;
    int type;
    float scale, radius, start, exponent, dx, dy;
};

struct Parameters
{
    explicit Parameters(State& state)
    {
        for (int i = 0; i < count; ++i)
            values[i] = state.getRawParameterValue(controls[i].id);
    }
    Settings read() const noexcept
    {
        Settings s;
        for (int i = 0; i < count; ++i)
        {
            const float value = values[i]->load(std::memory_order_relaxed);
            s.v[i] = std::isfinite(value) ? value : controls[i].initial;
        }
        return s;
    }
    const std::atomic<float>* values[count];
};

inline float frequencyX(float hz) noexcept
{
    return std::clamp(std::log10(std::max(20.f, hz)/20.f)/3.f, 0.f, 1.f);
}

struct Lights
{
    static constexpr int columns = 112, rows = 22;
    static_assert(std::atomic<float>::is_always_lock_free);
    std::atomic<bool> enabled {false};
    std::atomic<float> power[columns * rows];
    Lights() { for (auto& p : power) p.store(0); }
};
}
