#pragma once

#include "RackController.h"
#include "RackLookAndFeel.h"

namespace lzrack
{

inline const Theme& themeOf (juce::Component& component)
{
    if (auto* lnf = dynamic_cast<RackLookAndFeel*> (&component.getLookAndFeel()))
        return lnf->theme();
    static const Theme fallback = darkTheme();
    return fallback;
}

inline juce::String decibels (double db) { return juce::String (db, 1).replaceCharacter ('.', ',') + " dB"; }

// ---------------------------------------------------------------- meter

// Measuring surface: contrast before decoration, no hover effects.
class MeterBar final : public juce::Component
{
public:
    MeterBar() { setTooltip ("Pegel nach der Kette. Klick loescht die Uebersteuerungsmarke."); }

    void setMeter (lzdf::rack::Meter* m) { meter = m; }
    void setTooltip (const juce::String& text) { tooltip = text; }

    void paint (juce::Graphics& g) override
    {
        const auto& t = themeOf (*this);
        auto area = getLocalBounds().toFloat();
        g.setColour (t.dark ? t.background : juce::Colour (0xffdedcd4));
        g.fillRoundedRectangle (area, radius::small);

        if (meter != nullptr)
        {
            const float db = juce::jlimit (-60.0f, 6.0f, meter->peakDb());
            const float norm = (db + 60.0f) / 66.0f;
            auto filled = area.reduced (1.5f);
            filled = filled.withWidth (filled.getWidth() * norm);
            g.setColour (db > -6.0f ? t.meterLoud : t.meter);
            g.fillRoundedRectangle (filled, radius::small - 1.0f);
        }

        // marks at -20 and -6 dBFS
        g.setColour (t.line (1.2f));
        for (float db : { -20.0f, -6.0f })
        {
            const float x = area.getX() + area.getWidth() * (db + 60.0f) / 66.0f;
            g.drawVerticalLine ((int) x, area.getY() + 2.0f, area.getBottom() - 2.0f);
        }

        if (meter != nullptr && meter->clipped())
        {
            g.setColour (t.tally);
            g.fillRoundedRectangle (area.removeFromRight (area.getHeight()).reduced (1.5f), radius::small - 1.0f);
        }
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (meter != nullptr)
            meter->clearClip();
        repaint();
    }

private:
    lzdf::rack::Meter* meter = nullptr;
    juce::String tooltip;
};

// ---------------------------------------------------------------- notches of the suppressor

class NotchView final : public juce::Component
{
public:
    explicit NotchView (lzdf::rack::DefeedbackSlot& s) : slot (s) {}

    void paint (juce::Graphics& g) override
    {
        const auto& t = themeOf (*this);
        auto area = getLocalBounds().toFloat();
        g.setColour (t.dark ? t.background : juce::Colour (0xffeae8e0));
        g.fillRoundedRectangle (area, radius::small);

        const auto& detector = slot.getSuppressor().getDetector();
        const int bins = detector.getNumSpectrumBins();
        const double binHz = detector.getBinHz();
        const auto& spectrum = detector.getSpectrum();

        juce::Path curve;
        bool started = false;
        for (int k = 1; k < bins; ++k)
        {
            const double f = k * binHz;
            if (f < fMin || f > fMax)
                continue;
            const float x = xFor (f, area);
            const float db = juce::jlimit (-90.0f, 0.0f, spectrum[(size_t) k].load (std::memory_order_relaxed));
            const float y = area.getBottom() - area.getHeight() * (db + 90.0f) / 90.0f;
            if (! started)
            {
                curve.startNewSubPath (x, y);
                started = true;
            }
            else
                curve.lineTo (x, y);
        }
        g.setColour (t.textMuted.withAlpha (0.8f));
        g.strokePath (curve, juce::PathStrokeType (1.0f));

        for (const auto& notch : slot.getSuppressor().getBank().published())
        {
            if (! notch.active.load() && notch.depthDb.load() > -0.01f)
                continue;
            const float x = xFor (notch.freq.load(), area);
            const float depth = juce::jlimit (-40.0f, 0.0f, notch.depthDb.load());
            const float height = area.getHeight() * (-depth / 40.0f);
            g.setColour (notch.fixed.load() ? t.accent : t.tally);
            g.fillRect (x - 1.5f, area.getY() + 2.0f, 3.0f, height);
        }

        g.setColour (t.textMuted);
        g.setFont (juce::FontOptions (11.0f));
        for (double f : { 100.0, 1000.0, 10000.0 })
            g.drawText (f >= 1000.0 ? juce::String (f / 1000.0, 0) + " k" : juce::String ((int) f),
                        (int) xFor (f, area) + 3, (int) area.getBottom() - 15, 40, 13,
                        juce::Justification::left);
    }

private:
    static constexpr double fMin = 20.0, fMax = 20000.0;
    static float xFor (double f, juce::Rectangle<float> area)
    {
        return area.getX() + (float) (std::log (f / fMin) / std::log (fMax / fMin)) * area.getWidth();
    }

    lzdf::rack::DefeedbackSlot& slot;
};

// ---------------------------------------------------------------- parameters of one slot

class ParameterPanel final : public juce::Component, private juce::Timer
{
public:
    ParameterPanel (lzdf::rack::SlotProcessor& s, std::function<void()> changeCallback)
        : slot (s), onEdited (std::move (changeCallback))
    {
        if (auto* defeedback = dynamic_cast<lzdf::rack::DefeedbackSlot*> (&slot))
        {
            notches = std::make_unique<NotchView> (*defeedback);
            addAndMakeVisible (*notches);

            fixButton.onClick = [this] { slot.command ("fixAll"); };
            resetButton.onClick = [this] { slot.command ("reset"); };
            addAndMakeVisible (fixButton);
            addAndMakeVisible (resetButton);
        }

        for (int i = 0; i < slot.numParameters(); ++i)
        {
            auto row = std::make_unique<Row>();
            const auto info = slot.parameterInfo (i);
            row->name.setText (info.name, juce::dontSendNotification);
            row->name.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            row->value.setJustificationType (juce::Justification::centredRight);
            row->value.setFont (juce::FontOptions (13.0f));
            row->slider.setSliderStyle (juce::Slider::LinearHorizontal);
            row->slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            row->slider.setRange (0.0, 1.0, 0.0);
            row->slider.setValue (slot.parameterValue (i), juce::dontSendNotification);
            row->slider.onValueChange = [this, i, r = row.get()]
            {
                slot.setParameterValue (i, (float) r->slider.getValue());
                if (onEdited)
                    onEdited();
            };
            addAndMakeVisible (row->name);
            addAndMakeVisible (row->value);
            addAndMakeVisible (row->slider);
            rows.push_back (std::move (row));
        }

        setSize (420, preferredHeight());
        startTimerHz (20);
    }

    int preferredHeight() const
    {
        return (notches != nullptr ? 190 : 20) + (int) rows.size() * 46 + 24;
    }

    void paint (juce::Graphics& g) override { g.fillAll (themeOf (*this).background); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        if (notches != nullptr)
        {
            notches->setBounds (area.removeFromTop (130));
            area.removeFromTop (8);
            auto buttons = area.removeFromTop (38);
            fixButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (0, 2));
            buttons.removeFromLeft (8);
            resetButton.setBounds (buttons.reduced (0, 2));
            area.removeFromTop (8);
        }
        for (auto& row : rows)
        {
            auto line = area.removeFromTop (46);
            auto header = line.removeFromTop (18);
            row->value.setBounds (header.removeFromRight (110));
            row->name.setBounds (header);
            row->slider.setBounds (line.reduced (0, 2));
        }
    }

private:
    struct Row
    {
        juce::Label name, value;
        juce::Slider slider;
    };

    void timerCallback() override
    {
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto info = slot.parameterInfo (i);
            rows[(size_t) i]->value.setText (info.text, juce::dontSendNotification);
            const double current = slot.parameterValue (i);
            if (std::abs (current - rows[(size_t) i]->slider.getValue()) > 1.0e-4)
                rows[(size_t) i]->slider.setValue (current, juce::dontSendNotification);
        }
        if (notches != nullptr)
            notches->repaint();
    }

    lzdf::rack::SlotProcessor& slot;
    std::function<void()> onEdited;
    std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<NotchView> notches;
    juce::TextButton fixButton { "Alle fixieren" },
        resetButton { juce::String (juce::CharPointer_UTF8 ("Zur\xc3\xbc" "cksetzen")) };
};

// Window around a plugin editor or a parameter panel.
class SlotWindow final : public juce::DocumentWindow
{
public:
    SlotWindow (const juce::String& title, juce::Component* content, juce::Colour background,
                std::function<void (SlotWindow*)> closeCallback)
        : DocumentWindow (title, background, juce::DocumentWindow::closeButton),
          onClose (std::move (closeCallback))
    {
        setUsingNativeTitleBar (true);
        const bool resizable = [content]
        {
            if (auto* editor = dynamic_cast<juce::AudioProcessorEditor*> (content))
                return editor->isResizable();
            return false;
        }();
        setContentOwned (content, true);
        setResizable (resizable, false);
        centreWithSize (content->getWidth(), content->getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        if (onClose)
            onClose (this);
    }

private:
    std::function<void (SlotWindow*)> onClose;
};

// ---------------------------------------------------------------- one link in the chain

class SlotRow final : public juce::Component
{
public:
    SlotRow (lzdf::rack::RackChannel& ch, int slotIndex, std::function<void()> rebuild,
             std::function<void (int)> editCallback)
        : channel (ch), index (slotIndex), onChanged (std::move (rebuild)), onEdit (std::move (editCallback))
    {
        auto* processor = channel.processor (index);
        title.setText (processor != nullptr ? processor->name() : "leer", juce::dontSendNotification);
        title.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        addAndMakeVisible (title);

        bypass.setButtonText ("B");
        bypass.setClickingTogglesState (true);
        bypass.setToggleState (channel.slot (index).bypassed, juce::dontSendNotification);
        bypass.setTooltip ("Glied ueberbruecken");
        bypass.onClick = [this]
        {
            channel.slot (index).bypassed = bypass.getToggleState();
            if (onChanged)
                onChanged();
        };
        addAndMakeVisible (bypass);

        edit.setButtonText ("...");
        edit.setTooltip ("Werte dieses Glieds");
        edit.onClick = [this]
        {
            if (onEdit)
                onEdit (index);
        };
        addAndMakeVisible (edit);

        remove.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xc3\x97")));
        remove.setTooltip ("Glied aus der Kette nehmen");
        addAndMakeVisible (remove);
    }

    juce::TextButton& getRemoveButton() { return remove; }

    void paint (juce::Graphics& g) override
    {
        const auto& t = themeOf (*this);
        auto area = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (channel.slot (index).bypassed ? t.surfaceRaised.withAlpha (0.5f) : t.surfaceRaised);
        g.fillRoundedRectangle (area, radius::medium);
        g.setColour (t.line (1.0f));
        g.drawRoundedRectangle (area, radius::medium, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (6, 4);
        remove.setBounds (area.removeFromRight (30));
        area.removeFromRight (4);
        edit.setBounds (area.removeFromRight (34));
        area.removeFromRight (4);
        bypass.setBounds (area.removeFromRight (30));
        area.removeFromRight (6);
        title.setBounds (area);
    }

    void refresh()
    {
        bypass.setToggleState (channel.slot (index).bypassed, juce::dontSendNotification);
        if (auto* defeedback = dynamic_cast<lzdf::rack::DefeedbackSlot*> (channel.processor (index)))
        {
            const int active = defeedback->getSuppressor().activeNotchCount();
            title.setText ("LZ Defeedback" + dot() + juce::String (active) + " Filter",
                           juce::dontSendNotification);
        }
        repaint();
    }

private:
    lzdf::rack::RackChannel& channel;
    int index = 0;
    std::function<void()> onChanged;
    std::function<void (int)> onEdit;
    juce::Label title;
    juce::TextButton bypass, edit, remove;
};

// ---------------------------------------------------------------- one strip

class ChannelStrip final : public juce::Component
{
public:
    ChannelStrip (RackController& c, int channelIndex, std::function<void()> rebuild,
                  std::function<void (int, int)> editCallback)
        : controller (c), index (channelIndex), onChanged (std::move (rebuild)),
          onEditSlot (std::move (editCallback))
    {
        auto& channel = controller.rack.channel (index);

        name.setText (channel.name, juce::dontSendNotification);
        name.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        name.setEditable (false, true, false);
        name.onTextChange = [this]
        {
            controller.rack.channel (index).name = name.getText().toStdString();
            controller.snapshots.markDirty();
        };
        addAndMakeVisible (name);

        removeChannel.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xc3\x97")));
        removeChannel.setTooltip ("Kanal entfernen");
        removeChannel.onClick = [this]
        {
            auto& c2 = controller;
            const int i = index;
            juce::MessageManager::callAsync ([&c2, i] { c2.removeChannel (i); });
        };
        addAndMakeVisible (removeChannel);

        meter.setMeter (&channel.getOutputMeter());
        addAndMakeVisible (meter);

        gain.setSliderStyle (juce::Slider::LinearHorizontal);
        gain.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        gain.setRange (-40.0, 12.0, 0.1);
        gain.setValue (channel.getOutputGainDb(), juce::dontSendNotification);
        gain.setTooltip ("Ausgangspegel des Kanals");
        gain.onValueChange = [this]
        {
            controller.rack.channel (index).setOutputGainDb (gain.getValue());
            controller.snapshots.markDirty();
            gainValue.setText (decibels (gain.getValue()), juce::dontSendNotification);
        };
        addAndMakeVisible (gain);

        gainValue.setText (decibels (channel.getOutputGainDb()), juce::dontSendNotification);
        gainValue.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (gainValue);

        mute.setButtonText ("Stumm");
        mute.setClickingTogglesState (true);
        mute.setToggleState (channel.isMuted(), juce::dontSendNotification);
        mute.setColour (juce::TextButton::buttonOnColourId, themeOf (*this).tally);
        mute.onClick = [this]
        {
            controller.rack.channel (index).setMuted (mute.getToggleState());
            controller.snapshots.markDirty();
        };
        addAndMakeVisible (mute);

        for (auto* box : { &inputBox, &outputBox })
            addAndMakeVisible (*box);
        fillRouting();
        inputBox.onChange = [this]
        {
            std::lock_guard<std::recursive_mutex> edit (controller.rack.getLock());
            controller.rack.channel (index).firstInput = inputBox.getSelectedId() - 2;
        };
        outputBox.onChange = [this]
        {
            std::lock_guard<std::recursive_mutex> edit (controller.rack.getLock());
            controller.rack.channel (index).firstOutput = outputBox.getSelectedId() - 2;
        };

        addSlot.setButtonText ("+ Glied");
        addSlot.setTooltip ("Weiteres Plugin in diese Kette haengen");
        addAndMakeVisible (addSlot);

        buildSlots();
    }

    juce::TextButton& getAddSlotButton() { return addSlot; }
    int getChannelIndex() const noexcept { return index; }

    void buildSlots()
    {
        slotRows.clear();
        auto& channel = controller.rack.channel (index);
        for (int s = 0; s < channel.numSlots(); ++s)
        {
            auto row = std::make_unique<SlotRow> (channel, s, onChanged,
                                                  [this, s] (int)
                                                  {
                                                      if (onEditSlot)
                                                          onEditSlot (index, s);
                                                  });
            row->getRemoveButton().onClick = [this, s]
            {
                auto& c2 = controller;
                const int i = index;
                juce::MessageManager::callAsync ([&c2, i, s] { c2.removeSlot (i, s); });
            };
            addAndMakeVisible (*row);
            slotRows.push_back (std::move (row));
        }
        resized();
    }

    void refresh()
    {
        auto& channel = controller.rack.channel (index);
        meter.repaint();
        if (std::abs (gain.getValue() - channel.getOutputGainDb()) > 0.05)
        {
            gain.setValue (channel.getOutputGainDb(), juce::dontSendNotification);
            gainValue.setText (decibels (channel.getOutputGainDb()), juce::dontSendNotification);
        }
        mute.setToggleState (channel.isMuted(), juce::dontSendNotification);
        for (auto& row : slotRows)
            row->refresh();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = themeOf (*this);
        fillCard (g, t, getLocalBounds().toFloat());
        drawOverline (g, t, chainLabel, "Kette");
        drawOverline (g, t, routingLabel, "Ein / Aus");
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (14);
        auto header = area.removeFromTop (28);
        removeChannel.setBounds (header.removeFromRight (30));
        name.setBounds (header);
        area.removeFromTop (6);
        meter.setBounds (area.removeFromTop (14));
        area.removeFromTop (8);
        auto gainRow = area.removeFromTop (22);
        gainValue.setBounds (gainRow.removeFromRight (80));
        gain.setBounds (gainRow);
        area.removeFromTop (10);
        mute.setBounds (area.removeFromTop (38));
        area.removeFromTop (12);

        auto routing = area.removeFromBottom (30);
        inputBox.setBounds (routing.removeFromLeft (routing.getWidth() / 2 - 4));
        outputBox.setBounds (routing.removeFromRight (routing.getWidth() - 8));
        routingLabel = area.removeFromBottom (18);
        area.removeFromBottom (6);

        chainLabel = area.removeFromTop (18);
        area.removeFromTop (4);
        addSlot.setBounds (area.removeFromBottom (34));
        area.removeFromBottom (8);
        for (auto& row : slotRows)
        {
            row->setBounds (area.removeFromTop (34));
            area.removeFromTop (6);
        }
    }

private:
    void fillRouting()
    {
        auto* device = controller.deviceManager.getCurrentAudioDevice();
        const auto& channel = controller.rack.channel (index);
        inputBox.clear (juce::dontSendNotification);
        outputBox.clear (juce::dontSendNotification);
        inputBox.addItem ("Ein: -", 1);
        outputBox.addItem ("Aus: -", 1);
        const int inputs = device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 8;
        const int outputs = device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 8;
        for (int i = 0; i < juce::jmax (inputs, 1); ++i)
            inputBox.addItem ("Ein: " + juce::String (i + 1), i + 2);
        for (int i = 0; i < juce::jmax (outputs, 1); ++i)
            outputBox.addItem ("Aus: " + juce::String (i + 1), i + 2);
        inputBox.setSelectedId (channel.firstInput + 2, juce::dontSendNotification);
        outputBox.setSelectedId (channel.firstOutput + 2, juce::dontSendNotification);
    }

    RackController& controller;
    int index = 0;
    std::function<void()> onChanged;
    std::function<void (int, int)> onEditSlot;

    juce::Label name, gainValue;
    juce::TextButton removeChannel, mute, addSlot;
    juce::Slider gain;
    MeterBar meter;
    juce::ComboBox inputBox, outputBox;
    juce::Rectangle<int> chainLabel, routingLabel;
    std::vector<std::unique_ptr<SlotRow>> slotRows;
};

// ---------------------------------------------------------------- snapshots

class SnapshotPanel final : public juce::Component
{
public:
    explicit SnapshotPanel (RackController& c, std::function<void()> rebuild)
        : controller (c), onChanged (std::move (rebuild))
    {
        addNew.setButtonText ("+ Schnappschuss");
        addNew.onClick = [this] { askForName(); };
        addAndMakeVisible (addNew);

        panic.setButtonText ("Panik");
        panic.setTooltip ("Alle Filter aller Kanaele sofort zuruecksetzen");
        panic.onClick = [this] { controller.rack.panic(); };
        addAndMakeVisible (panic);

        fade.setSliderStyle (juce::Slider::LinearHorizontal);
        fade.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        fade.setRange (0.0, 10.0, 0.1);
        fade.setValue (controller.settings.fadeSeconds, juce::dontSendNotification);
        fade.onValueChange = [this]
        {
            controller.settings.fadeSeconds = fade.getValue();
            fadeValue.setText (juce::String (fade.getValue(), 1).replaceCharacter ('.', ',') + " s",
                               juce::dontSendNotification);
        };
        addAndMakeVisible (fade);
        fadeValue.setText (juce::String (controller.settings.fadeSeconds, 1).replaceCharacter ('.', ',') + " s",
                           juce::dontSendNotification);
        fadeValue.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (fadeValue);

        midiChannel.addItem ("MIDI: alle", 1);
        for (int i = 1; i <= 16; ++i)
            midiChannel.addItem ("MIDI: Kanal " + juce::String (i), i + 1);
        midiChannel.setSelectedId (controller.remote.getMidiChannel() + 1, juce::dontSendNotification);
        midiChannel.onChange = [this] { controller.remote.setMidiChannel (midiChannel.getSelectedId() - 1); };
        addAndMakeVisible (midiChannel);

        oscPort.setText (juce::String (controller.remote.getOscPort()), juce::dontSendNotification);
        oscPort.setInputRestrictions (5, "0123456789");
        oscPort.setTooltip ("OSC-Port, z. B. 9000");
        oscPort.onReturnKey = [this]
        {
            controller.remote.setOscPort (oscPort.getText().getIntValue());
            controller.openOscPort();
            if (onChanged)
                onChanged();
        };
        addAndMakeVisible (oscPort);

        status.setFont (juce::FontOptions (12.0f));
        status.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (status);

        buildRows();
    }

    void buildRows()
    {
        rows.clear();
        for (int i = 0; i < controller.snapshots.size(); ++i)
        {
            auto row = std::make_unique<Row>();
            row->recall.setButtonText (controller.snapshots.at (i).name);
            row->recall.setClickingTogglesState (false);
            row->recall.onClick = [this, i] { controller.recallSnapshot (i); };
            row->store.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x93")));
            row->store.setTooltip ("Aktuelle Werte in diesen Schnappschuss uebernehmen");
            row->store.onClick = [this, i] { controller.updateSnapshot (i); };
            row->remove.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xc3\x97")));
            row->remove.setTooltip ("Schnappschuss loeschen");
            row->remove.onClick = [this, i]
            {
                auto& c2 = controller;
                juce::MessageManager::callAsync ([&c2, i] { c2.removeSnapshot (i); });
            };
            addAndMakeVisible (row->recall);
            addAndMakeVisible (row->store);
            addAndMakeVisible (row->remove);
            rows.push_back (std::move (row));
        }
        resized();
        refresh();
    }

    void refresh()
    {
        const auto& t = themeOf (*this);
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const bool isActive = controller.snapshots.activeIndex() == i;
            rows[(size_t) i]->recall.setColour (juce::TextButton::buttonColourId,
                                                isActive ? t.accent : t.surfaceRaised);
            rows[(size_t) i]->recall.setColour (juce::TextButton::textColourOffId,
                                                isActive ? t.accentText : t.text);
        }
        juce::String text;
        if (controller.snapshots.isFading())
            text = "Blende " + juce::String (juce::roundToInt (controller.snapshots.progress() * 100.0)) + " %";
        else if (controller.snapshots.isDirty() && controller.snapshots.activeIndex() >= 0)
            text = "Werte weichen vom Schnappschuss ab";
        else
            text = controller.isOscConnected() ? "OSC hoert zu" : "OSC aus";
        const auto last = controller.getLastRemoteMessage();
        if (last.isNotEmpty())
            text += dot() + last;
        status.setText (text, juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = themeOf (*this);
        fillCard (g, t, getLocalBounds().toFloat());
        drawOverline (g, t, listLabel, juce::String (juce::CharPointer_UTF8 ("Schnappsch\xc3\xbc" "sse")));
        drawOverline (g, t, remoteLabel, "Umschalten");
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (14);
        listLabel = area.removeFromTop (18);
        area.removeFromTop (4);

        auto bottom = area.removeFromBottom (112);
        remoteLabel = bottom.removeFromTop (18);
        auto fadeRow = bottom.removeFromTop (22);
        fadeValue.setBounds (fadeRow.removeFromRight (60));
        fade.setBounds (fadeRow);
        bottom.removeFromTop (6);
        auto remoteRow = bottom.removeFromTop (30);
        midiChannel.setBounds (remoteRow.removeFromLeft (remoteRow.getWidth() / 2 - 4));
        oscPort.setBounds (remoteRow.removeFromRight (remoteRow.getWidth() - 8));
        bottom.removeFromTop (6);
        status.setBounds (bottom.removeFromTop (18));

        area.removeFromBottom (8);
        panic.setBounds (area.removeFromBottom (34));
        area.removeFromBottom (8);
        addNew.setBounds (area.removeFromBottom (38));
        area.removeFromBottom (8);

        for (auto& row : rows)
        {
            auto line = area.removeFromTop (38);
            row->remove.setBounds (line.removeFromRight (30));
            line.removeFromRight (4);
            row->store.setBounds (line.removeFromRight (30));
            line.removeFromRight (6);
            row->recall.setBounds (line);
            area.removeFromTop (6);
        }
    }

private:
    struct Row
    {
        juce::TextButton recall, store, remove;
    };

    void askForName()
    {
        auto* window = new juce::AlertWindow ("Schnappschuss sichern",
                                              "Name fuer die aktuellen Werte aller Kanaele:",
                                              juce::MessageBoxIconType::NoIcon);
        window->addTextEditor ("name", "Szene " + juce::String (controller.snapshots.size() + 1));
        window->addButton ("Sichern", 1, juce::KeyPress (juce::KeyPress::returnKey));
        window->addButton ("Abbrechen", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        window->enterModalState (true,
                                 juce::ModalCallbackFunction::create (
                                     [this, window] (int result)
                                     {
                                         if (result == 1)
                                             controller.storeSnapshot (window->getTextEditorContents ("name"));
                                         delete window;
                                     }),
                                 false);
    }

    RackController& controller;
    std::function<void()> onChanged;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton addNew, panic;
    juce::Slider fade;
    juce::Label fadeValue, status;
    juce::ComboBox midiChannel;
    juce::TextEditor oscPort;
    juce::Rectangle<int> listLabel, remoteLabel;
};

// ---------------------------------------------------------------- the whole surface

class RackComponent final : public juce::Component, private juce::Timer
{
public:
    explicit RackComponent (RackController& c, juce::PropertiesFile* properties)
        : controller (c), props (properties)
    {
        lookAndFeel.apply (darkTheme());
        setLookAndFeel (&lookAndFeel);

        title.setText ("LZ Defeedback Rack", juce::dontSendNotification);
        title.setFont (juce::FontOptions (20.0f, juce::Font::bold));
        addAndMakeVisible (title);

        status.setFont (juce::FontOptions (12.0f));
        status.setColour (juce::Label::textColourId, lookAndFeel.theme().textMuted);
        addAndMakeVisible (status);

        setupButton (audioButton, "Audio...", [this] { showAudioSettings(); });
        setupButton (pluginButton, "Plugins...", [this] { showPluginList(); });
        setupButton (loadButton, "Laden...", [this] { loadRack(); });
        setupButton (saveButton, "Sichern...", [this] { saveRack(); });
        setupButton (addChannelButton, "+ Kanal", [this] { controller.addChannel(); });
        setupButton (snapshotToggle, juce::String (juce::CharPointer_UTF8 ("Schnappsch\xc3\xbc" "sse")),
                     [this]
                     {
                         snapshotsOnTop = ! snapshotsOnTop;
                         resized();
                     });

        for (int i = 0; i < 3; ++i)
        {
            auto* button = themeButtons.add (new juce::TextButton (juce::StringArray { "Auto", "Hell", "Dunkel" }[i]));
            button->setClickingTogglesState (true);
            button->setRadioGroupId (1234);
            button->onClick = [this, i]
            {
                themeChoice = i;
                if (props != nullptr)
                    props->setValue ("theme", i);
                applyTheme();
            };
            addAndMakeVisible (*button);
        }

        snapshots = std::make_unique<SnapshotPanel> (controller, [this] { rebuild(); });
        addAndMakeVisible (*snapshots);

        stripHolder.setInterceptsMouseClicks (false, true);
        viewport.setViewedComponent (&stripHolder, false);
        viewport.setScrollBarsShown (false, true, false, true);
        addAndMakeVisible (viewport);

        empty.setJustificationType (juce::Justification::centred);
        empty.setFont (juce::FontOptions (15.0f));
        addAndMakeVisible (empty);

        controller.onRackChanged = [this] { rebuild(); };
        controller.onStateChanged = [this] { refresh(); };

        themeChoice = props != nullptr ? props->getIntValue ("theme", 0) : 0;
        themeButtons[juce::jlimit (0, 2, themeChoice)]->setToggleState (true, juce::dontSendNotification);
        applyTheme();

        rebuild();
        startTimerHz (20);
        setSize (1180, 720);
    }

    ~RackComponent() override
    {
        controller.onRackChanged = nullptr;
        controller.onStateChanged = nullptr;
        windows.clear();
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = themeOf (*this);
        g.fillAll (t.background);
        // quiet glow, two soft radial gradients as in the LZM rules
        auto area = getLocalBounds().toFloat();
        juce::ColourGradient glow (t.accent.withAlpha (t.dark ? 0.10f : 0.08f), area.getWidth() * 0.15f, 0.0f,
                                   t.background.withAlpha (0.0f), area.getWidth() * 0.15f,
                                   area.getHeight() * 0.7f, true);
        g.setGradientFill (glow);
        g.fillRect (area);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        const bool narrow = getWidth() < 980;
        const bool sidePanel = getWidth() >= 760;
        snapshotToggle.setVisible (! sidePanel);

        auto header = area.removeFromTop (narrow ? 80 : 38);
        auto topRow = narrow ? header.removeFromTop (34) : header;

        auto themeArea = topRow.removeFromRight (186);
        const int themeWidth = themeArea.getWidth() / 3;
        for (int i = 0; i < 3; ++i)
            themeButtons[i]->setBounds (
                themeArea.removeFromLeft (i == 2 ? themeArea.getWidth() : themeWidth).reduced (1, 0));

        title.setBounds (topRow.removeFromLeft (juce::jmin (250, topRow.getWidth())));
        if (narrow)
        {
            status.setBounds (topRow.reduced (8, 0));
            header.removeFromTop (8);
            layoutButtons (header.removeFromTop (34));
        }
        else
        {
            layoutButtons (topRow.removeFromRight (juce::jmin (560, topRow.getWidth())));
            status.setBounds (topRow.reduced (8, 0));
        }

        area.removeFromTop (12);

        if (sidePanel)
        {
            snapshots->setVisible (true);
            snapshots->setBounds (area.removeFromRight (284));
            area.removeFromRight (12);
            viewport.setBounds (area);
        }
        else
        {
            snapshots->setVisible (snapshotsOnTop);
            viewport.setBounds (area);
            if (snapshotsOnTop)
            {
                snapshots->setBounds (area);
                snapshots->toFront (false);
            }
        }
        empty.setBounds (viewport.getBounds());
        layoutStrips();
    }

private:
    void setupButton (juce::TextButton& button, const juce::String& text, std::function<void()> action)
    {
        button.setButtonText (text);
        button.onClick = std::move (action);
        addAndMakeVisible (button);
    }

    void layoutButtons (juce::Rectangle<int> row)
    {
        juce::TextButton* order[] = { &addChannelButton, &audioButton, &pluginButton,
                                      &loadButton,       &saveButton,  &snapshotToggle };
        int count = 0;
        for (auto* b : order)
            count += b->isVisible() ? 1 : 0;
        count = juce::jmax (1, count);
        const int w = row.getWidth() / count;
        for (auto* b : order)
            if (b->isVisible())
                b->setBounds (row.removeFromLeft (w).reduced (3, 0));
    }

    void layoutStrips()
    {
        const int stripWidth = 248, gap = 12;
        const int height = juce::jmax (360, viewport.getHeight() - 8);
        stripHolder.setSize ((int) strips.size() * (stripWidth + gap) + gap, height);
        int x = gap;
        for (auto& strip : strips)
        {
            strip->setBounds (x, 0, stripWidth, height);
            x += stripWidth + gap;
        }
        empty.setVisible (strips.empty());
    }

    void rebuild()
    {
        strips.clear();
        for (int i = 0; i < controller.rack.numChannels(); ++i)
        {
            auto strip = std::make_unique<ChannelStrip> (controller, i, [this] { refresh(); },
                                                         [this] (int channel, int slot)
                                                         { openSlotWindow (channel, slot); });
            strip->getAddSlotButton().onClick = [this, i] { showPluginMenu (i); };
            stripHolder.addAndMakeVisible (*strip);
            strips.push_back (std::move (strip));
        }
        snapshots->buildRows();
        empty.setText (juce::String (juce::CharPointer_UTF8 (
                           "Noch kein Kanal. \xe2\x80\x9e+ Kanal\xe2\x80\x9c legt einen Zug mit LZ Defeedback an.")),
                       juce::dontSendNotification);
        resized();
        refresh();
    }

    void refresh()
    {
        for (auto& strip : strips)
            strip->refresh();
        snapshots->refresh();
        status.setText (controller.deviceSummary() + dot() + "Latenz "
                            + juce::String (controller.latencyMs(), 1).replaceCharacter ('.', ',') + " ms",
                        juce::dontSendNotification);
    }

    void timerCallback() override
    {
        refresh();
        if (themeChoice == 0 && juce::Desktop::getInstance().isDarkModeActive() != lookAndFeel.theme().dark)
            applyTheme();
    }

    void applyTheme()
    {
        const bool dark = themeChoice == 0 ? juce::Desktop::getInstance().isDarkModeActive() : themeChoice == 2;
        lookAndFeel.apply (dark ? darkTheme() : lightTheme());
        status.setColour (juce::Label::textColourId, lookAndFeel.theme().textMuted);
        empty.setColour (juce::Label::textColourId, lookAndFeel.theme().textMuted);
        if (auto* parent = getTopLevelComponent())
            parent->repaint();
        rebuild();
    }

    void showAudioSettings()
    {
        auto* selector = new juce::AudioDeviceSelectorComponent (controller.deviceManager, 1, 16, 1, 16, true,
                                                                 false, false, false);
        selector->setSize (520, 480);
        addWindow ("Audio und MIDI", selector);
    }

    void showPluginList()
    {
        if (props == nullptr)
            return;
        auto* list = new juce::PluginListComponent (controller.formatManager, controller.knownPlugins,
                                                    props->getFile().getSiblingFile ("plugin-liste.xml"), props);
        list->setSize (640, 520);
        addWindow ("Plugins suchen", list);
    }

    void showPluginMenu (int channelIndex)
    {
        juce::PopupMenu menu;
        menu.addItem (1, "LZ Defeedback");
        menu.addSeparator();
        const auto types = controller.knownPlugins.getTypes();
        for (int i = 0; i < types.size(); ++i)
            menu.addItem (100 + i, types[i].name + "  (" + types[i].pluginFormatName + ")");
        if (types.isEmpty())
            menu.addItem (2, "Noch keine Plugins gefunden...", true);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (
                                strips[(size_t) channelIndex]->getAddSlotButton()),
                            [this, channelIndex, types] (int result)
                            {
                                if (result == 1)
                                    controller.addDefeedbackSlot (channelIndex);
                                else if (result == 2)
                                    showPluginList();
                                else if (result >= 100 && result - 100 < types.size())
                                {
                                    juce::String error;
                                    if (! controller.addPluginSlot (channelIndex, types[result - 100], error))
                                        juce::NativeMessageBox::showMessageBoxAsync (
                                            juce::MessageBoxIconType::WarningIcon, "Plugin nicht geladen", error);
                                }
                            });
    }

    void openSlotWindow (int channelIndex, int slotIndex)
    {
        auto* channel = controller.rack.channelOrNull (channelIndex);
        if (channel == nullptr)
            return;
        auto* processor = channel->processor (slotIndex);
        if (processor == nullptr)
            return;

        if (auto* hosted = dynamic_cast<HostedSlot*> (processor))
            if (auto* instance = hosted->getInstance())
                if (instance->hasEditor())
                {
                    if (auto* editor = instance->createEditorIfNeeded())
                    {
                        addWindow (instance->getName(), editor);
                        return;
                    }
                }

        auto* panel = new ParameterPanel (*processor, [this] { controller.snapshots.markDirty(); });
        addWindow (juce::String (processor->name()) + dot() + juce::String (channel->name), panel);
    }

    void addWindow (const juce::String& title_, juce::Component* content)
    {
        auto* window = new SlotWindow (title_, content, lookAndFeel.theme().background,
                                       [this] (SlotWindow* w)
                                       {
                                           juce::MessageManager::callAsync ([this, w]
                                                                           { windows.removeObject (w); });
                                       });
        windows.add (window);
    }

    void saveRack()
    {
        chooser = std::make_unique<juce::FileChooser> ("Rack sichern", defaultFile(), "*.lzrack");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto file = fc.getResult();
                                  if (file == juce::File())
                                      return;
                                  if (! controller.save (file.withFileExtension ("lzrack")))
                                      juce::NativeMessageBox::showMessageBoxAsync (
                                          juce::MessageBoxIconType::WarningIcon, "Nicht gesichert",
                                          "Die Datei liess sich nicht schreiben.");
                                  else if (props != nullptr)
                                      props->setValue ("lastRack", file.getFullPathName());
                              });
    }

    void loadRack()
    {
        chooser = std::make_unique<juce::FileChooser> ("Rack laden", defaultFile(), "*.lzrack");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto file = fc.getResult();
                                  if (file == juce::File())
                                      return;
                                  const auto result = controller.load (file);
                                  if (! result.ok)
                                      juce::NativeMessageBox::showMessageBoxAsync (
                                          juce::MessageBoxIconType::WarningIcon, "Nicht geladen", result.error);
                                  else if (result.missingSlots > 0)
                                      juce::NativeMessageBox::showMessageBoxAsync (
                                          juce::MessageBoxIconType::InfoIcon, "Plugins fehlen",
                                          juce::String (result.missingSlots)
                                              + " Glied(er) der Ketten sind auf diesem Rechner nicht "
                                                "installiert. Die Ketten behalten ihre Reihenfolge, die "
                                                "fehlenden Glieder sind durchgereicht.");
                                  if (result.ok && props != nullptr)
                                      props->setValue ("lastRack", file.getFullPathName());
                              });
    }

    juce::File defaultFile() const
    {
        const auto remembered = props != nullptr ? props->getValue ("lastRack") : juce::String();
        if (remembered.isNotEmpty())
            return juce::File (remembered);
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    }

    RackController& controller;
    juce::PropertiesFile* props = nullptr;
    RackLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Label title, status, empty;
    juce::TextButton audioButton, pluginButton, loadButton, saveButton, addChannelButton, snapshotToggle;
    juce::OwnedArray<juce::TextButton> themeButtons;
    juce::Viewport viewport;
    juce::Component stripHolder;
    std::vector<std::unique_ptr<ChannelStrip>> strips;
    std::unique_ptr<SnapshotPanel> snapshots;
    juce::OwnedArray<SlotWindow> windows;
    std::unique_ptr<juce::FileChooser> chooser;
    int themeChoice = 0;
    bool snapshotsOnTop = false;
};

} // namespace lzrack
