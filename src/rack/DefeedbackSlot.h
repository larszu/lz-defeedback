#pragma once

#include "../dsp/FeedbackSuppressor.h"
#include "SlotProcessor.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>

namespace lzdf::rack
{

// LZ Defeedback as the first link of a chain. Same controls as the plugin, same ranges,
// but addressed through normalised values so snapshots and OSC treat every slot alike.
class DefeedbackSlot final : public SlotProcessor
{
public:
    static constexpr const char* kIdentifier = "lzdf:defeedback";

    enum Param
    {
        sensitivity = 0,
        maxDepth,
        width,
        notches,
        mode,
        hold,
        release,
        numParams
    };

    DefeedbackSlot()
    {
        for (int i = 0; i < numParams; ++i)
            values[(size_t) i].store (toNormalised (i, range (i).def));
    }

    std::string identifier() const override { return kIdentifier; }
    std::string name() const override { return "LZ Defeedback"; }

    void prepare (double sampleRate, int maxBlock, int numChannels) override
    {
        suppressor.prepare (sampleRate, maxBlock, numChannels);
        applySettings();
    }

    void reset() override { suppressor.reset(); }

    void process (float* const* data, int numChannels, int numSamples) override
    {
        if (resetRequested.exchange (false))
            suppressor.reset();
        applySettings();
        if (fixRequested.exchange (false))
            suppressor.fixAllCurrent();
        suppressor.process (data, numChannels, numSamples);
    }

    int numParameters() const override { return numParams; }

    ParameterInfo parameterInfo (int index) const override
    {
        const auto r = range (index);
        const double v = toReal (index, values[(size_t) index].load());
        char buf[32] = {};
        switch (index)
        {
            case sensitivity: std::snprintf (buf, sizeof buf, "%.0f %%", v); break;
            case maxDepth:    std::snprintf (buf, sizeof buf, "%.1f dB", v); break;
            case width:       std::snprintf (buf, sizeof buf, "1/%d okt", (int) std::lround (1.0 / v)); break;
            case notches:     std::snprintf (buf, sizeof buf, "%d", (int) std::lround (v)); break;
            case mode:        std::snprintf (buf, sizeof buf, "%s", v > 0.5 ? "Einmessen" : "Live"); break;
            default:          std::snprintf (buf, sizeof buf, "%.1f s", v); break;
        }
        return { r.id, r.name, buf };
    }

    float parameterValue (int index) const override
    {
        return index >= 0 && index < numParams ? values[(size_t) index].load() : 0.0f;
    }

    void setParameterValue (int index, float value) override
    {
        if (index < 0 || index >= numParams)
            return;
        values[(size_t) index].store (value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value));
    }

    bool command (const std::string& what) override
    {
        if (what == "reset")
        {
            resetRequested.store (true);
            return true;
        }
        if (what == "fixAll")
        {
            fixRequested.store (true);
            return true;
        }
        return false;
    }

    // Real value of a parameter, for the display and for tests.
    double realValue (int index) const { return toReal (index, parameterValue (index)); }
    void setRealValue (int index, double v) { setParameterValue (index, toNormalised (index, v)); }

    const FeedbackSuppressor& getSuppressor() const noexcept { return suppressor; }
    FeedbackSuppressor& getSuppressor() noexcept { return suppressor; }

    struct Range
    {
        const char* id;
        const char* name;
        double min, max, def;
    };

    static Range range (int index)
    {
        switch (index)
        {
            case sensitivity: return { "sensitivity", "Empfindlichkeit", 0.0, 100.0, 50.0 };
            case maxDepth:    return { "maxDepth", "Max. Tiefe", -40.0, -6.0, -24.0 };
            case width:       return { "width", "Breite", 0.025, 0.33, 0.1 };
            case notches:     return { "notches", "Filter", 1.0, (double) NotchBank::maxNotches, 12.0 };
            case mode:        return { "mode", "Modus", 0.0, 1.0, 0.0 };
            case hold:        return { "hold", "Halten", 1.0, 60.0, 8.0 };
            default:          return { "release", "R\xc3\xbc" "ckkehr", 2.0, 120.0, 20.0 };
        }
    }

    static double toReal (int index, float normalised)
    {
        const auto r = range (index);
        const double v = r.min + (double) normalised * (r.max - r.min);
        return index == notches ? (double) std::lround (v) : v;
    }

    static float toNormalised (int index, double real)
    {
        const auto r = range (index);
        const double v = (real - r.min) / (r.max - r.min);
        return (float) (v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v));
    }

private:
    void applySettings() noexcept
    {
        FeedbackSuppressor::Settings s;
        s.sensitivity = toReal (sensitivity, values[(size_t) sensitivity].load()) / 100.0;
        s.maxDepthDb = toReal (maxDepth, values[(size_t) maxDepth].load());
        s.widthOct = toReal (width, values[(size_t) width].load());
        s.numNotches = (int) toReal (notches, values[(size_t) notches].load());
        s.mode = toReal (mode, values[(size_t) mode].load()) > 0.5 ? FeedbackSuppressor::Mode::setup
                                                          : FeedbackSuppressor::Mode::live;
        s.holdSeconds = toReal (hold, values[(size_t) hold].load());
        s.releaseSeconds = toReal (release, values[(size_t) release].load());

        const auto& cur = suppressor.getSettings();
        auto differs = [] (double a, double b) { return std::abs (a - b) > 1e-9; };
        if (differs (s.sensitivity, cur.sensitivity) || differs (s.maxDepthDb, cur.maxDepthDb)
            || differs (s.widthOct, cur.widthOct) || s.numNotches != cur.numNotches || s.mode != cur.mode
            || differs (s.holdSeconds, cur.holdSeconds) || differs (s.releaseSeconds, cur.releaseSeconds))
            suppressor.setSettings (s);
    }

    FeedbackSuppressor suppressor;
    std::array<std::atomic<float>, numParams> values {};
    std::atomic<bool> resetRequested { false }, fixRequested { false };
};

} // namespace lzdf::rack
