// Takes pictures of a plugin's editor without a window (see CMakeLists.txt). Steps, in order:
//   size:WxH        editor size          click:TEXT   clicks the first visible button with this text
//   wait:MS         runs timers + audio  shot:FILE    saves a .jpg / .png of the editor
//   state:FILE      loads a saved state  input:FILE   loops a .wav into the plugin's input
//   choose:ITEM     picks ITEM in the first visible drop-down list that has it
// Audio runs on a thread (silence or the input file in, MIDI from the plugin's own players) so grooves and
// animations move.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <thread>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

static juce::Button* findButton (juce::Component& c, const juce::String& text)
{
    if (auto* b = dynamic_cast<juce::Button*> (&c))
        if ([b] { for (const juce::Component* c = b; c != nullptr; c = c->getParentComponent()) if (! c->isVisible()) return false; return true; }())
            if (b->getButtonText().trim().equalsIgnoreCase (text.trim()) || b->getName().equalsIgnoreCase (text))
                return b;
    for (auto* child : c.getChildren())
        if (auto* b = findButton (*child, text)) return b;
    return nullptr;
}

static juce::ComboBox* findCombo (juce::Component& c, const juce::String& item, int& id)
{
    if (auto* b = dynamic_cast<juce::ComboBox*> (&c))
        if ([b] { for (const juce::Component* c = b; c != nullptr; c = c->getParentComponent()) if (! c->isVisible()) return false; return true; }())
            for (int i = 0; i < b->getNumItems(); ++i)
                if (b->getItemText (i).trim().equalsIgnoreCase (item.trim())) { id = b->getItemId (i); return b; }
    for (auto* child : c.getChildren())
        if (auto* b = findCombo (*child, item, id)) return b;
    return nullptr;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());
    double rate = 48000.0;
    const int block = 256;
    proc->setRateAndBufferSizeDetails (rate, block);
    proc->prepareToPlay (rate, block);

    // input:FILE, read before the audio starts (the steps are scanned for it)
    juce::AudioBuffer<float> input;
    for (int i = 1; i < argc; ++i)
        if (juce::String a (argv[i]); a.startsWith ("input:"))
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            const juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (a.fromFirstOccurrenceOf (":", false, false)));
            if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); r != nullptr)
            {
                input.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&input, 0, (int) r->lengthInSamples, 0, true, true);
            }
            else std::fprintf (stderr, "could not read %s\n", f.getFullPathName().toRawUTF8());
        }
    std::atomic<bool> run { true };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buf (juce::jmax (proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels(), 2), block);
        juce::MidiBuffer midi;
        auto next = std::chrono::steady_clock::now();
        int inPos = 0;
        while (run)
        {
            buf.clear();
            midi.clear();
            if (input.getNumSamples() > 0)
                for (int ch = 0; ch < juce::jmin (2, proc->getTotalNumInputChannels()); ++ch)
                    for (int k = 0; k < block; ++k)
                        buf.setSample (ch, k, input.getSample (ch % input.getNumChannels(), (inPos + k) % input.getNumSamples()));
            inPos = (inPos + block) % juce::jmax (1, input.getNumSamples());
            {
                const juce::ScopedLock sl (proc->getCallbackLock());
                proc->processBlock (buf, midi);
            }
            next += std::chrono::microseconds ((long long) (1.0e6 * block / rate));
            std::this_thread::sleep_until (next);
        }
    });

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditorIfNeeded());
    ed->setVisible (true);
    int status = 0;

    // the steps run from a timer inside the message loop, so the editor's own timers and async clicks happen
    struct Steps : juce::Timer
    {
        std::function<int()> step;   // returns ms to wait before the next one, -1 = done
        void timerCallback() override
        {
            stopTimer();
            const int ms = step();
            if (ms < 0) juce::MessageManager::getInstance()->stopDispatchLoop();
            else startTimer (juce::jmax (1, ms));
        }
    } steps;
    int i = 1;
    steps.step = [&]() -> int
    {
        if (i >= argc) return -1;
        const juce::String a (argv[i++]);
        const auto key = a.upToFirstOccurrenceOf (":", false, false), val = a.fromFirstOccurrenceOf (":", false, false);
        if (key == "size")
            ed->setSize (val.upToFirstOccurrenceOf ("x", false, false).getIntValue(), val.fromFirstOccurrenceOf ("x", false, false).getIntValue());
        else if (key == "wait")
            return val.getIntValue();
        else if (key == "click")
        {
            if (auto* b = findButton (*ed, val)) { b->triggerClick(); return 150; }
            std::fprintf (stderr, "no button \"%s\"\n", val.toRawUTF8());
            status = 1;
        }
        else if (key == "choose")
        {
            int id = 0;
            if (auto* b = findCombo (*ed, val, id)) { b->setSelectedId (id, juce::sendNotificationSync); return 150; }
            std::fprintf (stderr, "no drop-down with \"%s\"\n", val.toRawUTF8());
            status = 1;
        }
        else if (key == "input") {}
        else if (key == "state")
        {
            juce::MemoryBlock mb;
            juce::File (val).loadFileAsData (mb);
            proc->setStateInformation (mb.getData(), (int) mb.getSize());
            return 300;
        }
        else if (key == "shot")
        {
            const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            const juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (val));
            f.deleteFile();
            juce::FileOutputStream out (f);
            std::unique_ptr<juce::ImageFileFormat> fmt;
            if (f.hasFileExtension ("png")) fmt = std::make_unique<juce::PNGImageFormat>();
            else { auto j = std::make_unique<juce::JPEGImageFormat>(); j->setQuality (0.88f); fmt = std::move (j); }
            if (! out.openedOk() || ! fmt->writeImageToStream (img, out)) { std::fprintf (stderr, "could not write %s\n", val.toRawUTF8()); status = 1; }
            else std::printf ("%s %dx%d\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
        }
        else { std::fprintf (stderr, "unknown step %s\n", a.toRawUTF8()); status = 1; }
        return 1;
    };
    steps.startTimer (200);
    juce::MessageManager::getInstance()->runDispatchLoop();
    run = false;
    audio.join();
    ed.reset();
    proc->releaseResources();
    return status;
}
