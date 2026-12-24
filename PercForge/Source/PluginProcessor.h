#pragma once
#include <set>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"
#include "Sounds.h"
#include "MultiHit.h"
#include "RealKits.h"
#include "Grooves.h"
#include "Humanizer.h"
#include "Presets.h"
#include "Konnakol.h"
#include "Trigger.h"
#include "JamSession.h"
#include <map>

// A plugin on a mixer bus (an outboard compressor, a tape machine, a TONE3000 capture ...). The audio thread only ever
// *tries* the lock, so loading or swapping a plugin can never stall the audio: meanwhile the bus passes straight through.
class HostedBus : public perc::BusInsert
{
public:
    bool inUse() const override { return loaded.load() && ! bypassed.load(); }
    bool processInsert (float* L, float* R, int n) override;
    void prepare (double sampleRate, int blockSize, bool reprepare = true);
    int latencyNow() const { return inUse() ? latency.load() : 0; }

    juce::SpinLock lock;
    juce::CriticalSection stateLock;   // reading/writing the plugin's settings and swapping it (not the audio)
    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::atomic<int> latency { 0 };
    std::atomic<bool> loaded { false }, bypassed { false };
    double sr = 48000.0;
    int block = 512;
    juce::PluginDescription desc;   // message thread
private:
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
};

// The bus plugin's own window
class BusPluginWindow : public juce::DocumentWindow
{
public:
    BusPluginWindow (const juce::String& title, juce::AudioProcessorEditor* editor)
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

class PercForgeProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    PercForgeProcessor();
    ~PercForgeProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PercForge"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }

    // Programs = full kits
    int getNumPrograms() override { return (int) perc::kits().size(); }
    int getCurrentProgram() override { return currentKit; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::String paramId (int pad, int field) { return "p" + juce::String (pad) + "_" + perc::kSpecs[field].id; }

    // group bus controls: ids "bus<b>_<id>", order = BusParams fields
    struct BusSpec { const char* id; const char* name; float min, max, def, centre; const char* unit; };
    static constexpr int kNumBusSpecs = 12;
    static constexpr BusSpec kBusSpecs[kNumBusSpecs] {
        { "eqLow", "Low", -12, 12, 0, 0, "dB" },        { "eqMidFreq", "Mid Freq", 200, 8000, 1000, 1000, "Hz" },
        { "eqMid", "Mid", -12, 12, 0, 0, "dB" },        { "eqHigh", "High", -12, 12, 0, 0, "dB" },
        { "compThresh", "Threshold", -48, 0, 0, 0, "dB" }, { "compRatio", "Ratio", 1, 20, 1, 4, ":1" },
        { "compAttack", "Attack", 0.1f, 100, 10, 10, "ms" }, { "compRelease", "Release", 10, 1000, 150, 150, "ms" },
        { "compMakeup", "Makeup", 0, 24, 0, 0, "dB" },  { "level", "Level", -36, 12, 0, 0, "dB" },
        { "pan", "Pan", -1, 1, 0, 0, "" },              { "room", "Room", 0, 1, 0, 0, "" },
    };
    static juce::String busParamId (int bus, const char* id) { return "bus" + juce::String (bus) + "_" + id; }
    float getBusReduction (int b) const { return engine.busReduction[(size_t) b].load(); }

    // ---- a plugin on each bus (message thread). VST3 only; the LV2 PercForge doesn't host (see the .cpp).
    juce::Array<juce::File> findBusPlugins() const;   // VST3 plugins in the usual folders
    juce::String loadBusPlugin (int bus, const juce::File& vst3, const juce::MemoryBlock* state = nullptr);   // error text
    juce::String loadBusPlugin (int bus, const juce::PluginDescription& desc, const juce::MemoryBlock* state = nullptr);
    void unloadBusPlugin (int bus);
    void showBusPluginWindow (int bus);
    bool hasBusPlugin (int bus) const { return busPlugs[(size_t) bus].loaded.load(); }
    juce::String getBusPluginName (int bus) const { return busPlugs[(size_t) bus].desc.name; }
    int getBusPluginLatency (int bus) const { return busPlugs[(size_t) bus].latency.load(); }
    bool isBusPluginOn (int bus) const { return ! busPlugs[(size_t) bus].bypassed.load(); }
    void setBusPluginOn (int bus, bool on) { busPlugs[(size_t) bus].bypassed.store (! on); updateLatency(); }
    bool canHostPlugins() const { return wrapperType != wrapperType_LV2; }

    // ---- separate outputs: k = bus (0..5) or the room (6). Own = its own stereo output instead of the main one.
    void setOwnOutput (int k, bool on);
    bool getOwnOutput (int k) const { return ownOutput[(size_t) k].load(); }
    bool isOwnOutputLive (int k) const { return outLive[(size_t) k].load(); }   // the host uses that output
    static int outputNumber (int k) { return 2 + k; }   // as the host counts its outputs (1 = main)

    // ---- drum replacement: lanes of the Trigger input (params "trig<lane><Pad|Thresh|Retrig|Dyn>")
    static constexpr int kNumTrigLanes = 2;
    static juce::String trigId (int lane, const char* what) { return "trig" + juce::String (lane + 1) + what; }
    bool hasTriggerInput() const { return getBusCount (true) > 0; }
    bool isTriggerInputOn() const { return getBusCount (true) > 0 && getBus (true, 0)->isEnabled(); }
    float getTriggerLevel (int lane) const { return trigLanes[(size_t) lane].level.load(); }

    // "Kick follows the band", by ear: while on, every hit heard on the Trigger input (either channel, lane 1's
    // threshold) while the host plays is kept as a host position in quarter notes, for the beat generator
    static constexpr int kListenMax = 4096;
    void setListening (bool on)
    {
        if (on) { listenWrite.store (0); listenBarStart.store (-1.0); listenBarLen.store (4.0); }
        listening.store (on);
    }
    bool isListening() const { return listening.load(); }
    // after listening: the hits, and where the first bar heard started (host quarter notes) and how long a bar is
    std::vector<double> heardHits (double& barStart, double& barLen) const
    {
        const int n = juce::jmin (listenWrite.load(), kListenMax);
        barStart = listenBarStart.load();
        barLen = listenBarLen.load();
        return { listenRing.begin(), listenRing.begin() + n };
    }
    int heardCount() const { return juce::jmin (listenWrite.load(), kListenMax); }
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // ---- presets and resets (Presets.h), message thread ----
    // "id=value ..." ("*" = the parameter's default). pad >= 0: pad field ids go to that pad. Host undo/automation see it.
    void applyValues (const juce::String& values, int pad = -1);
    void resetBus (int bus);   // all its controls back to their defaults
    void applySection (const presets::Section& section, int preset, int pad = -1)   // preset < 0 = just reset
    {
        applyValues (juce::String (section.reset) + (preset >= 0 ? juce::String (" ") + section.list[(size_t) preset].values : juce::String()), pad);
    }
    // double-click a knob: back to its default
    void resetOnDoubleClick (juce::Slider& s, const juce::String& paramId)
    {
        if (auto* p = apvts.getParameter (paramId))
            s.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    }

    // ---- editor actions (message thread) ----
    void auditionPad (int pad, float velocity = 0.9f) { pendingAudition[(size_t) pad].store (velocity); }
    void loadSoundIntoPad (int pad, int templateIndex);
    void mutatePad (int pad, float amount);
    void randomizePad (int pad);
    void copyPad (int pad);
    void pastePad (int pad);
    bool hasClipboard() const { return clipboard.valid; }

    juce::String getPadName (int pad) const;
    void setPadName (int pad, const juce::String& name);
    int getHitCount (int pad) const { return engine.hitCounter[(size_t) pad].load(); }
    float getHitVelocity (int pad) const { return engine.hitVelocity[(size_t) pad].load(); }
    float getHatPedal() const { return engine.hatPedalShown.load(); }

    // MIDI learn: the next note received sets this pad's trigger note
    void startLearn (int pad) { learnPad.store (pad); }
    // ---- MIDI map (e-drums): incoming note -> pad note, before the pads. Saved with the project.
    // Learn adds to it ("this note plays that pad"), so a pad can answer several zones (head and rim).
    void setMidiMap (const juce::String& pairs, const juce::String& name);
    juce::String getMidiMapName() const { return apvts.state.getProperty ("midiMapName", "General MIDI").toString(); }
    juce::String getMidiMapPairs() const { return apvts.state.getProperty ("midiMap", "").toString(); }
    int  getLearningPad() const { return learnPad.load(); }

    // ---- your own samples ----
    juce::String addSamples (int pad, int bucket, const juce::Array<juce::File>& files); // returns error text
    // One recording of many hits of one drum: cut into hits, each placed in the bucket of its velocity.
    // Replaces the pad's samples. Returns a message for the user.
    juce::String importTake (int pad, const juce::File& file);
    // ---- real (sampled) kits, downloaded on request (RealKits.h) ----
    // Kit builder: puts the chosen pieces ("pack/piece" per slot, empty = generated sound) onto their pads,
    // downloading packs that are not installed yet. Only the slots in slotMask change.
    void buildKit (const realkits::KitChoice& choice, juce::uint32 slotMask);
    const realkits::KitChoice& getKitChoice() const { return kitChoice; }
    // Lite = small premixed packs; Full = the mics kept apart (close / overheads / room) where a pack has them.
    // Changing it reloads every slot of the kit.
    bool isFullKit() const { return fullKit; }
    void setFullKit (bool full) { if (full != fullKit && ! isKitBusy()) { fullKit = full; buildKit (kitChoice, (1u << realkits::kNumSlots) - 1u); } }
    void loadKitFolder (const juce::File& dir);      // any folder with a kit.json
    bool isKitBusy() const { return kitJob != nullptr && kitJob->isThreadRunning(); }
    realkits::Stage getKitStage() const { return kitStage.load(); }
    float getKitProgress() const { return kitProgress.load(); }
    juce::String getKitMessage() const { const juce::ScopedLock sl (kitLock); return kitMessage; }
    // ---- pack downloads, shown on the Build kit page (message thread)
    struct DownloadInfo { juce::String packId; juce::int64 got = 0, total = 0; double bytesPerSec = 0.0; };
    DownloadInfo getDownloadInfo() const;                    // packId empty = nothing downloading
    juce::String getPackError (const juce::String& packId) const;   // why the last try failed, empty = no failure
    void downloadPack (const juce::String& packId);
    // the recorded konnakol voice (pack "konnakol-voice" on the kits release): loaded, or downloaded first
    static constexpr const char* kVoicePack = "konnakol-voice";
    void wantVoice();
    bool loadVoice();         // folder id ("bigrusty", "bigrusty-full")
    bool removePack (const juce::String& packId);
    void installPacksFromZips (const juce::Array<juce::File>& zips);   // PercForge-<pack>.zip files from anywhere (offline install)
    void cancelKitJob();

    // for the Drum page's picture (message thread)
    perc::PadParams getPadParams (int pad) const
    {
        perc::PadParams prm;
        for (int f = 0; f < perc::kNumSpecs; ++f)
            perc::setField (prm, f, raw[pad][f]->load());
        return prm;
    }
    std::shared_ptr<perc::SampleSet> getSampleSet (int pad) const { return liveSets[(size_t) pad]; }
    // Grooves page: a MIDI file played on the kit (the editor owns the sequences, see GroovesView.h)
    perc::GroovePlayer groovePlayer;
    // Jam: the drummer listens to the Trigger input (your guitar) and plays along (JamSession.h; ticked by the timer)
    jam::Session jam;
    // the Grooves page's lanes: muted / soloed notes of the groove preview (message thread), and what the audio thread
    // leaves out (a muted lane, or not soloed while others are). Your playing and the trigger lanes are never muted.
    std::set<int> laneMute, laneSolo;
    std::array<std::atomic<bool>, 128> laneSilent {};
    void updateLanes()
    {
        for (int n = 0; n < 128; ++n)
            laneSilent[(size_t) n].store (laneMute.count (n) > 0 || (! laneSolo.empty() && laneSolo.count (n) == 0));
    }
    bool laneHeard (int note) const { return ! laneSilent[(size_t) (note & 127)].load(); }
    // Practice (Grooves page): every note you play, with where the groove preview was then (audio thread writes,
    // the Grooves page reads and compares with the groove's notes)
    struct PracticeHit { const perc::GrooveSeq* seq; double t; int note; float vel; };
    std::atomic<bool> practiceOn { false };
    int readPractice (std::vector<PracticeHit>& out)
    {
        const int w = practiceWrite.load (std::memory_order_acquire);
        if (w - practiceRead > kPracticeRing) practiceRead = w - kPracticeRing;   // fell behind: the newest
        for (; practiceRead < w; ++practiceRead) out.push_back (practiceRing[(size_t) (practiceRead % kPracticeRing)]);
        return (int) out.size();
    }
    // konnakol said out loud with the groove (the Grooves page's "Out loud"): level 0 = silent
    std::atomic<float> speakLevel { 0.0f };
    // konnakol for the notes you send (a MIDI track, an e-drum) while no groove previews: when (Time ms) + syllable,
    // read by the editor for the strip over the kit
    struct LiveSay { double ms; const char* say; };
    static constexpr int kLiveSayRing = 64;
    std::array<LiveSay, kLiveSayRing> liveSayRing {};
    std::atomic<int> liveSayWrite { 0 };
    std::atomic<double> hostBpm { 0.0 };   // the song's tempo (0 = the host has none), for the beat generator
    // the processor keeps every sequence handed to the player until the audio thread has let go of it
    void playGroove (std::shared_ptr<perc::GrooveSeq> seq, double fromSeconds = 0.0)
    {
        grooveKeep.push_back (seq);
        groovePlayer.play (seq.get(), fromSeconds);
    }
    // what the preview plays now (it can keep playing with the window closed; the reopened Grooves page shows it)
    std::shared_ptr<perc::GrooveSeq> playingGroove() const
    {
        for (const auto& sq : grooveKeep)
            if (sq.get() == groovePlayer.nowPlaying()) return sq;
        return jam.find (groovePlayer.nowPlaying());   // or the jam's
    }
    int editorPage = -1;   // the page shown when the window was closed (message thread)
    void queueGroove (std::shared_ptr<perc::GrooveSeq> seq)   // plays from the next loop on
    {
        grooveKeep.push_back (seq);
        groovePlayer.queue (seq.get());
    }
    float getPadReduction (int pad) const { return engine.padReduction[(size_t) pad].load(); }
    float getGlueReduction() const { return engine.glueReduction.load(); }
    void clearBucket (int pad, int bucket);
    juce::StringArray getBucketFileNames (int pad, int bucket) const;
    bool padHasSamples (int pad) const;
    juce::AudioFormatManager& getFormatManager() { return formatManager; }

    juce::AudioProcessorValueTreeState apvts;

    // Humanize knobs (ids are stored in sessions: append only). The order matches perc::HumanizeParams.
    struct HumanSpec { const char* id; const char* name; float lo, hi, def; const char* unit; };
    static constexpr std::array<HumanSpec, 10> kHumanSpecs {{
        { "humTiming",   "Humanize Timing",       0.0f, 30.0f,   6.0f, "ms" },
        { "humFeel",     "Humanize Feel",       -20.0f, 20.0f,   0.0f, "ms" },
        { "humSnare",    "Humanize Snare",      -20.0f, 20.0f,   3.0f, "ms" },
        { "humHats",     "Humanize Hats",       -20.0f, 20.0f,   0.0f, "ms" },
        { "humKick",     "Humanize Kick Tight",   0.0f,  1.0f,   0.6f, "" },
        { "humVel",      "Humanize Velocity",     0.0f, 40.0f,   8.0f, "%" },
        { "humDrift",    "Humanize Drift",        0.0f, 30.0f,   5.0f, "%" },
        { "humStrength", "Humanize Strength",    50.0f, 150.0f, 100.0f, "%" },
        { "humRepeat",   "Humanize Repeats",      0.0f, 25.0f,   6.0f, "%" },
        { "humLook",     "Humanize Lookahead",    0.0f, 40.0f,  25.0f, "ms" },
    }};

private:
    konnakol::Speaker speaker;
    beatgen::LiveCounter liveCounter;          // audio thread
    double liveClock = 0.0, livePhrase = -1.0e9, liveLast = -1.0e9;   // samples: free time when the song is stopped
    std::vector<std::unique_ptr<konnakol::Recorded>> voiceSets;
    std::atomic<bool> voiceAsked { false };
    std::vector<float> speakBuf;
    static constexpr int kPracticeRing = 512;
    std::array<PracticeHit, kPracticeRing> practiceRing {};
    std::atomic<int> practiceWrite { 0 };
    int practiceRead = 0;

    struct LoadedSample
    {
        juce::File file;
        std::shared_ptr<const perc::Sample> data;
        int start = -1, end = -1;   // >= 0: one hit cut from a multi-hit take (samples in the file)
        float vel = -1.0f, span = 0.0f;
        juce::String micFiles;   // Full packs: "close=<path>;oh=<path>;room=<path>" (then 'file' is the first of them)
    };
    using PadSamples = std::array<std::vector<LoadedSample>, perc::kNumBuckets>;

    void timerCallback() override;
    static BusesProperties makeBuses();
    std::array<HostedBus, perc::kNumBuses> busPlugs;
    std::array<std::unique_ptr<BusPluginWindow>, perc::kNumBuses> busWindows;
    juce::AudioPluginFormatManager pluginFormats;
    juce::ValueTree pendingBusPlugs;   // from a project, loaded on the message thread (timer) when it came on another
    juce::CriticalSection pendingLock;
    void restoreBusPlugs (const juce::ValueTree& tree);
    juce::ValueTree saveBusPlugs();

    // the background job that downloads, unpacks and decodes a real kit; the result is put onto the pads
    // by the timer, on the message thread
    struct LoadedKit
    {
        struct Pad { int pad = 0; juce::String name; std::vector<LoadedSample> hits; bool restore = false; };
        juce::String name;
        std::vector<Pad> pads;
    };
    void startKitJob (std::function<void (juce::Thread&)> work);
    bool installPack (juce::Thread& t, const juce::String& packId);
    bool unpackPack (const juce::String& packId, const juce::String& name, const juce::File& zip);
    void packFailed (const juce::String& packId, const juce::String& message);
    juce::String dlPack;                              // guarded by kitLock
    std::map<juce::String, juce::String> packErrors;  // guarded by kitLock
    std::atomic<juce::int64> dlGot { 0 }, dlTotal { 0 };
    std::atomic<double> dlRate { 0.0 };
    std::vector<std::shared_ptr<perc::GrooveSeq>> grooveKeep;   // message thread
    realkits::KitChoice kitChoice;   // message thread
    bool fullKit = false;
    void loadKitInto (juce::Thread& t, const juce::File& dir);
    void applyKit (LoadedKit& kit);
    void setKitStatus (realkits::Stage stage, const juce::String& message);
    void playSamplesAsRecorded (int pad);
    void playGenerated (int pad, const perc::PadParams& prm);
    std::unique_ptr<juce::Thread> kitJob;
    std::atomic<realkits::Stage> kitStage { realkits::Stage::idle };
    std::atomic<float> kitProgress { 0.0f };
    juce::CriticalSection kitLock;
    juce::String kitMessage;
    std::unique_ptr<LoadedKit> pendingKit;   // guarded by kitLock
    void syncParams();
    void applyPad (int pad, const perc::PadParams& p, bool includeTriggerAndSample);
    void publishSamples (int pad);
    std::shared_ptr<const perc::Sample> loadFile (const juce::File& f, juce::String& error);
    std::shared_ptr<perc::Sample> loadMono (const juce::File& f, double maxSeconds, juce::String& error);
    // a Full-pack hit: one file per mic group ("close=...;oh=...;room=..." paths), kept apart
    std::shared_ptr<perc::Sample> loadMics (const juce::String& micFiles, double maxSeconds, juce::String& error);
    std::atomic<float>* micRaw[3] {};
    std::atomic<float>* humOnRaw = nullptr;
    std::array<std::atomic<float>*, 10> humRaw {};
    perc::Humanizer humanizer;
    perc::HumanRole humanRole (const perc::Humanizer::Event& e) const;
    void updateLatency();

    perc::Engine engine;
    std::atomic<float>* raw[perc::kNumPads][perc::kNumSpecs] {};
    std::atomic<float>* spaceSizeRaw = nullptr;
    std::atomic<float>* spaceDarkRaw = nullptr;
    std::atomic<float>* spaceLevelRaw = nullptr;
    std::atomic<float>* masterRaw = nullptr;
    std::atomic<float>* glueRaw = nullptr;
    std::atomic<float>* harderRaw = nullptr;
    std::atomic<float>* buzzRaw = nullptr;
    std::atomic<float>* spotsRaw = nullptr;
    std::atomic<float>* punchRaw = nullptr;
    std::atomic<float>* monoBassRaw = nullptr;
    // MIDI In (audio thread): incoming notes moved, velocities scaled + offset (kit-wide, then per drum)
    std::atomic<float>* inShiftRaw = nullptr;
    std::atomic<float>* inScaleRaw = nullptr;
    std::atomic<float>* inOffsetRaw = nullptr;
    const int fInScale = perc::fieldIndex ("inVelScale"), fInOffset = perc::fieldIndex ("inVelOffset");
    int shiftedNote (int n) const { return juce::jlimit (0, 127, n + (int) std::lround (inShiftRaw->load (std::memory_order_relaxed))); }
    int padForNote (int note) const
    {
        for (int p = 0; p < perc::kNumPads; ++p)
            if ((int) engine.pads[(size_t) p].note == note) return p;
        return -1;
    }
    float inVelocity (int pad, float v) const
    {
        float scale = inScaleRaw->load (std::memory_order_relaxed) * 0.01f, offset = inOffsetRaw->load (std::memory_order_relaxed);
        if (pad >= 0 && pad < perc::kNumPads)
        {
            scale *= raw[pad][fInScale]->load (std::memory_order_relaxed) * 0.01f;
            offset += raw[pad][fInOffset]->load (std::memory_order_relaxed);
        }
        return juce::jlimit (1.0f / 127.0f, 1.0f, v * scale + offset / 127.0f);
    }
    bool hatPedalSeen = false;   // audio thread: an e-drum hi-hat pedal (CC4) has been heard
    std::array<std::atomic<float>*, perc::kNumBuses> busHarderRaw {};
    std::atomic<float>* busRaw[perc::kNumBuses][kNumBusSpecs] {};
    std::array<std::atomic<float>, perc::kNumPads> pendingAudition {};
    std::atomic<int> learnPad { -1 };
    std::array<std::atomic<int>, 128> noteMap {};   // -1 = the note as it comes
    void loadMidiMap();
    std::atomic<int> learnedNote { -1 };
    juce::AudioBuffer<float> scratch;
    juce::AudioBuffer<float> outScratch;   // the separate outputs before the master level (sized in prepareToPlay)
    std::vector<float> gainScratch;
    std::array<std::atomic<bool>, perc::Engine::kNumOuts> ownOutput {}, outLive {};
    void loadOwnOutputs();
    int collectTriggers (juce::AudioBuffer<float>& buffer, int numSamples);
    std::array<perc::TriggerLane, kNumTrigLanes> trigLanes;
    std::array<std::array<std::atomic<float>*, 4>, kNumTrigLanes> trigRaw {};
    struct TrigHit { int offset = 0, pad = 0; float velocity = 0.0f; };
    std::array<TrigHit, 64> trigFound;
    std::atomic<bool> listening { false };
    std::array<perc::TriggerLane, 2> listenLanes;
    std::array<int, 64> listenOffsets {};   // audio thread: this block's hits, placed once the host position is known
    int listenCount = 0;
    double listenSr = 48000.0;
    std::array<double, kListenMax> listenRing {};
    std::atomic<int> listenWrite { 0 };
    std::atomic<double> listenBarStart { -1.0 }, listenBarLen { 4.0 };
    juce::SmoothedValue<float> masterGain;
    int currentKit = 0;
    juce::Random random;

    // samples: message-thread model + the sets the audio thread reads
    juce::AudioFormatManager formatManager;
    std::array<PadSamples, perc::kNumPads> sampleModel;
    std::array<std::shared_ptr<perc::SampleSet>, perc::kNumPads> liveSets;
    // replaced sample sets, kept until no voice can still play them (see perc::Engine::setGen)
    struct OldSet { std::shared_ptr<perc::SampleSet> set; int pad; juce::uint32 gen, block; };
    std::vector<OldSet> graveyard;
    std::array<juce::uint32, perc::kNumPads> liveGen {};
    juce::uint32 nextGen = 0;
    void freeOldSets();

    struct Clipboard
    {
        bool valid = false;
        std::array<float, perc::kNumSpecs> values {};
        juce::String name;
        PadSamples samples;
    } clipboard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PercForgeProcessor)
};

// A "Presets" menu: Reset first, then the section's presets. onPick (-1 = reset, else the preset's index)
inline void showPresetMenu (juce::Component& target, const presets::Section& section, std::function<void (int)> onPick)
{
    juce::PopupMenu m;
    m.addItem (1, "Reset");
    m.addSeparator();
    for (size_t i = 0; i < section.list.size(); ++i)
        m.addItem ((int) i + 2, section.list[i].name);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target), [onPick] (int r)
    {
        if (r > 0) onPick (r - 2);
    });
}
