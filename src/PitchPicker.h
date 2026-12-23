#pragma once
#include "Parameters.h"

namespace tele
{
// Editor-owned popup so closing a host window also detaches every key.
class PitchPicker final : public juce::Component
{
public:
    explicit PitchPicker(State& state, int first = noteC) : grid(first == gridC)
    {
        setWantsKeyboardFocus(true);
        int white = 0;
        for (int pass : {0,1})
            for (int i = 0; i < 12; ++i)
            {
                const auto& d = controls[first+i];
                const auto name = juce::String(d.name).fromFirstOccurrenceOf(" ",false,false);
                const bool black = name.containsChar('#');
                if (black != bool(pass)) continue;
                auto& key = keys[i];
                key.setButtonText(name);
                key.setTitle(d.name);
                key.setClickingTogglesState(true);
                key.setColour(juce::TextButton::buttonColourId,juce::Colour(black ? 0xff101e34 : 0xffdce9ff));
                key.setColour(juce::TextButton::textColourOffId,juce::Colour(black ? 0xffdce9ff : 0xff101e34));
                key.setColour(juce::TextButton::buttonOnColourId,juce::Colour(black ? 0xffc88237 : 0xffffd093));
                key.setColour(juce::TextButton::textColourOnId,juce::Colour(0xff0a1324));
                panel.addAndMakeVisible(key);
                if (black)
                    key.setBounds(12+44*((i+1)*7/12)-15,34,30,58);
                else
                    key.setBounds(12+44*white++,34,44,106);
                links[i] = std::make_unique<State::ButtonAttachment>(state,d.id,key);
            }
        for (auto* b : {&all,&none,&done}) panel.addAndMakeVisible(b);
        all.setBounds(12,150,62,26);
        none.setBounds(80,150,62,26);
        done.setBounds(248,150,72,26);
        all.onClick = [this] { select(true); };
        none.onClick = [this] { select(false); };
        done.onClick = [this] { setVisible(false); };
        addAndMakeVisible(panel);
    }
    void resized() override { panel.setBounds((getWidth()-332)/2,(getHeight()-188)/2,332,188); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black.withAlpha(.32f));
        const auto r = panel.getBounds();
        g.setColour(juce::Colour(0xff132139));
        g.fillRoundedRectangle(r.toFloat(),8);
        g.setColour(juce::Colour(0xffffd093));
        g.drawRoundedRectangle(r.toFloat(),8,1);
        g.drawText(grid ? "Diffraction grid   /   All octaves" : "Pitch classes   /   All octaves   /   A4 = 440 Hz",r.withHeight(34),juce::Justification::centred);
    }
    void mouseDown(const juce::MouseEvent&) override { setVisible(false); }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        setVisible(false);
        return true;
    }
private:
    void select(bool on)
    {
        for (auto& key : keys) key.setToggleState(on,juce::sendNotificationSync);
    }
    const bool grid;
    juce::Component panel;
    struct PianoKey final : juce::TextButton
    {
        void paintButton(juce::Graphics& g, bool hover, bool down) override
        {
            const bool on = getToggleState();
            auto fill = findColour(on ? buttonOnColourId : buttonColourId);
            if (hover || down) fill = fill.brighter(.16f);
            auto area = getLocalBounds().toFloat().reduced(1);
            g.setColour(fill);
            g.fillRoundedRectangle(area,4);
            g.setColour(findColour(on ? textColourOnId : textColourOffId));
            if (hasKeyboardFocus(false)) g.drawRoundedRectangle(area.reduced(2),3,2);
            g.drawText(getButtonText(),getLocalBounds().removeFromBottom(30),juce::Justification::centred);
        }
    };
    PianoKey keys[12];
    juce::TextButton all {"All"}, none {"None"}, done {"Done"};
    std::unique_ptr<State::ButtonAttachment> links[12];
};
}
