#pragma once

#include "../rack/RackDocument.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace lzrack
{

// A hosted VST3/AU as one link of a chain. Parameters are addressed normalised, like
// every other slot, so snapshots treat the built-in suppressor and a plugin alike.
//
// Parameters are set from the message thread only (snapshot fade, remote control, UI);
// process() runs on the audio thread.
class HostedSlot final : public lzdf::rack::SlotProcessor
{
public:
    HostedSlot (std::unique_ptr<juce::AudioPluginInstance> pluginInstance, juce::String identifierString)
        : instance (std::move (pluginInstance)), ident (std::move (identifierString))
    {
        if (instance != nullptr)
            parameters = instance->getParameters();
    }

    ~HostedSlot() override
    {
        if (instance != nullptr)
            instance->releaseResources();
    }

    std::string identifier() const override { return ident.toStdString(); }
    std::string name() const override
    {
        return instance != nullptr ? instance->getName().toStdString() : ident.toStdString();
    }

    void prepare (double sampleRate, int maxBlock, int numChannels) override
    {
        if (instance == nullptr)
            return;
        stripChannels = juce::jmax (1, numChannels);
        block = juce::jmax (1, maxBlock);
        instance->releaseResources();
        instance->setPlayConfigDetails (stripChannels, stripChannels, sampleRate, block);
        instance->prepareToPlay (sampleRate, block);
        const int needed = juce::jmax (stripChannels, instance->getTotalNumInputChannels(),
                                       instance->getTotalNumOutputChannels());
        work.setSize (needed, block, false, true, true);
        work.clear();
        midi.clear();
    }

    void reset() override
    {
        if (instance != nullptr)
            instance->reset();
    }

    void process (float* const* data, int numChannels, int numSamples) override
    {
        if (instance == nullptr || numSamples > work.getNumSamples() || work.getNumChannels() == 0)
            return;

        const int strip = juce::jmin (numChannels, work.getNumChannels());
        for (int c = 0; c < work.getNumChannels(); ++c)
            work.copyFrom (c, 0, data[juce::jmin (c, strip - 1)], numSamples); // mono feeds the further inputs

        juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), work.getNumChannels(), numSamples);
        if (instance->isSuspended())
            return;
        instance->processBlock (view, midi);
        midi.clear();

        for (int c = 0; c < strip; ++c)
            juce::FloatVectorOperations::copy (data[c], work.getReadPointer (c), numSamples);
    }

    int numParameters() const override { return parameters.size(); }

    ParameterInfo parameterInfo (int index) const override
    {
        if (! juce::isPositiveAndBelow (index, parameters.size()))
            return {};
        auto* p = parameters[index];
        return { p->getName (64).toStdString(), p->getName (64).toStdString(),
                 p->getCurrentValueAsText().toStdString() };
    }

    float parameterValue (int index) const override
    {
        return juce::isPositiveAndBelow (index, parameters.size()) ? parameters[index]->getValue() : 0.0f;
    }

    void setParameterValue (int index, float value) override
    {
        if (juce::isPositiveAndBelow (index, parameters.size()))
            parameters[index]->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, value));
    }

    int latencySamples() const override { return instance != nullptr ? instance->getLatencySamples() : 0; }

    std::string saveStateBase64() const override
    {
        if (instance == nullptr)
            return {};
        juce::MemoryBlock raw;
        instance->getStateInformation (raw);
        return lzdf::rack::base64::encode (std::string ((const char*) raw.getData(), raw.getSize()));
    }

    void restoreStateBase64 (const std::string& text) override
    {
        if (instance == nullptr || text.empty())
            return;
        const auto raw = lzdf::rack::base64::decode (text);
        instance->setStateInformation (raw.data(), (int) raw.size());
    }

    juce::AudioPluginInstance* getInstance() const noexcept { return instance.get(); }

private:
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::String ident;
    juce::Array<juce::AudioProcessorParameter*> parameters;
    juce::AudioBuffer<float> work;
    juce::MidiBuffer midi;
    int stripChannels = 1, block = 512;
};

} // namespace lzrack
