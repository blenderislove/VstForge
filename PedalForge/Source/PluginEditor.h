#pragma once

#include <set>

#include "PluginProcessor.h"
#include "UiZoom.h"
#include "PedalGraphics.h"
#include "BoardLayout.h"
#include "PolyTuner.h"
#include "Chords.h"
#include "GuitarEar.h"
#include "Guitarist.h"
#include "Skins.h"
#include "PedalFace.h"

class PedalForgeEditor;

// One stomp box on the board: click to select, footswitch toggles it, drag to move it, right-click for more.
class PedalTile : public juce::Component, public juce::SettableTooltipClient
{
public:
    PedalTile (PedalForgeEditor& owner, PedalForgeProcessor& proc, int slot, int type);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    juce::Rectangle<int> cpuArea() const;   // where the CPU reading sits
    const int slot, type;
    bool selected = false;
    bool dragging = false;

private:
    face::Face currentFace() const;            // in this component's coordinates
    int controlAt (const face::Face&, juce::Point<float> p) const;   // index into face.controls, -1: none
    juce::RangedAudioParameter* paramOf (int param) const;
    void paintCpu (juce::Graphics&);

    PedalForgeEditor& owner;
    PedalForgeProcessor& proc;
    int turning = -1;            // param being turned on the pedal (-1: none)
    float turnStart = 0;         // its normalised value when the drag began
    juce::Image faceCache;       // the skin picture scaled to this pedal's picture window
    int faceGen = -1;
    gfx::Footswitch footswitch;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

// The split or the merge junction of a split (click to edit its settings, drag the split to move it with its paths)
class SplitBlock : public juce::Component, public juce::SettableTooltipClient
{
public:
    SplitBlock (PedalForgeEditor& o, PedalForgeProcessor& p, int splitId, bool merge);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    const int split;
    const bool isMerge;
    bool selected = false, dragging = false;
    float yA = 0, yB = 0;     // cable heights in local coordinates
private:
    PedalForgeEditor& owner;
    PedalForgeProcessor& proc;
};

// The board itself (inside a scrolling viewport): cables, labels and the drop marker; tiles are its children.
class BoardView : public juce::Component
{
public:
    explicit BoardView (PedalForgeEditor& o) : owner (o) {}
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    PedalForgeEditor& owner;
};

// The pedal library: every pedal type by category, plus the split. Click to add, or drag onto the board.
class LibraryPanel : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LibraryPanel (PedalForgeEditor& o);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    static constexpr int kSplitItem = -2;
private:
    struct Row { int kind; juce::Rectangle<int> area; const char* heading; };   // kind: a pedal type, kSplitItem, or -1 = heading
    std::vector<Row> rows() const;
    int itemAt (juce::Point<int>) const;
    PedalForgeEditor& owner;
    int hover = -100, pressed = -100;
    bool dragging = false;
};

// The snapshot footswitches (8 in a row): click to recall, right-click to rename / save / learn MIDI
class SnapshotBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SnapshotBar (PedalForgeProcessor& p);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    juce::Rectangle<int> buttonArea (int i) const;
    int buttonAt (juce::Point<int>) const;
    void menu (int i);
    void rename (int i);
    PedalForgeProcessor& proc;
    int hover = -1;
    std::unique_ptr<juce::AlertWindow> renameDialog;
};

// Strum tuner screen (Polytune style), shown over the board while the tuner is on.
// The chord being played, named in the header ("Am7", "C/G"). Click: a panel with the chord on the neck (in the
// tuner's tuning) and the options (on / off, prefer power chords; user settings, like the skin).
class ChordView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit ChordView (PedalForgeProcessor& p);
    ~ChordView() override;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void visibilityChanged() override { update(); }

    // what the panel (a click on the box) shows and changes
    juce::String chordName() const { return shown; }
    const std::vector<int>& chordNotes() const { return shownNotes; }   // MIDI notes, lowest first
    std::vector<int> tuning() const;
    juce::String tuningName() const;
    bool isOn() const { return on; }
    bool prefersPowerChords() const { return power; }
    bool isFresh() const { return juce::Time::getMillisecondCounterHiRes() * 0.001 - lastHeard < 2.5; }
    void setOn (bool v);
    void setPowerChords (bool v);
private:
    void timerCallback() override;
    void update();
    PedalForgeProcessor& proc;
    chords::Detector detector;
    std::vector<float> samples;
    bool on = true, power = false;
    juce::String shown, candidate;   // shown changes after the same name twice in a row
    std::vector<int> shownNotes, candidateNotes;
    double lastHeard = -100.0;
};

// The PLAYER screen: a guitarist who plays along with the input (strums, chord shapes, solos) and feels it, like
// PercForge's drummer. Over the board, like the tuner. Its own Timer reads the tuner feed as it comes (GuitarEar.h).
class PlayerView : public juce::Component, private juce::Timer
{
public:
    explicit PlayerView (PedalForgeProcessor& p);
    ~PlayerView() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    std::function<void()> onClose;
private:
    void timerCallback() override;
    void heard (const guitar::Heard& h, double now);
    void render();
    bool coveredBySibling() const;
    juce::Rectangle<int> viewArea() const;   // the 3D view; the pressed-strings strip is under it
    static double now() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }
    PedalForgeProcessor& proc;
    perc3d::Guitarist player;
    guitar::Ear ear;
    std::vector<float> fresh;
    uint32_t readPos = 0;
    double rate = 0.0;
    juce::Image frame;
    bool dirty = true, handCam = false, soloMode = false, lastDown = false;
    perc3d::V3 handTarget {};
    fingering::Fingering shape;
    int base = 5, noteString = 2, lastNote = -1;
    double lastChordT = -100.0, lastStrokeT = -100.0;
    juce::String chordName;
    juce::String technique;   // what the last notes did: bend, vibrato, hammer-on, pull-off, slide, palm mute
    double techniqueT = -100.0, lastLegatoT = -100.0;
    std::vector<std::uint32_t> pixels;
    juce::TextButton wideButton { "Player" }, handButton { "Hand" }, closeButton { "Done" };
    fingering::Tuning tuning;   // the tuner's (shapes are fingered in it)
    fingering::Fingering pressed;   // what the strip under the view shows
    double pressedT = -100.0;
    perc3d::FpsMeter fps;   // frames drawn, shown in the view's corner
    bool preferPower = false;
    float viewYaw = 0.0f, viewPitch = 0.0f, viewZoom = 1.0f;   // the mouse's turn / zoom / move on top of each view
    juce::Point<float> viewPan, dragLast;
    bool dragPan = false;
};

class TunerView : public juce::Component, private juce::Timer
{
public:
    explicit TunerView (PedalForgeProcessor& p);
    ~TunerView() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void()> onClose;
private:
    void timerCallback() override;
    void refreshTuning();
    std::vector<int> currentNotes() const;
    PedalForgeProcessor& proc;
    tuner::Analyzer analyzer;
    tuner::Reading reading, shown;
    chords::Detector chordDetector;
    juce::String chordName;   // the chord of the strum, under the string bars' heading
    std::vector<float> samples;
    int holdTicks = 0;
    juce::ComboBox tuningBox, modeBox;
    juce::Slider refSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ToggleButton muteButton { "Mute while tuning" };
    juce::TextButton closeButton { "Done" };
    juce::Label refLabel;
    std::vector<juce::Rectangle<int>> stringAreas;
};

class PedalForgeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    void setScaleFactor (float s) override { zoom.hostScale (s); }   // the host's display scaling, times our window size
    explicit PedalForgeEditor (PedalForgeProcessor&);
    ~PedalForgeEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // ---- called by the tiles, split blocks, board and library
    void selectSlot (int slot);
    void selectSplit (int split);
    void selectNothing();
    void pedalMenu (int slot);
    void openLoop (int slot);     // an FX Loop pedal clicked: its plugin's window, or the plugin list when empty
    void splitMenu (int split);
    void dragNode (int slot, int split, juce::Point<int> screenPos);   // moving a pedal (slot) or a split
    void dropNode();
    void dragNew (int kind, juce::Point<int> screenPos);               // from the library: a pedal type or a split
    void dropNew (int kind);
    void addFromLibrary (int kind);                                    // click: after the selected pedal, or at the end
    bool isStereo (int source) const;                                  // a slot, or a board::Source point
    const board::Layout& boardLayout() const { return layout; }
    const board::Drop& currentDrop() const { return drop; }
    bool isDragging() const { return dragSlot >= 0 || dragSplit >= 0 || dragKind != kNoKind; }
    PedalForgeProcessor& processor() { return proc; }
    const skins::Skin& skin() const { return currentSkin; }
    void setSkin (const juce::String& name);   // "" = plain pedals; remembered for the next sessions
    static constexpr int kNoKind = -100;

private:
    void timerCallback() override;
    void rebuildBoard();          // tiles and split blocks for the current board
    void layoutBoard();
    void buildControls();
    void updateStereo();
    void updateActiveControls();
    void setDragPosition (juce::Point<int> screenPos);

    PedalForgeProcessor& proc;
    gfx::PedalLook lnf;

    juce::Viewport viewport;
    BoardView boardView { *this };
    LibraryPanel library { *this };
    TunerView tunerView { proc };
    PlayerView playerView { proc };
    ChordView chordView { proc };
    SnapshotBar snapshotBar { proc };
    std::map<int, std::unique_ptr<PedalTile>> tiles;                   // by slot
    int loopPollTicks = 0;
    std::set<int> loopWindowsSeen;     // FX Loop slots whose plugin window was open at the last look
    std::map<int, juce::String> loopShown;   // what each FX Loop pedal's display shows (model|IR)
    std::map<int, std::pair<std::unique_ptr<SplitBlock>, std::unique_ptr<SplitBlock>>> splitBlocks;   // by split
    board::Layout layout;
    int shownVersion = -1;
    int selSlot = -1, selSplit = -1;
    int dragSlot = -1, dragSplit = -1, dragKind = kNoKind;
    juce::Point<int> dragPos;     // in board coordinates
    board::Drop drop;
    std::array<bool, pedal::kMaxSlots> stereo {};
    std::array<std::array<bool, 3>, pedal::kMaxSplits> stereoSplit {};
    bool stereoInput = false;
    juce::Rectangle<int> boardArea, libraryArea, panelArea, snapshotArea;

    // controls for the selected pedal or split (rebuilt on selection)
    std::vector<std::unique_ptr<juce::Component>> controls;
    std::vector<std::unique_ptr<juce::Label>> controlLabels;
    std::vector<int> controlParam;
    juce::TooltipWindow tooltips { this, 500 };
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAtt;

    juce::Label pedalTitle, pedalHint;
    juce::TextButton moveLeft { "<" }, moveRight { ">" }, duplicateButton { "Duplicate" }, removeButton { "Remove" };

    juce::ComboBox presetBox;
    juce::TextButton presetPrev { "<" }, presetNext { ">" };
    juce::Label presetHint;
    juce::TextButton tunerButton { "TUNER" };
    juce::TextButton playerButton { "PLAYER" };
    juce::TextButton skinButton { "SKIN" };
    juce::ToggleButton cpuButton { "Show CPU use" };
    int cpuTicks = 0;
public:
    bool showCpu = false;   // a CPU reading on each pedal (a user setting, like the window size)
private:
    skins::Skin currentSkin;
    void skinMenu();
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> tunerAtt;
    juce::Slider inGain { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Slider outGain { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label inLabel, outLabel;
    juce::ToggleButton trails { "Trails" };
    juce::Slider widthK { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Slider balanceK { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label widthLabel, balanceLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> widthAtt, balanceAtt, inAtt, outAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> trailsAtt;
    juce::Rectangle<int> meterArea;
    float meterL = 0, meterR = 0;

    // FX loop extras (for the selected FX Loop pedal)
    juce::ComboBox loopPicker;
    juce::TextButton loopOpen { "Open plugin" };
    juce::Label loopStatus;
    juce::Array<juce::File> loopFiles;
    std::unique_ptr<juce::FileChooser> loopChooser;
    juce::String loopMessage;
    void refreshLoopPicker();
    void loopPicked();
    juce::ComboBox loopPresetBox;
    juce::StringArray loopPrograms, loopSnapshots;
    std::unique_ptr<juce::AlertWindow> saveDialog;
    void refreshLoopPresets();
    void loopPresetPicked();

    // harmonizer extras
    juce::TextButton learnButton { "Learn key" };
    juce::Label harmStatus;
    juce::String learnMessage;
    int learnMessageTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalForgeEditor)
    forge::UiZoom zoom { *this, "PedalForge" };   // last: it scales the editor once everything exists
};
