#pragma once

#include <memory>
#include <string>
#include <vector>

namespace lzdf::rack
{

// One link of a channel chain: the built-in suppressor or a hosted VST3/AU plugin.
// Parameter values are normalised (0..1) so snapshots work for every slot the same way.
class SlotProcessor
{
public:
    struct ParameterInfo
    {
        std::string id;
        std::string name;
        std::string text; // value as shown to the user, e.g. "-24.0 dB"
    };

    virtual ~SlotProcessor() = default;

    // Stable identifier of what sits in the slot; used by document and snapshot matching.
    virtual std::string identifier() const = 0;
    // Name for the user.
    virtual std::string name() const = 0;

    virtual void prepare (double sampleRate, int maxBlock, int numChannels) = 0;
    virtual void reset() {}
    // In-place, numChannels channels of numSamples each.
    virtual void process (float* const* data, int numChannels, int numSamples) = 0;

    virtual int numParameters() const = 0;
    virtual ParameterInfo parameterInfo (int index) const = 0;
    virtual float parameterValue (int index) const = 0;        // 0..1
    virtual void setParameterValue (int index, float value) = 0; // 0..1

    // Latency the slot adds, in samples. The built-in suppressor reports 0.
    virtual int latencySamples() const { return 0; }

    // Opaque state (plugin chunk) for the rack document, Base64 encoded. Empty = nothing to save.
    virtual std::string saveStateBase64() const { return {}; }
    virtual void restoreStateBase64 (const std::string&) {}

    // Buttons such as "reset" or "fixAll"; returns false if the slot does not know the command.
    virtual bool command (const std::string&) { return false; }
};

} // namespace lzdf::rack
