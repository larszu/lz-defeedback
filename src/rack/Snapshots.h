#pragma once

#include "RackEngine.h"

#include <string>
#include <vector>

namespace lzdf::rack
{

// All values of one slot at one moment.
struct SlotSnapshot
{
    std::string identifier;
    bool bypassed = false;
    std::vector<float> values; // normalised, in parameter order
};

struct ChannelSnapshot
{
    std::string name; // only for information: a recall never renames a strip
    double inputGainDb = 0.0;
    double outputGainDb = 0.0;
    bool muted = false;
    std::vector<SlotSnapshot> slots;
};

struct Snapshot
{
    std::string name;
    std::vector<ChannelSnapshot> channels;
};

// Current state of the whole rack.
inline Snapshot captureSnapshot (const RackEngine& rack, const std::string& name)
{
    Snapshot snap;
    snap.name = name;
    for (int c = 0; c < rack.numChannels(); ++c)
    {
        const auto& ch = rack.channel (c);
        ChannelSnapshot cs;
        cs.name = ch.name;
        cs.inputGainDb = ch.getInputGainDb();
        cs.outputGainDb = ch.getOutputGainDb();
        cs.muted = ch.isMuted();
        for (int s = 0; s < ch.numSlots(); ++s)
        {
            SlotSnapshot ss;
            const auto* proc = ch.processor (s);
            if (proc != nullptr)
            {
                ss.identifier = proc->identifier();
                ss.bypassed = ch.slot (s).bypassed;
                for (int p = 0; p < proc->numParameters(); ++p)
                    ss.values.push_back (proc->parameterValue (p));
            }
            cs.slots.push_back (std::move (ss));
        }
        snap.channels.push_back (std::move (cs));
    }
    return snap;
}

// Snapshots of the whole rack, switchable during the show, with a crossfade.
//
// The fade is stepped by advance() from the message thread (about 50 Hz is enough):
// gains and mutes ride the engine's own ramps, so nothing clicks. Bypass cannot be
// faded and is switched when the fade is through.
class SnapshotStore
{
public:
    int add (const std::string& name, const RackEngine& rack)
    {
        snapshots.push_back (captureSnapshot (rack, name));
        return (int) snapshots.size() - 1;
    }

    void update (int index, const RackEngine& rack)
    {
        if (! valid (index))
            return;
        const auto keptName = snapshots[(size_t) index].name;
        snapshots[(size_t) index] = captureSnapshot (rack, keptName);
    }

    void insert (int index, const Snapshot& snap)
    {
        index = std::max (0, std::min (index, (int) snapshots.size()));
        snapshots.insert (snapshots.begin() + index, snap);
    }

    void remove (int index)
    {
        if (! valid (index))
            return;
        snapshots.erase (snapshots.begin() + index);
        // The running values belong to the snapshot that was recalled. If that one is deleted,
        // nothing is active any more; if one above it goes, the active one only moves up by one.
        // Without this the panel would mark a snapshot that was never called up.
        if (index == active)
            active = -1;
        else if (index < active)
            --active;
        if (index == target)
            target = -1;
        else if (index < target)
            --target;
        fading = false;
    }

    void rename (int index, const std::string& name)
    {
        if (valid (index))
            snapshots[(size_t) index].name = name;
    }

    void clear()
    {
        snapshots.clear();
        active = -1;
        fading = false;
    }

    int size() const noexcept { return (int) snapshots.size(); }
    bool valid (int index) const noexcept { return index >= 0 && index < (int) snapshots.size(); }
    const Snapshot& at (int index) const { return snapshots[(size_t) index]; }
    Snapshot& at (int index) { return snapshots[(size_t) index]; }
    int indexOf (const std::string& name) const
    {
        for (int i = 0; i < (int) snapshots.size(); ++i)
            if (snapshots[(size_t) i].name == name)
                return i;
        return -1;
    }

    // Start switching. fadeSeconds <= 0 switches at once.
    bool recall (int index, RackEngine& rack, double fadeSeconds)
    {
        if (! valid (index))
            return false;

        start = captureSnapshot (rack, "start");
        target = index;
        active = index;
        total = fadeSeconds;
        elapsed = 0.0;
        fading = fadeSeconds > 0.0;

        // mute rides the engine ramp over the whole fade time
        const auto& snap = snapshots[(size_t) index];
        for (int c = 0; c < rack.numChannels() && c < (int) snap.channels.size(); ++c)
            rack.channel (c).setMuted (snap.channels[(size_t) c].muted,
                                       std::max (RackChannel::defaultRampSeconds, fadeSeconds));

        if (! fading)
        {
            applyAt (1.0, rack);
            applyDiscrete (rack);
        }
        else
        {
            applyAt (0.0, rack);
        }
        return true;
    }

    // Step the running fade.
    void advance (double seconds, RackEngine& rack)
    {
        if (! fading)
            return;
        elapsed += seconds;
        if (elapsed >= total)
        {
            applyAt (1.0, rack);
            applyDiscrete (rack);
            fading = false;
            return;
        }
        applyAt (elapsed / total, rack);
    }

    bool isFading() const noexcept { return fading; }
    double progress() const noexcept { return fading && total > 0.0 ? elapsed / total : 1.0; }
    int activeIndex() const noexcept { return active; }
    // The active snapshot no longer matches once something is turned: the UI marks it.
    void markDirty() noexcept { dirty = true; }
    void clearDirty() noexcept { dirty = false; }
    bool isDirty() const noexcept { return dirty; }

private:
    void applyAt (double t, RackEngine& rack)
    {
        if (! valid (target))
            return;
        const auto& to = snapshots[(size_t) target];
        const auto lerp = [t] (double a, double b) { return a + (b - a) * t; };

        for (int c = 0; c < rack.numChannels(); ++c)
        {
            if (c >= (int) to.channels.size() || c >= (int) start.channels.size())
                break;
            auto& ch = rack.channel (c);
            const auto& a = start.channels[(size_t) c];
            const auto& b = to.channels[(size_t) c];
            ch.setInputGainDb (lerp (a.inputGainDb, b.inputGainDb));
            ch.setOutputGainDb (lerp (a.outputGainDb, b.outputGainDb));

            for (int s = 0; s < ch.numSlots(); ++s)
            {
                if (s >= (int) to.channels[(size_t) c].slots.size() || s >= (int) a.slots.size())
                    break;
                auto* proc = ch.processor (s);
                const auto& sa = a.slots[(size_t) s];
                const auto& sb = b.slots[(size_t) s];
                if (proc == nullptr || proc->identifier() != sb.identifier)
                    continue; // something else sits in the slot now
                const int n = std::min ((int) sb.values.size(),
                                        std::min ((int) sa.values.size(), proc->numParameters()));
                for (int p = 0; p < n; ++p)
                    proc->setParameterValue (p, (float) lerp (sa.values[(size_t) p], sb.values[(size_t) p]));
            }
        }
    }

    void applyDiscrete (RackEngine& rack)
    {
        if (! valid (target))
            return;
        const auto& to = snapshots[(size_t) target];
        for (int c = 0; c < rack.numChannels() && c < (int) to.channels.size(); ++c)
        {
            auto& ch = rack.channel (c);
            const auto& b = to.channels[(size_t) c];
            ch.setMuted (b.muted);
            for (int s = 0; s < ch.numSlots() && s < (int) b.slots.size(); ++s)
            {
                auto* proc = ch.processor (s);
                if (proc != nullptr && proc->identifier() == b.slots[(size_t) s].identifier)
                    ch.slot (s).bypassed = b.slots[(size_t) s].bypassed;
            }
        }
        dirty = false;
    }

    std::vector<Snapshot> snapshots;
    Snapshot start;
    int target = -1, active = -1;
    double total = 0.0, elapsed = 0.0;
    bool fading = false, dirty = false;
};

} // namespace lzdf::rack
