#pragma once

#include "SlotProcessor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace lzdf::rack
{

// Peak meter with falling hold and a clip mark that stays visible for a while.
class Meter
{
public:
    static constexpr float clipThreshold = 0.999f;

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        peak.store (0.0f, std::memory_order_relaxed);
        clipSecondsLeft.store (0.0f, std::memory_order_relaxed);
    }

    void push (const float* const* data, int numChannels, int numSamples) noexcept
    {
        float p = 0.0f;
        for (int c = 0; c < numChannels; ++c)
            for (int i = 0; i < numSamples; ++i)
                p = std::max (p, std::abs (data[c][i]));

        // held peak falls by 1/e in 350 ms
        const float decay = (float) std::exp (-((double) numSamples / fs) / 0.35);
        float held = peak.load (std::memory_order_relaxed) * decay;
        peak.store (std::max (held, p), std::memory_order_relaxed);

        if (p >= clipThreshold)
            clipSecondsLeft.store (2.0f, std::memory_order_relaxed);
        else
            clipSecondsLeft.store (std::max (0.0f, clipSecondsLeft.load (std::memory_order_relaxed)
                                                       - (float) ((double) numSamples / fs)),
                                   std::memory_order_relaxed);
    }

    float peakLinear() const noexcept { return peak.load (std::memory_order_relaxed); }
    float peakDb() const noexcept { return 20.0f * std::log10 (peakLinear() + 1.0e-9f); }
    bool clipped() const noexcept { return clipSecondsLeft.load (std::memory_order_relaxed) > 0.0f; }
    void clearClip() noexcept { clipSecondsLeft.store (0.0f, std::memory_order_relaxed); }

private:
    double fs = 48000.0;
    std::atomic<float> peak { 0.0f };
    std::atomic<float> clipSecondsLeft { 0.0f };
};

// Linear ramp, so gain and mute changes never click.
class Smoother
{
public:
    void prepare (double sampleRate, double startValue) noexcept
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        current = target = startValue;
        samplesLeft = 0;
    }

    void setTarget (double value, double seconds) noexcept
    {
        target = value;
        if (seconds <= 0.0)
        {
            current = value;
            samplesLeft = 0;
            return;
        }
        samplesLeft = std::max (1, (int) (seconds * fs));
        step = (target - current) / samplesLeft;
    }

    double next() noexcept
    {
        if (samplesLeft > 0)
        {
            current += step;
            if (--samplesLeft == 0)
                current = target;
        }
        return current;
    }

    double getCurrent() const noexcept { return current; }
    double getTarget() const noexcept { return target; }

private:
    double fs = 48000.0, current = 0.0, target = 0.0, step = 0.0;
    int samplesLeft = 0;
};

// One strip of the rack: hardware input -> chain of slots -> hardware output.
class RackChannel
{
public:
    static constexpr int maxAudioChannels = 2;
    static constexpr double defaultRampSeconds = 0.02;

    struct Slot
    {
        std::unique_ptr<SlotProcessor> processor;
        bool bypassed = false;
    };

    RackChannel()
    {
        inputGain.prepare (fs, 1.0);
        outputGain.prepare (fs, 1.0);
        muteGain.prepare (fs, 1.0);
        for (int c = 0; c < maxAudioChannels; ++c)
        {
            scratch[(size_t) c].assign ((size_t) block, 0.0f);
            scratchPtr[(size_t) c] = scratch[(size_t) c].data();
        }
    }

    std::string name = "Kanal";
    int firstInput = 0;  // index of the first hardware input, -1 = no input
    int firstOutput = 0; // index of the first hardware output, -1 = no output
    int numAudioChannels = 1;

    void prepare (double sampleRate, int maxBlock)
    {
        fs = sampleRate;
        block = std::max (1, maxBlock);
        for (int c = 0; c < maxAudioChannels; ++c)
        {
            scratch[(size_t) c].assign ((size_t) block, 0.0f);
            scratchPtr[(size_t) c] = scratch[(size_t) c].data();
        }
        inputGain.prepare (fs, inputGain.getTarget());
        outputGain.prepare (fs, outputGain.getTarget());
        muteGain.prepare (fs, muteGain.getTarget());
        inputMeter.prepare (fs);
        outputMeter.prepare (fs);
        for (auto& s : slots)
            if (s.processor != nullptr)
                s.processor->prepare (fs, block, numAudioChannels);
    }

    void process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples) noexcept
    {
        const int nch = std::min (numAudioChannels, maxAudioChannels);
        if (numSamples > block)
            return; // device went past the announced block size; prepare() is called again by the app

        for (int c = 0; c < nch; ++c)
        {
            const int src = firstInput + c;
            if (firstInput >= 0 && src < numIn && in != nullptr && in[src] != nullptr)
                std::memcpy (scratchPtr[(size_t) c], in[src], sizeof (float) * (size_t) numSamples);
            else
                std::memset (scratchPtr[(size_t) c], 0, sizeof (float) * (size_t) numSamples);
        }

        for (int i = 0; i < numSamples; ++i)
        {
            const float g = (float) inputGain.next();
            for (int c = 0; c < nch; ++c)
                scratchPtr[(size_t) c][i] *= g;
        }
        inputMeter.push (scratchPtr.data(), nch, numSamples);

        for (auto& s : slots)
            if (s.processor != nullptr && ! s.bypassed)
                s.processor->process (scratchPtr.data(), nch, numSamples);

        for (int i = 0; i < numSamples; ++i)
        {
            const float g = (float) (outputGain.next() * muteGain.next());
            for (int c = 0; c < nch; ++c)
                scratchPtr[(size_t) c][i] *= g;
        }
        outputMeter.push (scratchPtr.data(), nch, numSamples);

        for (int c = 0; c < nch; ++c)
        {
            const int dst = firstOutput + c;
            if (firstOutput < 0 || dst >= numOut || out == nullptr || out[dst] == nullptr)
                continue;
            for (int i = 0; i < numSamples; ++i)
                out[dst][i] += scratchPtr[(size_t) c][i]; // several strips may share one output
        }
    }

    // ---- chain

    int addSlot (std::unique_ptr<SlotProcessor> processor)
    {
        if (processor == nullptr)
            return -1;
        processor->prepare (fs, block, numAudioChannels);
        slots.push_back ({ std::move (processor), false });
        return (int) slots.size() - 1;
    }

    void removeSlot (int index)
    {
        if (index >= 0 && index < (int) slots.size())
            slots.erase (slots.begin() + index);
    }

    void moveSlot (int from, int to)
    {
        const int n = (int) slots.size();
        if (from < 0 || from >= n || to < 0 || to >= n || from == to)
            return;
        auto moved = std::move (slots[(size_t) from]);
        slots.erase (slots.begin() + from);
        slots.insert (slots.begin() + to, std::move (moved));
    }

    int numSlots() const noexcept { return (int) slots.size(); }
    Slot& slot (int index) { return slots[(size_t) index]; }
    const Slot& slot (int index) const { return slots[(size_t) index]; }
    SlotProcessor* processor (int index) const
    {
        return index >= 0 && index < (int) slots.size() ? slots[(size_t) index].processor.get() : nullptr;
    }

    int latencySamples() const noexcept
    {
        int n = 0;
        for (const auto& s : slots)
            if (s.processor != nullptr && ! s.bypassed)
                n += s.processor->latencySamples();
        return n;
    }

    void reset()
    {
        for (auto& s : slots)
            if (s.processor != nullptr)
                s.processor->reset();
        inputMeter.prepare (fs);
        outputMeter.prepare (fs);
    }

    // ---- levels

    void setInputGainDb (double db, double rampSeconds = defaultRampSeconds)
    {
        inputGainDb = db;
        inputGain.setTarget (dbToGain (db), rampSeconds);
    }
    void setOutputGainDb (double db, double rampSeconds = defaultRampSeconds)
    {
        outputGainDb = db;
        outputGain.setTarget (dbToGain (db), rampSeconds);
    }
    void setMuted (bool shouldBeMuted, double rampSeconds = defaultRampSeconds)
    {
        muted = shouldBeMuted;
        muteGain.setTarget (shouldBeMuted ? 0.0 : 1.0, rampSeconds);
    }

    double getInputGainDb() const noexcept { return inputGainDb; }
    double getOutputGainDb() const noexcept { return outputGainDb; }
    bool isMuted() const noexcept { return muted; }

    Meter& getInputMeter() noexcept { return inputMeter; }
    Meter& getOutputMeter() noexcept { return outputMeter; }
    const Meter& getInputMeter() const noexcept { return inputMeter; }
    const Meter& getOutputMeter() const noexcept { return outputMeter; }

    static double dbToGain (double db) { return db <= -80.0 ? 0.0 : std::pow (10.0, db / 20.0); }

private:
    double fs = 48000.0;
    int block = 512;
    double inputGainDb = 0.0, outputGainDb = 0.0;
    bool muted = false;

    std::vector<Slot> slots;
    std::array<std::vector<float>, maxAudioChannels> scratch {};
    std::array<float*, maxAudioChannels> scratchPtr {};
    Smoother inputGain, outputGain, muteGain;
    Meter inputMeter, outputMeter;
};

// The rack: all strips, driven by one audio callback.
class RackEngine
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        std::lock_guard<std::recursive_mutex> guard (mutex);
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        block = std::max (1, maxBlock);
        for (auto& c : channels)
            c->prepare (fs, block);
    }

    // Device buffers: inputs read-only, outputs are overwritten.
    void process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples) noexcept
    {
        for (int c = 0; c < numOut; ++c)
            if (out != nullptr && out[c] != nullptr)
                std::memset (out[c], 0, sizeof (float) * (size_t) numSamples);

        std::unique_lock<std::recursive_mutex> guard (mutex, std::try_to_lock);
        if (! guard.owns_lock())
            return; // the rack is being rebuilt: one silent block beats a crash

        for (auto& c : channels)
            c->process (in, numIn, out, numOut, numSamples);
    }

    int addChannel (const std::string& name, int firstInput, int firstOutput, int numAudioChannels = 1)
    {
        std::lock_guard<std::recursive_mutex> guard (mutex);
        auto ch = std::make_unique<RackChannel>();
        ch->name = name;
        ch->firstInput = firstInput;
        ch->firstOutput = firstOutput;
        ch->numAudioChannels = std::max (1, std::min (numAudioChannels, RackChannel::maxAudioChannels));
        ch->setInputGainDb (0.0, 0.0);
        ch->setOutputGainDb (0.0, 0.0);
        ch->setMuted (false, 0.0);
        ch->prepare (fs, block);
        channels.push_back (std::move (ch));
        return (int) channels.size() - 1;
    }

    void removeChannel (int index)
    {
        std::lock_guard<std::recursive_mutex> guard (mutex);
        if (index >= 0 && index < (int) channels.size())
            channels.erase (channels.begin() + index);
    }

    void clear()
    {
        std::lock_guard<std::recursive_mutex> guard (mutex);
        channels.clear();
    }

    int numChannels() const noexcept { return (int) channels.size(); }
    RackChannel& channel (int index) { return *channels[(size_t) index]; }
    const RackChannel& channel (int index) const { return *channels[(size_t) index]; }
    RackChannel* channelOrNull (int index) const
    {
        return index >= 0 && index < (int) channels.size() ? channels[(size_t) index].get() : nullptr;
    }

    // Worst case over all strips; the built-in suppressor adds nothing.
    int latencySamples() const
    {
        int n = 0;
        for (const auto& c : channels)
            n = std::max (n, c->latencySamples());
        return n;
    }

    void panic()
    {
        std::lock_guard<std::recursive_mutex> guard (mutex);
        for (auto& c : channels)
            c->reset();
    }

    double getSampleRate() const noexcept { return fs; }
    int getBlockSize() const noexcept { return block; }

    // Held while the rack is rebuilt (add/remove channel or slot) so the audio thread stays out.
    std::recursive_mutex& getLock() noexcept { return mutex; }

private:
    mutable std::recursive_mutex mutex;
    std::vector<std::unique_ptr<RackChannel>> channels;
    double fs = 48000.0;
    int block = 512;
};

} // namespace lzdf::rack
