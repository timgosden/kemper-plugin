#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

// Everything the plugin says to a Kemper Profiler Player, as plain message builders and
// parsers, so the self test can check them without hardware.
//
// Sources (none of them a Player-specific spec, because Kemper hasn't published one):
//  - Player manual quote (Kemper forum thread 62593): 10 banks x 5 rigs, loaded by program
//    changes 1-50.
//  - Kemper MIDI Parameter Documentation 8.6, as quoted on the forum by Kemper's Burkhard:
//    SysEx F0 00 20 33 00 00 01 00 <page> <param> <msb> <lsb> F7, and the matching NRPN
//    CC99 page, CC98 param, CC6 msb, CC38 lsb (amp on/off = page 0x0A param 0x02).
//  - Profiler CC list (forum thread 6140) and a Player III user's working map (thread 66592):
//    CC75-78 effect buttons, CC50-54 slots, CC31 tuner.
// Anything not confirmed on real hardware is marked verified = false in the tables.
namespace Kemper
{
    constexpr int numBanks = 10;
    constexpr int slotsPerBank = 5;
    constexpr int numRigs = numBanks * slotsPerBank;

    inline int rigIndex (int bank, int slot) { return juce::jlimit (0, numRigs - 1, bank * slotsPerBank + slot); }
    inline int bankOf (int rig)              { return juce::jlimit (0, numRigs - 1, rig) / slotsPerBank; }
    inline int slotOf (int rig)              { return juce::jlimit (0, numRigs - 1, rig) % slotsPerBank; }
    juce::String rigLabel (int rig); // "Bank 3 - 2"

    // How a control reaches the Player.
    enum class Route { CC, NRPN };

    struct Knob
    {
        const char* id;
        const char* name;
        Route route;
        int cc;            // for Route::CC
        int page, param;   // for Route::NRPN
        float defaultValue;
        bool verified;
        const char* help;
    };

    struct Switch
    {
        const char* id;
        const char* name;
        int cc;
        bool momentary; // sends 127 then 0 (tap tempo)
        bool verified;
        const char* help;
    };

    const std::vector<Knob>& knobs();
    const std::vector<Switch>& switches();

    // Builders. Channels are 1-16.
    juce::MidiMessage programChange (int channel, int rig);
    juce::MidiMessage controller (int channel, int cc, int value);
    std::vector<juce::MidiMessage> nrpn (int channel, int page, int param, int value14);
    juce::MemoryBlock sysexSetParam (int page, int param, int value14);  // no F0/F7
    juce::MemoryBlock sysexRequestParam (int page, int param);           // no F0/F7
    juce::MemoryBlock sysexRequestString (int page, int param);          // no F0/F7
    constexpr int rigNamePage = 0x00, rigNameParam = 0x01;

    // 0..1 to what goes out, and back.
    int toValue (const Knob& k, float normalised);
    float fromValue (const Knob& k, int value);

    // Parsers. SysEx data is without F0/F7.
    bool isKemper (const juce::uint8* d, int n);
    struct ParamReply { int page = -1, param = -1, value = 0; };
    bool parseParam (const juce::uint8* d, int n, ParamReply& out);   // function 0x01
    struct StringReply { int page = -1, param = -1; juce::String text; };
    bool parseString (const juce::uint8* d, int n, StringReply& out); // function 0x03

    // Collects incoming CC99/98/6/38 into whole NRPN writes.
    class NrpnReader
    {
    public:
        // Returns true when msg finished an NRPN write (on value LSB, or MSB if no LSB follows).
        bool feed (const juce::MidiMessage& msg, ParamReply& out);
    private:
        int page = -1, param = -1, msb = -1;
    };

    juce::String toHex (const juce::MidiMessage& m, int maxBytes = 24);
}
