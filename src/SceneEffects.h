#pragma once
#include "Parameters.h"

namespace tele
{
inline juce::Colour characterColour(int index)
{
    constexpr juce::uint32 colours[] { 0xff91c8c3, 0xff78e99c, 0xffcf9aff,
        0xff829fdf, 0xffff7167, 0xffffc27a, 0xffffe695, 0xffdba8ef, 0xff84e992,
        0xff69d9fa, 0xffdceeff, 0xffffce4d, 0xff9faedc, 0xffa4de80, 0xffc18bff, 0xffff96ca,
        0xffb3daca, 0xffff91b7, 0xff91bfff, 0xffad9ad6, 0xff78f4e3, 0xfffff2bd, 0xffed93ff, 0xffffb480, 0xff62e4cf };
    static_assert(std::size(colours) == characterCount);
    return juce::Colour(colours[index]);
}

inline bool sameBackdrop(const Settings& a, const Settings& b)
{
    for (auto index : {amount,mix,focusGain,bokehGain,mode,edgeX,edgeY,character,profile,reach,offset,aspect,falloff,direction})
        if (a.v[index] != b.v[index]) return false;
    const int style = int(a.v[character]);
    if (a.v[amount] > 0 && a.v[mix] > 0)
        for (int j = 0; j < characterControls[style].total(); ++j)
        {
            const int index = characterControls[style][j];
            if (a.v[index] != b.v[index]) return false;
        }
    return a.v[shape] == b.v[shape] && a.lasso == b.lasso && a.box() == b.box();
}

// The input meter is still visible when a layer is muted. Dry/Wet returns
// both the photograph and the lamps to their unprocessed appearance.
struct SceneEffects
{
    explicit SceneEffects(const Settings& s)
        : wet(s.v[mix]*.01f), blur(wet*s.v[amount]*.01f),
          focus(brightness(s.v[focusGain])), bokeh(brightness(s.v[bokehGain])),
          glowExpansion(s.v[character] == glow ? 1.6f : 0.f) {}

    static float brightness(float db)
    {
        const float fraction = 1+db/60;
        return db < 0 ? fraction*fraction : 1+db/24;
    }

    float exposure(float mask) const
    {
        return 1+wet*(bokeh+(focus-bokeh)*mask-1);
    }

    float lampWidth(float mask, float size, float intensity, bool reflection, float profileWeight = -1) const
    {
        const float defocus = blur*(profileWeight < 0 ? 1-mask : profileWeight);
        const float baseRadius = size*2.6f;
        const float radius = baseRadius+size*(intensity*2+defocus*4);
        // Narrow reflections must still shrink towards the muted footprint.
        const float normal = reflection ? std::max(radius,5+4*intensity) : 2*radius;
        const auto scale = [=](float level, float minimum)
        {
            return level <= 1 ? minimum+(normal-minimum)*level
                              : normal*(1+.3f*(level-1));
        };
        const float sharp = scale(focus,1+2*intensity);
        const float soft = scale(bokeh,4+4*intensity);
        const float width = normal+wet*(soft+(sharp-soft)*mask-normal);
        // Reduce the combined growth once, including Glow, without shrinking small indicators.
        const float expanded = width*(1+glowExpansion*defocus);
        const float resting = reflection ? std::max(baseRadius,5.f) : 2*baseRadius;
        const float floor = std::max(resting,4+4*intensity);
        return expanded-.4f*std::max(0.f,expanded-floor);
    }

    float wet, blur, focus, bokeh, glowExpansion;
};

// Generate the curtain once in photograph coordinates. Its colour and
// intensity are applied later when the layer mask or character changes.
class Aurora
{
public:
    void prepare(int imageWidth, int imageHeight)
    {
        width = imageWidth;
        height = imageHeight*2/5;
        opacity.resize(width*height);
        for (int x = 0; x < width; ++x)
        {
            const float u = float(x)/width;
            const float swell = std::sin(9*u+.4f);
            const float fold = std::sin(18*u+1.6f*std::sin(10*u));
            const float hem = .214f+.047f*swell+.03f*fold+.012f*std::sin(43*u+fold);
            const float upper = .134f+.044f*std::sin(12*u+2.6f)+.018f*fold;
            const float strength = .78f+.15f*std::sin(17*u)+.07f*std::sin(36*u);
            for (int y = 0; y < height; ++y)
            {
                const float v = float(y)/imageHeight;
                const float ray = (u+.045f*v)*700+2*fold;
                const float veil = .9f+.055f*std::sin(ray)+.045f*std::sin(.37f*ray);
                const auto ribbon = [](float d)
                {
                    const float t = d/(d > 0 ? .022f : .092f);
                    return std::exp(-t*t);
                };
                opacity[y*width+x] = juce::uint8(strength*veil*
                    (65*ribbon(v-hem)+34*ribbon(v-upper)));
            }
        }
    }

    const juce::uint8* row(int y) const { return y < height ? opacity.data()+y*width : nullptr; }

private:
    int width = 0, height = 0;
    std::vector<juce::uint8> opacity;
};
}
