#pragma once
#include "SceneEffects.h"

namespace tele
{
// A static exposure of the selected Character. Time becomes distance and
// modulation becomes spatial repetition. All samples come from the original
// photograph or the editor's existing three progressively softer copies.
class CharacterImage
{
    using Pixel = juce::PixelARGB;
    using Data = juce::Image::BitmapData;

public:
    explicit CharacterImage(const Settings& settings, const Data& photo)
        : s(settings), original(photo), style(int(s.v[character])),
          tint(characterColour(style).getPixelARGB()), centre(s.box().getCentre())
    {
        const auto& macros = characterControls[style];
        for (int j = 0; j < macros.total(); ++j)
        {
            const int i = macros[j];
            const auto& d = controls[i];
            n[i] = unit((s.v[i]-d.low)/(d.high-d.low));
        }
        switch (style)
        {
            case optical: blurLevel = .45f+2.55f*n[attack]; break;
            case motion: blurLevel = .5f+2.5f*n[motionWidth]; break;
            case dream: blurLevel = .6f+2.4f*n[bloom]; break;
            case cataracts: blurLevel = .3f+2.7f*n[cloudiness]; break;
            case glow: blurLevel = .4f+2.6f*n[roomSize]; break;
            case myopia: blurLevel = .5f+2.5f*n[rounding]; break;
            case strobe: cyclesPerPixel = (1+12*n[pulseRate])/180.f; break;
            case chromatic: split = frequencyX(1000*s.v[crossover]); break;
            case glare:
                n[excite] = s.exciteDrive();
                split = frequencyX(1000*s.v[brilliance]);
                break;
            case fisheye: radiusScale = 1.f/(.06f+.56f*n[lensRadius]); break;
            case kaleidoscope: tile = 55+int(215*n[spacing]); break;
            default: break;
        }
    }

    void beginRow(int row, const Data& fine, const Data& medium, const Data& coarse)
    {
        y = row;
        src = line(original,y);
        soft = line(fine,y);
        diffuse = line(coarse,y);
        const Pixel* levels[] {src,soft,line(medium,y),diffuse};
        const int index = std::min(2,int(blurLevel));
        low = levels[index];
        high = levels[index+1];
        fraction = juce::uint32((blurLevel-index)*256);

        if (style == doubleVision)
            shift = int(6+64*n[separation]+15*n[wanderDepth]*std::sin(y*(.012f+.13f*n[wanderRate])));
        if (style == ultraviolet)
            shift = int(3+50*n[shiftHz]+26*n[shimmer]*std::sin(y*(.018f+.22f*n[flutter])));
        ringColumn = -1;
    }

    Pixel render(int x, float u, float v, float strength)
    {
        auto pixel = src[x];
        const int r = pixel.getRed(), g = pixel.getGreen(), b = pixel.getBlue();
        const int luma = (r+2*g+b)/4;
        const auto sample = [&](int dx) { return src[std::clamp(x+dx,0,original.width-1)]; };
        const auto blurred = [&]
        {
            auto result = low[x];
            result.tween(high[x],fraction);
            return result;
        };
        const auto mixIn = [&](Pixel target, float weight = 1.f)
        {
            pixel.tween(target,juce::uint32(strength*weight*256));
            return pixel;
        };

        switch (style)
        {
            case optical:
            {
                auto p = blurred();
                // Widen the horizontal envelope independently of attack softness.
                const int gap = int(1+12*n[opticalWidth]);
                const auto left = soft[std::max(0,x-gap)], right = soft[std::min(original.width-1,x+gap)];
                p = blend(p,blend(left,right,.5f),.65f*n[opticalWidth]);
                return mixIn(damp(p,n[rolloff]));
            }
            case motion:
            {
                const int length = int(3+48*n[trail]);
                auto p = blend(blurred(),soft[std::max(0,x-length/2)],.36f);
                p = blend(p,soft[std::max(0,x-length)],.26f);
                return mixIn(damp(p,n[motionDamping]));
            }
            case dream:
            {
                const int driftPixels = int(18*n[drift]);
                auto p = blurred();
                p = blend(p,soft[std::max(0,x-driftPixels)],.5f*n[drift]);
                p = blend(p,tint,.05f+.18f*n[bloom]);
                return mixIn(damp(p,n[dreamDamping]));
            }
            case tunnel:
            {
                const int dx = int((u-centre.x)*original.width*.004f*s.v[headiness]);
                auto p = blend(sample(dx),sample(dx+int(-s.v[pitch]*5)),n[depth]);
                p = damp(p,1-n[darkness]);
                return mixIn(scale(p,(1-.62f*n[darkness])*(1-.82f*n[isolation])));
            }
            case bloodshot:
            {
                const int edge = std::abs(r-int(sample(-3).getRed()));
                auto p = rgb(18+r*(1+2*n[drive])+edge*(1+9*n[grit])+58*n[strain],
                             g*(1-.78f*n[strain]),b*(1-.76f*n[drive]));
                return mixIn(blend(p,sample(-12),.45f*n[bleed]));
            }
            case cataracts:
            {
                auto p = blurred();
                const float colour = .55f+1.25f*n[saturation];
                const auto channel = [&](int value) { return luma+(value-luma)*colour; };
                p = rgb(channel(p.getRed())+54*n[warmth],channel(p.getGreen()),
                        channel(p.getBlue())*(1-.45f*n[warmth]));
                return mixIn(blend(p,tint,.42f*n[haze]));
            }
            case glow:
            {
                const auto halo = blurred();
                const float light = unit((halo.getBlue()-130*n[threshold]+35)/65.f)*n[radiance];
                const auto tail = diffuse[std::max(0,x-int(30*n[decay]))];
                const float linger = n[decay]*tail.getBlue();
                return mixIn(rgb(r+light*(halo.getRed()+linger),g+light*(halo.getGreen()+.65f*linger),
                                 b+.32f*light*halo.getBlue()));
            }
            case afterimage:
            {
                const int hold = int(5+51*n[persistence]);
                auto p = blend(sample(-hold),sample(-hold-28),.6f*n[fadeTime]);
                p = blend(p,tint,.05f+.32f*(1-n[renewal]));
                return mixIn(p,.78f*n[memory]);
            }
            case night:
            {
                const float detail = unit((luma-70*n[noiseFloor])/25.f);
                const float level = (luma-50)*(.7f+1.4f*n[contrast])+50;
                const float boost = n[exposure]*unit((30+155*n[sensitivity]-luma)/70.f);
                const float green = detail*(level+150*boost);
                return mixIn(rgb(.16f*green,green,.31f*green));
            }
            case doubleVision:
                return mixIn(blend(sample(-shift),tint,.16f),.52f);
            case visualSnow:
            {
                const int size = 1+int(4*(1-n[snowColour]));
                const int length = size+int(9*n[snowRelease]);
                const auto grain = hash(x/length+(y/size)*original.width) >> 24;
                return mixIn(rgb(grain,grain,grain),snowBlend);
            }
            case strobe:
            {
                // A shutter frozen across the photograph, never a flashing display.
                const float phase = x*cyclesPerPixel;
                const float d = std::abs(phase-int(phase)-.5f);
                const float open = unit(.5f+(.005f*s.v[duty]-d)/(.005f+.48f*n[softness]));
                const float leak = n[flicker]*shutterLeak(uint32_t(phase+.5f),n[flickerRate]);
                return mixIn(blend(scale(pixel,.13f+.87f*leak),blend(pixel,tint,.15f),open));
            }
            case underexposure:
            {
                const float floor = 115*n[shadowThreshold];
                const float light = unit((luma-floor+8+70*n[shadowRelease])/90.f);
                return mixIn(scale(pixel,light*(1-.76f*n[shade])));
            }
            case floaters:
            {
                // Keep centres stable as the dials move. Faster orbits leave
                // more closely spaced rings within the sweep radius.
                const int col = x+(y/108%2)*68;
                if (col/136 != ringColumn)
                {
                    ringColumn = col/136;
                    const auto seed = hash(ringColumn+37*(y/108)+1);
                    const float radius = (10.f+30*n[sweep])*(.65f+.35f*((seed>>16)&255)/255.f);
                    const float dy = y%108-40.f-((seed>>8)%28);
                    ringX = 136*ringColumn+44.f+seed%48;
                    inverseRadiusSquared = 1/(radius*radius);
                    ringYTerm = dy*dy*inverseRadiusSquared;
                }
                const float dx = col-ringX;
                const float d = dx*dx*inverseRadiusSquared+ringYTerm;
                if (d >= 1) return pixel;
                const float phase = d*(1+5*n[orbit]);
                const float ring = unit(1-3.5f*std::abs(phase-int(phase)-.5f));
                return mixIn(blend(diffuse[x],tint,.15f+.6f*n[resonance]),
                             (.18f+.82f*ring)*unit(5*(1-d)));
            }
            case ultraviolet:
            {
                const auto p = sample(-shift);
                return mixIn(rgb(r+.72f*p.getBlue(),.42f*g,1.8f*p.getBlue()+28));
            }
            case negative:
            {
                const int span = int(1+45*n[neighbourhood]);
                const auto surround = blend(sample(-span),sample(span),.5f);
                const float liftGain = .42f+.66f*n[lift];
                return mixIn(rgb((215-r+.55f*surround.getRed())*liftGain,(215-g+.55f*surround.getGreen())*liftGain,
                                 (215-b+.55f*surround.getBlue())*liftGain),n[inversion]);
            }
            case myopia:
            {
                const auto spread = blend(diffuse[std::max(0,x-12)],diffuse[std::min(original.width-1,x+12)],.5f);
                const auto p = blend(blurred(),spread,.86f*n[scatter]);
                return mixIn(damp(p,n[nearCut]));
            }
            case chromatic:
            {
                const int gap = int(26*n[fringe]);
                const float balance = n[colourWidth]*(2*unit(.5f+4*(u-split))-1);
                return mixIn(rgb(sample(-gap).getRed()*(1-.65f*balance),g,
                                 sample(gap).getBlue()*(1+.65f*balance)));
            }
            case fisheye:
            {
                const float dx = u-centre.x, dy = v-centre.y;
                const float lens = 1/(1+(dx*dx+dy*dy)*radiusScale*radiusScale);
                const float zoom = .86f*n[magnify]*lens;
                const auto p = at(int(x-dx*zoom*original.width),int(y-dy*zoom*original.height));
                return mixIn(scale(p,1-.85f*n[periphery]*(1-lens)));
            }
            case blindSpot:
                return mixIn(rgb(6,9,21),s.spotRemoval(u));
            case prism:
            {
                const int gap = int(4+33*n[dispersion]);
                const int spread = int((y/36%6)*8*n[fan]);
                return mixIn(rgb(sample(-gap-spread).getRed(),sample(-int(28*n[refraction])).getGreen(),
                                 sample(gap+spread).getBlue()));
            }
            case glare:
            {
                const float band = unit(1-4*std::abs(u-split));
                const float flare = (luma*(.4f+n[excite])+diffuse[x].getBlue()*n[dazzle])*(1+2*band);
                return mixIn(blend(pixel,juce::Colours::ivory.getPixelARGB(),unit(flare/255)));
            }
            case diffraction:
            {
                const int period = 5+int(35*n[capture]);
                const int dx = (x+int(27*n[tuning]))%period-period/2;
                return mixIn(blend(sample(-dx),tint,.38f/(1+std::abs(dx))),.15f+.85f*n[pull]);
            }
            case caustics:
            {
                const float wave = std::sin(u*(22+48*n[flow])+v*9)
                                 + std::sin(v*(16+14*n[harmony])+u*11);
                const float ripple = wave+n[tremble]*.24f*std::sin(u*136+v*87);
                static const float low = frequencyX(registerEdges[0]), high = frequencyX(registerEdges[1]);
                const float mid = unit(.5f+20*(u-low)), top = unit(.5f+20*(u-high));
                const auto band = [&](int id)
                {
                    return (1-mid)*n[id]+(mid-top)*n[id+2]+top*n[id+4];
                };
                const float thickness = 1-band(depthsRarity);
                const float light = band(depthsLevel)*(.15f+.55f*n[concentration])*thickness
                                  /(thickness+12*ripple*ripple+.0001f);
                auto water = at(x+int(28*n[movement]*ripple),y+int(12*n[discovery]*wave));
                water = blend(water,diffuse[x],.55f*n[sustain]);
                return mixIn(blend(water,tint,light+.16f*n[waterGlow]));
            }
            case kaleidoscope:
            {
                int dx = std::abs(x%(2*tile)-tile), dy = std::abs(y%(2*tile)-tile);
                if (dx > dy) std::swap(dx,dy);
                const int offset = int(105*n[interval]);
                const int pan = int(90*n[panorama])*(x/tile%2 ? 1 : -1);
                return mixIn(blend(at(original.width/2+dx-offset+pan,dy+offset),tint,.12f));
            }
            default: return pixel;
        }
    }

private:
    static const Pixel* line(const Data& data, int row)
    {
        return reinterpret_cast<const Pixel*>(data.getLinePointer(row));
    }
    Pixel at(int x, int row) const
    {
        return line(original,std::clamp(row,0,original.height-1))[std::clamp(x,0,original.width-1)];
    }
    static juce::uint32 hash(int i)
    {
        auto h = juce::uint32(i)*0x9e3779b9u;
        return (h^(h >> 16))*0x85ebca6bu;
    }
    static float unit(float value) { return std::clamp(value,0.f,1.f); }
    static Pixel rgb(float r, float g, float b)
    {
        const auto byte = [](float c) { return juce::uint8(std::clamp(c,0.f,255.f)); };
        return Pixel(255,byte(r),byte(g),byte(b));
    }
    static Pixel blend(Pixel a, Pixel b, float weight)
    {
        a.tween(b,juce::uint32(256*weight));
        return a;
    }
    static Pixel scale(Pixel p, float gain)
    {
        return rgb(p.getRed()*gain,p.getGreen()*gain,p.getBlue()*gain);
    }
    static Pixel damp(Pixel p, float cutoff)
    {
        return rgb(p.getRed()*(.84f+.16f*cutoff),p.getGreen()*(.68f+.32f*cutoff),
                   p.getBlue()*(.42f+.58f*cutoff));
    }

    const Settings& s;
    const Data& original;
    const int style;
    const Pixel tint;
    const juce::Point<float> centre;
    float n[count] {};
    int ringColumn = -1;
    float ringX = 0, ringYTerm = 0, inverseRadiusSquared = 0;
    float blurLevel = 0, cyclesPerPixel = 0, split = 0, radiusScale = 1;
    int y = 0, shift = 0, tile = 1;
    const Pixel *src = nullptr, *soft = nullptr, *diffuse = nullptr, *low = nullptr, *high = nullptr;
    juce::uint32 fraction = 0;
};
}
