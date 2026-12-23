#pragma once
#include "CharacterImage.h"
#include "SceneData.h"

namespace tele
{
using namespace juce;
inline const Colour gold(0xffffd093), ink(0xff0a1324), frost(0xffdce9ff), muted(0xff94accd);

// Share only finished, read-only artwork across editors. JUCE expires
// unused images on its timer. Each rendering lambda has its own keys.
template <size_t N, typename Render>
void loadArtwork(Image* const (&images)[N], Render render)
{
    static char keys[N];
    const auto key = [](size_t i) { return reinterpret_cast<juce::int64>(&keys[i]); };
    bool missing[N] {};
    bool ready = true;
    for (size_t i = 0; i < N; ++i)
    {
        *images[i] = ImageCache::getFromHashCode(key(i));
        missing[i] = images[i]->isNull();
        if (missing[i]) ready = false;
    }
    if (ready) return;
    render();
    for (size_t i = 0; i < N; ++i)
        if (missing[i]) ImageCache::addImageToCache(*images[i],key(i));
}

class WinterScene final : public Component, private Timer
{
    static constexpr int cols = Lights::columns, rows = Lights::rows;
    struct Lamp { float x, y, size, threshold; bool reflection; };
public:
    WinterScene(State& state, Lights& meter, LassoStore& store) : params(state), lights(meter), stateProcessor(state.processor), lassos(store)
    {
        for (int i = 0; i < 4; ++i)
            geometry[i] = state.getParameter(controls[positionX+i].id);
        setWantsKeyboardFocus(true);
        setTitle("Rectangle. Arrows move, Shift resizes, Home resets.");
        setOpaque(true);
        loadArtwork({&sharp,&blur[0],&blur[1],&blur[2]},[this] { renderBackdrop(); });
        composite = Image(Image::ARGB,960,438,false,SoftwareImageType{});
        illuminated = Image(Image::ARGB,960,438,false,SoftwareImageType{});
        aurora.prepare(sharp.getWidth(),sharp.getHeight());
        buildLights();
        settings = readScene();
        for (auto& level : lights.power) level.store(0,std::memory_order_relaxed);
        lights.enabled.store(true,std::memory_order_relaxed);
        startTimerHz(25);
    }

    ~WinterScene() override { stopTimer(); lights.enabled.store(false,std::memory_order_relaxed); endDrag(); }

    void paint(Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const auto box = settings.box();
        const auto rect = area.getProportion(box);
        // Batch small lights into a single software layer. Scaling and
        // submitting thousands of separate textures dominates paint time.
        const SceneEffects effects(settings);
        const auto& base = backdrop(effects);
        if (std::any_of(std::begin(energy),std::end(energy),[](float v) { return v > 0; }))
        {
            drawLights(base,box,effects);
            g.drawImage(illuminated,area,RectanglePlacement::stretchToFit);
        }
        else g.drawImage(base,area,RectanglePlacement::stretchToFit);
        drawScales(g, area);
        if (settings.v[shape] != 0)
        {
            const auto colour = settings.v[mode] == 0 ? gold : Colour(0xff93e4ff);
            if (outline.isValid())
            {
                g.setColour(colour);
                // Coalesce pointer events into one raster pass per paint.
                if (moving && !previewOutline.isValid())
                    previewOutline = makeOutline(movedBits(movePosition));
                g.drawImage(moving ? previewOutline : outline,area,RectanglePlacement::stretchToFit,true);
            }
            if (tracing)
            {
                auto path = stroke;
                path.closeSubPath();
                path.setUsingNonZeroWinding(false);
                path.applyTransform(AffineTransform::scale(area.getWidth(),area.getHeight()));
                g.setColour(operation == Lasso::remove ? Colour(0xffff907f) : colour);
                g.strokePath(path,PathStrokeType(2.f));
                g.setOpacity(.22f);
                g.fillPath(path);
            }
            return;
        }
        g.setColour(Colours::black.withAlpha(.42f));
        g.drawRect(rect, 3.f);
        g.setColour(settings.v[mode] == 0 ? gold : Colour(0xff93e4ff));
        g.drawRect(rect, hasKeyboardFocus(false) ? 1.8f : 1.2f);
        for (auto x : {rect.getX(), rect.getRight()})
            for (auto y : {rect.getY(), rect.getBottom()})
                g.fillRoundedRectangle(x-3.5f,y-3.5f,7,7,1.5f);
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { endDrag(); repaint(); }
    void mouseMove(const MouseEvent& e) override
    {
        if (settings.v[shape] != 0) { setMouseCursor(MouseCursor::CrosshairCursor); return; }
        auto zone = hit(e.position);
        setMouseCursor(zone.getZoneFlags() == 0 ? (bounds().contains(e.position) ? MouseCursor::DraggingHandCursor
                                                                                   : MouseCursor::CrosshairCursor)
                       : zone.getMouseCursor());
    }
    void mouseDown(const MouseEvent& e) override
    {
        settings = readScene();
        if (settings.v[shape] != 0)
        {
            if (e.mods.isAltDown())
            {
                if (!mask || !e.mods.isLeftButtonDown()) return;
                moveStart = normalised(e.position);
                moving = std::make_unique<LassoMove>(*mask,Lasso::index(moveStart.x,moveStart.y),
                                                     e.mods.isCtrlDown(),e.mods.isShiftDown());
                if (moving->empty()) moving.reset();
                else
                {
                    previewOutline = outline;
                    setMouseCursor(MouseCursor::DraggingHandCursor);
                }
                return;
            }
            tracing = true;
            operation = e.mods.isShiftDown() ? Lasso::remove
                      : e.mods.isCtrlDown() ? Lasso::add : Lasso::replace;
            stroke.clear();
            stroke.startNewSubPath(normalised(e.position));
            return;
        }
        start = bounds();
        zone = hit(e.position);
        drawing = !start.contains(e.position) && zone.getZoneFlags() == 0;
        beginDrag();
    }
    void mouseDrag(const MouseEvent& e) override
    {
        if (moving)
        {
            movePosition = e.position;
            previewOutline = {};
            repaint();
            return;
        }
        if (tracing)
        {
            const auto p = normalised(e.position);
            if (stroke.getCurrentPosition().getDistanceFrom(p) > .001f)
            {
                stroke.lineTo(p);
                repaint();
            }
            return;
        }
        if (!dragging) return;
        const auto delta = e.position-e.getMouseDownPosition().toFloat();
        auto r = drawing ? Rectangle<float>(e.getMouseDownPosition().toFloat(), e.position)
                         : zone.resizeRectangleBy(start, delta);
        apply(r, !drawing && zone.getZoneFlags() == 0);
    }
    void mouseUp(const MouseEvent& e) override
    {
        if (moving && params.read().v[shape] != 0 && lassos.snapshot() == mask)
        {
            auto bits = movedBits(e.position);
            if (bits != mask->bits) publish(std::make_shared<Lasso>(bits));
        }
        else if (tracing && params.read().v[shape] != 0 && lassos.snapshot() == mask)
        {
            stroke.lineTo(normalised(e.position));
            if (auto result = Lasso::draw(stroke,operation,mask.get()))
                publish(std::move(result));
        }
        endDrag();
        repaint();
    }
    void mouseDoubleClick(const MouseEvent& e) override { if (!e.mods.isAltDown()) restore(); }

    bool keyPressed(const KeyPress& key) override
    {
        if ((tracing || moving) && key.getKeyCode() == KeyPress::escapeKey) { endDrag(); repaint(); return true; }
        if (dragging || tracing || moving) return false;
        if (key == KeyPress::homeKey) { restore(); return true; }
        if (params.read().v[shape] != 0) return false;
        const int x = (key.getKeyCode() == KeyPress::rightKey)-(key.getKeyCode() == KeyPress::leftKey);
        const int y = (key.getKeyCode() == KeyPress::downKey)-(key.getKeyCode() == KeyPress::upKey);
        if (!x && !y) return false;
        const float step = key.getModifiers().isCtrlDown() ? 1.f : 6.f;
        const bool move = !key.getModifiers().isShiftDown();
        auto r = bounds();
        beginDrag();
        apply(move ? r.translated(x*step,y*step) : r.withSize(r.getWidth()+x*step, r.getHeight()+y*step), move);
        endDrag();
        return true;
    }

private:
    void renderBackdrop()
    {
        const auto source = ImageFileFormat::loadFrom(SceneData::imagedim_png, SceneData::imagedim_pngSize);
        // Crop the printed axes from the supplied image. Both scales below
        // use exactly the same log mapping as the audio bins.
        sharp = source.getClippedImage({0, 98, 1672, 762}).rescaled(960, 438, Graphics::highResamplingQuality);
        for (int i = 0; i < 3; ++i)
            blur[i] = sharp.rescaled(320 >> i, 146 >> i, Graphics::highResamplingQuality)
                           .rescaled(960, 438, Graphics::mediumResamplingQuality);
        auto pixels = [](Image& img) { img = SoftwareImageType().convert(img).convertedToFormat(Image::ARGB); };
        pixels(sharp);
        for (auto& img : blur) pixels(img);
    }

    Point<float> normalised(Point<float> p) const
    {
        return {std::clamp(p.x/getWidth(),0.f,1.f),std::clamp(p.y/getHeight(),0.f,1.f)};
    }

    void publish(LassoStore::Snapshot next)
    {
        lassos.publish(std::move(next));
        stateProcessor.updateHostDisplay(AudioProcessor::ChangeDetails().withNonParameterStateChanged(true));
        settings = readScene();
        repaint();
    }

    static Image makeOutline(const Lasso::Bits& bits)
    {
        Image image(Image::SingleChannel,Lasso::cols,Lasso::rows,true,SoftwareImageType{});
        Image::BitmapData pixels(image,Image::BitmapData::writeOnly);
        auto selected = [&](int i) { return Lasso::contains(bits,i); };
        for (int y = 0; y < Lasso::rows; ++y)
        {
            auto* line = pixels.getLinePointer(y);
            for (int x = 0; x < Lasso::cols; ++x)
            {
                const int i = y*Lasso::cols+x;
                if (selected(i) && (x == 0 || y == 0 || x == Lasso::cols-1 || y == Lasso::rows-1
                    || !selected(i-1) || !selected(i+1)
                    || !selected(i-Lasso::cols) || !selected(i+Lasso::cols)))
                    line[x] = 255;
            }
        }
        return image;
    }

    Lasso::Bits movedBits(Point<float> position) const
    {
        const auto delta = normalised(position)-moveStart;
        return moving->translated(roundToInt(delta.x*Lasso::cols),roundToInt(delta.y*Lasso::rows));
    }

    Settings readScene()
    {
        auto s = params.read();
        if (s.v[shape] != settings.v[shape])
        {
            setTitle(s.v[shape] ? "Lasso. Ctrl adds, Shift removes, Alt moves, Alt+Shift excludes overlaps, Alt+Ctrl moves all, Escape cancels, Home clears."
                                : "Rectangle. Arrows move, Shift resizes, Home resets.");
            setMouseCursor(s.v[shape] ? MouseCursor::CrosshairCursor : MouseCursor::NormalCursor);
        }
        auto next = s.v[shape] != 0 ? lassos.snapshot() : nullptr;
        if (mask != next)
        {
            mask = std::move(next);
            outline = mask ? makeOutline(mask->bits) : Image{};
        }
        s.lasso = mask.get();
        return s;
    }

    Rectangle<float> bounds() const
    {
        const auto r = params.read().box();
        return getLocalBounds().toFloat().getProportion(r);
    }
    using Zone = ResizableBorderComponent::Zone;
    Zone hit(Point<float> p) const
    {
        auto r = bounds().expanded(5).getSmallestIntegerContainer();
        if (!r.contains(p.roundToInt())) return {};
        return Zone::fromPositionOnBorder(r.withZeroOrigin(), BorderSize<int>(10), p.roundToInt()-r.getPosition());
    }
    void beginDrag()
    {
        if (!dragging) for (auto* p : geometry) p->beginChangeGesture();
        dragging = true;
    }
    void endDrag()
    {
        if (dragging) for (auto* p : geometry) p->endChangeGesture();
        if (moving)
        {
            moving.reset();
            previewOutline = {};
            setMouseCursor(settings.v[shape] ? MouseCursor::CrosshairCursor : MouseCursor::NormalCursor);
        }
        tracing = dragging = false;
    }
    void restore()
    {
        if (params.read().v[shape] != 0) { publish({}); return; }
        beginDrag();
        for (auto* p : geometry) p->setValueNotifyingHost(p->getDefaultValue());
        endDrag();
        settings = params.read();
        repaint();
    }
    void apply(Rectangle<float> r, bool move)
    {
        const auto area = getLocalBounds().toFloat();
        r = move ? r.constrainedWithin(area) : r.getIntersection(area);
        auto set = [&](int i, float v)
        {
            auto* p = geometry[i];
            const auto normal = p->convertTo0to1(v*100);
            if (p->getValue() != normal) p->setValueNotifyingHost(normal);
        };
        const float w = std::max(.01f,r.getWidth()/area.getWidth()), h = std::max(.01f,r.getHeight()/area.getHeight());
        if (!move) { set(2,w); set(3,h); }
        if (w < .9999f) set(0,r.getX()/area.getWidth()/(1-w));
        if (h < .9999f) set(1,r.getY()/area.getHeight()/(1-h));
        settings = params.read();
        repaint();
    }

    void timerCallback() override
    {
        const auto next = readScene();
        if (next.v[shape] != settings.v[shape] || next.lasso != settings.lasso) endDrag();
        bool changed = !sameBackdrop(next,settings) || next.v[analysis] != settings.v[analysis];
        settings = next;
        const Selection selection(settings);
        const bool traces = settings.v[character] == afterimage;
        const float strength = settings.v[amount]*settings.v[mix]*.0001f;
        for (int i = 0; i < cols*rows; ++i)
        {
            const auto peak = lights.power[i].exchange(0,std::memory_order_relaxed);
            const float value = peak > 0 ? std::clamp(1.13f+.143f*std::log10(peak),0.f,1.f) : 0;
            float fresh = std::max(value, std::max(0.f,energy[i]-.16f));
            if (traces)
            {
                const float x = float(i%cols)/(cols-1), y = float(i/cols)/(rows-1);
                const float w = selection.weight(x,y,1-settings.focused(x,y,selection.box));
                const float fade = 40.f/(settings.v[persistence]+settings.v[fadeTime]);
                trace[i] = std::max(value*w*strength,std::max(0.f,trace[i]-fade));
                fresh = std::max(fresh,trace[i]);
            }
            else trace[i] = 0;
            changed |= fresh != energy[i];
            energy[i] = fresh;
        }
        if (changed) repaint();
    }

    // The light envelopes change much more often than the optical mask.
    // Composite the photograph only when its parameters actually change.
    const Image& backdrop(const SceneEffects& effects)
    {
        if (effects.wet == 0) return sharp;
        if (sameBackdrop(cached,settings)) return composite;
        cachedMask = mask;
        cached = settings;
        const auto box = settings.box();
        const Selection selection(settings);
        const int style = int(settings.v[character]);
        const auto tint = characterColour(style).getPixelARGB();
        using Data = Image::BitmapData;
        Data original(sharp,Data::readOnly), fine(blur[0],Data::readOnly), medium(blur[1],Data::readOnly),
             coarse(blur[2],Data::readOnly), dest(composite,Data::writeOnly);
        CharacterImage image(settings,original);
        for (int y = 0; y < dest.height; ++y)
        {
            image.beginRow(y,fine,medium,coarse);
            auto* src = reinterpret_cast<const PixelARGB*>(original.getLinePointer(y));
            auto* out = reinterpret_cast<PixelARGB*>(dest.getLinePointer(y));
            const auto* sky = aurora.row(y);
            const float v = float(y)/dest.height;
            for (int x = 0; x < dest.width; ++x)
            {
                const float u = float(x)/dest.width;
                const float focus = settings.focused(u,v,box);
                const float w = selection.weight(u,v,1-focus);
                const float amountHere = w*effects.blur;
                auto pixel = amountHere > 0 ? image.render(x,u,v,amountHere) : src[x];
                if (sky)
                {
                    // Mask against the rendered skyline so a blurred spire
                    // never leaves a sharp silhouette in the aurora.
                    const float blue = std::clamp((pixel.getBlue()-pixel.getRed()-38)/40.f,0.f,1.f);
                    pixel.tween(tint,uint32(sky[x]*effects.wet*blue));
                }
                const float gain = effects.exposure(focus);
                if (gain != 1)
                {
                    const auto channel = [gain](uint8 value) { return uint8(std::min(255.f,value*gain+.5f)); };
                    pixel.setARGB(255,channel(pixel.getRed()),channel(pixel.getGreen()),channel(pixel.getBlue()));
                }
                out[x] = pixel;
            }
        }
        return composite;
    }

    void buildLights()
    {
        Random random(1225);
        auto add = [&](float x, float y, float size)
        {
            lamps.push_back({x/1672,(y-98)/762,size,random.nextFloat()*.52f,false});
            if (y > 430 && random.nextFloat() < .32f)
                lamps.push_back({x/1672,(634+random.nextFloat()*120)/762,size,.12f,true});
        };
        // Window rows and strings follow landmarks in the unscaled photograph.
        auto line = [&](float x,float y,float end,float last,int num,float size)
        {
            for (int i = 0; i <= num; ++i)
                add(x+(end-x)*i/num, y+(last-y)*i/num, size);
        };
        line(52,619,217,619,5,3); add(196,565,4); add(72,692,3);
        line(139,588,205,500,12,1.4f); line(205,500,255,587,12,1.4f);
        line(356,635,567,590,22,1.8f); line(567,590,777,638,22,1.8f);
        line(475,480,572,471,7,2); line(595,365,614,365,2,2);
        for (float y : {529.f,559.f,590.f}) line(646,y,730,y,5,2);
        for (float y : {469.f,501.f,538.f}) line(840,y,1015,y-14,13,1.8f);
        line(818,625,1664,652,66,2);
        line(1110,459,1437,440,23,2);
        line(1159,534,1447,518,19,2.4f);
        line(1286,582,1512,582,32,1.8f);
        line(1286,582,1403,511,14,1.6f); line(1403,511,1512,582,14,1.6f);
        for (float x : {1302.f,1334.f,1371.f,1403.f,1440.f,1484.f}) line(x,588,x,646,7,1.5f);
        for (float y : {512.f,539.f,625.f}) line(1468,y,1662,y-8,14,2);
        for (int i = 0; i < 96; ++i)
        {
            const float a = i*MathConstants<float>::twoPi/96;
            add(1579+111*std::cos(a),382+114*std::sin(a),1.8f);
            if (i%4 == 0) add(1241+21*std::cos(a),385+22*std::sin(a),2);
            if (i%3 == 0) add(1579+61*std::cos(a),382+62*std::sin(a),1.7f);
        }
        for (auto tree : {Point<float>(28,164),{177,308},{214,345},{596,477},{1077,348}})
            for (int i = 0; i < 72; ++i)
            {
                const auto t = random.nextFloat();
                add(tree.x+(random.nextFloat()-.5f)*113*t,tree.y+t*std::min(255.f,602-tree.y),1.6f);
            }
        for (auto spire : {Point<float>(603,261),{982,323},{1079,279},{1193,246},{1295,152},{1397,274}})
            line(spire.x,spire.y,spire.x,spire.y+87,10,1.9f);
        // A sparse field of pin lights guarantees coverage even in open sky.
        for (int j = 0; j < rows; ++j)
            for (int i = 0; i < cols; ++i)
                lamps.push_back({(i+.15f+.7f*random.nextFloat())/cols,(j+.15f+.7f*random.nextFloat())/rows,
                                 1.4f+random.nextFloat(),.08f*random.nextFloat(),j >= 18});

        for (int i = 0; i < 2; ++i)
        {
            Image sprite(Image::ARGB,64,64,true,SoftwareImageType{});
            Graphics g(sprite);
            ColourGradient glow(Colour(0xfffff9de),32,32,Colour(0x00ff7545),32,0,true);
            glow.addColour(i ? .49 : .12, Colour(i ? 0xdfffad56 : 0xffffe8ad));
            glow.addColour(i ? .56 : .24, Colour(0x87ff7e26));
            g.setGradientFill(glow);
            g.fillAll();
            for (int j = 0; j < sizes; ++j)
            {
                const int width = j < 8 ? j+1 : 8+2*(j-7);
                const auto render = [&](int height)
                {
                    if (width > 8) return sprite.rescaled(width,height);
                    // Preserve a luminous core when the entire lamp is only
                    // a few pixels wide. Averaging a full halo loses it.
                    Image point(Image::ARGB,width,height,true,SoftwareImageType{});
                    Graphics brush(point);
                    const float cx = .5f*width, cy = .5f*height;
                    ColourGradient core(Colour(0xfffff3cc),cx,cy,Colour(0x00ff7545),0,cy,true);
                    core.addColour(.52,Colour(0xdfffad56));
                    core.addColour(.82,Colour(0x65ff813a));
                    brush.setGradientFill(core);
                    brush.addTransform(AffineTransform::scale(1.f,float(height)/width,cx,cy));
                    brush.fillRect(0.f,cy-cx,float(width),float(width));
                    return point;
                };
                sprites[i][0][j].load(render(width));
                if (j < reflectionSizes) sprites[i][1][j].load(render(width*5));
            }
        }
    }

    void drawLights(const Image& base, Rectangle<float> box, const SceneEffects& effects)
    {
        Image::BitmapData source(base,Image::BitmapData::readOnly);
        Image::BitmapData dest(illuminated,Image::BitmapData::writeOnly);
        for (int y = 0; y < dest.height; ++y)
            std::memcpy(dest.getLinePointer(y),source.getLinePointer(y),dest.width*sizeof(PixelARGB));

        const Selection selection(settings);
        const int style = int(settings.v[character]);
        // Sprites share just 256 alpha levels. Premultiply the active
        // tint once per level instead of once per illuminated pixel.
        const bool coloured = style == bloodshot || style == night || style == afterimage || style >= doubleVision;
        PixelARGB palette[256];
        if (coloured)
        {
            const auto tint = characterColour(style).getPixelARGB();
            for (int i = 0; i < 256; ++i)
            {
                palette[i] = tint;
                palette[i].setAlpha(uint8(i));
                palette[i].premultiply();
            }
        }
        float totals[cols] {};
        for (int i = 0; i < cols*rows; ++i)
            totals[i%cols] = std::max(totals[i%cols],energy[i]);
        for (const auto& lamp : lamps)
        {
            const int x = std::clamp(int(lamp.x*cols),0,cols-1), y = std::clamp(int(lamp.y*rows),0,rows-1);
            const int i = y*cols+x;
            const float power = std::max({energy[i], y ? .62f*energy[i-cols] : 0.f,
                y+1<rows ? .62f*energy[i+cols] : 0.f, totals[x]*(lamp.reflection ? .66f : .56f*lamp.y)});
            if (power <= lamp.threshold) continue;
            const float intensity = std::min(1.f,1.3f*(power-lamp.threshold)/(1-lamp.threshold));
            const float focus = settings.focused(lamp.x,lamp.y,box);
            const float w = selection.weight(lamp.x,lamp.y,1-focus);
            const float strength = effects.blur*w;
            const float width = effects.lampWidth(focus,lamp.size,intensity,lamp.reflection,
                                                  style == night || style == tunnel ? 0.f : w);
            const int index = width <= 8 ? roundToInt(width)-1 : 7+roundToInt((width-8)*.5f);
            const bool disc = strength > .25f && (style <= dream || style == cataracts);
            const auto& sprite = sprites[disc][lamp.reflection][std::clamp(index,0,(lamp.reflection ? reflectionSizes : sizes)-1)];
            const float brightness = style == tunnel ? 1-.85f*strength : 1.f;
            const auto alpha = uint32(brightness*intensity*(lamp.reflection ? 166.f : 256.f));
            const uint32 tint = coloured ? uint32(210*strength) : 0;
            const int left = roundToInt(lamp.x*dest.width)-sprite.width/2;
            const int top = roundToInt(lamp.y*dest.height)-sprite.height/2;
            const int startX = std::max(0,-left), endX = std::min(sprite.width,dest.width-left);
            const int endY = std::min(sprite.height,dest.height-top);
            for (int dy = std::max(0,-top); dy < endY; ++dy)
            {
                auto* out = reinterpret_cast<PixelARGB*>(dest.getLinePointer(top+dy));
                const auto* src = sprite.data.data()+dy*sprite.width;
                if (tint == 0)
                {
                    for (int dx = startX; dx < endX; ++dx)
                        out[left+dx].blend(src[dx],BlendMode::sourceOver,alpha);
                    continue;
                }
                for (int dx = startX; dx < endX; ++dx)
                {
                    auto colour = src[dx];
                    colour.tween(palette[colour.getAlpha()],tint);
                    out[left+dx].blend(colour,BlendMode::sourceOver,alpha);
                }
            }
        }
    }

    void drawScales(Graphics& g, Rectangle<float> a)
    {
        const float w = a.getWidth(), h = a.getHeight();
        for (auto top : {true,false})
        {
            g.setGradientFill(ColourGradient(ink.withAlpha(.94f),0,top ? 0 : h,ink.withAlpha(0.f),0,top ? 54 : h-54,false));
            g.fillRect(0.f,top ? 0.f : h-54,w,54.f);
            g.setColour(frost);
            g.setFont(FontOptions(13.f, Font::bold));
            auto tick = [&](float hz, String text)
            {
                const int x = roundToInt(w*frequencyX(hz));
                g.drawText(text,std::clamp(x-19,0,int(w)-38),top ? 3 : int(h)-22,38,19,Justification::centred);
                g.drawVerticalLine(std::min(x,int(w)-1),top ? 22 : h-29,top ? 29 : h-22);
            };
            if (top)
                for (int c = 1; c <= 10; ++c) tick(16.351598f*std::exp2(float(c)), "C"+String(c));
            else
                for (int hz : {20,50,100,200,500,1000,2000,5000,10000,20000})
                    tick(float(hz), hz >= 1000 ? String(hz/1000)+"k" : String(hz));
        }
    }
    Parameters params;
    Lights& lights;
    AudioProcessor& stateProcessor;
    LassoStore& lassos;
    LassoStore::Snapshot mask, cachedMask;
    Image outline, previewOutline;
    std::unique_ptr<LassoMove> moving;
    Point<float> moveStart, movePosition;
    Path stroke;
    Lasso::Operation operation = Lasso::replace;
    bool tracing = false;
    Settings settings;
    float energy[cols*rows] {}, trace[cols*rows] {};
    Settings cached;
    Aurora aurora;
    // Exact 1–8 px widths, then two-pixel steps to 40 for reflections and 80 for lamps.
    static constexpr int reflectionSizes = 24, sizes = 44;
    Image sharp, composite, illuminated, blur[3];
    struct Sprite
    {
        int width = 0, height = 0;
        std::vector<PixelARGB> data;
        void load(const Image& image)
        {
            Image::BitmapData pixels(image,Image::BitmapData::readOnly);
            width = pixels.width;
            height = pixels.height;
            data.resize(width*height);
            for (int y = 0; y < height; ++y)
                std::memcpy(data.data()+y*width,pixels.getLinePointer(y),width*sizeof(PixelARGB));
        }
    };
    Sprite sprites[2][2][sizes];
    std::vector<Lamp> lamps;
    RangedAudioParameter* geometry[4];
    Rectangle<float> start;
    Zone zone;
    bool dragging = false, drawing = false;
};
}
