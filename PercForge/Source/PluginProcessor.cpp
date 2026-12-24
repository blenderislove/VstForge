#include "PluginProcessor.h"
#if JUCE_LINUX
 #include <malloc.h>   // malloc_trim
#endif
#include <set>
#include "PluginEditor.h"

// "195 Hz", "4.5", "0.25" instead of "194.9999847": three significant digits are plenty for a knob
static juce::String shortNumber (float v, int)
{
    const float a = std::abs (v);
    return juce::String (v, a >= 100.0f ? 0 : a >= 10.0f ? 1 : 2);
}

juce::AudioProcessorValueTreeState::ParameterLayout PercForgeProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> params;

    // Host parameter order matters to saved automation: the original per-pad controls, then the globals,
    // then everything added later (channel strip, glue). New controls only ever go at the end.
    auto addPadParams = [&params] (int padFrom, int padTo, int fFrom, int fTo, int version)
    {
        for (int pad = padFrom; pad < padTo; ++pad)
        {
            const auto defaults = perc::kitPad (0, pad);
            const String prefix = "Pad " + String (pad + 1) + " ";

            for (int f = fFrom; f < fTo; ++f)
            {
                const auto& s = perc::kSpecs[f];
                const ParameterID id { paramId (pad, f), version };   // 2 = added later (AU wants this)
                const String name = prefix + s.name;
                const float def = perc::getField (defaults, f);
                const String sid (s.id);

                if (s.isInt)
                {
                    AudioParameterIntAttributes attr;
                    if (sid == "note")
                        attr = attr.withStringFromValueFunction ([] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3) + " (" + String (v) + ")"; });
                    else if (sid == "choke")
                        attr = attr.withStringFromValueFunction ([] (int v, int) { return v == 0 ? String ("Off") : "Group " + String (v); });
                    else if (sid == "material")
                        attr = attr.withStringFromValueFunction ([] (int v, int) { return String (perc::materialName (v)); });
                    else if (sid == "bus")
                        attr = attr.withStringFromValueFunction ([] (int v, int) { return String (perc::busName (v)); });
                    else if (sid == "reverse")
                        attr = attr.withStringFromValueFunction ([] (int v, int) { return v ? String ("On") : String ("Off"); });

                    params.push_back (std::make_unique<AudioParameterInt> (id, name, (int) s.min, (int) s.max,
                                                                           (int) std::lround (def), attr));
                }
                else
                {
                    NormalisableRange<float> range (s.min, s.max);
                    if (s.centre > 0.0f)
                        range.setSkewForCentre (s.centre);
                    params.push_back (std::make_unique<AudioParameterFloat> (id, name, range, def,
                                                                             AudioParameterFloatAttributes().withLabel (s.unit)
                                                                                 .withStringFromValueFunction (shortNumber)));
                }
            }
        }
    };
    addPadParams (0, perc::kNumBasePads, 0, perc::kFirstStripSpec, 1);

    auto global = [&params] (const char* id, const char* name, float lo, float hi, float def, const char* unit, int version = 1)
    {
        params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, version }, name,
                                                                 NormalisableRange<float> (lo, hi), def,
                                                                 AudioParameterFloatAttributes().withLabel (unit)
                                                                     .withStringFromValueFunction (shortNumber)));
    };
    const auto& k0 = perc::kits()[0];
    global ("spaceSize",  "Space Size",  0.0f, 1.0f, k0.spaceSize,  "");
    global ("spaceDark",  "Space Dark",  0.0f, 1.0f, k0.spaceDark,  "");
    global ("spaceLevel", "Space Level", 0.0f, 1.0f, k0.spaceLevel, "");
    global ("master",     "Master",    -36.0f, 6.0f, -9.0f, "dB");

    addPadParams (0, perc::kNumBasePads, perc::kFirstStripSpec, perc::kNumSpecs, 2);
    global ("glue",       "Glue",        0.0f, 1.0f, 0.0f, "", 2);
    addPadParams (perc::kNumBasePads, perc::kNumPads, 0, perc::kNumSpecs, 2);   // articulations + extra pieces

    // group busses (Kick, Snare, Toms, Hats, Cymbals, Perc): EQ, compressor, level, pan, room send
    for (int b = 0; b < perc::kNumBuses; ++b)
        for (const auto& bs : kBusSpecs)
        {
            NormalisableRange<float> range (bs.min, bs.max);
            if (bs.centre > 0.0f) range.setSkewForCentre (bs.centre);
            params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { busParamId (b, bs.id), 2 },
                                                                     String (perc::busName (b)) + " bus " + bs.name, range, bs.def,
                                                                     AudioParameterFloatAttributes().withLabel (bs.unit)
                                                                         .withStringFromValueFunction (shortNumber)));
        }

    // the whole kit's mic levels (Full packs)
    global ("micClose", "Kit Close Mics", -40.0f, 6.0f, 0.0f, "dB", 2);
    global ("micOH",    "Kit Overheads",  -40.0f, 6.0f, 0.0f, "dB", 2);
    global ("micRoom",  "Kit Room Mics",  -40.0f, 6.0f, 0.0f, "dB", 2);

    // Humanize (live timing / velocity variation of incoming MIDI). Off by default: old sessions play as before.
    params.push_back (std::make_unique<AudioParameterBool> (ParameterID { "humOn", 2 }, "Humanize", false));
    for (const auto& h : kHumanSpecs)
        global (h.id, h.name, h.lo, h.hi, h.def, h.unit, 2);

    // Drum replacement (the Trigger input): two lanes, the input's left and right channel. Pad 0 = off, so old
    // sessions don't change.
    for (int l = 0; l < kNumTrigLanes; ++l)
    {
        const String n = "Trigger " + String (l + 1) + " ";
        params.push_back (std::make_unique<AudioParameterInt> (ParameterID { trigId (l, "Pad"), 2 }, n + "Pad", 0, perc::kNumPads, 0,
            AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return v == 0 ? String ("Off") : "Pad " + String (v); })));
        global (trigId (l, "Thresh").toRawUTF8(), (n + "Threshold").toRawUTF8(), -60.0f, 0.0f, -24.0f, "dB", 2);
        global (trigId (l, "Retrig").toRawUTF8(), (n + "Retrigger").toRawUTF8(), 5.0f, 200.0f, 30.0f, "ms", 2);
        global (trigId (l, "Dyn").toRawUTF8(), (n + "Dynamics").toRawUTF8(), 0.0f, 1.0f, 1.0f, "", 2);
    }

    // Play harder (appended; 0 = as played): the whole kit, then each bus. Automate it for a crescendo.
    global ("harder", "Play Harder", -50.0f, 50.0f, 0.0f, "%", 2);
    for (int b = 0; b < perc::kNumBuses; ++b)
        global (busParamId (b, "harder").toRawUTF8(), (String (perc::busName (b)) + " Harder").toRawUTF8(), -50.0f, 50.0f, 0.0f, "%", 2);
    // appended: the snare wires buzz along with the kick and toms (0 = off, as before; starting kits set some)
    global ("snareBuzz", "Snare Buzz", 0.0f, 1.0f, 0.0f, "", 2);
    // appended: each cymbal stroke lands on a slightly different spot than the recording (0 = off, as before;
    // starting kits set some)
    global ("cymbalSpots", "Cymbal Spots", 0.0f, 1.0f, 0.0f, "", 2);
    // appended: a sub thump and beater click under every kick (0 = off, as before)
    global ("kickPunch", "Kick Punch", 0.0f, 1.0f, 0.0f, "", 2);
    // appended: the kick's and toms' low end kept in the middle below this frequency (0 = off, as before)
    global ("monoBass", "Mono Bass", 0.0f, 300.0f, 0.0f, "Hz", 2);
    // appended: MIDI coming in (e-drums, MIDI items; not the Grooves page): notes moved, velocities scaled + offset
    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "inNoteShift", 2 }, "MIDI In Notes", -48, 48, 0,
                                                            AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int)
                                                            { return v == 0 ? String ("as played") : (v > 0 ? "+" : "") + String (v); })));
    global ("inVelScale", "MIDI In Velocity", 10.0f, 300.0f, 100.0f, "%", 2);
    global ("inVelOffset", "MIDI In Velocity +", -64.0f, 64.0f, 0.0f, "", 2);

    return { params.begin(), params.end() };
}

// Main out, then one stereo output per bus and one for the room (the Mixer's Out buttons pick which bus uses its own).
// The Trigger input (drum replacement from recorded audio) only where the format takes an input on an instrument:
// not AU (a music device has no input) and not AAX.
juce::AudioProcessor::BusesProperties PercForgeProcessor::makeBuses()
{
    auto b = BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    for (int i = 0; i < perc::kNumBuses; ++i)
        b = b.withOutput (juce::String (perc::busName (i)) + " out", juce::AudioChannelSet::stereo(), true);
    b = b.withOutput ("Room out", juce::AudioChannelSet::stereo(), true);
    const auto type = juce::PluginHostType::getPluginLoadedAs();
    if (type != juce::AudioProcessor::wrapperType_AudioUnit && type != juce::AudioProcessor::wrapperType_AAX)
        b = b.withInput ("Trigger", juce::AudioChannelSet::stereo(), true);
    return b;
}

PercForgeProcessor::PercForgeProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    for (int pad = 0; pad < perc::kNumPads; ++pad)
        for (int f = 0; f < perc::kNumSpecs; ++f)
            raw[pad][f] = apvts.getRawParameterValue (paramId (pad, f));
    spaceSizeRaw  = apvts.getRawParameterValue ("spaceSize");
    spaceDarkRaw  = apvts.getRawParameterValue ("spaceDark");
    spaceLevelRaw = apvts.getRawParameterValue ("spaceLevel");
    masterRaw     = apvts.getRawParameterValue ("master");
    glueRaw       = apvts.getRawParameterValue ("glue");
    harderRaw     = apvts.getRawParameterValue ("harder");
    buzzRaw       = apvts.getRawParameterValue ("snareBuzz");
    spotsRaw      = apvts.getRawParameterValue ("cymbalSpots");
    punchRaw      = apvts.getRawParameterValue ("kickPunch");
    monoBassRaw   = apvts.getRawParameterValue ("monoBass");
    inShiftRaw    = apvts.getRawParameterValue ("inNoteShift");
    inScaleRaw    = apvts.getRawParameterValue ("inVelScale");
    inOffsetRaw   = apvts.getRawParameterValue ("inVelOffset");
    for (int b = 0; b < perc::kNumBuses; ++b)
        busHarderRaw[(size_t) b] = apvts.getRawParameterValue (busParamId (b, "harder"));
    micRaw[0] = apvts.getRawParameterValue ("micClose");
    micRaw[1] = apvts.getRawParameterValue ("micOH");
    micRaw[2] = apvts.getRawParameterValue ("micRoom");
    humOnRaw = apvts.getRawParameterValue ("humOn");
    static const char* const trigWhat[4] { "Pad", "Thresh", "Retrig", "Dyn" };
    for (int l = 0; l < kNumTrigLanes; ++l)
        for (int k = 0; k < 4; ++k)
            trigRaw[(size_t) l][(size_t) k] = apvts.getRawParameterValue (trigId (l, trigWhat[k]));
    for (size_t i = 0; i < kHumanSpecs.size(); ++i)
        humRaw[i] = apvts.getRawParameterValue (kHumanSpecs[i].id);
    for (int b = 0; b < perc::kNumBuses; ++b)
        for (int k = 0; k < kNumBusSpecs; ++k)
            busRaw[b][k] = apvts.getRawParameterValue (busParamId (b, kBusSpecs[k].id));

    for (int pad = 0; pad < perc::kNumPads; ++pad)
        setPadName (pad, perc::kitPadName (0, pad));

    formatManager.registerBasicFormats();
    pluginFormats.addFormat (new juce::VST3PluginFormat());
    for (int b = 0; b < perc::kNumBuses; ++b)
        engine.inserts[(size_t) b] = &busPlugs[(size_t) b];
    loadMidiMap();
    startTimerHz (20);
}

PercForgeProcessor::~PercForgeProcessor()
{
    stopTimer();
    for (auto& w : busWindows) w.reset();   // the plugins' windows go before the plugins
    for (int b = 0; b < perc::kNumBuses; ++b)
    {
        engine.inserts[(size_t) b] = nullptr;
        unloadBusPlugin (b);
    }
    if (kitJob != nullptr)
        kitJob->stopThread (10000);
    for (auto& s : engine.sampleSets)
        s.store (nullptr);
    graveyard.clear();
    for (auto& l : liveSets) l.reset();
    for (auto& pad : sampleModel) for (auto& b : pad) b.clear();
   #if JUCE_LINUX && defined (__GLIBC__)
    malloc_trim (0);   // give the kit's memory back to the host now, not when it exits
   #endif
}

bool PercForgeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    for (int i = 1; i < layouts.outputBuses.size(); ++i)   // the separate outputs: stereo, or switched off by the host
        if (! layouts.outputBuses[i].isDisabled() && layouts.outputBuses[i] != juce::AudioChannelSet::stereo())
            return false;
    for (const auto& in : layouts.inputBuses)              // the trigger input: mono, stereo or off
        if (! in.isDisabled() && in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void PercForgeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    scratch.setSize (2, juce::jmax (1, samplesPerBlock));
    outScratch.setSize (2 * perc::Engine::kNumOuts, juce::jmax (1, samplesPerBlock));
    gainScratch.assign ((size_t) juce::jmax (1, samplesPerBlock), 1.0f);
    speakBuf.assign ((size_t) juce::jmax (1, samplesPerBlock) * 2, 0.0f);
    speaker.prepare (sampleRate);
    masterGain.reset (sampleRate, 0.05);
    masterGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (masterRaw->load()));
    humanizer.prepare (sampleRate);
    for (auto& t : trigLanes) t.prepare (sampleRate);
    for (auto& t : listenLanes) t.prepare (sampleRate);
    jam.ear.prepare (sampleRate);
    listenSr = sampleRate;
    for (auto& bp : busPlugs) bp.prepare (sampleRate, samplesPerBlock);
    updateLatency();
}

// the humanizer's lookahead is latency only while it is on
// plus the slowest bus plugin: every other bus (and the pads' room send) is delayed to stay in time with it
void PercForgeProcessor::updateLatency()
{
    int slowest = 0;
    for (const auto& bp : busPlugs) slowest = juce::jmax (slowest, bp.latencyNow());
    slowest = juce::jmin (slowest, perc::kMaxBusDelay - 1);
    for (int b = 0; b < perc::kNumBuses; ++b)
        engine.busDelay[(size_t) b].store (slowest - juce::jmin (slowest, busPlugs[(size_t) b].latencyNow()));
    engine.sendDelay.store (slowest);
    const int want = (humOnRaw->load() > 0.5f ? (int) std::floor (humRaw[9]->load() * getSampleRate() / 1000.0) : 0) + slowest;
    if (want != getLatencySamples())
        setLatencySamples (want);
}

// ------------------------------------------------------------------ plugins on the busses

void HostedBus::prepare (double sampleRate, int blockSize, bool reprepare)
{
    sr = sampleRate; block = juce::jmax (32, blockSize);
    const juce::SpinLock::ScopedLockType sl (lock);   // the audio thread uses 'buffer' under this lock too
    if (instance != nullptr && reprepare)
    {
        instance->releaseResources();
        instance->prepareToPlay (sr, block);
        latency.store (instance->getLatencySamples());
    }
    const int ch = instance != nullptr ? juce::jmax (instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()) : 2;
    buffer.setSize (juce::jmax (2, ch), block, false, true, false);
}

bool HostedBus::processInsert (float* L, float* R, int n)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || instance == nullptr)
        return false;
    const int inCh = instance->getTotalNumInputChannels(), outCh = instance->getTotalNumOutputChannels();
    const int ch = juce::jmax (1, inCh, outCh);
    if (ch > buffer.getNumChannels())
        return false;   // never allocate here: wait for the next prepare
    for (int off = 0; off < n; off += block)
    {
        const int m = juce::jmin (block, n - off);
        buffer.setSize (ch, m, false, false, true);
        buffer.clear();
        if (inCh >= 2) { buffer.copyFrom (0, 0, L + off, m); buffer.copyFrom (1, 0, R + off, m); }
        else if (inCh == 1) { buffer.copyFrom (0, 0, L + off, m, 0.5f); buffer.addFrom (0, 0, R + off, m, 0.5f); }
        instance->processBlock (buffer, midi);
        midi.clear();
        if (outCh >= 2) { std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + m, L + off);
                          std::copy (buffer.getReadPointer (1), buffer.getReadPointer (1) + m, R + off); }
        else if (outCh == 1) { std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + m, L + off);
                               std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + m, R + off); }
    }
    latency.store (instance->getLatencySamples());
    return true;
}

juce::Array<juce::File> PercForgeProcessor::findBusPlugins() const
{
    juce::Array<juce::File> found;
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    juce::Array<juce::File> dirs;
   #if JUCE_WINDOWS
    dirs.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files").getChildFile ("VST3"));
    dirs.add (juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Programs").getChildFile ("Common").getChildFile ("VST3"));
   #elif JUCE_MAC
    dirs.add (juce::File ("/Library/Audio/Plug-Ins/VST3"));
    dirs.add (home.getChildFile ("Library/Audio/Plug-Ins/VST3"));
   #else
    dirs.add (home.getChildFile (".vst3")); dirs.add (juce::File ("/usr/lib/vst3")); dirs.add (juce::File ("/usr/local/lib/vst3"));
   #endif
    for (const auto& dir : dirs)
        if (dir.isDirectory())
            for (const auto& f : dir.findChildFiles (juce::File::findFilesAndDirectories, false, "*.vst3"))
                if (! f.getFileName().containsIgnoreCase ("PercForge"))   // never load ourselves
                    found.add (f);
    std::sort (found.begin(), found.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareIgnoreCase (b.getFileName()) < 0; });
    return found;
}

juce::String PercForgeProcessor::loadBusPlugin (int bus, const juce::File& vst3, const juce::MemoryBlock* state)
{
    if (vst3.getFileName().containsIgnoreCase ("PercForge"))
        return "PercForge can't load itself onto its own bus";
    juce::OwnedArray<juce::PluginDescription> types;
    for (auto* format : pluginFormats.getFormats())
        if (format->fileMightContainThisPluginType (vst3.getFullPathName()))
            format->findAllTypesForFile (types, vst3.getFullPathName());
    if (types.isEmpty())
        return vst3.getFileName() + ": couldn't read the plugin";
    for (auto* t : types)                       // prefer an effect over an instrument
        if (! t->isInstrument)
            return loadBusPlugin (bus, *t, state);
    return loadBusPlugin (bus, *types[0], state);
}

juce::String PercForgeProcessor::loadBusPlugin (int bus, const juce::PluginDescription& desc, const juce::MemoryBlock* state)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    if (! juce::isPositiveAndBelow (bus, perc::kNumBuses)) return "No such bus";
    // In the LV2 build JUCE runs its own message thread: closing a project with a hosted JUCE plugin can then hang
    // (the same trouble PedalForge's FX Loop had), so only the VST3 PercForge hosts.
    if (! canHostPlugins())
        return "Plugins on the busses work in the VST3 PercForge: load that one instead of the LV2";
    auto& bp = busPlugs[(size_t) bus];
    juce::String error;
    const double sr = getSampleRate() > 0 ? getSampleRate() : 48000.0;
    const int bs = juce::jmax (32, getBlockSize() > 0 ? getBlockSize() : 512);
    auto inst = pluginFormats.createPluginInstance (desc, sr, bs, error);
    if (inst == nullptr)
        return error.isNotEmpty() ? error : juce::String ("Couldn't load ") + desc.name;

    juce::AudioProcessor::BusesLayout stereo;   // ask for stereo in/out if the plugin can do it
    stereo.inputBuses.add (juce::AudioChannelSet::stereo());
    stereo.outputBuses.add (juce::AudioChannelSet::stereo());
    if (inst->getBusCount (true) == 1 && inst->getBusCount (false) == 1 && inst->checkBusesLayoutSupported (stereo))
        inst->setBusesLayout (stereo);
    inst->prepareToPlay (sr, bs);
    if (state != nullptr && state->getSize() > 0)
        inst->setStateInformation (state->getData(), (int) state->getSize());

    busWindows[(size_t) bus].reset();
    {
        const juce::ScopedLock stl (bp.stateLock);
        const juce::SpinLock::ScopedLockType sl (bp.lock);
        std::swap (bp.instance, inst);
        bp.latency.store (bp.instance->getLatencySamples());
    }
    bp.prepare (sr, bs, false);   // already prepared above (sizes the buffer for its channels)
    if (inst != nullptr) inst->releaseResources();   // the previous plugin, freed at the end of this scope
    bp.desc = desc;
    bp.loaded.store (true);
    updateLatency();
    return {};
}

void PercForgeProcessor::unloadBusPlugin (int bus)
{
    if (! juce::isPositiveAndBelow (bus, perc::kNumBuses)) return;
    auto& bp = busPlugs[(size_t) bus];
    busWindows[(size_t) bus].reset();
    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock stl (bp.stateLock);
        const juce::SpinLock::ScopedLockType sl (bp.lock);
        bp.loaded.store (false);
        std::swap (old, bp.instance);
        bp.latency.store (0);
    }
    if (old != nullptr) old->releaseResources();   // destroyed at the end of this function, outside the locks
    bp.desc = {};
    bp.bypassed.store (false);
    updateLatency();
}

void PercForgeProcessor::showBusPluginWindow (int bus)
{
    auto& bp = busPlugs[(size_t) bus];
    if (bp.instance == nullptr)
        return;
    auto& w = busWindows[(size_t) bus];
    if (w == nullptr)
    {
        auto* ed = bp.instance->createEditorIfNeeded();
        if (ed == nullptr)
            ed = new juce::GenericAudioProcessorEditor (*bp.instance);
        w = std::make_unique<BusPluginWindow> (juce::String (perc::busName (bus)) + " bus: " + bp.desc.name, ed);
    }
    w->setVisible (true);
    w->toFront (true);
}

// saved with the project: which plugin, on or off, and its settings
juce::ValueTree PercForgeProcessor::saveBusPlugs()
{
    {
        const juce::ScopedLock pl (pendingLock);
        if (pendingBusPlugs.isValid())
            return pendingBusPlugs.createCopy();   // not loaded yet: keep what the project had
    }
    juce::ValueTree t ("BUSPLUGS");
    for (int b = 0; b < perc::kNumBuses; ++b)
    {
        auto& bp = busPlugs[(size_t) b];
        const juce::ScopedLock stl (bp.stateLock);
        if (bp.instance == nullptr) continue;
        juce::ValueTree e ("P");
        e.setProperty ("bus", b, nullptr);
        e.setProperty ("on", ! bp.bypassed.load(), nullptr);
        if (auto xml = bp.desc.createXml())
            e.setProperty ("desc", xml->toString (juce::XmlElement::TextFormat().singleLine()), nullptr);
        juce::MemoryBlock mb;
        bp.instance->getStateInformation (mb);
        e.setProperty ("state", mb.toBase64Encoding(), nullptr);
        t.appendChild (e, nullptr);
    }
    return t;
}

void PercForgeProcessor::restoreBusPlugs (const juce::ValueTree& tree)
{
    std::array<bool, perc::kNumBuses> wanted {};
    for (const auto& e : tree)
    {
        const int b = e.getProperty ("bus", -1);
        if (! juce::isPositiveAndBelow (b, perc::kNumBuses)) continue;
        juce::PluginDescription desc;
        if (auto xml = juce::parseXML (e.getProperty ("desc").toString()))
            desc.loadFromXml (*xml);
        juce::MemoryBlock mb;
        mb.fromBase64Encoding (e.getProperty ("state").toString());
        const auto err = loadBusPlugin (b, desc, &mb);
        if (err.isEmpty())
        {
            busPlugs[(size_t) b].bypassed.store (! (bool) e.getProperty ("on", true));
            wanted[(size_t) b] = true;
        }
        else
            juce::Logger::outputDebugString ("[PercForge] " + juce::String (perc::busName (b)) + " bus plugin: " + err);
    }
    for (int b = 0; b < perc::kNumBuses; ++b)
        if (! wanted[(size_t) b] && hasBusPlugin (b)) unloadBusPlugin (b);
    updateLatency();
}

void PercForgeProcessor::syncParams()
{
    for (int pad = 0; pad < perc::kNumPads; ++pad)
        for (int f = 0; f < perc::kNumSpecs; ++f)
            perc::setField (engine.pads[(size_t) pad], f, raw[pad][f]->load());
    engine.spaceSize  = spaceSizeRaw->load();
    engine.spaceDark  = spaceDarkRaw->load();
    engine.spaceLevel = spaceLevelRaw->load();
    engine.glue       = glueRaw->load();
    engine.harder     = harderRaw->load() * 0.01f;
    engine.snareBuzz  = buzzRaw->load();
    engine.cymbalSpots = spotsRaw->load();
    engine.kickPunch  = punchRaw->load();
    engine.monoBassHz = monoBassRaw->load();
    for (int b = 0; b < perc::kNumBuses; ++b)
        engine.busHarder[(size_t) b] = busHarderRaw[(size_t) b]->load() * 0.01f;
    for (int m = 0; m < 3; ++m)   // -40 = off
        engine.micLevelDb[m] = micRaw[m]->load() <= -39.9f ? -200.0f : micRaw[m]->load();
    for (int b = 0; b < perc::kNumBuses; ++b)
    {
        auto& bp = engine.buses[(size_t) b];
        float* f[kNumBusSpecs] { &bp.eqLow, &bp.eqMidFreq, &bp.eqMid, &bp.eqHigh, &bp.compThresh, &bp.compRatio,
                                 &bp.compAttack, &bp.compRelease, &bp.compMakeup, &bp.level, &bp.pan, &bp.room };
        for (int k = 0; k < kNumBusSpecs; ++k) *f[k] = busRaw[b][k]->load();
    }
}

void PercForgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    // the trigger input is read before the buffer is cleared (input and output share channels)
    const int trigHits = collectTriggers (buffer, numSamples);
    buffer.clear();

    if (scratch.getNumSamples() < numSamples)
        scratch.setSize (2, numSamples, false, false, true);
    scratch.clear();


    syncParams();

    for (int pad = 0; pad < perc::kNumPads; ++pad)
        if (const float v = pendingAudition[(size_t) pad].exchange (0.0f); v > 0.0f)
            engine.triggerPad (pad, v);

    float* L = scratch.getWritePointer (0);
    float* R = scratch.getWritePointer (1);

    // Separate outputs: a bus (or the room) set to its own output goes there when the host uses that output;
    // otherwise it stays on the main output, so nothing goes silent.
    perc::Engine::Outs outs;
    bool anyOwn = false;
    const bool roomy = outScratch.getNumSamples() >= numSamples && (int) gainScratch.size() >= numSamples;
    for (int k = 0; k < perc::Engine::kNumOuts; ++k)
    {
        const int busIndex = k + 1;
        bool live = false;
        if (roomy && ownOutput[(size_t) k].load() && busIndex < getBusCount (false))
            if (auto* bus = getBus (false, busIndex); bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() == 2)
                live = true;
        outLive[(size_t) k].store (live);
        if (live)
        {
            outs.L[k] = outScratch.getWritePointer (2 * k);
            outs.R[k] = outScratch.getWritePointer (2 * k + 1);
            juce::FloatVectorOperations::clear (outs.L[k], numSamples);
            juce::FloatVectorOperations::clear (outs.R[k], numSamples);
            anyOwn = true;
        }
    }
    auto renderTo = [&] (int from, int count)
    {
        if (! anyOwn) { engine.render (L + from, R + from, count); return; }
        perc::Engine::Outs o = outs;
        for (int k = 0; k < perc::Engine::kNumOuts; ++k)
            if (o.L[k] != nullptr) { o.L[k] += from; o.R[k] += from; }
        engine.render (L + from, R + from, count, &o);
    };

    bool songPlaying = false, recording = false;
    double blockPpq = -1.0;   // the song position at this block's start (quarters), -1 = none
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            if (const auto bpm = pos->getBpm())
                hostBpm.store (*bpm);
            songPlaying = pos->getIsPlaying();
            recording = pos->getIsRecording();
            if (songPlaying && pos->getPpqPosition().hasValue() && pos->getBpm().hasValue())
                blockPpq = *pos->getPpqPosition();
            // the hits heard for "kick follows the band", as host quarter notes
            const auto ppq = pos->getPpqPosition();
            if (listenCount > 0 && songPlaying && ppq.hasValue() && pos->getBpm().hasValue())
            {
                if (listenBarStart.load() < 0.0)
                {
                    listenBarStart.store (pos->getPpqPositionOfLastBarStart().orFallback (std::floor (*ppq / 4.0) * 4.0));
                    if (const auto sig = pos->getTimeSignature()) listenBarLen.store (sig->numerator * 4.0 / juce::jmax (1, sig->denominator));
                }
                std::sort (listenOffsets.begin(), listenOffsets.begin() + listenCount);
                for (int i = 0; i < listenCount; ++i)
                {
                    const int w = listenWrite.load();
                    if (w >= kListenMax) break;
                    const double at = *ppq + listenOffsets[(size_t) i] / listenSr * *pos->getBpm() / 60.0;
                    if (w > 0 && at - listenRing[(size_t) w - 1] < 0.1 * *pos->getBpm() / 60.0) continue;   // one note, heard twice
                    listenRing[(size_t) w] = at;
                    listenWrite.store (w + 1);
                }
            }
        }

    // this block's hits: the host's MIDI and a groove previewed from the Grooves page, in time order
    using Ev = perc::Humanizer::Event;
    std::array<Ev, 1024> evs;
    int ne = 0;
    float livePedal = engine.hatPedal;   // the pedal as it is at each MIDI message of this block
    std::array<std::array<int, 3>, 64> played;   // practice: when, note, velocity (x 1000) of your notes this block
    int numPlayed = 0;
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        const int when = juce::jlimit (0, numSamples - 1, meta.samplePosition);
        if (msg.isController() && msg.getControllerNumber() == 4 && ne < (int) evs.size())   // hi-hat pedal
        {
            livePedal = (float) msg.getControllerValue() / 127.0f;
            hatPedalSeen = true;
            evs[(size_t) ne++] = { when, 1, 0, livePedal };
        }
        if (msg.isNoteOn())
        {
            // MIDI In: the note moved first (so Learn and the MIDI map see what plays), the velocity after the map
            const int inNote = shiftedNote (msg.getNoteNumber());
            int lp = learnPad.load();
            if (lp >= 0 && learnPad.compare_exchange_strong (lp, -1))
                learnedNote.store ((lp << 8) | inNote);
            const int mapped = noteMap[(size_t) inNote].load (std::memory_order_relaxed);
            const int note = mapped >= 0 ? mapped : inNote;
            if (numPlayed < (int) played.size())
                played[(size_t) numPlayed++] = { when, note, (int) (msg.getFloatVelocity() * 1000.0f) };
            // a live open-hat stroke with a pedal (CC4) plays as open / half-open / closed by where the pedal is
            const int openHat = (int) engine.pads[6].note;
            if (hatPedalSeen && note == openHat && ne < (int) evs.size())
            {
                const int pad = engine.livePadForOpenHat (livePedal);
                evs[(size_t) ne++] = { when, pad == 6 ? 0 : 3, pad == 6 ? note : pad, inVelocity (pad, msg.getFloatVelocity()) };
            }
            else if (ne < (int) evs.size())
                evs[(size_t) ne++] = { when, 0, note, inVelocity (padForNote (note), msg.getFloatVelocity()) };
        }
        else if (msg.isAftertouch() && msg.getAfterTouchValue() >= 64 && ne < (int) evs.size())
        {
            // e-drum cymbal grabbed (polyphonic aftertouch): choke it
            const int inNote = shiftedNote (msg.getNoteNumber());
            const int mapped = noteMap[(size_t) inNote].load (std::memory_order_relaxed);
            evs[(size_t) ne++] = { when, 2, mapped >= 0 ? mapped : inNote, 0.0f };
        }
    }
    // konnakol for the notes you send (no groove previewing): counted inside the song's beat while it plays, else
    // from the first note after a pause (that one = Ta) at the song's tempo
    if (numPlayed > 0 && groovePlayer.audioSeq() == nullptr)
    {
        const double sr = getSampleRate(), bpm = hostBpm.load() > 20.0 ? hostBpm.load() : 120.0;
        const double qps = bpm / 60.0 / sr;   // quarters a sample
        const float lvl = speakLevel.load (std::memory_order_relaxed);
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < numPlayed; ++i)
        {
            const int when = played[(size_t) i][0];
            const double t = liveClock + when;
            if (blockPpq < 0.0 && (t - liveLast) * qps > 2.0) { livePhrase = t; liveCounter.reset(); }
            liveLast = t;
            const double beat = blockPpq >= 0.0 ? blockPpq + when * qps : (t - livePhrase) * qps;
            if (const char* say = liveCounter.at (beat, 0.03 * sr * qps))
            {
                const int w = liveSayWrite.load (std::memory_order_relaxed);
                liveSayRing[(size_t) (w % kLiveSayRing)] = { nowMs + when / sr * 1000.0, say };
                liveSayWrite.store (w + 1, std::memory_order_release);
                if (lvl > 0.0f)
                {
                    const float vel = (float) played[(size_t) i][2] * 0.001f;
                    const float syl = (float) juce::jlimit (0.08, 0.24, 0.5 * 60.0 / bpm);
                    speaker.say (say, when, syl, lvl * (0.6f + 0.4f * vel), vel > 0.8f);
                }
            }
        }
    }
    liveClock += numSamples;

    {
        std::array<perc::GroovePlayer::Hit, 512> grooveHits;
        if (jam.listening.load())   // the jam keeps the groove on the tempo it hears (the ear has heard this block)
            jam.drive.process (groovePlayer, (double) jam.ear.total.load() - numSamples, numSamples, getSampleRate());
        // practice: where in the groove each of your notes fell (before collect() moves the groove on)
        if (numPlayed > 0 && practiceOn.load (std::memory_order_relaxed))
            if (const auto* sq = groovePlayer.audioSeq(); sq != nullptr && sq->length > 0.0)
            {
                const double t0 = groovePlayer.timeNow(), r = groovePlayer.speed(), sr = getSampleRate();
                for (int i = 0; i < numPlayed; ++i)
                {
                    const auto& pl = played[(size_t) i];
                    const int w = practiceWrite.load (std::memory_order_relaxed);
                    practiceRing[(size_t) (w % kPracticeRing)] = { sq, std::fmod (t0 + pl[0] / sr * r, sq->length), pl[1], (float) pl[2] * 0.001f };
                    practiceWrite.store (w + 1, std::memory_order_release);
                }
            }
        const auto* sayingSeq = groovePlayer.audioSeq();
        const int numGrooveHits = groovePlayer.collect (getSampleRate(), numSamples, grooveHits.data(), (int) grooveHits.size());
        // konnakol out loud: each syllable once (several drums may play the same stroke)
        if (const float lvl = speakLevel.load (std::memory_order_relaxed); lvl > 0.0f && sayingSeq != nullptr)
        {
            const float syl = (float) juce::jlimit (0.08, 0.24, 0.5 * 60.0 / juce::jmax (30.0, sayingSeq->bpm));
            int lastOffset = -1000;
            for (int i = 0; i < numGrooveHits; ++i)
                if (const auto& gh = grooveHits[(size_t) i]; gh.say != nullptr && gh.offset - lastOffset > 64)
                {
                    lastOffset = gh.offset;
                    speaker.say (gh.say, gh.offset, syl, lvl * (0.6f + 0.4f * gh.velocity), gh.velocity > 0.8f);
                }
        }
        for (int i = 0; i < numGrooveHits && ne < (int) evs.size(); ++i)
            if (! laneSilent[(size_t) (grooveHits[(size_t) i].note & 127)].load (std::memory_order_relaxed))   // muted / not soloed lanes
                evs[(size_t) ne++] = { grooveHits[(size_t) i].offset, 0, grooveHits[(size_t) i].note, grooveHits[(size_t) i].velocity };
        std::stable_sort (evs.begin(), evs.begin() + ne, [] (const Ev& x, const Ev& y) { return x.offset < y.offset; });
    }

    // Humanize: every hit goes through the queue (lookahead +/- its variation); switched off, what is queued plays now
    if (humOnRaw->load() > 0.5f)
    {
        perc::HumanizeParams hp;
        float* f[] { &hp.timingMs, &hp.feelMs, &hp.snareMs, &hp.hatsMs, &hp.kickTight, &hp.velPct, &hp.driftPct,
                     &hp.strengthPct, &hp.repeatPct, &hp.lookMs };
        for (size_t i = 0; i < kHumanSpecs.size(); ++i) *f[i] = humRaw[i]->load();
        // Song stopped or recording = someone playing live: no delay (only the song's MIDI is sent early by the
        // lookahead), so only the velocity is humanized. Hits still queued from the song come out at once.
        if (! songPlaying || recording)
            hp.timingMs = hp.feelMs = hp.snareMs = hp.hatsMs = hp.lookMs = 0.0f;
        for (int i = 0; i < ne; ++i)
            humanizer.add (evs[(size_t) i], humanRole (evs[(size_t) i]), hp);
        ne = humanizer.collect (numSamples, evs.data(), (int) evs.size());
    }
    else if (humanizer.hasPending())
    {
        std::array<Ev, 1024> queued;
        const int nq = humanizer.collect (1, queued.data(), (int) queued.size());   // everything still waiting
        for (int i = 0; i < nq && ne < (int) evs.size(); ++i)
            evs[(size_t) ne++] = { 0, queued[(size_t) i].type, queued[(size_t) i].note, queued[(size_t) i].value };
        std::stable_sort (evs.begin(), evs.begin() + ne, [] (const Ev& x, const Ev& y) { return x.offset < y.offset; });
        humanizer.reset();
    }

    // hits found in the Trigger input (already played by a person: not humanized)
    for (int i = 0; i < trigHits && ne < (int) evs.size(); ++i)
        evs[(size_t) ne++] = { trigFound[(size_t) i].offset, 3, trigFound[(size_t) i].pad, trigFound[(size_t) i].velocity };
    if (trigHits > 0)
        std::stable_sort (evs.begin(), evs.begin() + ne, [] (const Ev& x, const Ev& y) { return x.offset < y.offset; });

    int pos = 0;
    for (int i = 0; i < ne; ++i)
    {
        const auto& e = evs[(size_t) i];
        if (e.offset > pos)
        {
            renderTo (pos, e.offset - pos);
            pos = e.offset;
        }
        if (e.type == 1)      engine.setHatPedal (e.value);
        else if (e.type == 2) engine.chokeNote (e.note);
        else if (e.type == 3) engine.triggerPad (e.note, e.value);
        else                  engine.noteOn (e.note, e.value);
    }
    if (pos < numSamples)
        renderTo (pos, numSamples - pos);

    // the spoken syllables, on the main output only (both sides)
    if ((int) speakBuf.size() >= numSamples)
    {
        std::fill (speakBuf.begin(), speakBuf.begin() + numSamples, 0.0f);
        speaker.render (speakBuf.data(), numSamples);
        for (int i = 0; i < numSamples; ++i) { L[i] += speakBuf[(size_t) i]; R[i] += speakBuf[(size_t) i]; }
    }

    engine.publishSampleUse();

    masterGain.setTargetValue (juce::Decibels::decibelsToGain (masterRaw->load()));
    auto mainOut = getBusBuffer (buffer, false, 0);   // the other channels belong to the separate outputs
    if (mainOut.getNumChannels() == 0) return;
    const bool stereo = mainOut.getNumChannels() > 1;
    float* outL = mainOut.getWritePointer (0);
    float* outR = stereo ? mainOut.getWritePointer (1) : nullptr;
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = masterGain.getNextValue();
        if (anyOwn) gainScratch[(size_t) i] = g;
        const float l = std::tanh (L[i] * g);
        const float r = std::tanh (R[i] * g);
        if (stereo) { outL[i] = l; outR[i] = r; }
        else        { outL[i] = 0.5f * (l + r); }
    }
    // the separate outputs get the same master level and soft limit as the main one
    if (anyOwn)
        for (int k = 0; k < perc::Engine::kNumOuts; ++k)
            if (outs.L[k] != nullptr)
            {
                auto bus = getBusBuffer (buffer, false, k + 1);
                float* dl = bus.getWritePointer (0);
                float* dr = bus.getWritePointer (1);
                for (int i = 0; i < numSamples; ++i)
                {
                    const float g = gainScratch[(size_t) i];
                    dl[i] = std::tanh (outs.L[k][i] * g);
                    dr[i] = std::tanh (outs.R[k][i] * g);
                }
            }
    (void) trigHits;
}

// Drum replacement: the hits in the Trigger input's channels (lane 1 = left / mono, lane 2 = right)
int PercForgeProcessor::collectTriggers (juce::AudioBuffer<float>& buffer, int numSamples)
{
    listenCount = 0;
    const bool jamming = jam.listening.load();
    if (getBusCount (true) == 0 || ! getBus (true, 0)->isEnabled())
    {
        // the jam's clock keeps running on silence (and the Jam tab says the input isn't connected)
        if (jamming)
        {
            jam.noInput.store (true);
            static const float zeros[256] {};
            for (int i = 0; i < numSamples; i += 256) jam.ear.process (zeros, nullptr, juce::jmin (256, numSamples - i));
        }
        return 0;
    }
    auto in = getBusBuffer (buffer, true, 0);
    if (jamming)
    {
        // your playing goes to the jam's ear only (the trigger lanes would play drums on every strum)
        jam.noInput.store (false);
        jam.ear.process (in.getReadPointer (0), in.getNumChannels() > 1 ? in.getReadPointer (1) : nullptr, numSamples);
        return 0;
    }
    int found = 0;
    if (listening.load())
    {
        // the band's hits (bass, guitar...): both channels, merged when they land together
        perc::TriggerParams lp;
        lp.pad = 0;
        lp.threshDb = trigRaw[0][1]->load();
        lp.retrigMs = 100.0f;
        for (int c = 0; c < juce::jmin (2, in.getNumChannels()); ++c)
        {
            std::array<perc::TriggerLane::Hit, 16> hits;
            const int n = listenLanes[(size_t) c].process (in.getReadPointer (c), numSamples, lp, hits.data(), (int) hits.size());
            for (int i = 0; i < n && listenCount < (int) listenOffsets.size(); ++i)
            {
                bool near = false;
                for (int k = 0; k < listenCount; ++k) near = near || std::abs (listenOffsets[(size_t) k] - hits[(size_t) i].offset) < (int) (0.03 * listenSr);
                if (! near) listenOffsets[(size_t) listenCount++] = hits[(size_t) i].offset;
            }
        }
    }
    for (int l = 0; l < kNumTrigLanes && l < in.getNumChannels(); ++l)
    {
        perc::TriggerParams tp;
        tp.pad = (int) trigRaw[(size_t) l][0]->load() - 1;
        tp.threshDb = trigRaw[(size_t) l][1]->load();
        tp.retrigMs = trigRaw[(size_t) l][2]->load();
        tp.dynamics = trigRaw[(size_t) l][3]->load();
        std::array<perc::TriggerLane::Hit, 32> hits;
        const int c = trigLanes[(size_t) l].process (in.getReadPointer (l), numSamples, tp, hits.data(), (int) hits.size());
        for (int i = 0; i < c && found < (int) trigFound.size(); ++i)
            trigFound[(size_t) found++] = { hits[(size_t) i].offset, tp.pad, hits[(size_t) i].velocity };
    }
    return found;
}

// ---- separate outputs (message thread): saved as the state property "busOut" ("0101000": the busses, then the room)
void PercForgeProcessor::setOwnOutput (int k, bool on)
{
    if (! juce::isPositiveAndBelow (k, perc::Engine::kNumOuts)) return;
    ownOutput[(size_t) k].store (on);
    juce::String flags;
    for (const auto& o : ownOutput) flags << (o.load() ? "1" : "0");
    apvts.state.setProperty ("busOut", flags, nullptr);
}

void PercForgeProcessor::loadOwnOutputs()
{
    const auto flags = apvts.state.getProperty ("busOut", "").toString();
    for (int k = 0; k < perc::Engine::kNumOuts; ++k)
        ownOutput[(size_t) k].store (flags[k] == '1');
}

// which humanize group a note belongs to: the group bus of the first pad it plays (General MIDI ride notes count as hats,
// like the old REAPER script)
perc::HumanRole PercForgeProcessor::humanRole (const perc::Humanizer::Event& e) const
{
    if (e.type == 3 && e.note >= 0 && e.note < perc::kNumPads && engine.pads[(size_t) e.note].bus == 3)
        return perc::HumanRole::hats;   // a live hi-hat stroke sent straight to its pad (pedal position)
    if (e.type != 0) return perc::HumanRole::other;
    if (e.note == 51 || e.note == 53 || e.note == 59) return perc::HumanRole::hats;
    for (int p = 0; p < perc::kNumPads; ++p)
        if (engine.pads[(size_t) p].note == e.note)
            switch (engine.pads[(size_t) p].bus)
            {
                case 0:  return perc::HumanRole::kick;
                case 1:  return perc::HumanRole::snare;
                case 3:  return perc::HumanRole::hats;
                default: return perc::HumanRole::other;
            }
    return perc::HumanRole::other;
}

// ------------------------------------------------------------------ message-thread housekeeping

void PercForgeProcessor::timerCallback()
{
    jam.tick (groovePlayer, getSampleRate() > 0.0 ? getSampleRate() : 48000.0);
    {
        // bus plugins of a project that was opened on another thread: plugins are created on this one
        juce::ValueTree pending;
        {
            const juce::ScopedLock pl (pendingLock);
            std::swap (pending, pendingBusPlugs);
        }
        if (pending.isValid())
            restoreBusPlugs (pending);
    }
    updateLatency();
    // finish MIDI learn
    // finish MIDI learn: the note heard now plays that pad (a MIDI map entry; the pad keeps its own note too)
    const int learned = learnedNote.exchange (-1);
    if (learned >= 0)
    {
        const int pad = learned >> 8, note = learned & 0x7f;
        const int padNote = (int) raw[pad][perc::fieldIndex ("note")]->load();
        juce::StringArray pairs;
        for (const auto& t : juce::StringArray::fromTokens (getMidiMapPairs(), " ", ""))
            if (t.upToFirstOccurrenceOf (">", false, false).getIntValue() != note) pairs.add (t);
        if (note != padNote) pairs.add (juce::String (note) + ">" + juce::String (padNote));
        setMidiMap (pairs.joinIntoString (" "), "Custom");
    }

    // grooves the audio thread no longer plays (or is about to) can go
    {
        // the queued one first: the audio thread may move it to "playing" between the two reads
        const auto* queued = groovePlayer.queued();
        const auto* playing = groovePlayer.nowPlaying();
        const auto* wanted = groovePlayer.requested();
        grooveKeep.erase (std::remove_if (grooveKeep.begin(), grooveKeep.end(),
                                          [&] (const auto& sq) { return sq.get() != playing && sq.get() != wanted && sq.get() != queued; }),
                          grooveKeep.end());
    }

    // a real kit finished loading in the background: put it onto the pads
    std::unique_ptr<LoadedKit> kit;
    {
        const juce::ScopedLock sl (kitLock);
        kit = std::move (pendingKit);
    }
    if (kit != nullptr)
        applyKit (*kit);

    freeOldSets();
}

// ------------------------------------------------------------------ pads, kits, crafting

juce::String PercForgeProcessor::getPadName (int pad) const
{
    return apvts.state.getProperty ("padName" + juce::String (pad), "Pad " + juce::String (pad + 1)).toString();
}

void PercForgeProcessor::setPadName (int pad, const juce::String& name)
{
    apvts.state.setProperty ("padName" + juce::String (pad), name, nullptr);
}

void PercForgeProcessor::applyPad (int pad, const perc::PadParams& prm, bool includeTriggerAndSample)
{
    for (int f = 0; f < perc::kNumSpecs; ++f)
    {
        if (! perc::kSpecs[f].fromTemplate && ! includeTriggerAndSample)
            continue;
        if (auto* p = apvts.getParameter (paramId (pad, f)))
            p->setValueNotifyingHost (p->convertTo0to1 (perc::getField (prm, f)));
    }
}

const juce::String PercForgeProcessor::getProgramName (int index)
{
    if (juce::isPositiveAndBelow (index, getNumPrograms()))
        return perc::kits()[(size_t) index].name;
    return {};
}

void PercForgeProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;
    currentKit = index;
    for (int pad = 0; pad < perc::kNumPads; ++pad)
    {
        const auto prm = perc::kitPad (index, pad);
        applyPad (pad, prm, false);
        for (const char* id : { "note", "choke" })
        {
            const int f = perc::fieldIndex (id);
            if (auto* p = apvts.getParameter (paramId (pad, f)))
                p->setValueNotifyingHost (p->convertTo0to1 (perc::getField (prm, f)));
        }
        setPadName (pad, perc::kitPadName (index, pad));
    }

    // each kit brings its own room
    const auto& kit = perc::kits()[(size_t) index];
    for (auto [id, v] : { std::pair<const char*, float> { "spaceSize", kit.spaceSize },
                          std::pair<const char*, float> { "spaceDark", kit.spaceDark },
                          std::pair<const char*, float> { "spaceLevel", kit.spaceLevel } })
        if (auto* prm = apvts.getParameter (id))
            prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

void PercForgeProcessor::loadSoundIntoPad (int pad, int templateIndex)
{
    const auto& t = perc::templates()[(size_t) templateIndex];
    applyPad (pad, t.params, false);
    setPadName (pad, t.name);
}

void PercForgeProcessor::mutatePad (int pad, float amount)
{
    for (int f = 0; f < perc::kNumSpecs; ++f)
    {
        const juce::String id (perc::kSpecs[f].id);
        if (! perc::kSpecs[f].fromTemplate || id == "level")
            continue;
        if (auto* p = apvts.getParameter (paramId (pad, f)))
        {
            const float v = p->getValue() + (random.nextFloat() * 2.0f - 1.0f) * amount;
            p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
        }
    }
    auto name = getPadName (pad);
    if (! name.endsWithChar ('*'))
        setPadName (pad, name + "*");
}

void PercForgeProcessor::randomizePad (int pad)
{
    const int t = random.nextInt ((int) perc::templates().size());
    loadSoundIntoPad (pad, t);
    mutatePad (pad, 0.3f);
}

void PercForgeProcessor::copyPad (int pad)
{
    for (int f = 0; f < perc::kNumSpecs; ++f)
        if (auto* p = apvts.getParameter (paramId (pad, f)))
            clipboard.values[(size_t) f] = p->getValue();
    clipboard.name = getPadName (pad);
    clipboard.samples = sampleModel[(size_t) pad];
    clipboard.valid = true;
}

void PercForgeProcessor::pastePad (int pad)
{
    if (! clipboard.valid)
        return;
    for (int f = 0; f < perc::kNumSpecs; ++f)
    {
        const juce::String id (perc::kSpecs[f].id);
        if (id == "note" || id == "choke")
            continue;
        if (auto* p = apvts.getParameter (paramId (pad, f)))
            p->setValueNotifyingHost (clipboard.values[(size_t) f]);
    }
    setPadName (pad, clipboard.name);
    sampleModel[(size_t) pad] = clipboard.samples;
    publishSamples (pad);
}

// ------------------------------------------------------------------ samples

std::shared_ptr<const perc::Sample> PercForgeProcessor::loadFile (const juce::File& f, juce::String& error)
{
    return loadMono (f, 30.0, error);   // 30 s cap per file
}

std::shared_ptr<perc::Sample> PercForgeProcessor::loadMono (const juce::File& f, double maxSeconds, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (f));
    if (reader == nullptr)
    {
        error << f.getFileName() << ": not a supported audio file\n";
        return nullptr;
    }

    const auto maxSamples = (juce::int64) (reader->sampleRate * maxSeconds);
    const int length = (int) juce::jmin (reader->lengthInSamples, maxSamples);
    if (length <= 1)
    {
        error << f.getFileName() << ": file is empty\n";
        return nullptr;
    }

    const int channels = (int) juce::jmax (1u, reader->numChannels);
    juce::AudioBuffer<float> buf (channels, length);
    reader->read (&buf, 0, length, 0, true, true);

    auto s = std::make_shared<perc::Sample>();
    s->sampleRate = reader->sampleRate;
    s->data.resize ((size_t) length);
    if (channels == 2)   // keep the stereo image (cymbals and overheads): mid + side
    {
        s->side.resize ((size_t) length);
        bool anySide = false;
        for (int i = 0; i < length; ++i)
        {
            const float l = buf.getSample (0, i), r = buf.getSample (1, i);
            s->data[(size_t) i] = 0.5f * (l + r);
            s->side[(size_t) i] = 0.5f * (l - r);
            anySide = anySide || std::abs (l - r) > 1.0e-5f;
        }
        if (! anySide)
            s->side.clear();   // a mono file saved as stereo
        return s;
    }
    for (int i = 0; i < length; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < channels; ++c)
            sum += buf.getSample (c, i);
        s->data[(size_t) i] = sum / (float) channels;
    }
    return s;
}

std::shared_ptr<perc::Sample> PercForgeProcessor::loadMics (const juce::String& micFiles, double maxSeconds, juce::String& error)
{
    static const char* groups[3] { "close", "oh", "room" };
    auto s = std::make_shared<perc::Sample>();
    s->multiMic = true;
    size_t len = 0;
    for (const auto& item : juce::StringArray::fromTokens (micFiles, ";", ""))
    {
        const auto grp = item.upToFirstOccurrenceOf ("=", false, false);
        for (int m = 0; m < 3; ++m)
            if (grp == groups[m])
                if (auto one = loadMono (juce::File (item.fromFirstOccurrenceOf ("=", false, false)), maxSeconds, error))
                {
                    s->sampleRate = one->sampleRate;
                    s->mics[(size_t) m].data = std::move (one->data);
                    s->mics[(size_t) m].side = std::move (one->side);
                    len = std::max (len, s->mics[(size_t) m].data.size());
                }
    }
    if (len < 2)
        return nullptr;
    for (auto& m : s->mics)   // all the same length, so the voice reads them with one position
        if (! m.data.empty())
        {
            m.data.resize (len, 0.0f);
            if (! m.side.empty()) m.side.resize (len, 0.0f);
        }
    return s;
}

juce::String PercForgeProcessor::addSamples (int pad, int bucket, const juce::Array<juce::File>& files)
{
    juce::String error;
    auto& b = sampleModel[(size_t) pad][(size_t) bucket];
    for (const auto& f : files)
        if (auto s = loadFile (f, error))
            b.push_back ({ f, s, -1, -1, -1.0f, 0.0f, {} });
    publishSamples (pad);
    return error.trim();
}

// One slice of a take, with a short fade at the end so it never clicks when cut before the tail is gone
static std::shared_ptr<const perc::Sample> makeSlice (const perc::Sample& take, int start, int end, float vel, float span)
{
    start = juce::jlimit (0, (int) take.data.size(), start);
    end = juce::jlimit (start, (int) take.data.size(), end);
    auto s = std::make_shared<perc::Sample>();
    s->sampleRate = take.sampleRate;
    s->data.assign (take.data.begin() + start, take.data.begin() + end);
    if (! take.side.empty())
        s->side.assign (take.side.begin() + start, take.side.begin() + end);
    const int fade = juce::jmin ((int) s->data.size() / 4, (int) (take.sampleRate * 0.012));
    for (int i = 0; i < fade; ++i)
    {
        const float g = (float) i / (float) fade;
        s->data[s->data.size() - 1 - (size_t) i] *= g;
        if (! s->side.empty())
            s->side[s->side.size() - 1 - (size_t) i] *= g;
    }
    s->recVel = vel;
    s->spanDb = span;
    return s;
}

juce::String PercForgeProcessor::importTake (int pad, const juce::File& file)
{
    juce::String error;
    auto take = loadMono (file, 600.0, error);   // takes can be long: up to 10 minutes
    if (take == nullptr)
        return error.trim();

    const auto hits = perc::multihit::detect (take->data.data(), (int) take->data.size(), take->sampleRate);
    if (hits.empty())
        return file.getFileName() + ": no hits found. Is it one drum, hit several times with a little space between hits?";

    const float span = perc::multihit::spanDb (hits);
    auto& model = sampleModel[(size_t) pad];
    for (auto& b : model) b.clear();
    int perBucket[perc::kNumBuckets] {};
    for (const auto& h : hits)
    {
        const int b = perc::bucketForVelocity ((float) h.velocity / 127.0f);
        ++perBucket[b];
        model[(size_t) b].push_back ({ file, makeSlice (*take, h.start, h.end, (float) h.velocity, span),
                                       h.start, h.end, (float) h.velocity, span, {} });
    }
    publishSamples (pad);

    playSamplesAsRecorded (pad);
    setPadName (pad, file.getFileNameWithoutExtension());

    juce::String msg;
    msg << "Imported " << (int) hits.size() << " hits from " << file.getFileName() << ":";
    for (int b = 0; b < perc::kNumBuckets; ++b)
        msg << " " << perc::bucketName (b) << " " << perBucket[b] << (b < perc::kNumBuckets - 1 ? "," : "");
    return msg;
}

// play the recording as it is: no synth layer, no colouring, gentle extra velocity response
// (the hits already carry their own dynamics)
void PercForgeProcessor::playSamplesAsRecorded (int pad)
{
    for (auto [id, v] : { std::pair<const char*, float> { "synthLevel", 0.0f }, { "sampleLevel", 1.0f }, { "velSens", 0.2f },
                          { "sampleStart", 0.0f }, { "sampleLength", 10000.0f }, { "reverse", 0.0f }, { "sampleTune", 0.0f },
                          { "resMix", 0.0f }, { "fold", 0.0f }, { "crush", 0.0f }, { "drive", 0.0f }, { "lfoAmp", 0.0f },
                          { "lfoPitch", 0.0f }, { "repeats", 0.0f }, { "chaos", 0.0f }, { "attack", 0.0f } })
        if (auto* p = apvts.getParameter (paramId (pad, perc::fieldIndex (id))))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
}

// Undoes playSamplesAsRecorded when a pad goes back to its generated sound (else the synth stays at 0 = silent).
void PercForgeProcessor::playGenerated (int pad, const perc::PadParams& prm)
{
    for (const char* id : { "synthLevel", "sampleLevel", "velSens", "sampleStart", "sampleLength", "reverse", "sampleTune",
                            "resMix", "fold", "crush", "drive", "lfoAmp", "lfoPitch", "repeats", "chaos", "attack" })
    {
        const int f = perc::fieldIndex (id);
        if (auto* p = apvts.getParameter (paramId (pad, f)))
            p->setValueNotifyingHost (p->convertTo0to1 (perc::getField (prm, f)));
    }
}

// ------------------------------------------------------------------ real kits (downloaded on request)

namespace
{
    struct JobThread : juce::Thread
    {
        explicit JobThread (std::function<void (juce::Thread&)> w) : juce::Thread ("PercForge kit"), work (std::move (w)) {}
        void run() override { work (*this); }
        std::function<void (juce::Thread&)> work;
    };
}

void PercForgeProcessor::setKitStatus (realkits::Stage stage, const juce::String& message)
{
    const juce::ScopedLock sl (kitLock);
    kitMessage = message;
    kitStage.store (stage);
}

void PercForgeProcessor::startKitJob (std::function<void (juce::Thread&)> work)
{
    if (isKitBusy())
        return;
    if (kitJob != nullptr)
        kitJob->stopThread (1000);
    kitProgress.store (0.0f);
    kitJob = std::make_unique<JobThread> (std::move (work));
    kitJob->startThread();
}

void PercForgeProcessor::packFailed (const juce::String& packId, const juce::String& message)
{
    {
        const juce::ScopedLock sl (kitLock);
        packErrors[packId] = message;
        dlPack.clear();
    }
    setKitStatus (realkits::Stage::failed, message);
}

PercForgeProcessor::DownloadInfo PercForgeProcessor::getDownloadInfo() const
{
    DownloadInfo d;
    {
        const juce::ScopedLock sl (kitLock);
        d.packId = dlPack;
    }
    d.got = dlGot.load();
    d.total = dlTotal.load();
    d.bytesPerSec = dlRate.load();
    return d;
}

juce::String PercForgeProcessor::getPackError (const juce::String& packId) const
{
    const juce::ScopedLock sl (kitLock);
    const auto it = packErrors.find (packId);
    return it != packErrors.end() ? it->second : juce::String();
}

namespace
{
    juce::String packDisplayName (const juce::String& packId)
    {
        if (packId == PercForgeProcessor::kVoicePack) return "Konnakol voice";
        const bool full = packId.endsWith ("-full");
        const auto* info = realkits::findPack (full ? packId.dropLastCharacters (5) : packId);
        return (info != nullptr ? juce::String (info->name) : packId) + (full ? " Full" : "");
    }
}

// Downloads and unpacks one pack (worker thread). True when it is installed.
bool PercForgeProcessor::installPack (juce::Thread& t, const juce::String& packId)
{
    if (realkits::isInstalled (packId))
        return true;
    const juce::String name = packDisplayName (packId);
    const auto base = realkits::kitsFolder();
    if (! base.createDirectory())
    {
        packFailed (packId, "Could not make the kits folder " + base.getFullPathName());
        return false;
    }
    const auto zip = base.getChildFile (packId + ".zip.part");
    zip.deleteFile();
    {
        const juce::ScopedLock sl (kitLock);
        dlPack = packId;
        packErrors.erase (packId);
    }
    dlGot.store (0);
    dlTotal.store (0);
    dlRate.store (0.0);
    setKitStatus (realkits::Stage::downloading, "Connecting to GitHub for " + name + "...");
    kitProgress.store (0.0f);
    {
        int status = 0;
        auto in = juce::URL (realkits::urlFor (packId)).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                               .withConnectionTimeoutMs (20000)
                                                                               .withNumRedirectsToFollow (10)
                                                                               .withStatusCode (&status));
        if (in == nullptr || status >= 400)
        {
            packFailed (packId, status == 404 && packId == kVoicePack
                                  ? juce::String ("No recorded konnakol voice online yet, so the made-up voice speaks. To use your own: record the "
                                                  "syllables once (see the README, make_voice_pack.py) and use \"Install from zip\".")
                              : status == 404 ? name + " is not on the download server yet. If you have its zip, use \"Install from zip\"."
                              : status >= 400 ? "GitHub answered " + juce::String (status) + " for " + name + ". Try again later."
                                              : "Could not reach GitHub to download " + name + ". Check the internet connection.");
            return false;
        }
        juce::FileOutputStream out (zip);
        if (! out.openedOk())
        {
            packFailed (packId, "Could not write to " + base.getFullPathName());
            return false;
        }
        const auto total = in->getTotalLength();
        dlTotal.store (juce::jmax ((juce::int64) 0, total));
        setKitStatus (realkits::Stage::downloading, "Downloading " + name);
        juce::HeapBlock<char> buf (1 << 16);
        juce::int64 got = 0, rateFrom = 0;
        auto rateTime = juce::Time::getMillisecondCounterHiRes();
        while (! in->isExhausted())
        {
            if (t.threadShouldExit())
            {
                out.flush();
                zip.deleteFile();
                packFailed (packId, "Download of " + name + " cancelled.");
                return false;
            }
            const int n = in->read (buf.get(), 1 << 16);
            if (n <= 0) break;
            if (! out.write (buf.get(), (size_t) n))
            {
                zip.deleteFile();
                packFailed (packId, "The disk is full or not writable: " + base.getFullPathName());
                return false;
            }
            got += n;
            dlGot.store (got);
            kitProgress.store (total > 0 ? (float) got / (float) total : 0.0f);
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (now - rateTime > 1000.0)
            {
                const double r = (double) (got - rateFrom) * 1000.0 / (now - rateTime);
                dlRate.store (dlRate.load() > 0.0 ? 0.6 * dlRate.load() + 0.4 * r : r);
                rateFrom = got;
                rateTime = now;
            }
        }
        out.flush();
        if (got == 0 || (total > 0 && got < total))
        {
            zip.deleteFile();
            packFailed (packId, "The download of " + name + " stopped at " + juce::String ((double) got / 1.0e6, 1)
                                    + " MB. Check the connection and try again.");
            return false;
        }
    }
    const bool ok = unpackPack (packId, name, zip);
    zip.deleteFile();
    return ok;
}

// Unpacks a pack's zip into its folder (worker thread).
bool PercForgeProcessor::unpackPack (const juce::String& packId, const juce::String& name, const juce::File& zip)
{
    setKitStatus (realkits::Stage::unpacking, "Unpacking " + name + "...");
    const auto base = realkits::kitsFolder();
    base.createDirectory();
    const auto tmp = base.getChildFile (packId + ".unpack");
    tmp.deleteRecursively();
    {
        juce::ZipFile z (zip);
        if (z.getNumEntries() == 0 || z.uncompressTo (tmp).failed())
        {
            tmp.deleteRecursively();
            packFailed (packId, "The zip of " + name + " is damaged (or the disk is full). Try again.");
            return false;
        }
    }
    auto root = tmp;   // the zip may hold one top folder
    if (! root.getChildFile ("pack.json").existsAsFile())
        for (const auto& f : tmp.findChildFiles (juce::File::findDirectories, false))
            if (f.getChildFile ("pack.json").existsAsFile()) { root = f; break; }
    if (! root.getChildFile ("pack.json").existsAsFile())
    {
        tmp.deleteRecursively();
        packFailed (packId, "That zip is not a PercForge pack (no pack.json inside).");
        return false;
    }
    const auto dir = realkits::folderFor (packId);
    dir.deleteRecursively();
    if (! root.moveFileTo (dir))
    {
        tmp.deleteRecursively();
        packFailed (packId, "Could not install " + name + " into " + dir.getFullPathName());
        return false;
    }
    tmp.deleteRecursively();
    {
        const juce::ScopedLock sl (kitLock);
        packErrors.erase (packId);
        dlPack.clear();
    }
    return true;
}

// The recorded konnakol voice: read its takes (message thread or the kit job's thread), then hand them to the speaker.
// Sets are kept until the plugin closes, so the audio thread never plays a freed one.
bool PercForgeProcessor::loadVoice()
{
    const auto dir = realkits::folderFor (kVoicePack);
    if (! dir.getChildFile ("pack.json").existsAsFile()) return false;
    auto set = std::make_unique<konnakol::Recorded>();
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    int found = 0;
    for (int i = 0; i < konnakol::kSyllables; ++i)
        for (int loud = 0; loud < 2; ++loud)
        {
            const auto f = dir.getChildFile (juce::String (konnakol::kSyllableNames[i]) + (loud ? "_loud" : "") + ".wav");
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            if (r == nullptr || r->lengthInSamples < 16) continue;
            juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, b.getNumSamples(), 0, true, true);
            auto& take = loud ? set->loud[i] : set->normal[i];
            take.rate = r->sampleRate;
            take.s.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
            take.s.push_back (0.0f);   // one past the end for the interpolation
            ++found;
        }
    if (found == 0) return false;
    const juce::ScopedLock sl (kitLock);
    voiceSets.push_back (std::move (set));
    speaker.setRecorded (voiceSets.back().get());
    return true;
}

void PercForgeProcessor::wantVoice()
{
    if (speaker.hasRecorded() || voiceAsked.exchange (true)) return;
    if (loadVoice()) return;
    // not here yet: download it like a kit (the generated voice speaks meanwhile); a kit loading now = ask again later
    if (isKitBusy()) { voiceAsked.store (false); return; }
    startKitJob ([this] (juce::Thread& t)
    {
        if (installPack (t, kVoicePack) && loadVoice())
            setKitStatus (realkits::Stage::done, "The konnakol voice is installed.");
        else
            voiceAsked.store (false);   // try again next time
    });
}

void PercForgeProcessor::downloadPack (const juce::String& packId)
{
    startKitJob ([this, packId] (juce::Thread& t)
    {
        if (installPack (t, packId))
            setKitStatus (realkits::Stage::done, packDisplayName (packId) + " is installed.");
    });
}

bool PercForgeProcessor::removePack (const juce::String& packId)
{
    if (isKitBusy())
        return false;
    const auto dir = realkits::folderFor (packId);
    const bool ok = ! dir.exists() || dir.deleteRecursively();
    setKitStatus (realkits::Stage::done, ok ? packDisplayName (packId) + " removed. Pads already loaded keep playing until you change the kit."
                                            : "Could not remove " + dir.getFullPathName());
    return ok;
}

void PercForgeProcessor::installPacksFromZips (const juce::Array<juce::File>& zips)
{
    // PercForge-<pack>.zip, as on the release; the name says which pack (and edition) it is
    juce::StringArray ids;
    juce::Array<juce::File> files;
    for (const auto& zip : zips)
    {
        auto id = zip.getFileNameWithoutExtension();
        if (id.startsWithIgnoreCase ("PercForge-"))
            id = id.substring (10);
        id = id.toLowerCase();
        const auto plain = id.endsWith ("-full") ? id.dropLastCharacters (5) : id;
        if (realkits::findPack (plain) == nullptr && id != kVoicePack)   // the konnakol voice is a pack too
        {
            setKitStatus (realkits::Stage::failed, zip.getFileName() + " is not one of PercForge's packs (expected a name like PercForge-bigrusty.zip).");
            return;
        }
        ids.add (id);
        files.add (zip);
    }
    startKitJob ([this, ids, files] (juce::Thread& t)
    {
        int done = 0;
        for (int i = 0; i < ids.size() && ! t.threadShouldExit(); ++i)
            if (unpackPack (ids[i], packDisplayName (ids[i]), files[i]))
                ++done;
        if (ids.contains (kVoicePack)) { voiceAsked.store (false); juce::MessageManager::callAsync ([this] { if (speakLevel.load() > 0.0f) wantVoice(); }); }
        if (done == ids.size())
            setKitStatus (realkits::Stage::done, (done == 1 ? packDisplayName (ids[0]) + " is" : juce::String (done) + " packs are")
                                                     + " installed. Pick a starting kit or any piece above.");
    });
}

void PercForgeProcessor::cancelKitJob()
{
    if (kitJob != nullptr)
        kitJob->signalThreadShouldExit();
}

namespace
{
    // a piece missing a zone plays its nearest one (a tom without rim hits plays its centre hits)
    juce::String zoneFallback (const juce::String& zone)
    {
        if (zone == "rim" || zone == "choke" || zone == "edge") return "main";
        if (zone == "half")   return "open";
        if (zone == "splash") return "pedal";
        return {};
    }
    // hits kept per zone: all short ones; long cymbal tails are big in memory, so fewer
    int maxHits (const juce::String& kind, const juce::String& zone)
    {
        const bool longTail = kind == "crash" || kind == "china" || kind == "ride" || kind == "splash"
                              || (kind == "hihat" && (zone == "open" || zone == "half" || zone == "splash"));
        // what is played over and over keeps more takes, so no two strokes sound alike
        if (kind == "hihat" && (zone == "closed" || zone == "pedal")) return 64;
        if (kind == "ride" && zone == "main") return 32;
        return longTail ? 16 : 32;
    }
}

void PercForgeProcessor::buildKit (const realkits::KitChoice& choice, juce::uint32 slotMask)
{
    if (isKitBusy())
        return;
    for (int s = 0; s < realkits::kNumSlots; ++s)
        if ((slotMask >> s) & 1u)
            kitChoice[(size_t) s] = choice[(size_t) s];
    const bool full = fullKit;
    startKitJob ([this, choice, slotMask, full] (juce::Thread& t)
    {
        // 1. download the packs that are needed and not here yet
        // Full: the pack's separate-mics edition where there is one
        auto folderPack = [full] (const juce::String& id)
        {
            const auto* info = realkits::findPack (id);
            return full && info != nullptr && info->fullSizeMB > 0 ? id + "-full" : id;
        };
        juce::StringArray packs;
        for (int s = 0; s < realkits::kNumSlots; ++s)
            if (((slotMask >> s) & 1u) && choice[(size_t) s].isNotEmpty())
                packs.addIfNotAlreadyThere (folderPack (choice[(size_t) s].upToFirstOccurrenceOf ("/", false, false)));
        // a pack that can't be had (offline, not on the server yet) leaves its slots on the generated sound
        // instead of stopping the whole kit
        juce::StringArray missingPacks;
        for (const auto& id : packs)
            if (! installPack (t, id))
            {
                if (t.threadShouldExit())
                    return;
                missingPacks.add (packDisplayName (id));
            }
        if (missingPacks.size() == packs.size() && ! packs.isEmpty())
            return;   // nothing came: keep the failure message

        // 2. decode the hits of each chosen piece
        auto kit = std::make_unique<LoadedKit>();
        std::map<juce::String, juce::var> packJson;
        for (const auto& id : packs)
            packJson[id] = juce::JSON::parse (realkits::folderFor (id).getChildFile ("pack.json"));

        struct Job { int pad; int slot; juce::String kind; juce::String name; juce::File dir; const juce::Array<juce::var>* hits; int keep; };
        std::vector<Job> jobs;
        int total = 0;
        for (int s = 0; s < realkits::kNumSlots; ++s)
        {
            if (! ((slotMask >> s) & 1u))
                continue;
            const auto& slot = realkits::slots()[(size_t) s];
            const auto& ref = choice[(size_t) s];
            const juce::var* piece = nullptr;
            const auto packId = folderPack (ref.upToFirstOccurrenceOf ("/", false, false));
            const auto pieceId = ref.fromFirstOccurrenceOf ("/", false, false);
            if (ref.isNotEmpty())
                if (const auto* list = packJson[packId]["pieces"].getArray())
                    for (const auto& pc : *list)
                        if (pc["id"].toString() == pieceId) { piece = &pc; break; }
            for (const auto& zp : slot.zones)
            {
                const juce::Array<juce::var>* hits = nullptr;
                juce::String zone (zp.zone);
                if (piece != nullptr)
                {
                    hits = (*piece)["zones"][juce::Identifier (zone)].getArray();
                    if (hits == nullptr && zoneFallback (zone).isNotEmpty())
                        hits = (*piece)["zones"][juce::Identifier (zoneFallback (zone))].getArray();
                }
                if (hits == nullptr || hits->isEmpty())
                {
                    kit->pads.push_back ({ zp.pad, {}, {}, true });   // back to PercForge's own sound
                    continue;
                }
                const auto kind = (*piece)["kind"].toString();
                auto name = (*piece)["name"].toString();
                if (zone != "main") name << " " << zone;
                const int keep = juce::jmin (hits->size(), maxHits (kind, zone));
                jobs.push_back ({ zp.pad, s, kind, name, realkits::folderFor (packId), hits, keep });
                total += keep;
            }
        }

        setKitStatus (realkits::Stage::loading, "Loading the kit...");
        int done = 0;
        juce::String error;
        std::map<juce::String, std::shared_ptr<perc::Sample>> cache;   // the kick's two pads share hits
        std::array<std::set<perc::Sample*>, realkits::kNumSlots> slotHits;
        std::array<juce::String, realkits::kNumSlots> slotKind;
        for (const auto& j : jobs)
        {
            slotKind[(size_t) j.slot] = j.kind;
            LoadedKit::Pad pad { j.pad, j.name, {}, false };
            const int n = j.hits->size();
            for (int i = 0; i < j.keep; ++i)
            {
                if (t.threadShouldExit())
                {
                    setKitStatus (realkits::Stage::failed, "Loading cancelled.");
                    return;
                }
                // spread the kept hits over the whole velocity range (pack.json lists them soft to hard)
                const auto& h = j.hits->getReference (j.keep > 1 ? juce::roundToInt ((double) i * (n - 1) / (j.keep - 1)) : n - 1);
                const float vel = (float) (int) h["vel"];
                juce::File file;
                juce::String micFiles;
                if (auto* files = h["files"].getDynamicObject())   // Full pack: one file per mic group
                {
                    for (const auto& kv : files->getProperties())
                        micFiles << (micFiles.isEmpty() ? "" : ";") << kv.name.toString() << "=" << j.dir.getChildFile (kv.value.toString()).getFullPathName();
                    file = juce::File (micFiles.fromFirstOccurrenceOf ("=", false, false).upToFirstOccurrenceOf (";", false, false));
                }
                else
                    file = j.dir.getChildFile (h["file"].toString());
                auto& hit = cache[file.getFullPathName()];   // a hit has one velocity, so pads can share it
                if (hit == nullptr)
                    if ((hit = micFiles.isNotEmpty() ? loadMics (micFiles, 20.0, error) : loadMono (file, 20.0, error)) != nullptr)
                    {
                        hit->recVel = vel;
                        hit->spanDb = 18.0f;   // nudges the level between recorded velocity layers
                        if (! h["peak"].isVoid()) hit->sourcePeak = (float) (double) h["peak"];
                    }
                kitProgress.store ((float) ++done / (float) juce::jmax (1, total));
                if (hit != nullptr)
                {
                    pad.hits.push_back ({ file, hit, -1, -1, vel, 18.0f, micFiles });
                    slotHits[(size_t) j.slot].insert (hit.get());
                }
            }
            kit->pads.push_back (std::move (pad));
        }

        // Packs were recorded at different levels: bring each piece's hardest hit to a level that suits its kind,
        // so pieces from different packs sit together in one kit (the hits keep their own dynamics)
        std::set<perc::Sample*> scaled;   // the same piece can sit in two slots: scale its hits once
        for (int s = 0; s < realkits::kNumSlots; ++s)
        {
            float peak = 0.0f;
            for (auto* h : slotHits[(size_t) s])
            {
                if (h->sourcePeak > 0.0f)
                    peak = std::max (peak, h->sourcePeak);
                else if (! h->multiMic)
                    for (size_t i = 0; i < h->data.size(); ++i)
                        peak = std::max (peak, std::abs (h->data[i]) + (h->side.empty() ? 0.0f : std::abs (h->side[i])));
                else   // all mics at their default level, as they play
                    for (size_t i = 0; i < h->length(); ++i)
                    {
                        float m = 0.0f, sd = 0.0f;
                        for (const auto& mic : h->mics)
                        {
                            if (mic.data.empty()) continue;
                            m += mic.data[i];
                            if (! mic.side.empty()) sd += mic.side[i];
                        }
                        peak = std::max (peak, std::abs (m) + std::abs (sd));
                    }
            }
            if (peak <= 1.0e-6f)
                continue;
            const float gain = juce::Decibels::decibelsToGain (realkits::targetPeakDb (slotKind[(size_t) s])) / peak;
            for (auto* h : slotHits[(size_t) s])
            {
                if (! scaled.insert (h).second)
                    continue;
                for (auto& x : h->data) x *= gain;
                for (auto& x : h->side) x *= gain;
                for (auto& mic : h->mics)
                {
                    for (auto& x : mic.data) x *= gain;
                    for (auto& x : mic.side) x *= gain;
                }
            }
        }
        int padCount = 0;
        for (const auto& p : kit->pads) padCount += p.hits.empty() ? 0 : 1;
        {
            const juce::ScopedLock sl (kitLock);
            pendingKit = std::move (kit);
        }
        setKitStatus (realkits::Stage::done, "Kit ready: real drums on " + juce::String (padCount) + " pads"
                                             + (error.isNotEmpty() ? " (some files could not be read)" : "")
                                             + (missingPacks.isEmpty() ? "" : "; generated sound for " + missingPacks.joinIntoString (", ")
                                                                                 + " (could not download)"));
    });
}

void PercForgeProcessor::loadKitFolder (const juce::File& dir)
{
    startKitJob ([this, dir] (juce::Thread& t) { loadKitInto (t, dir); });
}

// decodes every hit listed in kit.json (worker thread); the timer then puts the kit onto the pads
void PercForgeProcessor::loadKitInto (juce::Thread& t, const juce::File& dir)
{
    const auto json = juce::JSON::parse (dir.getChildFile ("kit.json"));
    const auto* pads = json["pads"].getArray();
    if (pads == nullptr)
    {
        setKitStatus (realkits::Stage::failed, "No kit.json in " + dir.getFullPathName());
        return;
    }
    auto kit = std::make_unique<LoadedKit>();
    kit->name = json["name"].toString();
    setKitStatus (realkits::Stage::loading, "Loading " + kit->name + "...");
    int total = 0, done = 0;
    for (const auto& p : *pads)
        if (const auto* hits = p["hits"].getArray()) total += hits->size();
    juce::String error;
    std::map<juce::String, std::shared_ptr<perc::Sample>> cache;   // pads can share hits (Kick 2 = Kick)
    for (const auto& p : *pads)
    {
        LoadedKit::Pad pad;
        pad.pad = (int) p["pad"];
        pad.name = p["name"].toString();
        if (! juce::isPositiveAndBelow (pad.pad, perc::kNumPads))
            continue;
        if (const auto* hits = p["hits"].getArray())
            for (const auto& h : *hits)
            {
                if (t.threadShouldExit())
                {
                    setKitStatus (realkits::Stage::failed, "Loading cancelled.");
                    return;
                }
                const auto file = dir.getChildFile (h["file"].toString());
                auto& s = cache[file.getFullPathName()];
                if (s == nullptr)
                    s = loadMono (file, 30.0, error);
                kitProgress.store ((float) ++done / (float) juce::jmax (1, total));
                if (s == nullptr)
                    continue;
                const float vel = (float) (int) h["vel"];
                auto hit = std::make_shared<perc::Sample> (*s);   // each pad's copy knows its velocity
                hit->recVel = vel;
                hit->spanDb = 18.0f;   // nudges the level between recorded velocity layers
                pad.hits.push_back ({ file, hit, -1, -1, vel, 18.0f, {} });
            }
        if (! pad.hits.empty())
            kit->pads.push_back (std::move (pad));
    }
    const auto name = kit->name;
    const int padCount = (int) kit->pads.size();
    {
        const juce::ScopedLock sl (kitLock);
        pendingKit = std::move (kit);
    }
    setKitStatus (realkits::Stage::done, "Loaded " + name + " onto " + juce::String (padCount) + " pads"
                                         + (error.isNotEmpty() ? " (some files could not be read)" : ""));
}

void PercForgeProcessor::applyKit (LoadedKit& kit)
{
    for (auto& p : kit.pads)
    {
        auto& model = sampleModel[(size_t) p.pad];
        for (auto& b : model) b.clear();
        if (p.restore)   // no piece for this pad: PercForge's generated sound of the current kit
        {
            publishSamples (p.pad);
            const auto prm = perc::kitPad (currentKit, p.pad);
            applyPad (p.pad, prm, false);
            playGenerated (p.pad, prm);
            setPadName (p.pad, perc::kitPadName (currentKit, p.pad));
            continue;
        }
        for (auto& h : p.hits)
            model[(size_t) perc::bucketForVelocity (h.vel / 127.0f)].push_back (h);
        publishSamples (p.pad);
        playSamplesAsRecorded (p.pad);
        setPadName (p.pad, p.name);
    }
}

void PercForgeProcessor::clearBucket (int pad, int bucket)
{
    sampleModel[(size_t) pad][(size_t) bucket].clear();
    publishSamples (pad);
}

juce::StringArray PercForgeProcessor::getBucketFileNames (int pad, int bucket) const
{
    juce::StringArray names;
    for (const auto& s : sampleModel[(size_t) pad][(size_t) bucket])
        names.add (s.start >= 0 ? "hit v" + juce::String ((int) s.vel) + "  " + s.file.getFileNameWithoutExtension()
                                : s.file.getFileNameWithoutExtension());
    return names;
}

bool PercForgeProcessor::padHasSamples (int pad) const
{
    for (const auto& b : sampleModel[(size_t) pad])
        if (! b.empty()) return true;
    return false;
}

void PercForgeProcessor::setMidiMap (const juce::String& pairs, const juce::String& name)
{
    apvts.state.setProperty ("midiMap", pairs, nullptr);
    apvts.state.setProperty ("midiMapName", name, nullptr);
    loadMidiMap();
}

void PercForgeProcessor::loadMidiMap()
{
    std::array<int, 128> m;
    m.fill (-1);
    for (const auto& t : juce::StringArray::fromTokens (getMidiMapPairs(), " ", ""))
    {
        const int in = t.upToFirstOccurrenceOf (">", false, false).getIntValue();
        const int out = t.fromFirstOccurrenceOf (">", false, false).getIntValue();
        if (juce::isPositiveAndBelow (in, 128) && juce::isPositiveAndBelow (out, 128)) m[(size_t) in] = out;
    }
    for (size_t i = 0; i < 128; ++i) noteMap[i].store (m[i]);
}

void PercForgeProcessor::applyValues (const juce::String& values, int pad)
{
    static const char* busNames[perc::kNumBuses] { "kick", "snare", "toms", "hats", "cymbals", "perc" };
    for (const auto& tok : juce::StringArray::fromTokens (values, " ", ""))
    {
        const auto key = tok.upToFirstOccurrenceOf ("=", false, false);
        const auto val = tok.fromFirstOccurrenceOf ("=", false, false);
        if (key.isEmpty() || val.isEmpty()) continue;
        juce::String id = key;
        if (key.contains ("."))
        {
            const auto bus = key.upToFirstOccurrenceOf (".", false, false);
            for (int b = 0; b < perc::kNumBuses; ++b)
                if (bus == busNames[b]) id = busParamId (b, key.fromFirstOccurrenceOf (".", false, false).toRawUTF8());
        }
        else if (pad >= 0 && perc::fieldIndex (key.toRawUTF8()) >= 0)
            id = paramId (pad, perc::fieldIndex (key.toRawUTF8()));
        auto* p = apvts.getParameter (id);
        jassert (p != nullptr);   // a typo in Presets.h
        if (p == nullptr) continue;
        const float norm = val == "*" ? p->getDefaultValue() : p->convertTo0to1 (val.getFloatValue());
        if (std::abs (norm - p->getValue()) < 1.0e-6f) continue;
        p->beginChangeGesture();
        p->setValueNotifyingHost (norm);
        p->endChangeGesture();
    }
}

void PercForgeProcessor::resetBus (int bus)
{
    juce::String v;
    for (const auto& bs : kBusSpecs)
        v << busParamId (bus, bs.id) << "=* ";
    v << busParamId (bus, "harder") << "=*";
    applyValues (v);
}

// Frees replaced sample sets as soon as no voice can still play them, and gives the memory back to the system
// (glibc keeps freed memory of the kit-loading thread otherwise: switching kits looked like a leak).
void PercForgeProcessor::freeOldSets()
{
    const auto blocks = engine.blocksDone.load();
    const auto before = graveyard.size();
    graveyard.erase (std::remove_if (graveyard.begin(), graveyard.end(), [&] (const OldSet& o)
                     {
                         return blocks - o.block >= 2 && engine.oldestGenInUse[(size_t) o.pad].load() > o.gen;
                     }),
                     graveyard.end());
    if (graveyard.size() != before)
    {
       #if JUCE_LINUX && defined (__GLIBC__)
        malloc_trim (0);
       #endif
    }
}

void PercForgeProcessor::publishSamples (int pad)
{
    auto set = std::make_shared<perc::SampleSet>();
    for (int b = 0; b < perc::kNumBuckets; ++b)
        for (const auto& s : sampleModel[(size_t) pad][(size_t) b])
            set->buckets[(size_t) b].push_back (s.data);

    const auto gen = ++nextGen;
    engine.sampleSets[(size_t) pad].store (set->empty() ? nullptr : set.get());
    engine.setGen[(size_t) pad].store (gen);   // after the set (see Engine::setGen)
    if (liveSets[(size_t) pad] != nullptr)
        graveyard.push_back ({ liveSets[(size_t) pad], pad, liveGen[(size_t) pad], engine.blocksDone.load() });
    liveSets[(size_t) pad] = set;
    liveGen[(size_t) pad] = gen;
}

// ------------------------------------------------------------------ state

void PercForgeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.removeChild (state.getChildWithName ("SAMPLES"), nullptr);

    juce::ValueTree samples ("SAMPLES");
    for (int pad = 0; pad < perc::kNumPads; ++pad)
        for (int b = 0; b < perc::kNumBuckets; ++b)
            for (const auto& s : sampleModel[(size_t) pad][(size_t) b])
            {
                juce::ValueTree e ("S");
                e.setProperty ("pad", pad, nullptr);
                e.setProperty ("bucket", b, nullptr);
                e.setProperty ("path", s.file.getFullPathName(), nullptr);
                if (s.start >= 0)   // a hit cut from a take: remember where, the file is re-cut on load
                {
                    e.setProperty ("start", s.start, nullptr);
                    e.setProperty ("end", s.end, nullptr);
                }
                if (s.micFiles.isNotEmpty())   // Full pack hit: its mic files
                    e.setProperty ("mics", s.micFiles, nullptr);
                if (s.vel > 0.0f)   // the velocity it was played at (takes and real kits)
                {
                    e.setProperty ("vel", s.vel, nullptr);
                    e.setProperty ("span", s.span, nullptr);
                }
                samples.appendChild (e, nullptr);
            }
    state.appendChild (samples, nullptr);

    state.removeChild (state.getChildWithName ("KIT"), nullptr);
    juce::ValueTree kitTree ("KIT");   // the kit builder's choices (the samples themselves are in SAMPLES)
    kitTree.setProperty ("full", fullKit, nullptr);
    for (int s = 0; s < realkits::kNumSlots; ++s)
        if (kitChoice[(size_t) s].isNotEmpty())
            kitTree.setProperty ("s" + juce::String (s), kitChoice[(size_t) s], nullptr);
    state.appendChild (kitTree, nullptr);

    state.removeChild (state.getChildWithName ("BUSPLUGS"), nullptr);
    state.appendChild (saveBusPlugs(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void PercForgeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    auto tree = juce::ValueTree::fromXml (*xml);
    const auto samples = tree.getChildWithName ("SAMPLES").createCopy();
    tree.removeChild (tree.getChildWithName ("SAMPLES"), nullptr);
    const auto kitTree = tree.getChildWithName ("KIT").createCopy();
    tree.removeChild (tree.getChildWithName ("KIT"), nullptr);
    auto plugs = tree.getChildWithName ("BUSPLUGS").createCopy();
    tree.removeChild (tree.getChildWithName ("BUSPLUGS"), nullptr);
    if (! plugs.isValid()) plugs = juce::ValueTree ("BUSPLUGS");   // an older project: no plugins on the busses
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        { const juce::ScopedLock pl (pendingLock); pendingBusPlugs = {}; }
        restoreBusPlugs (plugs);
    }
    else
    {
        const juce::ScopedLock pl (pendingLock);
        pendingBusPlugs = plugs;
    }
    for (int s = 0; s < realkits::kNumSlots; ++s)
        kitChoice[(size_t) s] = kitTree.getProperty ("s" + juce::String (s)).toString();
    fullKit = (bool) kitTree.getProperty ("full", false);
    apvts.replaceState (tree);
    loadMidiMap();
    loadOwnOutputs();

    for (auto& pad : sampleModel)
        for (auto& b : pad)
            b.clear();

    juce::String ignored;
    std::map<juce::String, std::shared_ptr<perc::Sample>> takes;   // each take file is read once
    std::map<juce::String, std::shared_ptr<perc::Sample>> kitHits;
    for (const auto& e : samples)
    {
        const int pad = e.getProperty ("pad");
        const int b = e.getProperty ("bucket");
        const juce::File f (e.getProperty ("path").toString());
        if (! (juce::isPositiveAndBelow (pad, perc::kNumPads) && juce::isPositiveAndBelow (b, perc::kNumBuckets) && f.existsAsFile()))
            continue;
        if (e.hasProperty ("start"))
        {
            auto& take = takes[f.getFullPathName()];
            if (take == nullptr)
                take = loadMono (f, 600.0, ignored);
            if (take == nullptr)
                continue;
            const int start = e.getProperty ("start"), end = e.getProperty ("end");
            const float vel = e.getProperty ("vel"), span = e.getProperty ("span");
            sampleModel[(size_t) pad][(size_t) b].push_back ({ f, makeSlice (*take, start, end, vel, span), start, end, vel, span, {} });
        }
        else if (e.hasProperty ("vel"))   // a hit of a real kit: knows its velocity
        {
            const float vel = e.getProperty ("vel"), span = e.getProperty ("span");
            const auto micFiles = e.getProperty ("mics").toString();
            auto& s = kitHits[f.getFullPathName()];   // pads can share a hit (both kick pedals)
            if (s == nullptr)
                if ((s = micFiles.isNotEmpty() ? loadMics (micFiles, 30.0, ignored) : loadMono (f, 30.0, ignored)) != nullptr)
                {
                    s->recVel = vel;
                    s->spanDb = span;
                }
            if (s != nullptr)
                sampleModel[(size_t) pad][(size_t) b].push_back ({ f, s, -1, -1, vel, span, micFiles });
        }
        else if (auto s = loadFile (f, ignored))
            sampleModel[(size_t) pad][(size_t) b].push_back ({ f, s, -1, -1, -1.0f, 0.0f, {} });
    }
    for (int pad = 0; pad < perc::kNumPads; ++pad)
        publishSamples (pad);
}

juce::AudioProcessorEditor* PercForgeProcessor::createEditor() { return new PercForgeEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PercForgeProcessor(); }
