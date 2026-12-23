#pragma once
#include "WinterScene.h"
#include "QuickTargets.h"
#include "PitchPicker.h"

namespace tele
{
class DialStyle final : public LookAndFeel_V4
{
public:
    DialStyle()
    {
        setColour(Slider::rotarySliderFillColourId, gold);
        setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour(Slider::textBoxTextColourId, gold);
        setColour(ComboBox::backgroundColourId, Colour(0xff172841));
        setColour(ComboBox::outlineColourId, Colour(0xff354965));
        setColour(ComboBox::textColourId, frost);
        setColour(ComboBox::arrowColourId, gold);
        setColour(PopupMenu::backgroundColourId, ink);
        setColour(PopupMenu::highlightedBackgroundColourId, Colour(0xff294368));
    }

    Font getTextButtonFont(TextButton& button, int h) override
    {
        if (button.getComponentID() == "switch") return Font(FontOptions(h*.85f));
        if (button.getComponentID() == "waterPage") return Font(FontOptions(13,Font::bold));
        return LookAndFeel_V4::getTextButtonFont(button,h);
    }

    void drawComboBox(Graphics& g, int w, int h, bool down, int x, int y, int bw, int bh, ComboBox& box) override
    {
        if (box.getComponentID() != "character")
            return LookAndFeel_V4::drawComboBox(g,w,h,down,x,y,bw,bh,box);
        const auto bounds = box.getLocalBounds().toFloat().reduced(.5f);
        g.setColour(box.findColour(ComboBox::backgroundColourId));
        g.fillRoundedRectangle(bounds,4);
        g.setColour(box.hasKeyboardFocus(true) || down ? gold : box.findColour(ComboBox::outlineColourId));
        g.drawRoundedRectangle(bounds,4,1);
    }

    void positionComboBoxText(ComboBox& box, Label& text) override
    {
        LookAndFeel_V4::positionComboBoxText(box,text);
        if (box.getComponentID() == "resolution")
        {
            text.setFont(FontOptions(13));
            text.setMinimumHorizontalScale(.8f);
        }
        if (box.getComponentID() == "character")
        {
            text.setMinimumHorizontalScale(.7f);
            text.setBounds(box.getLocalBounds().reduced(28,0));
            text.setJustificationType(Justification::centred);
        }
    }

    void drawPopupMenuItem(Graphics& g, const Rectangle<int>& area, bool separator, bool active,
                           bool highlighted, bool ticked, bool submenu, const String& text,
                           const String& shortcut, const Drawable* icon, const Colour* colour) override
    {
        if (!separator)
            return LookAndFeel_V4::drawPopupMenuItem(g,area,false,active,highlighted,ticked,
                                                      submenu,text,shortcut,icon,colour);
        g.setColour(Colour(0xff425773));
        g.fillRect(area.getX()+8,area.getCentreY(),area.getWidth()-16,1);
    }

    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float value, float startAngle,
                          float endAngle, Slider& slider) override
    {
        const auto c = Rectangle<int>(x,y,w,h).toFloat().getCentre();
        const float radius = std::min(w,h)*.5f-3;
        const float angle = startAngle+value*(endAngle-startAngle);
        auto arc = [&](float from,float to,Colour colour)
        {
            Path path;
            path.addCentredArc(c.x,c.y,radius,radius,0,from,to,true);
            g.setColour(colour);
            g.strokePath(path,PathStrokeType(3.4f,PathStrokeType::curved,PathStrokeType::rounded));
        };
        const auto accent = slider.findColour(Slider::rotarySliderFillColourId);
        const auto track = Colour(0xff304562);
        arc(startAngle,endAngle,accent == gold ? track : track.interpolatedWith(accent,.24f));
        arc(startAngle,angle,slider.hasKeyboardFocus(true) ? Colours::white : accent);
        g.setColour(Colour(0xff1a2b44));
        g.fillEllipse(Rectangle<float>(2*radius-9,2*radius-9).withCentre(c));
        g.setColour(accent == gold ? frost : accent);
        g.drawLine({c.getPointOnCircumference(radius*.42f,angle),c.getPointOnCircumference(radius-7,angle)},2.f);
    }
};

class Dial final : public Slider
{
public:
    void mouseDown(const MouseEvent& e) override
    {
        setMouseDragSensitivity(e.mods.isShiftDown() ? 1300 : 210);
        Slider::mouseDown(e);
    }
    bool keyPressed(const KeyPress& key) override
    {
        if (key == KeyPress::returnKey) { showTextBox(); return true; }
        if (key == KeyPress::homeKey) { setValue(getDoubleClickReturnValue(),sendNotificationSync); return true; }
        return Slider::keyPressed(key);
    }
};

// Indexed by the Character parameter, independent of the menu grouping.
struct CharacterInfo
{
    const char* description;
    bool supportsCompensation;
};

inline constexpr CharacterInfo characterInfo[] {
    { "Softens attacks while keeping gaps clear.", false },       // Optical
    { "Smears attacks into short reverb trails.", true },         // Motion
    { "Adds a long, gently drifting reverb.", true },             // Dream
    { "Darkens the sound and blends in a lower voice.", false },  // Tunnel Vision
    { "Blends soft and hard clipping with short echoes.", true }, // Bloodshot
    { "Softens highs with warm saturation and reverb.", true },   // Cataracts
    { "Sends loud peaks into a bright reverb.", true },           // Bloom
    { "Holds a fading trace of earlier sounds.", true },          // Afterimage
    { "Brings out quiet details near louder tones.", true },      // Night Vision
    { "Adds a delayed double that drifts in stereo.", false },    // Double Vision
    { "Blends in filtered noise that follows the signal.", true }, // Visual Snow
    { "Chops the sound into rhythmic pulses.", false },           // Strobe
    { "Fades quiet details faster than loud accents.", false },   // Underexposure
    { "Sweeps two resonant peaks at different speeds.", true },   // Floaters
    { "Shifts frequencies up for a metallic shimmer.", true },    // Ultraviolet
    { "Reverses the contrast between nearby tones.", true },      // Negative
    { "Rolls off highs and rounds off attacks.", false },         // Myopia
    { "Staggers mids and highs across time and stereo.", false }, // Chromatic Aberration
    { "Boosts the centre of the band and dips the edges.", true }, // Fisheye
    { "Cuts a movable, soft-edged notch.", false },               // Blind Spot
    { "Raises mids and highs and spreads them in stereo.", false }, // Prism
    { "Adds bright harmonics and resonant reverb.", true },       // Glare
    { "Alternates four pitch-shifted echoes left and right.", false }, // Kaleidoscope
    { "Pulls spectral peaks toward the notes in Grid.", true },
    { "Grows moving voices from selected resonances.", false }
};
static_assert(std::size(characterInfo) == characterCount);

class CharacterArrow final : public Button
{
public:
    explicit CharacterArrow(int step) : Button(step < 0 ? "Previous Character" : "Next Character"), direction(step)
    {
        setTooltip(getName());
    }

    int destination(const ComboBox& box) const
    {
        return (box.getSelectedItemIndex()+direction+characterCount)%characterCount;
    }

    void updateMarker(const ComboBox& box)
    {
        const bool supported = characterInfo[box.getItemId(destination(box))-1].supportsCompensation;
        if (marked == supported) return;
        marked = supported;
        repaint();
    }

    void paintButton(Graphics& g, bool over, bool down) override
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        g.setColour(over || hasKeyboardFocus(true) ? gold : frost);
        if (over || down) g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2),4.f);
        if (over || down) g.setColour(ink);
        Path chevron;
        chevron.startNewSubPath(c.x-2*direction,c.y-4);
        chevron.lineTo(c.x+2*direction,c.y);
        chevron.lineTo(c.x-2*direction,c.y+4);
        g.strokePath(chevron,PathStrokeType(1.8f,PathStrokeType::curved,PathStrokeType::rounded));
        if (marked)
        {
            g.setFont(14.f);
            g.drawText("*",direction < 0 ? 3 : getWidth()-12,3,9,14,Justification::centred);
        }
    }

private:
    const int direction;
    bool marked = false;
};

class GainButton final : public Button
{
public:
    GainButton() : Button("Gain compensation")
    {
        setClickingTogglesState(true);
        setTitle(getName());
        setTooltip("Gain compensation reduces boosts on Characters marked with *. "
                   "Protected audio stays unchanged.");
    }

    void paintButton(Graphics& g, bool over, bool down) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1);
        const bool on = getToggleState();
        g.setColour(on ? gold.withMultipliedBrightness(down ? .8f : 1.f) : Colour(0xff1d314d));
        g.fillRoundedRectangle(bounds,5);
        g.setColour(over || hasKeyboardFocus(true) ? frost : on ? gold : Colour(0xff354965));
        g.drawRoundedRectangle(bounds,5,1.5f);
        // A waveform between two arrows pointing towards unity.
        g.setColour(on ? ink : muted);
        const auto centre = bounds.getCentre();
        for (int i = -4; i <= 4; ++i)
        {
            const float h = i == 0 ? 3 : std::abs(i) == 2 ? 6 : std::abs(i) == 3 ? 4 : 2;
            g.fillRoundedRectangle(centre.x+3*i-1,centre.y-h,2,2*h,1);
        }
        Path arrows;
        for (float sign : {-1.f,1.f})
        {
            arrows.startNewSubPath(centre.x-3,centre.y+sign*10);
            arrows.lineTo(centre.x,centre.y+sign*7);
            arrows.lineTo(centre.x+3,centre.y+sign*10);
        }
        g.strokePath(arrows,PathStrokeType(1.7f,PathStrokeType::curved,PathStrokeType::rounded));
    }
};

class LogoButton final : public Button
{
public:
    LogoButton() : Button("Advanced mode")
    {
        setClickingTogglesState(true);
        setMouseCursor(MouseCursor::PointingHandCursor);
        setTooltip("Toggle Advanced mode to browse Characters by sound. Automation stays unchanged.");

        loadArtwork({&normal,&inverted},[this] { renderLogo(); });
    }

private:
    void renderLogo()
    {
        const auto source = ImageFileFormat::loadFrom(SceneData::BOKEH_logo_png, SceneData::BOKEH_logo_pngSize);
        const auto crop = source.getClippedImage({326, 166, 1536, 384})
                                .rescaled(528, 132, Graphics::highResamplingQuality);
        normal = Image(Image::RGB, crop.getWidth(), crop.getHeight(), false);
        inverted = Image(Image::RGB, crop.getWidth(), crop.getHeight(), false);

        // Give the inverted white strokes a fine rim against the dark header.
        const Image::BitmapData original(crop, Image::BitmapData::readOnly);
        const auto highlight = [&](int x, int y)
        {
            const auto c = original.getPixelColour(jlimit(0, original.width-1, x), jlimit(0, original.height-1, y));
            return std::min({c.getRed(), c.getGreen(), c.getBlue()});
        };
        Image::BitmapData pixels(normal, Image::BitmapData::writeOnly);
        Image::BitmapData inverse(inverted, Image::BitmapData::writeOnly);
        for (int y = 0; y < pixels.height; ++y)
            for (int x = 0; x < pixels.width; ++x)
            {
                const auto colour = original.getPixelColour(x, y);
                const float weight = jlimit(0.f, 1.f, (colour.getBrightness() - .24f) * 4.f);
                pixels.setPixelColour(x, y, ink.interpolatedWith(colour, weight));
                const auto rim = std::max({highlight(x-2,y), highlight(x+2,y), highlight(x,y-2), highlight(x,y+2)});
                const auto backdrop = ink.interpolatedWith(muted, jlimit(0.f, 1.f, (rim-96)/159.f));
                const auto negative = Colour::fromRGB(255-colour.getRed(), 255-colour.getGreen(), 255-colour.getBlue());
                // Exclude faint background reflections that would turn bright in the negative.
                const float foreground = jlimit(0.f, 1.f, (colour.getBrightness() - .32f) / .17f);
                inverse.setPixelColour(x, y, backdrop.interpolatedWith(negative, foreground));
            }
    }

    void paintButton(Graphics& g, bool, bool) override
    {
        g.drawImageWithin(getToggleState() ? inverted : normal, 0, 0, getWidth(), getHeight(), RectanglePlacement::centred);
        if (hasKeyboardFocus(false))
        {
            g.setColour(gold);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1), 4, 1);
        }
    }

    Image normal, inverted;
};

class Editor final : public AudioProcessorEditor, private Timer
{
public:
    Editor(AudioProcessor& processor, State& state, Lights& meter, LassoStore& store, bool& advancedMode,
           const std::atomic<int>& index, const std::atomic<int>& scale, std::function<void(int)> choose)
        : AudioProcessorEditor(processor), params(state), lassos(store), scene(state,meter,store), picker(state), gridPicker(state,gridC),
          resolutionIndex(index), resolutionScale(scale)
    {
        setLookAndFeel(&style);
        setOpaque(true);
        addAndMakeVisible(scene);
        target.setTitle("Quick Target");
        target.setTextWhenNothingSelected("Custom");
        target.setTooltip("Set Mode, Analysis and the selection shape. Names starting with Keep protect the selection.");
        for (int i = 0; i < std::size(quickTargets); ++i)
        {
            if (i == 8 || i == 10 || quickTargets[i].drawing == QuickTarget::comb) target.addSeparator();
            target.addItem(quickTargets[i].name,i+1);
        }
        target.onChange = [this,&state]
        {
            if (const int id = target.getSelectedId(); id > 0)
                quickTargets[id-1].apply(state,lassos);
        };
        addAndMakeVisible(target);
        resolution.setComponentID("resolution");
        resolution.setTitle("Resolution");
        resolution.setTooltip("Analysis | lookahead in samples. Stop playback before changing resolution to reset tails and update host latency.");
        resolution.onChange = [this,choose = std::move(choose)]
        {
            const int selected = resolution.getSelectedItemIndex();
            if (selected < 0) return;
            displayedResolution = selected;
            choose(selected);
        };
        addAndMakeVisible(resolution);
        addAndMakeVisible(compensation);
        compensationLink = std::make_unique<State::ButtonAttachment>(state,controls[gainCompensation].id,compensation);
        switchButton.setComponentID("switch");
        switchButton.setTitle("Switch mode and swap layer levels");
        switchButton.setTooltip("Invert Inside/Outside mode and exchange the two layer levels.");
        switchButton.setColour(TextButton::buttonColourId, Colour(0xff1d314d));
        switchButton.setColour(TextButton::textColourOffId, gold);
        switchButton.onClick = [&state]
        {
            // Snapshot both values before notifying the host. The two
            // level parameters share the same range, skew and mute point.
            auto& m = *state.getParameter(controls[mode].id);
            auto& f = *state.getParameter(controls[focusGain].id);
            auto& b = *state.getParameter(controls[bokehGain].id);
            const float oldMode = m.getValue(), focus = f.getValue(), bokeh = b.getValue();
            for (auto* p : {&m,&f,&b}) p->beginChangeGesture();
            m.setValueNotifyingHost(1.f-oldMode);
            f.setValueNotifyingHost(bokeh);
            b.setValueNotifyingHost(focus);
            for (auto* p : {&b,&f,&m}) p->endChangeGesture();
        };
        addAndMakeVisible(switchButton);
        for (int i = 0; i < noteC-mode; ++i)
        {
            auto& box = menus[i];
            box.setTitle(controls[mode+i].name);
            addAndMakeVisible(box);
            if (mode+i == character)
            {
                logo.setToggleState(advancedMode,dontSendNotification);
                logo.onClick = [this,&advancedMode]
                {
                    advancedMode = logo.getToggleState();
                    updateCharacterMenu();
                };
                addAndMakeVisible(logo);
                setupCharacters(box,state);
                continue;
            }
            const auto names = choices(mode+i);
            box.addItemList(names,1);
            menuLinks[i] = std::make_unique<State::ComboBoxAttachment>(state,controls[mode+i].id,box);
        }
        for (int i = 0; i < count; ++i)
        {
            if (!isContinuous(i) || (i >= positionX && i <= height) || i == isolation || i == inversion || i == snowMix) continue;
            dials[i] = std::make_unique<Dial>();
            auto& dial = *dials[i];
            const auto& d = controls[i];
            dial.setTooltip(tooltip(i));
            dial.setTitle(d.name);
            dial.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
            dial.setTextBoxStyle(Slider::TextBoxBelow,false,90,22);
            dial.setWantsKeyboardFocus(true);
            dial.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
            dial.setColour(Slider::textBoxTextColourId,gold);
            addAndMakeVisible(dial);
            links[i] = std::make_unique<State::SliderAttachment>(state,d.id,dial);
        }
        addAndMakeVisible(notes);
        notes.setTooltip("Switch to Pitch classes and choose the notes that count as harmonic.");
        notes.setColour(TextButton::buttonColourId,Colour(0xff1d314d));
        notes.setColour(TextButton::textColourOffId,gold);
        notes.onClick = [this]
        {
            menus[analysis-mode].setSelectedId(pitchAxis+1,sendNotificationSync);
            picker.setVisible(true);
            picker.toFront(true);
            picker.grabKeyboardFocus();
        };
        addChildComponent(gridButton);
        gridButton.setTooltip("Choose destination notes independently of analysis. Empty grid leaves the sound alone.");
        gridButton.onClick = [this]
        {
            gridPicker.setVisible(true);
            gridPicker.toFront(true);
            gridPicker.grabKeyboardFocus();
        };
        const char* names[] {"Voices","Movement","Registers"};
        for (int i = 0; i < 3; ++i)
        {
            auto& button = pages[i];
            addChildComponent(button);
            button.setButtonText(names[i]);
            button.setComponentID("waterPage");
            button.setRadioGroupId(1);
            button.setColour(TextButton::buttonOnColourId,characterColour(caustics));
            button.setColour(TextButton::textColourOnId,ink);
            button.onClick = [this,i]
            {
                waterPage = i;
                updateDials();
            };
        }
        for (auto* b : {&gridButton,&pages[0],&pages[1],&pages[2]})
        {
            b->setColour(TextButton::buttonColourId,Colour(0xff243651));
            b->setColour(TextButton::textColourOffId,gold);
        }
        addChildComponent(gridPicker);
        addChildComponent(picker);
        setSize(960,782);
        setResizable(true,true);
        setResizeLimits(850,670,1440,1046);
        styleIndex = -1;
        timerCallback();
        startTimerHz(15);
    }
    ~Editor() override { stopTimer(); setLookAndFeel(nullptr); }

    void resized() override
    {
        const int w = getWidth();
        int x = w-20;
        for (int i = 2; i >= 0; --i)
        {
            const int size = i == 0 ? 94 : i == 1 ? 130 : 194;
            menus[i].setBounds(x-size,23,size,30);
            x -= size+10;
        }
        switchButton.setBounds(x-38,23,38,30);
        target.setBounds(switchButton.getX()-172,23,162,30);
        compensation.setBounds(target.getX()-48,23,38,30);
        logo.setBounds(2,0,std::min(264,compensation.getX()-8),66);
        auto selector = menus[character-mode].getBounds().reduced(1);
        previousCharacter.setBounds(selector.removeFromLeft(28));
        nextCharacter.setBounds(selector.removeFromRight(28));
        picker.setBounds(getLocalBounds());
        gridPicker.setBounds(getLocalBounds());
        gridButton.setBounds(w*5/9-112,getHeight()-246,104,19);
        const int tab = std::min(106,(w*5/9-108)/3);
        for (int i = 0; i < 3; ++i)
            pages[i].setBounds(w*5/9-8-(3-i)*tab,getHeight()-246,tab-3,19);
        menus[shape-mode].setBounds(10,getHeight()-275,112,25);
        notes.setBounds(130,getHeight()-275,92,25);
        scene.setBounds(0,66,w,getHeight()-344);
        const int inset = std::clamp((w*2/9-184)/2,6,18);
        menus[profile-mode].setBounds(inset,getHeight()-100,w*2/9-2*inset,28);
        resolution.setBounds(inset,getHeight()-42,w*2/9-2*inset,28);
        visitSlots([&](int id,int left,int right,int y)
        {
            dials[id]->setBounds(left,y,right-left,registerControl(id) ? 67 : 82);
        });
    }
    void paint(Graphics& g) override
    {
        g.fillAll(ink);
        const int w = getWidth(), h = getHeight();
        g.setColour(muted);
        g.setFont(FontOptions(11,Font::bold).withKerningFactor(.11f));
        g.drawText("QUICK TARGET",target.getX()+3,4,150,18,Justification::centredLeft);
        for (int i = 0; i < 3; ++i)
            g.drawText(String(controls[mode+i].name).toUpperCase(),menus[i].getX()+3,4,125,18,Justification::centredLeft);
        g.setColour(Colour(0xff132139));
        g.fillRect(0,h-278,w,31);
        g.setColour(gold);
        g.setFont(FontOptions(13,Font::bold));
        g.drawFittedText(range,232,h-278,272,31,Justification::centredLeft,1);
        g.setColour(muted);
        g.setFont(FontOptions(13));
        g.drawFittedText(hint,510,h-278,w-520,31,Justification::centredRight,1);
        g.setColour(Colour(0xff101e34));
        g.fillRect(0,h-247,w*5/9,123);
        g.fillRect(w*7/9,h-247,w-w*7/9,123);
        g.fillRect(w*2/9,h-123,w*5/9,123);
        g.setColour(Colour(0xff243651));
        g.fillRect(0,h-124,w,1);
        g.setFont(FontOptions(11,Font::bold).withKerningFactor(.11f));
        auto group = [&](int start,int size,const String& title,int y)
        {
            g.drawText(title,start*w/9,y,size*w/9,20,Justification::centred);
        };
        g.setColour(characterColour(styleIndex));
        if (styleIndex == caustics)
            g.drawText("CAUSTICS",10,h-246,98,20,Justification::centredLeft);
        else group(0,5,choices(character)[styleIndex].toUpperCase(),h-246);
        visitSlots([&](int linked,int,int right,int yTop)
        {
            if (!startsPair(linked)) return;
            if (registerControl(linked))
            {
                const char* names[] {"DEPTHS","CURRENTS","GLINTS"};
                g.drawText(names[(linked-depthsRarity)/2],right-60,h-226,120,15,Justification::centred);
            }
            const float x = float(right), y = yTop+(registerControl(linked) ? 22.f : 30.f);
            g.drawRoundedRectangle(x-8,y-2.5f,7,5,2.5f,1.4f);
            g.drawRoundedRectangle(x+1,y-2.5f,7,5,2.5f,1.4f);
            g.drawLine(x-4,y,x+4,y,1.5f);
        });
        g.setColour(gold);
        group(5,2,"LAYERS",h-246);
        group(7,2,"MASTER",h-246);
        group(0,2,"PROFILE",h-121);
        group(0,2,"RESOLUTION",h-63);
        group(7,2,"FEATHER",h-122);
        if (profileIndex == uniform)
        {
            g.setColour(muted);
            g.setFont(FontOptions(14));
            group(2,5,"Equal intensity across the eligible region",h-75);
            group(2,5,"Use Feather to soften the edges.",h-54);
        }
        g.setColour(frost);
        g.setFont(FontOptions(14,Font::bold));
        visitSlots([&](int id,int left,int right,int y)
        {
            g.drawFittedText(label(id),left,y-20,right-left,20,Justification::centred,1);
        });
    }

private:
    void updateCharacterMenu()
    {
        auto& box = menus[character-mode];
        // Replace only the popup contents. The current item ID and label stay valid.
        box.getRootMenu()->clear();
        const auto names = choices(character);
        const auto group = [&](const char* title, std::initializer_list<Character> entries)
        {
            PopupMenu submenu;
            for (auto id : entries)
                submenu.addItem(id+1,names[id]+(characterInfo[id].supportsCompensation ? "*" : ""));
            box.getRootMenu()->addSubMenu(title,submenu);
        };
        if (logo.getToggleState())
        {
            group("Blur", {optical,myopia});
            group("Reverb", {motion,dream,glow});
            group("Delay", {afterimage,kaleidoscope});
            group("Modulation", {doubleVision,chromatic,floaters,strobe});
            group("Distortion", {bloodshot,cataracts,glare});
            group("Pitch", {tunnel,prism,ultraviolet,diffraction,caustics});
            group("Filter", {fisheye,blindSpot});
            group("Dynamics & Texture", {night,underexposure,negative,visualSnow});
        }
        else
        {
            group("Defocus", {optical,motion,dream});
            group("Optical & Perceptual", {doubleVision,afterimage,myopia,chromatic,fisheye});
            group("Visual Abnormalities", {tunnel,bloodshot,cataracts,floaters,visualSnow,blindSpot});
            group("Lighting & Photography", {glow,strobe,underexposure,prism,glare,diffraction,caustics});
            group("Alternative Vision", {night,ultraviolet,negative,kaleidoscope});
        }
        jassert(box.getNumItems() == characterCount);
        updateCharacterHints(box);
    }

    void updateCharacterHints(ComboBox& box)
    {
        const int id = box.getSelectedId();
        if (id == 0) return; // Initial menu build precedes the parameter attachment.
        const auto& info = characterInfo[id-1];
        String tip(info.description);
        if (info.supportsCompensation) tip += "\nGain compensation supported.";
        box.setTooltip(tip);
        previousCharacter.updateMarker(box);
        nextCharacter.updateMarker(box);
    }

    void setupCharacters(ComboBox& box, State& state)
    {
        box.setComponentID("character");
        updateCharacterMenu();

        // Item IDs follow the host parameter. Indices follow the grouped menu.
        characterLink = std::make_unique<ParameterAttachment>(*state.getParameter(controls[character].id),
            [this,&box](float value)
            {
                box.setSelectedId(roundToInt(value)+1,dontSendNotification);
                updateCharacterHints(box);
            });
        box.onChange = [this,&box]
        {
            if (const auto id = box.getSelectedId(); id > 0)
                characterLink->setValueAsCompleteGesture(float(id-1));
        };
        characterLink->sendInitialUpdate();
        for (auto* arrow : {&previousCharacter,&nextCharacter})
        {
            addAndMakeVisible(arrow);
            arrow->onClick = [&box,arrow]
            {
                box.setSelectedItemIndex(arrow->destination(box),sendNotificationSync);
            };
        }
    }

    static bool registerControl(int id) { return id >= depthsRarity && id <= glintsLevel; }

    bool startsPair(int id) const
    {
        return id == characterControls[styleIndex].linked
            || (registerControl(id) && (id-depthsRarity)%2 == 0);
    }

    template<class Visitor>
    void visitSlots(Visitor visit) const
    {
        const int w = getWidth(), top = getHeight()-207, bottom = getHeight()-83;
        const auto& row = characterControls[styleIndex];
        const int first = styleIndex == caustics ? 4*waterPage : 0;
        const int slots = 1+(styleIndex == caustics ? (waterPage == 2 ? 6 : 4) : row.size);
        const int span = w*5/9;
        visit(amount,0,span/slots,top);
        for (int i = 0; i < slots-1; ++i)
        {
            const int boundary = (i+2)*span/slots;
            const int id = row[first+i];
            if (startsPair(id))
            {
                // Pull both centres towards the shared boundary. Keep room
                // for the rotary arcs, chain and editable values at 850 px.
                const int gap = std::clamp(span*4/(5*slots),registerControl(id) ? 60 : 74,94);
                const int y = top+(registerControl(id) ? 15 : 0);
                visit(id,boundary-gap,boundary,y);
                visit(row[first+i+1],boundary,boundary+gap,y);
                ++i;
            }
            else visit(id,(i+1)*span/slots,boundary,top);
        }
        constexpr int globals[] {focusGain,bokehGain,mix,output,edgeX,edgeY};
        for (int i = 0; i < 6; ++i)
        {
            const int col = i < 4 ? i+5 : i+3;
            visit(globals[i],col*w/9,(col+1)*w/9,i < 4 ? top : bottom);
        }
        const auto& group = profileControls[profileIndex];
        for (int i = 0; i < group.size; ++i)
            visit(group.indices[i],w*2/9+i*(w*5/9)/group.size,w*2/9+(i+1)*(w*5/9)/group.size,bottom);
    }

    String label(int index) const
    {
        if (index == flickerRate) return "Rate";
        if (registerControl(index)) return startsPair(index) ? "Rarity" : "Level";
        if (index == sustain) return "Persistence";
        if (index == tuning) return "A4";
        if (index == amount) return "Intensity";
        if (index == depth) return "Dry/Wet";
        if (index == bokehGain) return "Effect level";
        if (index == bloom || index == fadeTime) return "Decay";
        if (index == opticalWidth || index == motionWidth) return "Envelope";
        if (index == motionDamping || index == dreamDamping) return "Damping";
        if (index == edgeX) return "Pitch";
        if (index == edgeY)
        {
            const char* names[] = {"Harmonicity","Stability","Peak score","Combined","Level","Pitch match"};
            return names[axis];
        }
        return controls[index].name;
    }

    static String tooltip(int i)
    {
        switch (i)
        {
            case capture: return "Maximum distance to the nearest grid note. More distant peaks pass through.";
            case pull: return "Travel part or all of the pitch interval to the target note.";
            case tuning: return "Reference frequency of A4 for the Diffraction grid.";
            case discovery: return "Move from tracking real peaks to inventing related tones from their energy.";
            case harmony: return "Favour simple frequency ratios between voices.";
            case concentration: return "Gather the original texture into sharper, brighter resonances.";
            case sustain: return "Extend each voice's lifetime and fade.";
            case flow: return "Speed of the shared current and individual phrases.";
            case tremble: return "Irregular vibrato, brightness and amplitude fluctuations.";
            case movement: return "Depth of pitch drift, swells and stereo movement.";
            case depthsRarity: case currentsRarity: case glintsRarity:
                return "Longer gaps between new phrases in this register. At 100% no new voices start.";
            case depthsLevel: case currentsLevel: case glintsLevel:
                return "Volume of this pair of voices, including its harmonics and glow send.";
            case waterGlow: return "Send the voices into a diffuse reverberant tail.";
            case amount: return "Strength of the transformation within the profile.";
            case reach: return "Distance over which the profile changes, in normalized scene units.";
            case falloff: return "Shape the intensity curve. Higher powers concentrate the effect.";
            case aspect: return "Weight horizontal distance relative to vertical distance.";
            case offset: return "Distance from the boundary to the halo peak or start of remote processing.";
            case direction: return "0 degrees points right, 90 up, 180 left, 270 down.";
            case darkness: return "Lower the cutoff of the peripheral low-pass filter.";
            case depth: return "Blend original and shifted pitch. Darkness applies to both.";
            case pitch: return "Transposition in semitones. -12 is one octave down.";
            case headiness: return "Widen at negative values, keep original width at 0%, or narrow to mono at +100%.";
            case grit: return "Blend soft saturation into hard clipping.";
            case drive: return "Gain before the distortion stage.";
            case strain: return "Bias the waveshaper to introduce even harmonics.";
            case bleed: return "Send distortion into short reflections.";
            case cloudiness: return "Dampen high frequencies before saturation.";
            case warmth: return "Increase asymmetry in the soft saturation curve.";
            case saturation: return "Drive and blend the soft saturation stage.";
            case haze: return "Add dense, dark reflections.";
            case threshold: return "Envelope level for half-strength excitation.";
            case radiance: return "Level of additional ambience.";
            case roomSize: return "Expansion and brightness of the reverberant field.";
            case decay: return "Time to fall by 20 dB at low frequencies.";
            case persistence: return "Hold a captured partial before it begins to fade.";
            case memory: return "Level of retained traces behind the live input.";
            case fadeTime: return "Time for a held trace to fall by 60 dB after release.";
            case renewal: return "Speed of replacement by new sound.";
            case sensitivity: return "Spectral level below which details are enhanced.";
            case exposure: return "Maximum upward gain.";
            case contrast: return "Favour weak components near stronger ones.";
            case noiseFloor: return "Suppress enhancement below this spectral level.";
            case separation: return "Distance between the original and the second voice.";
            case wanderDepth: return "Delay modulation depth. More wander produces wider pitch swings.";
            case wanderRate: return "Speed of the moving second voice.";
            case snowColour: return "Low-pass cutoff of the grain.";
            case snowRelease: return "How slowly the noise fades after a sound.";
            case pulseRate: return "Gate cycles per second, independent of host tempo.";
            case flicker: return "Let a random amount of sound through selected closed bars.";
            case flickerRate: return "Chance that Flicker lightens each closed bar.";
            case duty: return "Open portion of each cycle.";
            case softness: return "Round the transitions between open and closed.";
            case shadowThreshold: return "Expand signals below this peak level downwards.";
            case shadowRelease: return "Time for the detector to fall after a peak.";
            case shade: return "Darken even the loudest details.";
            case orbit: return "Speed of the two sweeping resonances.";
            case sweep: return "Frequency range travelled by each resonance.";
            case resonance: return "Peak gain of the moving bands.";
            case shiftHz: return "Add this many hertz to every selected partial.";
            case shimmer: return "Excursion around the upward frequency shift.";
            case flutter: return "Modulation cycles per second.";
            case neighbourhood: return "Local frequency span for comparing peaks with dips.";
            case nearCut: return "Low-pass cutoff for the softened image.";
            case scatter: return "Blend in a short chain of diffusers.";
            case rounding: return "Soften the onset of new attacks.";
            case fringe: return "Time between the low, middle and high bands.";
            case crossover: return "Move both crossover frequencies together.";
            case colourWidth: return "Balance bass left and treble right in stereo.";
            case magnify: return "Boost frequencies near the horizontal centre of the selection.";
            case lensRadius: return "Half-width of the central resonance.";
            case periphery: return "Recede towards the edges of the spectrum.";
            case spotOffset: return "Shift the hole relative to the selection centre.";
            case spotSize: return "Width of the missing frequency band.";
            case spotDepth: return "Remove up to all the energy in the hole.";
            case refraction: return "Shift mids up by this interval and highs up an octave.";
            case dispersion: return "Time between the three colours.";
            case fan: return "Spread shifted bands across the stereo field.";
            case excite: return "Drive the oversampled harmonic exciter. A quadratic curve gives finer control at low settings.";
            case brilliance: return "Centre of the bright resonant band.";
            case dazzle: return "Send the bright band into a reflective space.";
            case interval: return "Mirror this interval above and below the source.";
            case spacing: return "Time between successive reflections.";
            case panorama: return "Alternate left and right balances for each pair.";
            case lift: return "Maximum boost applied to weaker frequencies.";
            case edgeX: return "Full width of the frequency transition in semitones.";
            case edgeY: return "Full vertical transition width on the 0 to 1 analysis scale.";
            case attack: return "Longer times spread attacks further and soften the leading edge.";
            case opticalWidth: return "Smooth peaks and fill nearby dips over this width in semitones.";
            case motionWidth: return "Width in semitones used to smooth prominent spectral peaks.";
            case rolloff: return "Midpoint of the high shelf. Lower values soften more of the upper spectrum.";
            case trail: case bloom: return "Time for low frequencies in the diffusion network to fall by 20 dB.";
            case motionDamping: case dreamDamping: return "Cutoff of the filter in the feedback path. Lower values shorten bright tails.";
            case drift: return "Peak pitch variation in cents at the input to the long diffuser.";
            case mix: return "Blend the delayed input with both processed layers.";
            default: return String(controls[i].name)+" in dB. Turn fully down to mute.";
        }
    }

    void timerCallback() override
    {
        const int scale = resolutionScale.load();
        const int index = resolutionIndex.load();
        if (scale != displayedScale)
        {
            displayedScale = scale;
            displayedResolution = -1;
            resolution.clear(dontSendNotification);
            for (const auto& r : resolutions)
                resolution.addItem(String(r.name)+" ["+String(r.size*scale)+"|"+String(r.ahead*scale)+"]",
                                   resolution.getNumItems()+1);
        }
        if (index != displayedResolution)
        {
            displayedResolution = index;
            resolution.setSelectedItemIndex(index,dontSendNotification);
        }
        auto s = params.read();
        auto mask = s.v[shape] != 0 ? lassos.snapshot() : nullptr;
        s.lasso = mask.get();
        const int selected = int(std::count(s.v+noteC,s.v+noteC+12,1.f));
        if (selected != noteCount || s.v[analysis] != axis)
        {
            noteCount = selected;
            notes.setButtonText(s.v[analysis] == pitchAxis ? "Notes "+String(selected)+"/12" : "Notes...");
        }
        if (styleIndex != int(s.v[character]) || profileIndex != int(s.v[profile]))
        {
            styleIndex = int(s.v[character]);
            profileIndex = int(s.v[profile]);
            updateDials();
        }
        const int gridSize = int(std::count(s.v+gridC,s.v+gridC+12,1.f));
        if (gridSize != lastGridSize)
        {
            lastGridSize = gridSize;
            gridButton.setButtonText("Grid "+String(gridSize)+"/12");
        }
        updateRange(s,mask);
    }

    void updateDials()
    {
        for (int i = 0; i < 3; ++i)
        {
            pages[i].setVisible(styleIndex == caustics);
            pages[i].setToggleState(i == waterPage,dontSendNotification);
        }
        gridButton.setVisible(styleIndex == diffraction);
        if (styleIndex != diffraction) gridPicker.setVisible(false);
        for (int i = attack; i < count; ++i)
            if (dials[i]) dials[i]->setVisible(false);
        visitSlots([&](int id,int,int,int)
        {
            auto& dial = *dials[id];
            dial.setVisible(true);
            if (id == amount || (id >= attack && (id < reach || id >= darkness)))
            {
                dial.setColour(Slider::rotarySliderFillColourId,characterColour(styleIndex));
                dial.setColour(Slider::textBoxTextColourId,characterColour(styleIndex));
            }
        });
        resized();
        repaint(0,getHeight()-247,getWidth(),247);
    }

    void updateRange(const Settings& s,const LassoStore::Snapshot& mask)
    {
        const bool rangeChanged = s.box() != previous || s.v[analysis] != axis || s.v[shape] != tool;
        if (!rangeChanged && s.v[mode] == previousMode && previousMask == mask) return;
        previousMask = mask;
        previousMode = int(s.v[mode]);
        const auto match = std::find_if(std::begin(quickTargets),std::end(quickTargets),
                                        [&](const QuickTarget& t) { return t.matches(s); });
        target.setSelectedId(match == std::end(quickTargets) ? 0 : int(match-quickTargets)+1,
                             dontSendNotification);
        if (!rangeChanged) return;
        axis = int(s.v[analysis]);
        tool = int(s.v[shape]);
        previous = s.box();
        auto hz = [](float x) { return String(roundToInt(20*std::pow(1000.f,x))); };
        range = hz(previous.getX())+" - "+hz(previous.getRight())+" Hz     |     "+label(edgeY)+"  "
              + String(1-previous.getBottom(),3)+" - "+String(1-previous.getY(),3);
        const char* labels[] = {"Harmonic / Noise","Sustained / Transient","Peaks / Spread","Combined / Diffuse","Loud / Quiet","Matched / Other"};
        if (previous.isEmpty()) range = "Empty lasso   /   Drag to draw";
        hint = tool ? "Ctrl adds   /   Shift removes   /   Alt moves"
                    : String(labels[axis])+"    |    Drag to edit   /   Double-click resets";
        repaint(0,getHeight()-278,getWidth(),278);
    }
    LogoButton logo;
    DialStyle style;
    Parameters params;
    LassoStore& lassos;
    LassoStore::Snapshot previousMask;
    WinterScene scene;
    PitchPicker picker, gridPicker;
    TextButton pages[3], gridButton;
    int waterPage = 0;
    int lastGridSize = -1;
    TextButton notes;
    int tool = -1, noteCount = -1;
    ComboBox target;
    const std::atomic<int>& resolutionIndex;
    const std::atomic<int>& resolutionScale;
    int displayedScale = 0, displayedResolution = -1;
    ComboBox resolution;
    GainButton compensation;
    std::unique_ptr<State::ButtonAttachment> compensationLink;
    TextButton switchButton {String::charToString(0x21c4)};
    ComboBox menus[noteC-mode];
    CharacterArrow previousCharacter {-1}, nextCharacter {1};
    std::unique_ptr<ParameterAttachment> characterLink;
    std::unique_ptr<Dial> dials[count];
    std::unique_ptr<State::ComboBoxAttachment> menuLinks[noteC-mode];
    std::unique_ptr<State::SliderAttachment> links[count];
    Rectangle<float> previous;
    int axis = 0, previousMode = -1, styleIndex = 0, profileIndex = 0;
    String range, hint;
    TooltipWindow tips {this,550};
};
}
