#pragma once

#include "PluginProcessor.h"
#include "UiZoom.h"
#include "KitView.h"
#include "HardwareLook.h"
#include "KitBuilder.h"
#include "MixerView.h"
#include "DrumView.h"
#include "GroovesView.h"

// One expression bucket (Ghost / Soft / Hard / Accent) for the selected pad.
// Drop audio files on it or press "+ Add".
class BucketBox : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    BucketBox (PercForgeProcessor& p, int bucketIndex);

    void setPad (int newPad) { pad = newPad; refresh(); }
    void refresh();
    std::function<void (const juce::String&)> onMessage;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override              { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void addFiles (const juce::Array<juce::File>& files);

    PercForgeProcessor& proc;
    const int bucket;
    int pad = 0;
    bool dragOver = false;
    juce::StringArray names;
    juce::TextButton addButton { "+ Add" }, clearButton { "Clear" };
    std::unique_ptr<juce::FileChooser> chooser;
};

class PercForgeEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
{
public:
    void setScaleFactor (float s) override { zoom.hostScale (s); }   // the host's display scaling, times our window size
    explicit PercForgeEditor (PercForgeProcessor&);
    ~PercForgeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    int sayLoop = 0;            // konnakol bubbles: passes of the loop, so each stroke is said again
    double lastSayPos = 0.0;
    void timerCallback() override;
    void selectPad (int pad);
    void showMessage (const juce::String& text);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::ToggleButton toggle;           // used instead of the slider for on/off params
        juce::Label label;
        bool isToggle = false;
        std::unique_ptr<SliderAttachment> sliderAttachment;
        std::unique_ptr<ButtonAttachment> buttonAttachment;
    };

    struct GlobalKnob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    PercForgeProcessor& proc;
    HardwareLook lnf;   // MasterForge's metal knobs, LCD values and LED buttons

    DrumKitView kitView;   // the 16 pads, drawn as a drum kit
    std::array<int, perc::kNumPads> lastHits {};
    int selectedPad = 0;

    std::array<Knob, perc::kNumSpecs> knobs;
    std::array<GlobalKnob, 8> globals;

    juce::ComboBox kitBox, soundBox;
    juce::Label padTitle, statusLabel;
    juce::TextButton kitPrev { "<" }, kitNext { ">" }, soundPrev { "<" }, soundNext { ">" };
    // My sounds: the whole plugin (kit, every pad, mixer, room) saved as a file and loaded back
    juce::TextButton mySounds { "My sounds" };
    std::unique_ptr<juce::AlertWindow> nameWindow;
    static juce::File soundsFolder();
    juce::String kitLookKey() const;
    void showSoundsMenu();
    void saveSoundAs (const juce::String& name);
    void loadSound (const juce::File& f);
    int browseSound = -1;
    void stepSound (int delta);
    juce::TextButton playButton { "Play" }, mutateButton { "Mutate" }, randomButton { "Random" },
                     copyButton { "Copy" }, pasteButton { "Paste" }, learnButton { "Learn" },
                     importButton { "Import multi-hit take..." };
    std::unique_ptr<juce::FileChooser> takeChooser;

    // pages on the right: the selected pad's sound, the kit builder (real drums), the bus mixer
    enum Page { pageSound, pageBuilder, pageMixer, pageDrum, pageGrooves };
    static constexpr int kNumPages = 5;
    std::array<juce::TextButton, kNumPages> pageButtons { juce::TextButton ("Sound design"), juce::TextButton ("Build kit"),
                                                          juce::TextButton ("Mixer"), juce::TextButton ("Drum"),
                                                          juce::TextButton ("Grooves") };
    int page = pageSound;
    void setPage (int newPage);
    bool wasLearning = false;
    KitBuilderView builder;
    MixerView mixer;
    DrumView drumView;
    GroovesView grooves;
    juce::Rectangle<int> pageRect;
    realkits::Stage shownKitStage = realkits::Stage::idle;
    int shownKitPercent = -1;
    bool wasBusy = false;
    float shownPadGr = 0.0f, shownGlueGr = 0.0f;
    void drawMeter (juce::Graphics& g, juce::Rectangle<int> panel, float reductionDb);
    std::array<std::unique_ptr<BucketBox>, perc::kNumBuckets> buckets;
    int messageTicks = 0;

    std::array<juce::Rectangle<int>, perc::kNumGroups> groupRects;
    juce::Rectangle<int> padsRect, spaceRect, bucketsRect, toolbarRect, statusRect;

    // artwork from PercForge/art (built in), drawn once per size with the panels' smoked glass
    juce::Image painting, backdrop;
    void renderBackdrop();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PercForgeEditor)
    forge::UiZoom zoom { *this, "PercForge" };   // last: it scales the editor once everything exists
};
