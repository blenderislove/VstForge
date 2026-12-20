#pragma once

#include "PluginProcessor.h"
#include "UiZoom.h"
#include "HardwareLook.h"
#include "ChordsPanel.h"

// The sound library: packs > instruments > sounds, as LED push buttons (the lit one is playing).
// Sits in a scrolling viewport on the LIBRARY plate; transparent so the plate shows through.
class SoundLibrary : public juce::Component
{
public:
    explicit SoundLibrary (SynthForgeProcessor&);
    void refresh();   // light the current sound's LED
    void paint (juce::Graphics&) override;
    void resized() override;
    int preferredHeight() const { return height; }

private:
    struct Header { juce::String text; bool pack; int y; juce::Colour colour; };
    SynthForgeProcessor& proc;
    juce::OwnedArray<juce::TextButton> buttons;
    juce::Array<int> buttonSound;
    juce::Array<Header> headers;
    int height = 0;
};

// Hardware look shared with VoxChain and MasterForge: smoked plates with screws and enamel badges over the
// artwork (first picture in SynthForge/art/, or a night sky), metal knobs with LED scales, LCD windows.
class SynthForgeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    void setScaleFactor (float s) override { zoom.hostScale (s); }   // the host's display scaling, times our window size
    explicit SynthForgeEditor (SynthForgeProcessor&);
    ~SynthForgeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void step (int delta);
    void renderBackdrop();
    void applyModelColour (int model);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    SynthForgeProcessor& proc;
    HardwareLook look;
    juce::Image painting;   // optional artwork (built in from SynthForge/art/ when present)
    juce::Image backdrop;   // painting or sky + plates + screws + badges, redrawn on resize / instrument change

    SoundLibrary library;
    juce::Viewport libraryView;
    juce::TextButton prevButton { "<" }, nextButton { ">" };
    juce::TextButton chordsButton { "CHORDS" };   // shows the chord progressions over the knob plates
    ChordsPanel chordsPanel { proc };
    std::array<Knob, synth::kNumKnobs> modelKnobs;
    std::array<Knob, 5> sharedKnobs;   // attack, release, space, volume, duck
    juce::MidiKeyboardComponent keyboard;
    // Your Samples: load a folder of your recordings (shown on the instrument plate only for that instrument)
    juce::TextButton samplesButton { "Load samples..." };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shownSamples;
    juce::Rectangle<int> samplesTextArea;
    void showSamplesMenu();

    int shownModel = -1, shownSound = -1;
    bool shownEdited = false;
    juce::Rectangle<int> libraryPlate, displayPlate, lcdArea, modelPlate, sharedPlate, keysPlate;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthForgeEditor)
    forge::UiZoom zoom { *this, "SynthForge" };   // last: it scales the editor once everything exists
};
