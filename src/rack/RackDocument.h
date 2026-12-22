#pragma once

#include "RemoteControl.h"

#include <functional>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace lzdf::rack
{

// Base64 for the opaque state of hosted plugins.
namespace base64
{
inline const char* alphabet()
{
    return "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}

inline std::string encode (const std::string& raw)
{
    std::string out;
    const auto* table = alphabet();
    size_t i = 0;
    while (i + 2 < raw.size())
    {
        const unsigned v = ((unsigned) (unsigned char) raw[i] << 16)
                           | ((unsigned) (unsigned char) raw[i + 1] << 8)
                           | (unsigned) (unsigned char) raw[i + 2];
        out += table[(v >> 18) & 63];
        out += table[(v >> 12) & 63];
        out += table[(v >> 6) & 63];
        out += table[v & 63];
        i += 3;
    }
    if (i < raw.size())
    {
        unsigned v = (unsigned) (unsigned char) raw[i] << 16;
        const bool two = i + 1 < raw.size();
        if (two)
            v |= (unsigned) (unsigned char) raw[i + 1] << 8;
        out += table[(v >> 18) & 63];
        out += table[(v >> 12) & 63];
        out += two ? table[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

inline std::string decode (const std::string& text)
{
    auto value = [] (char c) -> int
    {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string out;
    unsigned int buffer = 0;
    int bits = 0;
    for (char c : text)
    {
        const int v = value (c);
        if (v < 0)
            continue;
        buffer = ((buffer << 6) | (unsigned int) v) & 0x00ffffffu; // bounded, never overflows
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out += (char) ((buffer >> bits) & 0xffu);
        }
    }
    return out;
}
} // namespace base64

// The rack as text: strips, chains, snapshots and the remote settings.
// Tab separated, one record per line, numbers always with a dot (locale independent).
namespace document
{

inline std::string escape (const std::string& text)
{
    std::string out;
    for (char c : text)
    {
        if (c == '\\')
            out += "\\\\";
        else if (c == '\t')
            out += "\\t";
        else if (c == '\n')
            out += "\\n";
        else
            out += c;
    }
    return out;
}

inline std::string unescape (const std::string& text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '\\' || i + 1 >= text.size())
        {
            out += text[i];
            continue;
        }
        const char c = text[++i];
        out += c == 't' ? '\t' : (c == 'n' ? '\n' : c);
    }
    return out;
}

inline std::string number (double v)
{
    std::ostringstream s;
    s.imbue (std::locale::classic());
    s.precision (6);
    s << std::fixed << v;
    return s.str();
}

inline double toDouble (const std::string& text, double fallback = 0.0)
{
    std::istringstream s (text);
    s.imbue (std::locale::classic());
    double v = 0.0;
    if (! (s >> v))
        return fallback;
    return v;
}

inline std::vector<std::string> fields (const std::string& line)
{
    std::vector<std::string> out;
    std::string current;
    for (char c : line)
    {
        if (c == '\t')
        {
            out.push_back (current);
            current.clear();
        }
        else
            current += c;
    }
    out.push_back (current);
    return out;
}

struct Settings
{
    double fadeSeconds = 1.0;
};

inline std::string toText (const RackEngine& rack, const SnapshotStore& snapshots, const RemoteMap& remote,
                           const Settings& settings)
{
    std::string out = "lzdf-rack\t1\n";
    out += "fade\t" + number (settings.fadeSeconds) + "\n";
    out += "midi\t" + std::to_string (remote.isMidiEnabled() ? 1 : 0) + "\t"
           + std::to_string (remote.getMidiChannel()) + "\n";
    out += "osc\t" + std::to_string (remote.isOscEnabled() ? 1 : 0) + "\t"
           + std::to_string (remote.getOscPort()) + "\n";

    for (int c = 0; c < rack.numChannels(); ++c)
    {
        const auto& ch = rack.channel (c);
        out += "channel\t" + escape (ch.name) + "\t" + std::to_string (ch.firstInput) + "\t"
               + std::to_string (ch.firstOutput) + "\t" + std::to_string (ch.numAudioChannels) + "\t"
               + number (ch.getInputGainDb()) + "\t" + number (ch.getOutputGainDb()) + "\t"
               + (ch.isMuted() ? "1" : "0") + "\n";

        for (int s = 0; s < ch.numSlots(); ++s)
        {
            const auto* proc = ch.processor (s);
            if (proc == nullptr)
                continue;
            out += "slot\t" + escape (proc->identifier()) + "\t" + (ch.slot (s).bypassed ? "1" : "0") + "\n";
            if (proc->numParameters() > 0)
            {
                out += "param";
                for (int p = 0; p < proc->numParameters(); ++p)
                    out += "\t" + number (proc->parameterValue (p));
                out += "\n";
            }
            const auto state = proc->saveStateBase64();
            if (! state.empty())
                out += "state\t" + state + "\n";
        }
    }

    for (int i = 0; i < snapshots.size(); ++i)
    {
        const auto& snap = snapshots.at (i);
        out += "snapshot\t" + escape (snap.name) + "\n";
        for (const auto& cs : snap.channels)
        {
            out += "schannel\t" + number (cs.inputGainDb) + "\t" + number (cs.outputGainDb) + "\t"
                   + (cs.muted ? "1" : "0") + "\n";
            for (const auto& ss : cs.slots)
            {
                out += "sslot\t" + escape (ss.identifier) + "\t" + (ss.bypassed ? "1" : "0");
                for (float v : ss.values)
                    out += "\t" + number (v);
                out += "\n";
            }
        }
    }
    return out;
}

// Builds a slot from its identifier; returns nullptr if the plugin is not installed here.
using SlotBuilder = std::function<std::unique_ptr<SlotProcessor> (const std::string& identifier)>;

// Stands in for a plugin that is missing on this machine: passes audio through and keeps
// identifier and state, so saving again loses nothing.
class MissingSlot final : public SlotProcessor
{
public:
    explicit MissingSlot (std::string id) : ident (std::move (id)) {}

    std::string identifier() const override { return ident; }
    std::string name() const override { return ident + " (fehlt)"; }
    void prepare (double, int, int) override {}
    void process (float* const*, int, int) override {}
    int numParameters() const override { return 0; }
    ParameterInfo parameterInfo (int) const override { return {}; }
    float parameterValue (int) const override { return 0.0f; }
    void setParameterValue (int, float) override {}
    std::string saveStateBase64() const override { return state; }
    void restoreStateBase64 (const std::string& s) override { state = s; }

private:
    std::string ident, state;
};

struct LoadResult
{
    bool ok = false;
    std::string error;
    int channels = 0;
    int missingSlots = 0; // plugins that are not installed on this machine
};

inline LoadResult fromText (const std::string& text, RackEngine& rack, SnapshotStore& snapshots,
                            RemoteMap& remote, Settings& settings, const SlotBuilder& builder)
{
    LoadResult result;
    std::istringstream lines (text);
    std::string line;
    if (! std::getline (lines, line) || fields (line)[0] != "lzdf-rack")
    {
        result.error = "Keine Rack-Datei";
        return result;
    }

    std::lock_guard<std::recursive_mutex> guard (rack.getLock());
    rack.clear();
    snapshots.clear();

    RackChannel* channel = nullptr;
    SlotProcessor* slotProcessor = nullptr;
    Snapshot* snapshot = nullptr;
    ChannelSnapshot* channelSnapshot = nullptr;
    std::vector<Snapshot> loadedSnapshots;

    while (std::getline (lines, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        const auto f = fields (line);
        const std::string& key = f[0];

        if (key == "fade" && f.size() >= 2)
        {
            settings.fadeSeconds = toDouble (f[1], 1.0);
        }
        else if (key == "midi" && f.size() >= 3)
        {
            remote.setMidiEnabled (f[1] == "1");
            remote.setMidiChannel ((int) toDouble (f[2], 0.0));
        }
        else if (key == "osc" && f.size() >= 3)
        {
            remote.setOscEnabled (f[1] == "1");
            remote.setOscPort ((int) toDouble (f[2], 9000.0));
        }
        else if (key == "channel" && f.size() >= 8)
        {
            const int index = rack.addChannel (unescape (f[1]), (int) toDouble (f[2], 0.0),
                                               (int) toDouble (f[3], 0.0), (int) toDouble (f[4], 1.0));
            channel = rack.channelOrNull (index);
            slotProcessor = nullptr;
            if (channel != nullptr)
            {
                channel->setInputGainDb (toDouble (f[5], 0.0), 0.0);
                channel->setOutputGainDb (toDouble (f[6], 0.0), 0.0);
                channel->setMuted (f[7] == "1", 0.0);
                ++result.channels;
            }
        }
        else if (key == "slot" && f.size() >= 3 && channel != nullptr)
        {
            const auto id = unescape (f[1]);
            auto built = builder ? builder (id) : nullptr;
            if (built == nullptr)
            {
                built = std::make_unique<MissingSlot> (id);
                ++result.missingSlots;
            }
            const int index = channel->addSlot (std::move (built));
            slotProcessor = channel->processor (index);
            if (index >= 0)
                channel->slot (index).bypassed = f[2] == "1";
        }
        else if (key == "param" && slotProcessor != nullptr)
        {
            for (size_t i = 1; i < f.size(); ++i)
                slotProcessor->setParameterValue ((int) i - 1, (float) toDouble (f[i], 0.0));
        }
        else if (key == "state" && f.size() >= 2 && slotProcessor != nullptr)
        {
            slotProcessor->restoreStateBase64 (f[1]);
        }
        else if (key == "snapshot" && f.size() >= 2)
        {
            loadedSnapshots.push_back ({ unescape (f[1]), {} });
            snapshot = &loadedSnapshots.back();
            channelSnapshot = nullptr;
        }
        else if (key == "schannel" && f.size() >= 4 && snapshot != nullptr)
        {
            ChannelSnapshot cs;
            cs.inputGainDb = toDouble (f[1], 0.0);
            cs.outputGainDb = toDouble (f[2], 0.0);
            cs.muted = f[3] == "1";
            snapshot->channels.push_back (std::move (cs));
            channelSnapshot = &snapshot->channels.back();
        }
        else if (key == "sslot" && f.size() >= 3 && channelSnapshot != nullptr)
        {
            SlotSnapshot ss;
            ss.identifier = unescape (f[1]);
            ss.bypassed = f[2] == "1";
            for (size_t i = 3; i < f.size(); ++i)
                ss.values.push_back ((float) toDouble (f[i], 0.0));
            channelSnapshot->slots.push_back (std::move (ss));
        }
    }

    for (const auto& snap : loadedSnapshots)
        snapshots.insert (snapshots.size(), snap);

    rack.prepare (rack.getSampleRate(), rack.getBlockSize());
    result.ok = true;
    return result;
}

} // namespace document
} // namespace lzdf::rack
