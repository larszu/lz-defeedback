#pragma once

#include "../rack/DefeedbackSlot.h"
#include "HostedSlot.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_osc/juce_osc.h>

namespace lzrack
{

// "  <middle dot>  " as a separator; written as an escape so MSVC needs no UTF-8 switch.
inline juce::String dot() { return juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")); }

// Everything behind the surface: audio device, the rack itself, snapshots, remote control
// and the rack file. The audio callback only ever touches the engine.
class RackController final : public juce::AudioIODeviceCallback,
                             private juce::MidiInputCallback,
                             private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback>,
                             private juce::Timer,
                             private juce::AsyncUpdater
{
public:
    RackController()
    {
        juce::addDefaultFormatsToManager (formatManager); // VST3 and AU
        startTimerHz (25); // steps the snapshot crossfade
    }

    ~RackController() override
    {
        stopTimer();
        osc.removeListener (this);
        osc.disconnect();
        deviceManager.removeMidiInputDeviceCallback ({}, this);
        deviceManager.removeAudioCallback (this);
    }

    // ---------------------------------------------------------------- audio

    void start (const juce::XmlElement* savedDeviceState)
    {
        deviceManager.initialise (2, 2, savedDeviceState, true);
        deviceManager.addAudioCallback (this);
        deviceManager.addMidiInputDeviceCallback ({}, this);
        openOscPort();
    }

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override
    {
        rack.prepare (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
    }

    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        rack.process (inputChannelData, numInputChannels, outputChannelData, numOutputChannels, numSamples);
    }

    // ---------------------------------------------------------------- rack

    // Held while the rack is rebuilt; the audio thread then puts out one silent block.
    using ScopedEdit = std::lock_guard<std::recursive_mutex>;

    int addChannel (const juce::String& name = {})
    {
        int index = 0;
        {
            ScopedEdit edit (rack.getLock());
            const int inputs = rack.numChannels();
            index = rack.addChannel ((name.isNotEmpty() ? name : "Kanal " + juce::String (inputs + 1)).toStdString(),
                                     inputs, inputs, 1);
            rack.channel (index).addSlot (std::make_unique<lzdf::rack::DefeedbackSlot>());
        }
        changed();
        return index;
    }

    void removeChannel (int index)
    {
        {
            ScopedEdit edit (rack.getLock());
            rack.removeChannel (index);
        }
        changed();
    }

    bool addPluginSlot (int channelIndex, const juce::PluginDescription& description, juce::String& error)
    {
        auto instance = formatManager.createPluginInstance (description, rack.getSampleRate(),
                                                            rack.getBlockSize(), error);
        if (instance == nullptr)
            return false;
        auto slot = std::make_unique<HostedSlot> (std::move (instance), description.createIdentifierString());
        {
            ScopedEdit edit (rack.getLock());
            if (auto* channel = rack.channelOrNull (channelIndex))
                channel->addSlot (std::move (slot));
            else
                return false;
        }
        changed();
        return true;
    }

    void addDefeedbackSlot (int channelIndex)
    {
        {
            ScopedEdit edit (rack.getLock());
            if (auto* channel = rack.channelOrNull (channelIndex))
                channel->addSlot (std::make_unique<lzdf::rack::DefeedbackSlot>());
        }
        changed();
    }

    void removeSlot (int channelIndex, int slotIndex)
    {
        {
            ScopedEdit edit (rack.getLock());
            if (auto* channel = rack.channelOrNull (channelIndex))
                channel->removeSlot (slotIndex);
        }
        changed();
    }

    void moveSlot (int channelIndex, int from, int to)
    {
        {
            ScopedEdit edit (rack.getLock());
            if (auto* channel = rack.channelOrNull (channelIndex))
                channel->moveSlot (from, to);
        }
        changed();
    }

    // Builds a slot from its identifier when a rack file is read.
    std::unique_ptr<lzdf::rack::SlotProcessor> buildSlot (const std::string& identifier)
    {
        if (identifier == lzdf::rack::DefeedbackSlot::kIdentifier)
            return std::make_unique<lzdf::rack::DefeedbackSlot>();

        if (auto description = knownPlugins.getTypeForIdentifierString (identifier))
        {
            juce::String error;
            auto instance = formatManager.createPluginInstance (*description, rack.getSampleRate(),
                                                                rack.getBlockSize(), error);
            if (instance != nullptr)
                return std::make_unique<HostedSlot> (std::move (instance), description->createIdentifierString());
        }
        return nullptr;
    }

    // ---------------------------------------------------------------- snapshots

    void storeSnapshot (const juce::String& name)
    {
        snapshots.add (name.toStdString(), rack);
        snapshots.clearDirty();
        changed();
    }

    void recallSnapshot (int index)
    {
        snapshots.recall (index, rack, settings.fadeSeconds);
        stateChanged();
    }

    void updateSnapshot (int index)
    {
        snapshots.update (index, rack);
        snapshots.clearDirty();
        changed();
    }

    void removeSnapshot (int index)
    {
        snapshots.remove (index);
        changed();
    }

    // ---------------------------------------------------------------- remote

    void openOscPort()
    {
        osc.removeListener (this);
        osc.disconnect();
        oscConnected = false;
        if (! remote.isOscEnabled())
            return;
        oscConnected = osc.connect (remote.getOscPort());
        if (oscConnected)
            osc.addListener (this);
    }

    bool isOscConnected() const noexcept { return oscConnected; }
    juce::String getLastRemoteMessage() const { return lastRemote; }

    // ---------------------------------------------------------------- file

    bool save (const juce::File& file)
    {
        const auto text = lzdf::rack::document::toText (rack, snapshots, remote, settings);
        if (! file.replaceWithText (text))
            return false;
        documentFile = file;
        return true;
    }

    lzdf::rack::document::LoadResult load (const juce::File& file)
    {
        lzdf::rack::document::LoadResult result;
        if (! file.existsAsFile())
        {
            result.error = "Datei nicht gefunden";
            return result;
        }
        {
            ScopedEdit edit (rack.getLock());
            result = lzdf::rack::document::fromText (file.loadFileAsString().toStdString(), rack, snapshots,
                                                     remote, settings,
                                                     [this] (const std::string& id)
                                                     { return buildSlot (id); });
        }
        if (result.ok)
        {
            documentFile = file;
            openOscPort();
            changed();
        }
        return result;
    }

    juce::File getDocumentFile() const { return documentFile; }

    // ---------------------------------------------------------------- status

    double latencyMs() const
    {
        double samples = rack.latencySamples();
        if (auto* device = deviceManager.getCurrentAudioDevice())
        {
            samples += device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()
                       + device->getCurrentBufferSizeSamples();
            return samples / juce::jmax (1.0, device->getCurrentSampleRate()) * 1000.0;
        }
        return samples / juce::jmax (1.0, rack.getSampleRate()) * 1000.0;
    }

    juce::String deviceSummary() const
    {
        if (auto* device = deviceManager.getCurrentAudioDevice())
            return device->getName() + dot() + juce::String (device->getCurrentSampleRate() / 1000.0, 1)
                   + " kHz" + dot() + juce::String (device->getCurrentBufferSizeSamples()) + " Samples";
        return "Kein Audiogeraet";
    }

    std::function<void()> onRackChanged;  // strips or chains were rebuilt
    std::function<void()> onStateChanged; // values moved (snapshot, remote control)

    lzdf::rack::RackEngine rack;
    lzdf::rack::SnapshotStore snapshots;
    lzdf::rack::RemoteMap remote;
    lzdf::rack::document::Settings settings;

    juce::AudioDeviceManager deviceManager;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;

private:
    void changed()
    {
        if (onRackChanged)
            onRackChanged();
    }

    void stateChanged()
    {
        if (onStateChanged)
            onStateChanged();
    }

    void timerCallback() override
    {
        if (snapshots.isFading())
        {
            snapshots.advance (1.0 / 25.0, rack);
            stateChanged();
        }
    }

    // MIDI arrives on its own thread: collect and carry out on the message thread.
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message) override
    {
        if (! message.isProgramChange())
            return;
        const auto action = remote.fromProgramChange (message.getChannel(), message.getProgramChangeNumber());
        if (! action.isValid())
            return;
        {
            const juce::ScopedLock sl (pendingLock);
            pending.push_back (action);
            pendingText = "MIDI PC " + juce::String (message.getProgramChangeNumber()) + " (Kanal "
                          + juce::String (message.getChannel()) + ")";
        }
        triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        std::vector<lzdf::rack::RemoteAction> actions;
        {
            const juce::ScopedLock sl (pendingLock);
            actions.swap (pending);
            lastRemote = pendingText;
        }
        for (const auto& action : actions)
            lzdf::rack::applyAction (action, rack, snapshots, settings.fadeSeconds);
        if (! actions.empty())
            stateChanged();
    }

    void oscMessageReceived (const juce::OSCMessage& message) override
    {
        std::vector<float> args;
        for (const auto& argument : message)
        {
            if (argument.isFloat32())
                args.push_back (argument.getFloat32());
            else if (argument.isInt32())
                args.push_back ((float) argument.getInt32());
            else if (argument.isString())
                args.push_back (argument.getString().getFloatValue());
        }
        const auto address = message.getAddressPattern().toString();
        const auto action = remote.fromOsc (address.toStdString(), args.data(), (int) args.size());
        lastRemote = "OSC " + address;
        if (action.isValid())
        {
            lzdf::rack::applyAction (action, rack, snapshots, settings.fadeSeconds);
            stateChanged();
        }
    }

    juce::OSCReceiver osc;
    bool oscConnected = false;
    juce::String lastRemote, pendingText;
    juce::CriticalSection pendingLock;
    std::vector<lzdf::rack::RemoteAction> pending;
    juce::File documentFile;
};

} // namespace lzrack
