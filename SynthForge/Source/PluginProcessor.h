#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "SynthEngine.h"
#include "Packs.h"
#include "Progressions.h"

// Host parameters (never rename or remove these ids; append new ones at the end):
//   model           which instrument model plays (choice; saved as its number, models are append-only)
//   m1 .. m6        the model's six knobs, 0..1; their names follow the model ("Hardness", "Drawbar Low"...)
//   attack, release, space, volume
class SynthForgeProcessor : public juce::AudioProcessor
{
public:
    SynthForgeProcessor();
    ~SynthForgeProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SynthForge"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    // Programs = the sounds of every pack, in order
    int getNumPrograms() override { return (int) synth::allSounds().size(); }
    int getCurrentProgram() override { return currentSound; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (std::atomic<int>& modelForNames);
    static juce::String knobId (int k) { return "m" + juce::String (k + 1); }

    int getModel() const { return modelForNames.load(); }
    juce::String getSoundName() const { return apvts.state.getProperty ("soundName", "Grand Piano").toString(); }
    bool isEdited() const { return edited.load(); }   // a knob moved since the sound was loaded

    juce::MidiKeyboardState keyboardState;   // the editor's on-screen keyboard

    // ---- Your Samples: a folder of audio files (or one file), read in the background; the path is saved with the
    // project (the audio itself is not: it stays where it is on disk)
    void loadSamples (const juce::File& folderOrFile);
    void clearSamples();
    juce::String getSamplesText() const;   // what the screen shows: name and how many samples, or loading / a problem
    bool hasSamples() const { return engine.samples.load() != nullptr; }

    // ---- chord progressions (Progressions.h): the CHORDS panel plays one on the current sound, in a loop
    void playProgression (std::shared_ptr<synth::prog::Sequence> seq)   // message thread
    {
        progKeep.push_back (seq);
        // keep the last few (the audio thread may not have picked up the newest yet) and what it plays now
        const auto* now = progPlayer.nowPlaying();
        while (progKeep.size() > 4)
        {
            auto it = std::find_if (progKeep.begin(), progKeep.end() - 3, [now] (const auto& q) { return q.get() != now; });
            if (it == progKeep.end() - 3) break;
            progKeep.erase (it);
        }
        progPlayer.play (seq.get());
    }
    void stopProgression() { progPlayer.stop(); }
    std::shared_ptr<synth::prog::Sequence> playingProgression() const
    {
        for (const auto& q : progKeep)
            if (q.get() == progPlayer.nowPlaying()) return q;
        return {};
    }
    double progressionPosition() const { return progPlayer.position(); }
    double hostBpm() const { return bpm.load(); }   // 0 until the host tells it

private:
    synth::prog::ProgressionPlayer progPlayer;
    std::vector<std::shared_ptr<synth::prog::Sequence>> progKeep;   // message thread
    std::array<synth::prog::ProgressionPlayer::Hit, 256> progHits {};
    std::atomic<double> bpm { 0.0 };

    std::atomic<int> modelForNames { 0 };   // read by the knob parameters' getName(); declared before apvts on purpose
    std::atomic<bool> edited { false };

public:
    juce::AudioProcessorValueTreeState apvts;

private:
    void syncEngine();
    void handleMidi (const juce::MidiMessage&);
    synth::Engine engine;
    std::atomic<float>* modelRaw = nullptr;
    std::atomic<float>* knobRaw[synth::kNumKnobs] {};
    std::atomic<float>* attackRaw = nullptr;
    std::atomic<float>* releaseRaw = nullptr;
    std::atomic<float>* spaceRaw = nullptr;
    std::atomic<float>* volumeRaw = nullptr;
    std::atomic<float>* duckRaw = nullptr;
    float duckEnv = 0.0f;   // audio thread: the kick's level on the side input
    static BusesProperties makeBuses();
    std::atomic<float> trimDb { 0.0f };
    juce::AudioBuffer<float> scratch;

    // every set loaded in this session stays alive until the plugin closes or a minute after it was replaced,
    // so notes still sounding from an older set never read freed memory
    struct Loaded { std::shared_ptr<synth::SampleSet> set; double replacedAt = 0.0; };
    std::vector<Loaded> sampleSets;
    juce::CriticalSection samplesLock;   // sampleSets, samplesPath, samplesStatus (never the audio thread)
    juce::String samplesPath, samplesStatus;
    juce::ThreadPool loader { 1 };
    void installSamples (std::shared_ptr<synth::SampleSet>, const juce::String& path, const juce::String& status);
    int currentSound = 0;
    std::atomic<bool> loadingSound { false };

    struct EditWatcher : juce::AudioProcessorValueTreeState::Listener
    {
        SynthForgeProcessor& owner;
        explicit EditWatcher (SynthForgeProcessor& o) : owner (o) {}
        void parameterChanged (const juce::String&, float) override;
    } editWatcher { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthForgeProcessor)
};
