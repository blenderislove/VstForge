#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PedalEngine.h"
#include "Snapshots.h"
#include <map>

// Runs the plugin loaded into an FX Loop pedal. The audio thread only ever *tries* the lock, so loading a
// plugin on the UI thread can never make the audio stall: during the swap the loop simply passes the signal.
class HostedLoop : public pedal::LoopHost
{
public:
    bool processLoop (float* L, float* R, int n) override;
    int loopLatency() override { return latency.load(); }
    void prepare (double sampleRate, int blockSize, bool reprepare = true);

    juce::SpinLock lock;
    // Reading or writing the plugin's settings, and swapping the instance. Separate from 'lock' so the host saving
    // the project doesn't silence the loop, and so two threads never ask one plugin for its settings at once.
    juce::CriticalSection stateLock;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::atomic<int> latency { 0 };
    double sr = 48000.0;
    int block = 512;
    // message thread
    juce::PluginDescription desc;
    juce::String presetName;
    juce::String model, ir;    // what the plugin has loaded (amp model, cabinet IR; several joined by " / "), "" = none found
    juce::String plugPreset;   // the plugin's own preset name, when its state says (TONE3000)
    std::atomic<bool> loaded { false };
private:
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
};

// Window showing the hosted plugin's own interface
class LoopWindow : public juce::DocumentWindow
{
public:
    LoopWindow (const juce::String& title, juce::AudioProcessorEditor* editor)
        : juce::DocumentWindow (title, juce::Colours::black, juce::DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override { setVisible (false); }
};

// A generic control of a pedal slot. What it means depends on the pedal in the slot, so its name ("P3 Delay
// Time"), its text ("380 ms") and its default follow the slot's pedal type. The value is normalised 0..1;
// the engine maps it to the real range (pedal::fromNorm, with the same skew the old per-pedal knobs had).
class SlotParam : public juce::RangedAudioParameter
{
public:
    SlotParam (int slot, int knob, const std::atomic<int>& type);   // knob -1 = the on switch
    float getValue() const override { return value.load(); }
    void setValue (float v) override { value.store (juce::jlimit (0.0f, 1.0f, v)); }
    float getDefaultValue() const override;
    juce::String getName (int maximumStringLength) const override;
    juce::String getLabel() const override { return {}; }
    juce::String getText (float normalisedValue, int) const override;
    float getValueForText (const juce::String& text) const override;
    bool isBoolean() const override { return knob < 0; }
    int getNumSteps() const override { return knob < 0 ? 2 : juce::AudioProcessor::getDefaultNumParameterSteps(); }
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }
    int spec() const;   // index into pedal::kParams for the current type, -1 = unused knob
    const int slot, knob;
private:
    const std::atomic<int>& type;
    std::atomic<float> value { 0.0f };
    juce::NormalisableRange<float> range { 0.0f, 1.0f };
};

class PedalForgeProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
    // declared first: the parameters (built in apvts's initialiser) refer to it
    std::array<std::atomic<int>, pedal::kMaxSlots> slotTypes {};
public:
    PedalForgeProcessor();
    ~PedalForgeProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PedalForge"; }
    bool acceptsMidi() const override  { return true; }   // footswitches select snapshots
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }

    int getNumPrograms() override { return pedal::kNumPresets; }
    int getCurrentProgram() override { return currentPreset; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // ---- the board (message thread)
    using Types = pedal::Engine::Types;
    board::Chain getBoard() const { return engine.getBoard(); }
    int slotType (int slot) const { return juce::isPositiveAndBelow (slot, pedal::kMaxSlots) ? slotTypes[(size_t) slot].load() : -1; }
    int addPedal (int type, const board::ChainPath& path, int index);   // the new slot, or -1 if the board is full
    int duplicatePedal (int slot);                                       // a copy right after it, same settings
    void removePedal (int slot);
    int addSplit (const board::ChainPath& path, int index);             // an empty split (two dry paths)
    void removeSplit (int split);                                        // its pedals stay, in line
    void wrapInSplit (int slot, int side);                               // puts the pedal on path A/B of a new split
    bool moveNode (const board::ChainPath& fromPath, int fromIndex, const board::ChainPath& toPath, int toIndex);
    bool setChain (const board::Chain& c);   // a rearranged board (same pedals); new splits start at their defaults
    int boardVersion() const { return version.load(); }                  // changes whenever the board does

    // ---- parameters of the pedals and splits
    static juce::String slotParamId (int slot, int knob) { return "s" + juce::String (slot + 1) + (knob < 0 ? "on" : "k" + juce::String (knob + 1)); }
    static juce::String splitParamId (int split, int k) { return "j" + juce::String (split + 1) + "_" + pedal::kParams[pedal::kSplitFirst + k].id; }
    // the id of the APVTS parameter behind pedal-table parameter p of a slot ("" if the slot's pedal doesn't have it)
    juce::String paramIdFor (int slot, int p) const;
    juce::String paramIdForSplit (int split, int p) const { return splitParamId (split, p - pedal::kSplitFirst); }
    // every value of a slot (or a split) in the table layout, for displays and the dimmed-controls rules
    void slotValues (int slot, float* out) const;
    void splitValues (int split, float* out) const;

    // live stereo-ness (0 = mono) of the signal leaving each pedal / entering the board / at splits & merges
    float stereoOut (int slot) const   { return engine.stereoOut[slot].load(); }
    float cpuLoad (int slot) const     { return engine.cpuLoad[slot].load(); }   // 0.01 = 1 % of a core
    float stereoIn() const             { return engine.stereoIn.load(); }
    float stereoPathA (int split) const { return engine.stereoA[split].load(); }
    float stereoPathB (int split) const { return engine.stereoB[split].load(); }
    float stereoMerge (int split) const { return engine.stereoMerge[split].load(); }
    bool isStereoBus() const { return getTotalNumOutputChannels() > 1; }

    // ---- harmonizer key learning + displays (message thread)
    void startLearn (int slot) { learnSlot = slot; engine.startLearn(); }
    void stopLearn()  { engine.stopLearn(); }
    bool isLearning() const { return engine.learnState.load() == 1; }
    int learningSlot() const { return learnSlot; }
    float learnProgress() const { return engine.learnProgress.load(); }
    juce::String pollLearn();                       // applies a finished result to Key/Scale; returns a status message
    int learnHearing() const { return engine.learnNote.load(); }
    int detectedNote (int slot) const;
    int harmonySemis (int slot, int voice) const;
    float peakL() const { return engine.peakL.load(); }
    float peakR() const { return engine.peakR.load(); }

    // ---- FX loops (message thread), one hosted plugin per FX Loop pedal
    juce::Array<juce::File> findLoopPlugins() const;         // VST3 plugins in the usual folders
    juce::String loadLoopPlugin (int slot, const juce::File& vst3, const juce::MemoryBlock* state = nullptr);   // returns error text
    juce::String loadLoopPlugin (int slot, const juce::PluginDescription& desc, const juce::MemoryBlock* state = nullptr);
    void unloadLoopPlugin (int slot);
    void showLoopWindow (int slot);
    bool loopWindowShowing (int slot) const { return loopWindows[(size_t) slot] != nullptr && loopWindows[(size_t) slot]->isVisible(); }
    bool hasLoopPlugin (int slot) const { return loops[(size_t) slot].loaded.load(); }
    juce::String getLoopPluginName (int slot) const { return loops[(size_t) slot].desc.name; }
    int getLoopLatency (int slot) const { return loops[(size_t) slot].latency.load(); }
    juce::StringArray getLoopPrograms (int slot) const;
    void setLoopProgram (int slot, int index);
    juce::StringArray getLoopSnapshots (int slot) const;
    juce::String saveLoopSnapshot (int slot, const juce::String& name);   // returns error text
    juce::String loadLoopSnapshot (int slot, const juce::String& name);
    void deleteLoopSnapshot (int slot, const juce::String& name);
    juce::File loopPresetFolder (int slot) const;
    juce::String getLoopPresetName (int slot) const { return loops[(size_t) slot].presetName; }
    // What the loop's plugin has loaded, for the pedal's display: the model / IR file names its state mentions
    // (NAM-style amp plugins such as TONE3000 store them), else the preset or program name.
    juce::String getLoopModel (int slot) const { return loops[(size_t) slot].model; }
    juce::String getLoopIr (int slot) const { return loops[(size_t) slot].ir; }
    juce::String getLoopPluginPreset (int slot) const { return loops[(size_t) slot].plugPreset; }
    bool refreshLoopContents (int slot);   // true when what it shows changed

    // ---- tuner (message thread). The "tuner" parameter switches it on (and mutes, if set to); while the tuner
    // view is open the engine records a decimated copy of the input for the analysis.
    bool tunerOn() const { return tunerParam->load() > 0.5f; }
    void setTunerOn (bool on);
    void setTunerListening (bool on) { tunerWants = on; updateListening(); }
    void setChordListening (bool on) { chordWants = on; updateListening(); }    // the chord name reads the same feed
    void setPlayerListening (bool on) { playerWants = on; updateListening(); }  // so does the PLAYER screen
    // the input copy written since pos (the PLAYER screen reads it as it comes)
    int tunerReadNew (uint32_t& pos, float* out, int max) const { return engine.tunerFeed.readNew (pos, out, max); }
    uint32_t tunerWritten() const { return engine.tunerFeed.written.load(); }
    bool tunerSamples (std::vector<float>& out, int n) const { out.resize ((size_t) n); return engine.tunerFeed.latest (out.data(), n); }
    double tunerRate() const { return engine.tunerFeed.rate; }
    juce::var getTunerSetting (const juce::Identifier& id, const juce::var& def) const { return apvts.state.getProperty (id, def); }
    void setTunerSetting (const juce::Identifier& id, const juce::var& v);

    // ---- snapshots (message thread). 8 footswitches; each remembers how the pedals on this board are set:
    // on/off, every knob, the splits, the output level and the state of each FX Loop's plugin (not the board layout, not which plugin).
    // Selected by click, keys 1-8, MIDI (Program Change 1-8 or a learned CC / note) or the "snapshot" parameter.
    int activeSnapshot() const { return activeSnap; }
    void selectSnapshot (int index);         // keeps the active one's tweaks (if set to), then recalls this one
    void saveSnapshot (int index);           // the current settings into that snapshot
    bool snapshotStored (int index) const;   // false: it becomes a copy of the current sound when you first pick it
    juce::String snapshotName (int index) const;
    void setSnapshotName (int index, const juce::String& name);
    bool remembersTweaks() const;            // on: changes you make go into the active snapshot (Helix style)
    void setRemembersTweaks (bool on);
    bool programChangeSelects() const { return pcSelects.load(); }
    void setProgramChangeSelects (bool on);
    void learnSnapshotMidi (int index) { learnedMidi.store (0); midiLearnTarget.store (index); }   // -1 stops
    int snapshotMidiLearning() const { return midiLearnTarget.load(); }
    void forgetSnapshotMidi (int index);
    juce::String snapshotMidiText (int index) const;   // "CC 64", "Note C3" or ""

    juce::AudioProcessorValueTreeState apvts;

private:
    bool tunerWants = false, chordWants = false, playerWants = false;   // message thread
    void updateListening() { engine.tunerListen.store (tunerWants || chordWants || playerWants); }
    juce::ValueTree snapshotsTree();     // created on first use (old sessions have none)
    juce::ValueTree snapshotsTree() const { return apvts.state.getChildWithName ("SNAPSHOTS"); }
    void storeSnapshot (int index);
    void recallSnapshot (int index);
    void snapshotsAdopt (int slot, int split);   // a new pedal / split: same settings in every stored snapshot
    void snapshotsCopySlot (int from, int to);   // a duplicated pedal: the same settings per snapshot as the original
    void snapshotsClear();                       // a preset built a new board
    void loadSnapshotSettings();                 // after a state load
    void setMidiCode (int index, int code);
    void timerCallback() override;               // MIDI and parameter changes arrive here from the audio thread


    void handleAsyncUpdate() override;    // reports latency changes to the host on the message thread
    void afterLoopStateChange (int slot);
    void applyBoard (board::Chain chain, const Types& types);   // engine + saved state + host parameter names
    void setParam (const juce::String& id, float realOrNorm, bool normalised);
    void resetSlot (int slot, int type, bool on);               // the slot's knobs to the type's defaults
    void copySlot (int from, int to);
    void migrateOldSession (const juce::ValueTree& oldTree);
    void defaultBoard();

    std::array<HostedLoop, pedal::kMaxSlots> loops;
    std::array<std::unique_ptr<LoopWindow>, pedal::kMaxSlots> loopWindows;
    juce::AudioPluginFormatManager pluginFormats;
    std::atomic<int> reportedLatency { 0 };
    std::atomic<int> loopLoadGen { 0 };   // the latest state the FX loops should load (setStateInformation)
    JUCE_DECLARE_WEAK_REFERENCEABLE (PedalForgeProcessor)

    pedal::Engine engine;
    std::array<SlotParam*, pedal::kMaxSlots * (1 + pedal::kSlotKnobs)> slotParams {};
    std::array<std::atomic<float>*, pedal::kMaxSplits * pedal::kSplitParams> splitRaw {};
    std::array<std::atomic<float>*, pedal::kNumParams> globalRaw {};   // global parameters (module -1), else nullptr
    std::atomic<float>* tunerParam = nullptr;
    std::atomic<bool> tunerMutes { true };   // the tuner silences the output while it's on (a setting)
    juce::AudioBuffer<float> monoScratch;
    int currentPreset = 0;
    int learnSlot = -1;
    std::atomic<int> version { 0 };

    juce::AudioParameterChoice* snapParam = nullptr;
    int activeSnap = 0, lastSnapParam = 0;
    std::atomic<int> pendingSnap { -1 }, midiLearnTarget { -1 }, learnedMidi { 0 };
    std::atomic<bool> pcSelects { true };
    snap::MidiMap midiMap;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalForgeProcessor)
};
