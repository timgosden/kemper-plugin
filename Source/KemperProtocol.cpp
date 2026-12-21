#include "KemperProtocol.h"

namespace Kemper
{
    juce::String rigLabel (int rig)
    {
        return "Bank " + juce::String (bankOf (rig) + 1) + " - " + juce::String (slotOf (rig) + 1);
    }

    const std::vector<Knob>& knobs()
    {
        // Gain and the delay/reverb knobs are the Profiler's fixed CCs. The amp EQ has no CC,
        // so it goes by NRPN to the EQ page; those addresses are from the Profiler docs and
        // still need checking on the Player (right-click a knob > Learn fixes a wrong one).
        static const std::vector<Knob> list
        {
            { "gain",     "GAIN",     Route::CC,   72, 0,    0,    0.5f, false, "Amp gain (CC 72)" },
            { "bass",     "BASS",     Route::NRPN, 0,  0x0B, 0x04, 0.5f, false, "Amp EQ bass (NRPN page 11, param 4)" },
            { "middle",   "MIDDLE",   Route::NRPN, 0,  0x0B, 0x05, 0.5f, false, "Amp EQ middle (NRPN page 11, param 5)" },
            { "treble",   "TREBLE",   Route::NRPN, 0,  0x0B, 0x06, 0.5f, false, "Amp EQ treble (NRPN page 11, param 6)" },
            { "presence", "PRESENCE", Route::NRPN, 0,  0x0B, 0x07, 0.5f, false, "Amp EQ presence (NRPN page 11, param 7)" },
            { "volume",   "VOLUME",   Route::CC,   7,  0,    0,    1.0f, false, "Volume pedal (CC 7)" },
            { "wah",      "WAH",      Route::CC,   1,  0,    0,    0.0f, false, "Wah pedal (CC 1)" },
            { "dlymix",   "DLY MIX",  Route::CC,   68, 0,    0,    0.3f, false, "Delay mix (CC 68)" },
            { "dlyfb",    "FEEDBACK", Route::CC,   69, 0,    0,    0.3f, false, "Delay feedback (CC 69)" },
            { "revmix",   "REV MIX",  Route::CC,   70, 0,    0,    0.3f, false, "Reverb mix (CC 70)" },
            { "revtime",  "REV TIME", Route::CC,   71, 0,    0,    0.4f, false, "Reverb time (CC 71)" },
        };
        return list;
    }

    const std::vector<Switch>& switches()
    {
        static const std::vector<Switch> list
        {
            { "fx1",   "FX 1",  75, false, false, "Effect button 1 (CC 75)" },
            { "fx2",   "FX 2",  76, false, false, "Effect button 2 (CC 76)" },
            { "fx3",   "FX 3",  77, false, false, "Effect button 3 (CC 77)" },
            { "fx4",   "FX 4",  78, false, false, "Effect button 4 (CC 78)" },
            { "dly",   "DELAY", 27, false, false, "Delay on/off, trails kept (CC 27)" },
            { "rev",   "REVERB",29, false, false, "Reverb on/off, trails kept (CC 29)" },
            { "tuner", "TUNER", 31, false, false, "Tuner (CC 31)" },
            { "tap",   "TAP",   30, true,  false, "Tap tempo (CC 30)" },
        };
        return list;
    }

    juce::MidiMessage programChange (int channel, int rig)
    {
        return juce::MidiMessage::programChange (juce::jlimit (1, 16, channel), juce::jlimit (0, numRigs - 1, rig));
    }

    juce::MidiMessage controller (int channel, int cc, int value)
    {
        return juce::MidiMessage::controllerEvent (juce::jlimit (1, 16, channel), cc & 0x7F, juce::jlimit (0, 127, value));
    }

    std::vector<juce::MidiMessage> nrpn (int channel, int page, int param, int value14)
    {
        value14 = juce::jlimit (0, 16383, value14);
        return { controller (channel, 99, page & 0x7F),
                 controller (channel, 98, param & 0x7F),
                 controller (channel, 6, value14 >> 7),
                 controller (channel, 38, value14 & 0x7F) };
    }

    static juce::MemoryBlock header (int function)
    {
        // Manufacturer 00 20 33, product type 00, device id 00, function, instance 00.
        const juce::uint8 h[] = { 0x00, 0x20, 0x33, 0x00, 0x00, (juce::uint8) (function & 0x7F), 0x00 };
        return juce::MemoryBlock (h, sizeof (h));
    }

    juce::MemoryBlock sysexSetParam (int page, int param, int value14)
    {
        value14 = juce::jlimit (0, 16383, value14);
        auto b = header (0x01);
        const juce::uint8 rest[] = { (juce::uint8) (page & 0x7F), (juce::uint8) (param & 0x7F),
                                     (juce::uint8) (value14 >> 7), (juce::uint8) (value14 & 0x7F) };
        b.append (rest, sizeof (rest));
        return b;
    }

    juce::MemoryBlock sysexRequestParam (int page, int param)
    {
        auto b = header (0x41);
        const juce::uint8 rest[] = { (juce::uint8) (page & 0x7F), (juce::uint8) (param & 0x7F) };
        b.append (rest, sizeof (rest));
        return b;
    }

    juce::MemoryBlock sysexRequestString (int page, int param)
    {
        auto b = header (0x43);
        const juce::uint8 rest[] = { (juce::uint8) (page & 0x7F), (juce::uint8) (param & 0x7F) };
        b.append (rest, sizeof (rest));
        return b;
    }

    int toValue (const Knob& k, float v)
    {
        v = juce::jlimit (0.0f, 1.0f, v);
        return k.route == Route::CC ? juce::roundToInt (v * 127.0f) : juce::roundToInt (v * 16383.0f);
    }

    float fromValue (const Knob& k, int value)
    {
        return k.route == Route::CC ? juce::jlimit (0, 127, value) / 127.0f
                                    : juce::jlimit (0, 16383, value) / 16383.0f;
    }

    bool isKemper (const juce::uint8* d, int n)
    {
        return n >= 7 && d[0] == 0x00 && d[1] == 0x20 && d[2] == 0x33;
    }

    // Replies: 00 20 33 <product> <device> <function> <instance> <page> <param> ...
    bool parseParam (const juce::uint8* d, int n, ParamReply& out)
    {
        if (! isKemper (d, n) || d[5] != 0x01 || n < 11)
            return false;
        out.page = d[7];
        out.param = d[8];
        out.value = (d[9] << 7) | d[10];
        return true;
    }

    bool parseString (const juce::uint8* d, int n, StringReply& out)
    {
        if (! isKemper (d, n) || d[5] != 0x03 || n < 9)
            return false;
        out.page = d[7];
        out.param = d[8];
        juce::String s;
        for (int i = 9; i < n && d[i] != 0; ++i)
            if (d[i] >= 0x20 && d[i] < 0x7F)
                s << (juce::juce_wchar) d[i];
        out.text = s.trim();
        return true;
    }

    bool NrpnReader::feed (const juce::MidiMessage& m, ParamReply& out)
    {
        if (! m.isController())
            return false;
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        switch (cc)
        {
            case 99: page = v; param = -1; msb = -1; return false;
            case 98: param = v; msb = -1; return false;
            case 6:
                msb = v;
                return false;
            case 38:
                if (page < 0 || param < 0 || msb < 0)
                    return false;
                out.page = page;
                out.param = param;
                out.value = (msb << 7) | v;
                msb = -1;
                return true;
            default:
                return false;
        }
    }

    juce::String toHex (const juce::MidiMessage& m, int maxBytes)
    {
        juce::String s;
        const auto* d = m.getRawData();
        const int n = m.getRawDataSize();
        for (int i = 0; i < juce::jmin (n, maxBytes); ++i)
            s << juce::String::toHexString ((int) d[i]).paddedLeft ('0', 2).toUpperCase() << " ";
        if (n > maxBytes)
            s << "... (" << n << " bytes)";
        return s.trim();
    }
}
