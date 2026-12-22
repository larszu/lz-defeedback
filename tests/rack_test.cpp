// Tests for the standalone rack (no JUCE, no hardware): chain per channel, levels,
// snapshots with crossfade, MIDI/OSC mapping and the rack document.
#include "../src/rack/DefeedbackSlot.h"
#include "../src/rack/RackDocument.h"

#include <cstdio>
#include <cstring>
#include <locale>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace lzdf;
using namespace lzdf::rack;

namespace
{
double fs = 48000.0;
constexpr int block = 64;
int failures = 0;

void check (bool ok, const std::string& what)
{
    std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what.c_str());
    if (! ok)
        ++failures;
}

bool near (double a, double b, double tol) { return std::abs (a - b) <= tol; }

// ---------------------------------------------------------------- test slot

// Stands in for a hosted plugin: one gain parameter, reports latency, carries state.
class GainSlot final : public SlotProcessor
{
public:
    explicit GainSlot (std::string id = "test:gain", int latency = 0) : ident (std::move (id)), lat (latency) {}

    std::string identifier() const override { return ident; }
    std::string name() const override { return "Testverstaerker"; }
    void prepare (double, int, int) override { ++prepareCalls; }
    void reset() override { ++resetCalls; }

    void process (float* const* data, int numChannels, int numSamples) override
    {
        const float g = (float) std::pow (10.0, (-24.0 + 24.0 * (double) gain) / 20.0);
        for (int c = 0; c < numChannels; ++c)
            for (int i = 0; i < numSamples; ++i)
                data[c][i] *= g;
    }

    int numParameters() const override { return 1; }
    ParameterInfo parameterInfo (int) const override { return { "gain", "Verstaerkung", "" }; }
    float parameterValue (int) const override { return gain; }
    void setParameterValue (int, float v) override { gain = v; }
    int latencySamples() const override { return lat; }
    std::string saveStateBase64() const override { return base64::encode (state); }
    void restoreStateBase64 (const std::string& s) override { state = base64::decode (s); }
    bool command (const std::string& what) override
    {
        if (what == "reset")
        {
            ++resetCalls;
            return true;
        }
        return false;
    }

    std::string state = "Zustand";
    int prepareCalls = 0, resetCalls = 0;

private:
    std::string ident;
    int lat = 0;
    float gain = 1.0f;
};

// ---------------------------------------------------------------- feedback loop

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad bandpass (double f, double q)
    {
        Biquad b;
        const double w = 2 * lzdf::kPi * f / fs, al = std::sin (w) / (2 * q), a0 = 1 + al;
        b.b0 = al / a0;
        b.b2 = -al / a0;
        b.a1 = -2 * std::cos (w) / a0;
        b.a2 = (1 - al) / a0;
        return b;
    }
    double tick (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

struct LoopResult
{
    double tailRmsDb = 0.0, tailPeak = 0.0;
};

// source -> mic -> rack -> speaker (saturating) -> room (mode plus broadband, 7 ms) -> mic,
// same model as tests/sim_test.cpp, but the signal runs through the whole rack.
LoopResult runLoop (RackEngine& rack, double seconds, double modeHz, double modeGain)
{
    Biquad mode = Biquad::bandpass (modeHz, 8.0);
    std::mt19937 rng (7);
    std::normal_distribution<double> noise (0.0, 0.01);

    const int total = (int) (seconds * fs);
    const int delay = (int) (0.0073 * fs);
    const int tailStart = total - (int) (5.0 * fs);
    std::vector<double> speaker ((size_t) total + block, 0.0);
    std::vector<float> in ((size_t) block), out ((size_t) block);
    double tailSum = 0.0;
    LoopResult r;

    for (int n0 = 0; n0 < total; n0 += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const int n = n0 + i;
            const double delayed = n >= delay ? speaker[(size_t) (n - delay)] : 0.0;
            in[(size_t) i] = (float) (noise (rng) + 0.15 * delayed + modeGain * mode.tick (delayed));
        }
        const float* inPtr[1] = { in.data() };
        float* outPtr[1] = { out.data() };
        rack.process (inPtr, 1, outPtr, 1, block);

        for (int i = 0; i < block; ++i)
        {
            const double y = out[(size_t) i];
            speaker[(size_t) (n0 + i)] = std::tanh (y);
            if (n0 + i >= tailStart)
            {
                tailSum += y * y;
                r.tailPeak = std::max (r.tailPeak, std::abs (y));
            }
        }
    }
    r.tailRmsDb = 20.0 * std::log10 (std::sqrt (tailSum / (total - tailStart)) + 1e-12);
    return r;
}

// ---------------------------------------------------------------- tests

// Strip with the suppressor as the first link, optionally a second (hosted) slot.
int setupRack (RackEngine& rack, bool withGainSlot)
{
    rack.prepare (fs, block);
    const int c = rack.addChannel ("Mikrofon 1", 0, 0, 1);
    rack.channel (c).addSlot (std::make_unique<DefeedbackSlot>());
    if (withGainSlot)
        rack.channel (c).addSlot (std::make_unique<GainSlot>());
    return c;
}

void testChainSuppressesFeedback()
{
    std::printf ("chain per channel (suppressor as first link):\n");
    {
        RackEngine rack;
        rack.prepare (fs, block);
        rack.addChannel ("Mikrofon 1", 0, 0, 1);
        const auto open = runLoop (rack, 12.0, 1200.0, 1.25);
        std::printf ("    empty chain: tail %.1f dBFS, peak %.2f\n", open.tailRmsDb, open.tailPeak);
        check (open.tailRmsDb > -15.0, "without the suppressor the loop really is unstable");
    }
    {
        RackEngine rack;
        const int c = setupRack (rack, false);
        const auto with = runLoop (rack, 12.0, 1200.0, 1.25);
        const int notches = static_cast<DefeedbackSlot*> (rack.channel (c).processor (0))
                                ->getSuppressor()
                                .activeNotchCount();
        std::printf ("    with suppressor: tail %.1f dBFS, peak %.2f, %d notches\n", with.tailRmsDb,
                     with.tailPeak, notches);
        check (with.tailRmsDb < -30.0, "the chain keeps the loop at source level");
        check (with.tailPeak < 0.25, "no howl left over");
        check (notches >= 1, "a notch was set");
    }
    {
        RackEngine rack;
        const int c = setupRack (rack, false);
        rack.channel (c).slot (0).bypassed = true;
        const auto bypassed = runLoop (rack, 12.0, 1200.0, 1.25);
        std::printf ("    suppressor bypassed: tail %.1f dBFS\n", bypassed.tailRmsDb);
        check (bypassed.tailRmsDb > -15.0, "a bypassed slot really is out of the path");
    }
}

void testTransparency()
{
    std::printf ("idle rack:\n");
    RackEngine rack;
    setupRack (rack, false);
    std::mt19937 rng (11);
    std::uniform_real_distribution<float> dist (-0.25f, 0.25f);
    std::vector<float> in ((size_t) block), out ((size_t) block);
    bool identical = true;
    for (int n = 0; n < 200; ++n)
    {
        for (auto& v : in)
            v = dist (rng);
        const std::vector<float> original = in;
        const float* inPtr[1] = { in.data() };
        float* outPtr[1] = { out.data() };
        rack.process (inPtr, 1, outPtr, 1, block);
        for (int i = 0; i < block; ++i)
            identical = identical && out[(size_t) i] == original[(size_t) i];
    }
    check (identical, "signal passes bit identical while nothing couples");
    check (rack.latencySamples() == 0, "no added latency");
}

void testLevelsAndMeters()
{
    std::printf ("levels, mute and meters:\n");
    RackEngine rack;
    const int c = setupRack (rack, false);
    auto& channel = rack.channel (c);
    channel.setOutputGainDb (-6.0, 0.0);

    std::vector<float> in ((size_t) block, 0.5f), out ((size_t) block);
    const float* inPtr[1] = { in.data() };
    float* outPtr[1] = { out.data() };
    rack.process (inPtr, 1, outPtr, 1, block);
    check (near (out[10], 0.5 * std::pow (10.0, -6.0 / 20.0), 1e-4), "output gain -6 dB halves the level");
    check (near (channel.getOutputMeter().peakDb(), -12.04, 0.5), "meter shows the level after the chain");
    check (! channel.getOutputMeter().clipped(), "no clip mark at -12 dBFS");

    for (auto& v : in)
        v = 1.2f;
    channel.setOutputGainDb (0.0, 0.0);
    rack.process (inPtr, 1, outPtr, 1, block);
    check (channel.getOutputMeter().clipped(), "clip mark at full scale");
    for (auto& v : in)
        v = 0.0f;
    for (int n = 0; n < (int) (2.5 * fs / block); ++n)
        rack.process (inPtr, 1, outPtr, 1, block);
    check (! channel.getOutputMeter().clipped(), "clip mark clears again after about two seconds");

    // mute ramps instead of jumping
    for (auto& v : in)
        v = 0.5f;
    channel.setMuted (true, 0.05);
    float previous = 0.5f;
    float biggestJump = 0.0f;
    for (int n = 0; n < 60; ++n)
    {
        rack.process (inPtr, 1, outPtr, 1, block);
        for (int i = 0; i < block; ++i)
        {
            biggestJump = std::max (biggestJump, std::abs (out[(size_t) i] - previous));
            previous = out[(size_t) i];
        }
    }
    check (biggestJump < 0.01f, "mute ramps down without a click");
    check (std::abs (previous) < 1.0e-6f, "muted strip is silent");
}

void testSummingAndRouting()
{
    std::printf ("routing:\n");
    RackEngine rack;
    rack.prepare (fs, block);
    const int a = rack.addChannel ("A", 0, 0, 1);
    const int b = rack.addChannel ("B", 1, 0, 1);
    rack.channel (a).setOutputGainDb (0.0, 0.0);
    rack.channel (b).setOutputGainDb (0.0, 0.0);

    std::vector<float> in0 ((size_t) block, 0.2f), in1 ((size_t) block, 0.3f), out ((size_t) block);
    const float* inPtr[2] = { in0.data(), in1.data() };
    float* outPtr[1] = { out.data() };
    rack.process (inPtr, 2, outPtr, 1, block);
    check (near (out[5], 0.5, 1e-5), "two strips on one output are summed");

    rack.channel (b).firstOutput = 3; // output does not exist on this device
    rack.process (inPtr, 2, outPtr, 1, block);
    check (near (out[5], 0.2, 1e-5), "a strip pointing at a missing output is dropped, not a crash");
}

void testSnapshots()
{
    std::printf ("snapshots:\n");
    RackEngine rack;
    const int c = setupRack (rack, true);
    auto& channel = rack.channel (c);
    auto* defeedback = static_cast<DefeedbackSlot*> (channel.processor (0));
    SnapshotStore store;

    defeedback->setRealValue (DefeedbackSlot::sensitivity, 20.0);
    channel.setOutputGainDb (-10.0, 0.0);
    channel.slot (1).bypassed = false;
    const int quiet = store.add ("Predigt", rack);

    defeedback->setRealValue (DefeedbackSlot::sensitivity, 80.0);
    channel.setOutputGainDb (0.0, 0.0);
    channel.setMuted (true, 0.0);
    channel.slot (1).bypassed = true;
    const int loud = store.add ("Band", rack);

    check (store.size() == 2, "two snapshots stored");
    check (store.at (quiet).channels.size() == 1 && store.at (quiet).channels[0].slots.size() == 2,
           "a snapshot holds every strip and every slot");

    store.recall (quiet, rack, 1.0);
    check (store.isFading(), "recall with a fade time crossfades");
    for (int n = 0; n < 25; ++n)
        store.advance (0.02, rack); // 0.5 s
    check (near (defeedback->realValue (DefeedbackSlot::sensitivity), 50.0, 4.0),
           "parameters sit half way after half the fade");
    check (near (channel.getOutputGainDb(), -5.0, 0.5), "gain sits half way after half the fade");
    check (channel.slot (1).bypassed, "bypass only switches when the fade is through");
    for (int n = 0; n < 30; ++n)
        store.advance (0.02, rack);
    check (! store.isFading(), "fade ends");
    check (near (defeedback->realValue (DefeedbackSlot::sensitivity), 20.0, 0.01), "target value reached exactly");
    check (near (channel.getOutputGainDb(), -10.0, 0.01), "target gain reached exactly");
    check (! channel.slot (1).bypassed, "bypass taken over at the end");
    check (! channel.isMuted(), "mute taken over");

    store.recall (loud, rack, 0.0);
    check (! store.isFading() && near (defeedback->realValue (DefeedbackSlot::sensitivity), 80.0, 0.01),
           "fade time 0 switches at once");

    // a changed chain must not take the rack down
    channel.removeSlot (1);
    channel.addSlot (std::make_unique<GainSlot> ("test:other"));
    channel.processor (1)->setParameterValue (0, 0.75f); // something else sits there now
    const bool recalled = store.recall (quiet, rack, 0.0);
    check (recalled && near (channel.getOutputGainDb(), -10.0, 0.01),
           "recall with a changed chain keeps what still fits");
    check (near (channel.processor (1)->parameterValue (0), 0.75, 1e-6),
           "a different plugin in the slot keeps its own value");
    check (! store.recall (7, rack, 0.0), "an unknown snapshot number is refused");
}

// Reordering a chain: the engine can do it, the surface cannot yet (docs/ROADMAP.md).
// Tested all the same, so the order is right the day a button is wired up.
void testSlotOrder()
{
    std::printf ("order of the chain:\n");
    RackEngine rack;
    rack.prepare (fs, block);
    const int c = rack.addChannel ("Mikrofon 1", 0, 0, 1);
    auto& channel = rack.channel (c);
    channel.addSlot (std::make_unique<GainSlot> ("test:a"));
    channel.addSlot (std::make_unique<GainSlot> ("test:b"));
    channel.addSlot (std::make_unique<GainSlot> ("test:c"));

    channel.moveSlot (0, 2);
    check (channel.processor (0)->identifier() == "test:b"
               && channel.processor (1)->identifier() == "test:c"
               && channel.processor (2)->identifier() == "test:a",
           "a link moved to the back");
    channel.moveSlot (2, 0);
    check (channel.processor (0)->identifier() == "test:a"
               && channel.processor (1)->identifier() == "test:b"
               && channel.processor (2)->identifier() == "test:c",
           "and back to the front again");

    channel.processor (1)->setParameterValue (0, 0.25f);
    channel.moveSlot (1, 0);
    check (channel.processor (0)->identifier() == "test:b"
               && near (channel.processor (0)->parameterValue (0), 0.25, 1e-6),
           "a moved link keeps its values");

    channel.moveSlot (-1, 0);
    channel.moveSlot (0, 9);
    check (channel.numSlots() == 3 && channel.processor (0)->identifier() == "test:b",
           "a number out of range changes nothing");
}

// Deleting a snapshot must not leave the panel marking one that was never called up.
void testSnapshotRemoval()
{
    std::printf ("deleting a snapshot:\n");
    RackEngine rack;
    setupRack (rack, false);
    SnapshotStore store;
    store.add ("Predigt", rack);
    store.add ("Band", rack);
    store.add ("Abendmahl", rack);

    store.recall (2, rack, 0.0);
    store.remove (0); // one above the active snapshot falls away
    check (store.activeIndex() == 1 && store.valid (store.activeIndex())
               && store.at (store.activeIndex()).name == "Abendmahl",
           "deleting an earlier snapshot keeps the right one marked");

    store.recall (0, rack, 0.0);
    store.remove (0); // the active one itself
    check (store.activeIndex() < 0, "deleting the active snapshot leaves nothing marked");

    store.remove (5);
    check (store.size() == 1, "an unknown number deletes nothing");
}

void testRemoteMapping()
{
    std::printf ("MIDI and OSC:\n");
    RemoteMap map;
    map.setMidiChannel (10);

    check (map.fromProgramChange (10, 0).snapshot == 0, "program 0 on channel 10 selects the first snapshot");
    check (! map.fromProgramChange (11, 0).isValid(), "another MIDI channel is ignored");
    map.setMidiChannel (0);
    check (map.fromProgramChange (3, 4).snapshot == 4, "omni listens on every channel");
    map.setMidiEnabled (false);
    check (! map.fromProgramChange (3, 4).isValid(), "MIDI switched off ignores program changes");
    map.setMidiEnabled (true);

    const float one = 1.0f, zero = 0.0f, gain = -6.0f, half = 0.5f;
    auto a = map.fromOsc ("/lzdf/snapshot/3", nullptr, 0);
    check (a.kind == RemoteAction::Kind::recallSnapshot && a.snapshot == 2, "/lzdf/snapshot/3 is the third snapshot");
    check (! map.fromOsc ("/lzdf/snapshot/3", &zero, 1).isValid(), "button release (argument 0) does not switch");
    check (map.fromOsc ("/lzdf/snapshot/3", &one, 1).snapshot == 2, "button press switches");
    a = map.fromOsc ("/lzdf/snapshot", &zero, 1);
    check (! a.isValid(), "snapshot 0 does not exist");
    const float three = 3.0f;
    check (map.fromOsc ("/lzdf/snapshot", &three, 1).snapshot == 2, "snapshot number as an argument works too");

    a = map.fromOsc ("/lzdf/channel/2/mute", &one, 1);
    check (a.kind == RemoteAction::Kind::channelMute && a.channel == 1 && a.value == 1.0f, "mute on strip 2");
    a = map.fromOsc ("/lzdf/channel/2/gain", &gain, 1);
    check (a.kind == RemoteAction::Kind::channelGainDb && near (a.value, -6.0, 1e-6), "gain in dB on strip 2");
    a = map.fromOsc ("/lzdf/channel/1/slot/2/param/1", &half, 1);
    check (a.kind == RemoteAction::Kind::slotParameter && a.slot == 1 && a.parameter == 0 && a.value == 0.5f,
           "parameter of a slot");
    a = map.fromOsc ("/lzdf/channel/1/slot/1/bypass", &one, 1);
    check (a.kind == RemoteAction::Kind::slotBypass && a.slot == 0, "bypass of a slot");
    a = map.fromOsc ("/lzdf/channel/1/defeedback/reset", nullptr, 0);
    check (a.kind == RemoteAction::Kind::slotCommand && a.slot == 0 && a.command == "reset",
           "defeedback/reset is the first slot");
    check (map.fromOsc ("/lzdf/panic", nullptr, 0).kind == RemoteAction::Kind::panic, "panic");

    for (const char* bad : { "/other/snapshot/1", "/lzdf", "/lzdf/channel/0/mute", "/lzdf/channel/x/mute",
                             "/lzdf/channel/1/slot/1/param", "/lzdf/channel/1/nonsense", "" })
        check (! map.fromOsc (bad, &one, 1).isValid(), std::string ("rubbish address ignored: ") + bad);

    map.setOscEnabled (false);
    check (! map.fromOsc ("/lzdf/panic", nullptr, 0).isValid(), "OSC switched off ignores messages");
}

void testRemoteActions()
{
    std::printf ("remote control on the rack:\n");
    RackEngine rack;
    const int c = setupRack (rack, true);
    SnapshotStore store;
    RemoteMap map;
    auto& channel = rack.channel (c);
    auto* defeedback = static_cast<DefeedbackSlot*> (channel.processor (0));

    channel.setOutputGainDb (-3.0, 0.0);
    store.add ("A", rack);
    channel.setOutputGainDb (-12.0, 0.0);
    store.add ("B", rack);

    const float one = 1.0f;
    check (applyAction (map.fromOsc ("/lzdf/snapshot/1", &one, 1), rack, store, 0.0)
               && near (channel.getOutputGainDb(), -3.0, 0.01),
           "OSC recalls snapshot 1");
    check (applyAction (map.fromProgramChange (1, 1), rack, store, 0.0)
               && near (channel.getOutputGainDb(), -12.0, 0.01),
           "program change 1 recalls snapshot 2");

    const float value = 0.25f;
    check (applyAction (map.fromOsc ("/lzdf/channel/1/slot/1/param/1", &value, 1), rack, store, 0.0)
               && near (defeedback->parameterValue (0), 0.25, 1e-6),
           "OSC sets a parameter");
    check (applyAction (map.fromOsc ("/lzdf/channel/1/mute", &one, 1), rack, store, 0.0) && channel.isMuted(),
           "OSC mutes a strip");
    check (! applyAction (map.fromOsc ("/lzdf/channel/9/mute", &one, 1), rack, store, 0.0),
           "a strip that does not exist is refused");
    check (applyAction (map.fromOsc ("/lzdf/channel/1/defeedback/reset", nullptr, 0), rack, store, 0.0),
           "OSC resets the suppressor");
    check (applyAction (map.fromOsc ("/lzdf/panic", nullptr, 0), rack, store, 0.0), "panic resets every strip");
}

void testLatencyReporting()
{
    std::printf ("latency:\n");
    RackEngine rack;
    rack.prepare (fs, block);
    const int c = rack.addChannel ("A", 0, 0, 1);
    rack.channel (c).addSlot (std::make_unique<DefeedbackSlot>());
    rack.channel (c).addSlot (std::make_unique<GainSlot> ("test:delay", 64));
    check (rack.latencySamples() == 64, "latency of the hosted slots is reported");
    rack.channel (c).slot (1).bypassed = true;
    check (rack.latencySamples() == 0, "a bypassed slot adds nothing");
}

void testBase64()
{
    std::printf ("Base64:\n");
    bool ok = true;
    for (size_t n = 0; n < 64; ++n)
    {
        std::string raw;
        for (size_t i = 0; i < n; ++i)
            raw += (char) (i * 7 + 1);
        ok = ok && base64::decode (base64::encode (raw)) == raw;
    }
    check (ok, "round trip for every remainder length");
    std::string binary;
    for (int i = 0; i < 256; ++i)
        binary += (char) i;
    check (base64::decode (base64::encode (binary)) == binary, "all byte values survive");
}

void testDocument()
{
    std::printf ("rack document:\n");
    document::Settings settings;
    settings.fadeSeconds = 1.5;
    RemoteMap map;
    map.setMidiChannel (12);
    map.setOscPort (9123);
    map.setOscEnabled (false);

    RackEngine rack;
    const int c = setupRack (rack, true);
    rack.channel (c).name = "Kanzel\tMikro"; // tab on purpose: must survive escaping
    rack.channel (c).setInputGainDb (3.5, 0.0);
    rack.channel (c).setOutputGainDb (-7.25, 0.0);
    rack.channel (c).slot (1).bypassed = true;
    auto* defeedback = static_cast<DefeedbackSlot*> (rack.channel (c).processor (0));
    defeedback->setRealValue (DefeedbackSlot::maxDepth, -18.0);
    rack.addChannel ("Monitor", 1, 1, 1);

    SnapshotStore store;
    store.add ("Predigt", rack);
    rack.channel (c).setOutputGainDb (-2.0, 0.0);
    store.add ("Band", rack);

    const std::string text = document::toText (rack, store, map, settings);

    RackEngine loadedRack;
    loadedRack.prepare (fs, block);
    SnapshotStore loadedStore;
    RemoteMap loadedMap;
    document::Settings loadedSettings;
    const auto result = document::fromText (
        text, loadedRack, loadedStore, loadedMap, loadedSettings,
        [] (const std::string& id) -> std::unique_ptr<SlotProcessor>
        {
            if (id == DefeedbackSlot::kIdentifier)
                return std::make_unique<DefeedbackSlot>();
            if (id == "test:gain")
                return std::make_unique<GainSlot>();
            return nullptr;
        });

    check (result.ok && result.channels == 2 && result.missingSlots == 0, "document read back");
    check (loadedRack.numChannels() == 2 && loadedRack.channel (0).name == "Kanzel\tMikro",
           "names with a tab survive");
    check (near (loadedRack.channel (0).getInputGainDb(), 3.5, 1e-4)
               && near (loadedRack.channel (0).getOutputGainDb(), -2.0, 1e-4),
           "gains read back");
    check (loadedRack.channel (0).slot (1).bypassed, "bypass read back");
    check (near (static_cast<DefeedbackSlot*> (loadedRack.channel (0).processor (0))
                     ->realValue (DefeedbackSlot::maxDepth),
                 -18.0, 0.05),
           "parameters read back");
    check (loadedStore.size() == 2 && loadedStore.at (1).name == "Band", "snapshots read back");
    check (near (loadedStore.at (0).channels[0].outputGainDb, -7.25, 1e-4), "snapshot values read back");
    check (loadedMap.getMidiChannel() == 12 && loadedMap.getOscPort() == 9123 && ! loadedMap.isOscEnabled()
               && near (loadedSettings.fadeSeconds, 1.5, 1e-6),
           "remote settings read back");

    const std::string again = document::toText (loadedRack, loadedStore, loadedMap, loadedSettings);
    check (again == text, "writing it again gives the same file");

    // plugin missing on this machine
    RackEngine withoutPlugins;
    withoutPlugins.prepare (fs, block);
    SnapshotStore store2;
    RemoteMap map2;
    document::Settings settings2;
    const auto missing = document::fromText (text, withoutPlugins, store2, map2, settings2,
                                             [] (const std::string& id) -> std::unique_ptr<SlotProcessor>
                                             {
                                                 if (id == DefeedbackSlot::kIdentifier)
                                                     return std::make_unique<DefeedbackSlot>();
                                                 return nullptr;
                                             });
    check (missing.ok && missing.missingSlots == 1, "a missing plugin is reported");
    check (withoutPlugins.channel (0).numSlots() == 2, "the chain keeps its order with a placeholder");
    std::vector<float> in ((size_t) block, 0.1f), out ((size_t) block);
    const float* inPtr[1] = { in.data() };
    float* outPtr[1] = { out.data() };
    withoutPlugins.process (inPtr, 1, outPtr, 1, block);
    check (near (out[3], 0.1 * std::pow (10.0, (3.5 - 2.0) / 20.0), 1e-4),
           "a placeholder passes audio through");
    const std::string textAgain = document::toText (withoutPlugins, store2, map2, settings2);
    check (textAgain.find ("test:gain") != std::string::npos && store2.at (0).channels[0].slots.size() == 2,
           "identifier and snapshot values of the missing plugin are kept");

    check (! document::fromText ("irgendwas\n", rack, store, map, settings, nullptr).ok,
           "a foreign file is refused");
}

// The rack file travels between machines: a locale with a comma as the decimal mark must
// not change a single number in it.
void testLocaleIndependence()
{
    std::printf ("rack file in a comma locale:\n");
    const char* candidates[] = { "de_DE.UTF-8", "de_DE", "German_Germany.1252", "de-DE" };
    std::locale previous;
    std::string used;
    for (const char* name : candidates)
    {
        try
        {
            previous = std::locale::global (std::locale (name));
            used = name;
            break;
        }
        catch (const std::exception&)
        {
        }
    }
    if (used.empty())
    {
        std::printf ("    no comma locale on this machine, nothing to test\n");
        return;
    }
    std::printf ("    locale: %s\n", used.c_str());

    RackEngine rack;
    const int c = setupRack (rack, false);
    rack.channel (c).setInputGainDb (3.5, 0.0);
    rack.channel (c).setOutputGainDb (-7.25, 0.0);
    document::Settings settings;
    settings.fadeSeconds = 1.5;
    RemoteMap map;
    SnapshotStore store;
    store.add ("Predigt", rack);
    const std::string text = document::toText (rack, store, map, settings);

    RackEngine back;
    back.prepare (fs, block);
    SnapshotStore backStore;
    RemoteMap backMap;
    document::Settings backSettings;
    const auto result = document::fromText (
        text, back, backStore, backMap, backSettings,
        [] (const std::string& id) -> std::unique_ptr<SlotProcessor>
        {
            if (id == DefeedbackSlot::kIdentifier)
                return std::make_unique<DefeedbackSlot>();
            return nullptr;
        });

    check (text.find (',') == std::string::npos, "no comma as a decimal mark in the file");
    check (result.ok && back.numChannels() == 1 && near (back.channel (0).getInputGainDb(), 3.5, 1e-4)
               && near (back.channel (0).getOutputGainDb(), -7.25, 1e-4),
           "gains read back unchanged in a comma locale");
    check (near (backSettings.fadeSeconds, 1.5, 1e-9), "fade time read back unchanged");
    check (backStore.size() == 1 && near (backStore.at (0).channels[0].outputGainDb, -7.25, 1e-4),
           "snapshot values read back unchanged");

    std::locale::global (previous);
}

void testStateChunks()
{
    std::printf ("plugin state in the document:\n");
    RackEngine rack;
    rack.prepare (fs, block);
    const int c = rack.addChannel ("A", 0, 0, 1);
    auto slot = std::make_unique<GainSlot>();
    slot->state = std::string ("binary\0bytes", 12);
    rack.channel (c).addSlot (std::move (slot));

    SnapshotStore store;
    RemoteMap map;
    document::Settings settings;
    const auto text = document::toText (rack, store, map, settings);

    RackEngine loaded;
    loaded.prepare (fs, block);
    SnapshotStore store2;
    RemoteMap map2;
    document::Settings settings2;
    document::fromText (text, loaded, store2, map2, settings2,
                        [] (const std::string& id) -> std::unique_ptr<SlotProcessor>
                        { return id == "test:gain" ? std::make_unique<GainSlot>() : nullptr; });
    check (static_cast<GainSlot*> (loaded.channel (0).processor (0))->state == std::string ("binary\0bytes", 12),
           "state with null bytes survives");
}
} // namespace

int main()
{
    testChainSuppressesFeedback();
    testTransparency();
    testLevelsAndMeters();
    testSummingAndRouting();
    testSlotOrder();
    testSnapshots();
    testSnapshotRemoval();
    testRemoteMapping();
    testRemoteActions();
    testLatencyReporting();
    testBase64();
    testDocument();
    testLocaleIndependence();
    testStateChunks();

    std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
