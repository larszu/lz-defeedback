#pragma once

#include "Snapshots.h"

#include <string>
#include <vector>

namespace lzdf::rack
{

// What a remote message asks the rack to do. Produced by RemoteMap, carried out by applyAction().
struct RemoteAction
{
    enum class Kind
    {
        none,
        recallSnapshot,
        channelMute,
        channelGainDb,
        slotParameter,
        slotBypass,
        slotCommand,
        panic
    };

    Kind kind = Kind::none;
    int channel = -1;   // rack strip, 0 based
    int slot = -1;      // slot in the chain, 0 based
    int parameter = -1; // parameter in the slot, 0 based
    int snapshot = -1;  // snapshot, 0 based
    float value = 0.0f;
    std::string command;

    bool isValid() const noexcept { return kind != Kind::none; }
};

// Translates MIDI program changes and OSC messages into rack actions.
//
// MIDI: program 0 selects the first snapshot (desks that count from 1 therefore match
//       their own display). The MIDI channel is 0 for omni or 1..16.
//
// OSC (numbers in the address count from 1, like the display):
//   /lzdf/snapshot/3                     snapshot 3 (an argument of 0 is ignored, so a
//   /lzdf/snapshot            <int|float> button release does not switch twice)
//   /lzdf/panic
//   /lzdf/channel/2/mute      <0|1>
//   /lzdf/channel/2/gain      <dB>
//   /lzdf/channel/2/slot/1/bypass   <0|1>
//   /lzdf/channel/2/slot/1/param/4  <0..1>
//   /lzdf/channel/2/slot/1/reset
//   /lzdf/channel/2/defeedback/reset       (short for slot 1)
//   /lzdf/channel/2/defeedback/fixAll
class RemoteMap
{
public:
    void setMidiEnabled (bool shouldBeEnabled) noexcept { midiEnabled = shouldBeEnabled; }
    bool isMidiEnabled() const noexcept { return midiEnabled; }
    // 0 = omni, otherwise 1..16
    void setMidiChannel (int channel) noexcept { midiChannel = channel < 0 ? 0 : (channel > 16 ? 16 : channel); }
    int getMidiChannel() const noexcept { return midiChannel; }

    void setOscEnabled (bool shouldBeEnabled) noexcept { oscEnabled = shouldBeEnabled; }
    bool isOscEnabled() const noexcept { return oscEnabled; }
    void setOscPort (int port) noexcept { oscPort = port; }
    int getOscPort() const noexcept { return oscPort; }

    RemoteAction fromProgramChange (int incomingMidiChannel, int program) const
    {
        RemoteAction a;
        if (! midiEnabled)
            return a;
        if (midiChannel != 0 && incomingMidiChannel != midiChannel)
            return a;
        if (program < 0)
            return a;
        a.kind = RemoteAction::Kind::recallSnapshot;
        a.snapshot = program;
        return a;
    }

    RemoteAction fromOsc (const std::string& address, const float* args, int numArgs) const
    {
        RemoteAction a;
        if (! oscEnabled)
            return a;

        const auto parts = split (address);
        if (parts.size() < 2 || parts[0] != "lzdf")
            return a;

        const auto arg = [args, numArgs] (int index, float fallback)
        { return index < numArgs && args != nullptr ? args[index] : fallback; };

        if (parts[1] == "panic" && parts.size() == 2)
        {
            a.kind = RemoteAction::Kind::panic;
            return a;
        }

        if (parts[1] == "snapshot")
        {
            int oneBased = -1;
            if (parts.size() == 3)
            {
                oneBased = toInt (parts[2]);
                if (numArgs > 0 && arg (0, 1.0f) == 0.0f)
                    return a; // button release
            }
            else if (parts.size() == 2 && numArgs > 0)
            {
                oneBased = (int) (arg (0, 0.0f) + 0.5f);
            }
            if (oneBased >= 1)
            {
                a.kind = RemoteAction::Kind::recallSnapshot;
                a.snapshot = oneBased - 1;
            }
            return a;
        }

        if (parts[1] != "channel" || parts.size() < 4)
            return a;

        const int channelOneBased = toInt (parts[2]);
        if (channelOneBased < 1)
            return a;
        a.channel = channelOneBased - 1;

        if (parts[3] == "mute" && parts.size() == 4)
        {
            a.kind = RemoteAction::Kind::channelMute;
            a.value = arg (0, 1.0f) != 0.0f ? 1.0f : 0.0f;
            return a;
        }
        if (parts[3] == "gain" && parts.size() == 4 && numArgs > 0)
        {
            a.kind = RemoteAction::Kind::channelGainDb;
            a.value = arg (0, 0.0f);
            return a;
        }

        // slot addressing, either by number or by the name of the built-in suppressor
        int slotOneBased = -1;
        size_t rest = 0;
        if (parts[3] == "slot" && parts.size() >= 5)
        {
            slotOneBased = toInt (parts[4]);
            rest = 5;
        }
        else if (parts[3] == "defeedback" && parts.size() >= 5)
        {
            slotOneBased = 1;
            rest = 4;
        }
        if (slotOneBased < 1 || rest == 0 || rest >= parts.size())
        {
            a.channel = -1;
            return a;
        }
        a.slot = slotOneBased - 1;

        const std::string& verb = parts[rest];
        if (verb == "bypass" && parts.size() == rest + 1)
        {
            a.kind = RemoteAction::Kind::slotBypass;
            a.value = arg (0, 1.0f) != 0.0f ? 1.0f : 0.0f;
            return a;
        }
        if (verb == "param" && parts.size() == rest + 2 && numArgs > 0)
        {
            const int p = toInt (parts[rest + 1]);
            if (p >= 1)
            {
                a.kind = RemoteAction::Kind::slotParameter;
                a.parameter = p - 1;
                a.value = arg (0, 0.0f);
                return a;
            }
        }
        if (parts.size() == rest + 1 && (verb == "reset" || verb == "fixAll"))
        {
            if (numArgs > 0 && arg (0, 1.0f) == 0.0f)
            {
                a.channel = -1;
                a.slot = -1;
                return a; // button release
            }
            a.kind = RemoteAction::Kind::slotCommand;
            a.command = verb;
            return a;
        }

        a.channel = -1;
        a.slot = -1;
        return a;
    }

    static std::vector<std::string> split (const std::string& address)
    {
        std::vector<std::string> parts;
        std::string current;
        for (char c : address)
        {
            if (c == '/')
            {
                if (! current.empty())
                    parts.push_back (current);
                current.clear();
            }
            else
                current += c;
        }
        if (! current.empty())
            parts.push_back (current);
        return parts;
    }

    // -1 for anything that is not a plain number.
    static int toInt (const std::string& text)
    {
        if (text.empty())
            return -1;
        int value = 0;
        for (char c : text)
        {
            if (c < '0' || c > '9')
                return -1;
            value = value * 10 + (c - '0');
            if (value > 100000)
                return -1;
        }
        return value;
    }

private:
    bool midiEnabled = true, oscEnabled = true;
    int midiChannel = 0, oscPort = 9000;
};

// Carries out an action. Call from the message thread; the engine ramps keep it click-free.
// Returns false if the action did not fit the current rack.
inline bool applyAction (const RemoteAction& action, RackEngine& rack, SnapshotStore& snapshots,
                         double fadeSeconds)
{
    using Kind = RemoteAction::Kind;
    switch (action.kind)
    {
        case Kind::none:
            return false;

        case Kind::panic:
            rack.panic();
            return true;

        case Kind::recallSnapshot:
            return snapshots.recall (action.snapshot, rack, fadeSeconds);

        default:
            break;
    }

    auto* channel = rack.channelOrNull (action.channel);
    if (channel == nullptr)
        return false;

    if (action.kind == Kind::channelMute)
    {
        channel->setMuted (action.value != 0.0f);
        snapshots.markDirty();
        return true;
    }
    if (action.kind == Kind::channelGainDb)
    {
        channel->setOutputGainDb (action.value);
        snapshots.markDirty();
        return true;
    }

    auto* proc = channel->processor (action.slot);
    if (proc == nullptr)
        return false;

    if (action.kind == Kind::slotBypass)
    {
        channel->slot (action.slot).bypassed = action.value != 0.0f;
        snapshots.markDirty();
        return true;
    }
    if (action.kind == Kind::slotParameter)
    {
        if (action.parameter < 0 || action.parameter >= proc->numParameters())
            return false;
        proc->setParameterValue (action.parameter, action.value);
        snapshots.markDirty();
        return true;
    }
    if (action.kind == Kind::slotCommand)
        return proc->command (action.command);

    return false;
}

} // namespace lzdf::rack
