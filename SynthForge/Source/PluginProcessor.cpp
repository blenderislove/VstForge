#include "PluginProcessor.h"
#include "../../common/FloatCmp.h"
#include "PluginEditor.h"

namespace
{
// A model knob: its name follows the model that is playing ("P3 Delay Time" style, as in PedalForge)
class ModelKnobParam : public juce::AudioParameterFloat
{
public:
    ModelKnobParam (int knob, const std::atomic<int>& model)
        : juce::AudioParameterFloat (juce::ParameterID { SynthForgeProcessor::knobId (knob), 1 },
                                     "Knob " + juce::String (knob + 1),
                                     juce::NormalisableRange<float> (0.0f, 1.0f),
                                     synth::kModels[0].defaults[knob],
                                     juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                                         [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; })),
          index (knob), modelRef (model) {}

    juce::String getName (int maxLength) const override
    {
        const int m = juce::jlimit (0, synth::kNumModels - 1, modelRef.load());
        return juce::String (synth::kModels[m].knobs[index]).substring (0, maxLength);
    }

private:
    const int index;
    const std::atomic<int>& modelRef;
};

juce::String percent (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
}

juce::AudioProcessorValueTreeState::ParameterLayout SynthForgeProcessor::createLayout (std::atomic<int>& model)
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> params;

    StringArray models;
    for (const auto& m : synth::kModels)
        models.add (m.name);
    params.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "model", 1 }, "Instrument", models, 0));

    for (int k = 0; k < synth::kNumKnobs; ++k)
        params.push_back (std::make_unique<ModelKnobParam> (k, model));

    const auto& first = *synth::allSounds()[0].sound;
    params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", NormalisableRange<float> (0.0f, 1.0f),
        first.attack, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            const float s = synth::attackSeconds (v);
            return s < 1.0f ? String (roundToInt (s * 1000.0f)) + " ms" : String (s, 2) + " s";
        })));
    params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", NormalisableRange<float> (0.0f, 1.0f),
        first.release, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            const float s = synth::releaseSeconds (v);
            return s < 1.0f ? String (roundToInt (s * 1000.0f)) + " ms" : String (s, 2) + " s";
        })));
    params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "space", 1 }, "Space", NormalisableRange<float> (0.0f, 1.0f),
        first.space, AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "volume", 1 }, "Volume", NormalisableRange<float> (-24.0f, 6.0f),
        0.0f, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return (v > 0.05f ? "+" : "") + String (v, 1) + " dB";
        })));
    // appended: the kick (on the "Kick (duck)" input) pushes the sound down for a moment; 0 = no change
    params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "duck", 2 }, "Duck from Kick", NormalisableRange<float> (0.0f, 1.0f),
        0.0f, AudioParameterFloatAttributes().withStringFromValueFunction (percent)));

    return { params.begin(), params.end() };
}

SynthForgeProcessor::SynthForgeProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "PARAMS", createLayout (modelForNames))
{
    modelRaw = apvts.getRawParameterValue ("model");
    for (int k = 0; k < synth::kNumKnobs; ++k)
        knobRaw[k] = apvts.getRawParameterValue (knobId (k));
    attackRaw  = apvts.getRawParameterValue ("attack");
    releaseRaw = apvts.getRawParameterValue ("release");
    spaceRaw   = apvts.getRawParameterValue ("space");
    volumeRaw  = apvts.getRawParameterValue ("volume");
    duckRaw    = apvts.getRawParameterValue ("duck");

    for (const auto& id : { "model", "m1", "m2", "m3", "m4", "m5", "m6", "attack", "release", "space" })
        apvts.addParameterListener (id, &editWatcher);

    setCurrentProgram (0);
}

void SynthForgeProcessor::EditWatcher::parameterChanged (const juce::String& id, float value)
{
    if (id == "model")
        owner.modelForNames.store (juce::jlimit (0, synth::kNumModels - 1, juce::roundToInt (value)));
    if (! owner.loadingSound.load())
        owner.edited.store (true);
}

// a side input for the kick (send the kick track there and turn up Duck): off until the host switches it on.
// Not in AU / AAX, where instruments with inputs confuse hosts.
juce::AudioProcessor::BusesProperties SynthForgeProcessor::makeBuses()
{
    auto b = BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    const auto type = juce::PluginHostType::getPluginLoadedAs();
    if (type != juce::AudioProcessor::wrapperType_AudioUnit && type != juce::AudioProcessor::wrapperType_AAX)
        b = b.withInput ("Kick (duck)", juce::AudioChannelSet::stereo(), false);
    return b;
}

bool SynthForgeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    for (const auto& in : layouts.inputBuses)
        if (! in.isDisabled() && in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void SynthForgeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    syncEngine();
    engine.prepare (sampleRate);   // allocates the reverb: fine here, never on the audio thread
    scratch.setSize (2, juce::jmax (1, samplesPerBlock));
    keyboardState.reset();
}

void SynthForgeProcessor::syncEngine()
{
    const int m = juce::jlimit (0, synth::kNumModels - 1, juce::roundToInt (modelRaw->load()));
    engine.model = m;
    for (int k = 0; k < synth::kNumKnobs; ++k)
        engine.knobs[m][k] = knobRaw[k]->load();
    engine.attack   = attackRaw->load();
    engine.release  = releaseRaw->load();
    engine.space    = spaceRaw->load();
    engine.volumeDb = volumeRaw->load();
    engine.trimDb   = trimDb.load();
}

void SynthForgeProcessor::handleMidi (const juce::MidiMessage& msg)
{
    if (msg.isNoteOn())
        engine.noteOn (msg.getNoteNumber(), msg.getFloatVelocity());
    else if (msg.isNoteOff())
        engine.noteOff (msg.getNoteNumber());
    else if (msg.isSustainPedalOn())
        engine.setSustain (true);
    else if (msg.isSustainPedalOff())
        engine.setSustain (false);
    else if (msg.isPitchWheel())
        engine.setPitchBend ((float) (msg.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
    else if (msg.isController() && msg.getControllerNumber() == 1)
        engine.setModWheel ((float) msg.getControllerValue() / 127.0f);
    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        engine.allNotesOff (msg.isAllSoundOff());
}

void SynthForgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
            if (const auto b = pos->getBpm())
                bpm.store (*b);
    // a progression playing from the CHORDS panel: its notes join the incoming MIDI (and light the keyboard)
    const int nProg = progPlayer.collect (getSampleRate(), numSamples, progHits.data(), (int) progHits.size());
    for (int i = 0; i < nProg; ++i)
    {
        const auto& h = progHits[(size_t) i];
        midi.addEvent (h.velocity > 0 ? juce::MidiMessage::noteOn (1, h.note, h.velocity) : juce::MidiMessage::noteOff (1, h.note),
                       h.offset);
    }
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);   // adds the on-screen keyboard's notes

    if (scratch.getNumSamples() < numSamples)
        scratch.setSize (2, numSamples, false, false, true);   // only if the host lied about the block size
    syncEngine();

    float* L = scratch.getWritePointer (0);
    float* R = scratch.getWritePointer (1);
    int pos = 0;
    for (const auto meta : midi)
    {
        const int when = juce::jlimit (0, numSamples, meta.samplePosition);
        if (when > pos)
        {
            engine.render (L + pos, R + pos, when - pos);
            pos = when;
        }
        handleMidi (meta.getMessage());
    }
    if (pos < numSamples)
        engine.render (L + pos, R + pos, numSamples - pos);

    // duck: the kick on the side input pulls the sound down (fast down, ~120 ms back up), so kick and bass don't fight
    const float duckAmt = duckRaw->load();
    if (getBusCount (true) > 0 && getBus (true, 0)->isEnabled())
    {
        const auto in = getBusBuffer (buffer, true, 0);
        const float att = 1.0f - std::exp (-1.0f / (0.001f * (float) getSampleRate()));
        const float rel = 1.0f - std::exp (-1.0f / (0.12f * (float) getSampleRate()));
        for (int i = 0; i < numSamples; ++i)
        {
            float x = 0.0f;
            for (int ch = 0; ch < in.getNumChannels(); ++ch) x = std::max (x, std::abs (in.getSample (ch, i)));
            duckEnv += (x - duckEnv) * (x > duckEnv ? att : rel);
            if (duckAmt > 0.0f)
            {
                // a kick peaking at -12 dBFS or louder ducks fully: down to -15 dB at 100 %
                const float g = 1.0f - duckAmt * 0.82f * std::min (1.0f, duckEnv * 4.0f);
                L[i] *= g;
                R[i] *= g;
            }
        }
    }

    if (buffer.getNumChannels() > 1)
    {
        buffer.copyFrom (0, 0, scratch, 0, 0, numSamples);
        buffer.copyFrom (1, 0, scratch, 1, 0, numSamples);
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
            buffer.clear (ch, 0, numSamples);
    }
    else
    {
        buffer.copyFrom (0, 0, scratch, 0, 0, numSamples);
        buffer.addFrom (0, 0, scratch, 1, 0, numSamples);
        buffer.applyGain (0, 0, numSamples, 0.5f);
    }
}

// ------------------------------------------------------------------ sounds

const juce::String SynthForgeProcessor::getProgramName (int index)
{
    if (juce::isPositiveAndBelow (index, getNumPrograms()))
        return synth::allSounds()[(size_t) index].sound->name;
    return {};
}

void SynthForgeProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;
    currentSound = index;
    const auto& s = *synth::allSounds()[(size_t) index].sound;

    loadingSound.store (true);
    auto set = [this] (const juce::String& id, float value)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    set ("model", (float) s.model);
    modelForNames.store (s.model);
    for (int k = 0; k < synth::kNumKnobs; ++k)
        set (knobId (k), s.knobs[k]);
    set ("attack", s.attack);
    set ("release", s.release);
    set ("space", s.space);
    trimDb.store (s.trimDb);
    loadingSound.store (false);
    edited.store (false);

    apvts.state.setProperty ("sound", index, nullptr);
    apvts.state.setProperty ("soundName", s.name, nullptr);
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

// ------------------------------------------------------------------ state

SynthForgeProcessor::~SynthForgeProcessor()
{
    loader.removeAllJobs (true, 10000);
    engine.samples.store (nullptr);
}

// ---- Your Samples -----------------------------------------------------------------------------------------------

void SynthForgeProcessor::loadSamples (const juce::File& what)
{
    {
        const juce::ScopedLock sl (samplesLock);
        samplesStatus = "Loading " + what.getFileName() + "...";
    }
    loader.addJob ([this, what]
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        juce::Array<juce::File> files;
        if (what.isDirectory())
            files = what.findChildFiles (juce::File::findFiles, false, formats.getWildcardForAllFormats());
        else if (what.existsAsFile())
            files.add (what);
        files.sort();
        std::vector<synth::RawSample> raw;
        int skipped = 0;
        double total = 0.0;
        for (const auto& f : files)
        {
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
            if (reader == nullptr || reader->lengthInSamples <= 0) { ++skipped; continue; }
            // at most 60 s a file and about 2 GB of audio in all
            const auto len = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
            total += (double) len * 8.0;
            if (total > 2.0e9) { ++skipped; continue; }
            juce::AudioBuffer<float> buf ((int) juce::jmin (2u, reader->numChannels), len);
            reader->read (&buf, 0, len, 0, true, buf.getNumChannels() > 1);
            synth::RawSample r;
            r.name = f.getFileName().toStdString();
            r.sampleRate = reader->sampleRate;
            r.l.assign (buf.getReadPointer (0), buf.getReadPointer (0) + len);
            if (buf.getNumChannels() > 1) r.r.assign (buf.getReadPointer (1), buf.getReadPointer (1) + len);
            const auto& meta = reader->metadataValues;   // loop points stored in the file (WAV "smpl")
            if (meta.getValue ("NumSampleLoops", "0").getIntValue() > 0)
            {
                r.loopStart = meta.getValue ("Loop0Start", "-1").getIntValue();
                r.loopEnd = meta.getValue ("Loop0End", "-1").getIntValue();
            }
            raw.push_back (std::move (r));
        }
        auto set = synth::SampleSet::build (raw, what.getFileNameWithoutExtension().toStdString());
        juce::String status;
        if (set->zones.empty())
        {
            status = "No audio files I can read in " + what.getFileName();
            installSamples (nullptr, what.getFullPathName(), status);
            return;
        }
        status << what.getFileName() << ": " << (int) set->zones.size() << (set->zones.size() == 1 ? " sample" : " samples");
        if (skipped > 0) status << " (" << skipped << " skipped)";
        installSamples (std::move (set), what.getFullPathName(), status);
    });
}

void SynthForgeProcessor::installSamples (std::shared_ptr<synth::SampleSet> set, const juce::String& path, const juce::String& status)
{
    const juce::ScopedLock sl (samplesLock);
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    // free sets that were replaced more than a minute ago (no note plays that long after)
    sampleSets.erase (std::remove_if (sampleSets.begin(), sampleSets.end(), [now] (const Loaded& l)
                      { return l.replacedAt > 0.0 && now - l.replacedAt > 60.0; }), sampleSets.end());
    for (auto& l : sampleSets)
        if (fcmp::isZero (l.replacedAt)) l.replacedAt = now;
    if (set != nullptr) sampleSets.push_back ({ set, 0.0 });
    engine.samples.store (set.get(), std::memory_order_release);
    samplesPath = path;
    samplesStatus = status;
}

void SynthForgeProcessor::clearSamples()
{
    installSamples (nullptr, {}, {});
}

juce::String SynthForgeProcessor::getSamplesText() const
{
    const juce::ScopedLock sl (samplesLock);
    if (samplesStatus.isNotEmpty()) return samplesStatus;
    return "No samples loaded: Load a folder of your recordings";
}

void SynthForgeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    {
        const juce::ScopedLock sl (samplesLock);
        state.setProperty ("samplesPath", samplesPath, nullptr);
    }
    state.setProperty ("trim", trimDb.load(), nullptr);
    state.setProperty ("edited", edited.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SynthForgeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);

    loadingSound.store (true);
    apvts.replaceState (tree);
    loadingSound.store (false);

    currentSound = juce::jlimit (0, getNumPrograms() - 1, (int) tree.getProperty ("sound", 0));
    trimDb.store ((float) tree.getProperty ("trim", 0.0f));
    edited.store ((bool) tree.getProperty ("edited", false));
    modelForNames.store (juce::jlimit (0, synth::kNumModels - 1, juce::roundToInt (modelRaw->load())));

    // the project's samples (Your Samples): load them again from where they are
    const juce::String path = tree.getProperty ("samplesPath", "").toString();
    juce::String current;
    {
        const juce::ScopedLock sl (samplesLock);
        current = samplesPath;
    }
    if (path.isEmpty())
    {
        if (current.isNotEmpty()) clearSamples();
    }
    else if (path != current || ! hasSamples())
    {
        const juce::File f (path);
        if (f.exists()) loadSamples (f);
        else
        {
            const juce::ScopedLock sl (samplesLock);
            samplesPath = path;   // keep it with the project, so it comes back when the folder does
            samplesStatus = "Can't find " + path;
        }
    }
}

juce::AudioProcessorEditor* SynthForgeProcessor::createEditor() { return new SynthForgeEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SynthForgeProcessor(); }
