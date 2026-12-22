#pragma once
#include "../../common/FloatCmp.h"
// The beat generator's step editor (Grooves page): the style's pattern as a grid, one row per drum, one column per step.
// Click a step to add or remove a hit, drag to paint; right-click (or shift-click, or the mouse wheel) changes how hard
// it is played. The generator keeps adding its variation, fills and parts on top, live. "Save as my style" keeps it
// under "Your styles" (beatgen::userStyles, saved as a user setting by GroovesView).

#include "HardwareLook.h"
#include "BeatGen.h"

class StepEditor : public juce::Component
{
public:
    using Lines = std::vector<std::pair<int, std::string>>;
    std::function<void (const Lines&)> onChange;                    // every edit: play it
    std::function<void (const juce::String& name, const Lines&)> onSave;
    std::function<void()> onDelete, onDone;

    StepEditor()
    {
        for (auto* b : { &addBox, &lengthBox })
            addAndMakeVisible (b);
        for (auto* b : { &clearButton, &revertButton, &saveButton, &deleteButton, &doneButton })
        {
            addAndMakeVisible (b);
            b->getProperties().set ("noLed", true);
        }
        addBox.setTextWhenNothingSelected ("+ Drum");
        addBox.setTooltip ("Add a row for another drum");
        addBox.onChange = [this]
        {
            const int note = addBox.getSelectedId() - 1000;
            addBox.setSelectedId (0, juce::dontSendNotification);
            if (note == 0) return;
            lines.push_back ({ note, std::string (lineLength(), '.') });
            sortRows();
            fillAddBox();
            changed();
        };
        lengthBox.addItem ("1 bar", 1);
        lengthBox.addItem ("2 bars", 2);
        lengthBox.addItem ("4 bars", 4);
        lengthBox.setTooltip ("How long the pattern is before it repeats");
        lengthBox.onChange = [this] { setBars (lengthBox.getSelectedId()); };
        clearButton.setTooltip ("Remove every hit");
        clearButton.onClick = [this] { for (auto& l : lines) std::fill (l.second.begin(), l.second.end(), '.'); changed(); };
        revertButton.setTooltip ("Back to the pattern you started from");
        revertButton.onClick = [this] { lines = startLines; sortRows(); fillAddBox(); updateLength(); changed(); };
        saveButton.setTooltip ("Keep this pattern under \"Your styles\" in the Style list");
        saveButton.onClick = [this] { askName(); };
        deleteButton.setTooltip ("Remove this style from \"Your styles\"");
        deleteButton.onClick = [this] { if (onDelete) onDelete(); };
        doneButton.setTooltip ("Close the editor (without saving, the style goes back to what it was)");
        doneButton.onClick = [this] { if (onDone) onDone(); };
    }

    // start editing a style (its number: built-in or your own)
    void edit (int styleId)
    {
        base = beatgen::baseStyleOf (styleId);
        const auto& st = beatgen::styleOf (styleId);
        steps = st.steps;
        title = st.name;
        num = st.num; den = st.den;
        pulses = beatgen::pulseSteps (st);
        ownStyle = styleId >= beatgen::kUserStyleBase;
        lines = beatgen::linesOf (styleId);
        startLines = lines;
        sortRows();
        fillAddBox();
        updateLength();
        deleteButton.setVisible (ownStyle);
        resized();
        repaint();
    }

    const Lines& getLines() const { return lines; }
    int baseStyle() const { return base; }
    bool editingOwnStyle() const { return ownStyle; }
    juce::String styleName() const { return title; }

    static juce::String drumName (int note)
    {
        using namespace beatgen;
        switch (note)
        {
            case kCym:      return "Cymbal";
            case kKick:     return "Kick";
            case kSide:     return "Side stick";
            case kSnare:    return "Snare";
            case kRim:      return "Rim shot";
            case kFloorLow: return "Low floor tom";
            case kHat:      return "Hi-hat";
            case kFloor:    return "Floor tom";
            case kPedal:    return "Hat pedal";
            case kTomMid:   return "Mid tom";
            case kOpenHat:  return "Open hat";
            case kTomHi:    return "High tom";
            case kCrash:    return "Crash";
            case kRide:     return "Ride";
            case kChina:    return "China";
            case kBell:     return "Ride bell";
            case kCowbell:  return "Cowbell";
            case kCrash2:   return "Crash 2";
            default:        return "Note " + juce::String (note);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Colours::lcd);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.0f, 1.0f);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("Edit steps: " + title + (title.contains ("/") ? juce::String() : "  (" + juce::String (num) + "/" + juce::String (den) + ")"), titleRect, juce::Justification::centredLeft, true);
        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText ("Click: hit on/off, drag to paint.  Right-click or wheel: softer / harder.  Variation, fills and parts still play on top.",
                    hintRect, juce::Justification::centredLeft, true);

        const int cols = (int) lineLength();
        if (lines.empty() || cols == 0)
        {
            g.drawText ("No drums: add one with + Drum", grid, juce::Justification::centred);
            return;
        }
        const float cw = (float) grid.getWidth() / (float) cols, rh = rowHeight();
        for (int r = 0; r < (int) lines.size(); ++r)
        {
            const float y = (float) grid.getY() + rh * (float) r;
            g.setColour (r % 2 == 0 ? Colours::panel.withAlpha (0.6f) : Colours::panel.withAlpha (0.3f));
            g.fillRect ((float) labels.getX(), y, (float) (grid.getRight() - labels.getX()), rh);
            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (juce::jlimit (9.0f, 12.0f, rh * 0.6f)));
            g.drawText (drumName (lines[(size_t) r].first), juce::Rectangle<float> ((float) labels.getX(), y, (float) labels.getWidth() - 8.0f, rh),
                        juce::Justification::centredRight, true);
            for (int c = 0; c < cols; ++c)
            {
                const auto cell = juce::Rectangle<float> ((float) grid.getX() + cw * (float) c, y, cw, rh).reduced (juce::jmin (2.0f, cw * 0.12f), 2.0f);
                const char v = lines[(size_t) r].second[(size_t) c];
                const bool beat = isPulse (c % steps);
                g.setColour (beat ? Colours::outline.brighter (0.25f) : Colours::outline);
                g.fillRoundedRectangle (cell, 2.0f);
                if (v != '.')
                {
                    const float a = v == 'X' ? 1.0f : v == 'x' ? 0.8f : v == 'o' ? 0.55f : 0.32f;
                    g.setColour (Colours::accent.withAlpha (a));
                    g.fillRoundedRectangle (cell, 2.0f);
                    if (v == 'X')
                    {
                        g.setColour (Colours::text);
                        g.drawRoundedRectangle (cell.reduced (0.5f), 2.0f, 1.2f);
                    }
                }
            }
        }
        // konnakol: how each step is said, counted in its beat (Ta Ka Di Mi) or odd group (Ta Ki Ta ...)
        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (juce::jlimit (8.0f, 11.0f, cw * 0.42f)));
        g.drawText ("Say", sayRow.withWidth (labels.getWidth() - 8), juce::Justification::centredRight, true);
        for (int c = 0; c < cols; ++c)
            if (const char* say = beatgen::konnakolAt (pulses, steps, c % steps))
            {
                g.setColour (isPulse (c % steps) ? Colours::text : Colours::dimText);
                g.drawText (say, juce::Rectangle<float> ((float) grid.getX() + cw * (float) c, (float) sayRow.getY(), cw, (float) sayRow.getHeight()),
                            juce::Justification::centred, false);
            }
        // bar lines
        g.setColour (Colours::accent2.withAlpha (0.7f));
        for (int b = 0; b <= cols / steps; ++b)
            g.drawVerticalLine (grid.getX() + (int) std::lround (cw * (float) (b * steps)), (float) grid.getY(), (float) grid.getBottom());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto head = r.removeFromTop (26);
        doneButton.setBounds (head.removeFromRight (70).reduced (0, 1));
        head.removeFromRight (6);
        deleteButton.setBounds (head.removeFromRight (70).reduced (0, 1));
        if (deleteButton.isVisible()) head.removeFromRight (6);
        saveButton.setBounds (head.removeFromRight (140).reduced (0, 1));
        head.removeFromRight (6);
        revertButton.setBounds (head.removeFromRight (70).reduced (0, 1));
        head.removeFromRight (6);
        clearButton.setBounds (head.removeFromRight (64).reduced (0, 1));
        head.removeFromRight (6);
        lengthBox.setBounds (head.removeFromRight (84).reduced (0, 1));
        head.removeFromRight (6);
        addBox.setBounds (head.removeFromRight (110).reduced (0, 1));
        titleRect = head;
        hintRect = r.removeFromTop (16);
        r.removeFromTop (4);
        sayRow = r.removeFromBottom (18);
        labels = r.removeFromLeft (96);
        grid = r;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto [row, col] = cellAt (e.position);
        if (row < 0) return;
        char& v = lines[(size_t) row].second[(size_t) col];
        if (e.mods.isPopupMenu() || e.mods.isShiftDown())
        {
            v = v == '.' ? 'g' : v == 'g' ? 'o' : v == 'o' ? 'x' : v == 'x' ? 'X' : 'g';
            paintWith = 0;
        }
        else
        {
            v = v == '.' ? 'x' : '.';
            paintWith = v;
        }
        lastCell = { row, col };
        changed();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (paintWith == 0) return;
        const auto [row, col] = cellAt (e.position);
        if (row < 0 || std::make_pair (row, col) == lastCell) return;
        lastCell = { row, col };
        char& v = lines[(size_t) row].second[(size_t) col];
        if (v == paintWith || (paintWith == 'x' && v != '.')) return;
        v = paintWith;
        changed();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const auto [row, col] = cellAt (e.position);
        if (row < 0 || fcmp::isZero (w.deltaY)) return;
        static const char order[] { '.', 'g', 'o', 'x', 'X' };
        char& v = lines[(size_t) row].second[(size_t) col];
        int i = (int) (std::find (std::begin (order), std::end (order), v) - std::begin (order));
        i = juce::jlimit (0, 4, (i > 4 ? 0 : i) + (w.deltaY > 0.0f ? 1 : -1));
        if (order[i] == v) return;
        v = order[i];
        changed();
    }

private:
    Lines lines, startLines;
    int steps = 16, base = 0, num = 4, den = 4;
    std::vector<int> pulses;
    bool ownStyle = false;
    juce::String title;
    char paintWith = 0;
    std::pair<int, int> lastCell { -1, -1 };
    juce::Rectangle<int> titleRect, hintRect, labels, grid, sayRow;
    juce::ComboBox addBox, lengthBox;
    juce::TextButton clearButton { "Clear" }, revertButton { "Revert" }, saveButton { "Save as my style" },
                     deleteButton { "Delete" }, doneButton { "Done" };

    size_t lineLength() const { return lines.empty() ? (size_t) steps : lines.front().second.size(); }
    float rowHeight() const { return juce::jmin (28.0f, (float) grid.getHeight() / (float) juce::jmax (1, (int) lines.size())); }
    bool isPulse (int s) const { return std::find (pulses.begin(), pulses.end(), s) != pulses.end(); }

    std::pair<int, int> cellAt (juce::Point<float> p) const
    {
        const int cols = (int) lineLength();
        if (! grid.toFloat().contains (p) || lines.empty() || cols == 0) return { -1, -1 };
        const int row = (int) ((p.y - (float) grid.getY()) / rowHeight());
        const int col = (int) ((p.x - (float) grid.getX()) / ((float) grid.getWidth() / (float) cols));
        if (row < 0 || row >= (int) lines.size() || col < 0 || col >= cols) return { -1, -1 };
        return { row, col };
    }

    // cymbals at the top, kick at the bottom (like a drum chart)
    void sortRows()
    {
        auto rank = [] (int note)
        {
            using namespace beatgen;
            static const int order[] { kCym, kCrash, kCrash2, kChina, kRide, kBell, kOpenHat, kHat, kCowbell, kTomHi, kTomMid,
                                       kSnare, kRim, kSide, kFloor, kFloorLow, kPedal, kKick };
            const auto* it = std::find (std::begin (order), std::end (order), note);
            return (int) (it - std::begin (order));
        };
        std::stable_sort (lines.begin(), lines.end(), [&] (const auto& a, const auto& b) { return rank (a.first) < rank (b.first); });
    }

    void fillAddBox()
    {
        using namespace beatgen;
        addBox.clear (juce::dontSendNotification);
        for (int note : std::initializer_list<int> { kKick, kSnare, kSide, kRim, kHat, kOpenHat, kPedal, kTomHi, kTomMid, kFloor, kFloorLow, kRide, kBell,
                          kCrash, kCrash2, kChina, kCowbell, kCym })
            if (std::none_of (lines.begin(), lines.end(), [note] (const auto& l) { return l.first == note; }))
                addBox.addItem (drumName (note), note + 1000);
    }

    void updateLength()
    {
        const int bars = juce::jmax (1, (int) (lineLength() / (size_t) steps));
        lengthBox.setSelectedId (bars == 1 || bars == 2 || bars == 4 ? bars : 0, juce::dontSendNotification);
        if (bars != 1 && bars != 2 && bars != 4) lengthBox.setText (juce::String (bars) + " bars", juce::dontSendNotification);
    }

    // longer: the bars repeat; shorter: the first bars stay
    void setBars (int bars)
    {
        if (bars < 1) return;
        const size_t len = (size_t) (bars * steps);
        for (auto& [note, s] : lines)
        {
            const std::string old = s;
            s.resize (len, '.');
            for (size_t i = old.size(); i < len; ++i) s[i] = old[i % old.size()];
        }
        changed();
    }

    void changed()
    {
        repaint();
        if (onChange) onChange (lines);
    }

    void askName()
    {
        auto* w = new juce::AlertWindow ("Save as my style", "A name for this pattern (it shows under \"Your styles\"):", juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", ownStyle ? title : title + " (mine)");
        w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<StepEditor> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
        {
            if (safe == nullptr || result != 1) return;
            const auto name = w->getTextEditorContents ("name").trim();
            if (name.isNotEmpty() && safe->onSave) safe->onSave (name, safe->lines);
        }), true);
    }
};
