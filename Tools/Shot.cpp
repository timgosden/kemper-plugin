// Renders the panel to PNG and runs the self test, without a plugin host.
//   PlayerShot selftest
//   PlayerShot <out.png> [browser|setup]
#include "../Source/PluginEditor.h"
#include <iostream>
#include <set>

static int selfTest()
{
    int failures = 0;
    auto expect = [&] (bool ok, const juce::String& what)
    {
        if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
    };
    auto bytes = [] (const juce::MidiMessage& m) { return Kemper::toHex (m, 64); };

    // Tables
    std::set<juce::String> ids;
    std::set<int> ccs;
    for (auto& k : Kemper::knobs())
    {
        expect (ids.insert (k.id).second, "duplicate id " + juce::String (k.id));
        expect (k.defaultValue >= 0.0f && k.defaultValue <= 1.0f, "bad default " + juce::String (k.id));
        if (k.route == Kemper::Route::CC)
        {
            expect (ccs.insert (k.cc).second, "two controls on CC " + juce::String (k.cc));
            expect (k.cc > 0 && k.cc < 120 && k.cc != 6 && k.cc != 38 && k.cc != 98 && k.cc != 99, "bad CC " + juce::String (k.id));
        }
        else
            expect (k.page >= 0 && k.page < 128 && k.param >= 0 && k.param < 128, "bad NRPN " + juce::String (k.id));
    }
    for (auto& s : Kemper::switches())
    {
        expect (ids.insert (s.id).second, "duplicate id " + juce::String (s.id));
        expect (ccs.insert (s.cc).second, "two controls on CC " + juce::String (s.cc));
    }
    expect (ids.count ("rig") == 0, "rig id clash");

    // Rigs
    expect (Kemper::numRigs == 50, "50 rigs");
    expect (Kemper::rigIndex (2, 1) == 11 && Kemper::bankOf (11) == 2 && Kemper::slotOf (11) == 1, "rig maths");
    expect (Kemper::rigLabel (11) == "Bank 3 - 2", "rig label");
    expect (bytes (Kemper::programChange (1, 11)) == "C0 0B", "program change: " + bytes (Kemper::programChange (1, 11)));
    expect (bytes (Kemper::programChange (3, 99)) == "C2 31", "program change clamps to 50 rigs");

    // NRPN, as Kemper's own example: amp on = B0 63 0A B0 62 02 B0 06 00 B0 26 01
    juce::String n;
    for (auto& m : Kemper::nrpn (1, 0x0A, 0x02, 1))
        n << bytes (m) << " ";
    expect (n.trim() == "B0 63 0A B0 62 02 B0 06 00 B0 26 01", "NRPN: " + n);

    // SysEx, as Kemper's example: amp off = F0 00 20 33 00 00 01 00 0A 02 00 00 F7
    auto set = Kemper::sysexSetParam (0x0A, 0x02, 0);
    expect (bytes (juce::MidiMessage::createSysExMessage (set.getData(), (int) set.getSize())) == "F0 00 20 33 00 00 01 00 0A 02 00 00 F7", "SysEx set");
    auto req = Kemper::sysexRequestString (0, 1);
    expect (bytes (juce::MidiMessage::createSysExMessage (req.getData(), (int) req.getSize())) == "F0 00 20 33 00 00 43 00 00 01 F7", "SysEx name request");
    auto preq = Kemper::sysexRequestParam (0x0B, 0x04);
    expect (bytes (juce::MidiMessage::createSysExMessage (preq.getData(), (int) preq.getSize())) == "F0 00 20 33 00 00 41 00 0B 04 F7", "SysEx param request");

    // Parsing replies
    const juce::uint8 nameReply[] = { 0x00, 0x20, 0x33, 0x00, 0x00, 0x03, 0x00, 0x00, 0x01, 'P', 'l', 'e', 'x', 'i', ' ', 'C', 'r', 'u', 'n', 'c', 'h', 0x00 };
    Kemper::StringReply sr;
    expect (Kemper::parseString (nameReply, (int) sizeof (nameReply), sr) && sr.page == 0 && sr.param == 1 && sr.text == "Plexi Crunch", "name reply");
    const juce::uint8 paramReply[] = { 0x00, 0x20, 0x33, 0x00, 0x00, 0x01, 0x00, 0x0B, 0x04, 0x40, 0x00 };
    Kemper::ParamReply pr;
    expect (Kemper::parseParam (paramReply, (int) sizeof (paramReply), pr) && pr.page == 11 && pr.param == 4 && pr.value == 8192, "param reply");
    expect (! Kemper::parseParam (nameReply, (int) sizeof (nameReply), pr), "name isn't a param");
    const juce::uint8 other[] = { 0x00, 0x20, 0x32, 0x00, 0x00, 0x01, 0x00, 0x0B, 0x04, 0x40, 0x00 };
    expect (! Kemper::parseParam (other, (int) sizeof (other), pr), "Behringer isn't Kemper");

    // NRPN reader
    Kemper::NrpnReader reader;
    int done = 0;
    for (auto& m : Kemper::nrpn (1, 0x0B, 0x06, 12000))
        if (reader.feed (m, pr)) ++done;
    expect (done == 1 && pr.page == 11 && pr.param == 6 && pr.value == 12000, "NRPN reader");

    // Values
    for (auto& k : Kemper::knobs())
        for (float v : { 0.0f, 0.25f, 0.5f, 1.0f })
            expect (std::abs (Kemper::fromValue (k, Kemper::toValue (k, v)) - v) < 0.005f, "value round trip " + juce::String (k.id));

    // State round trip through the processor
    {
        PlayerLinkProcessor a;
        a.port.closePorts();
        a.channel = 5;
        a.sendClock = false;
        a.selectRig (11);
        a.setRigName (11, "Plexi Crunch");
        if (auto* p = a.params.getParameter ("gain")) p->setValueNotifyingHost (0.8f);
        if (auto* p = a.params.getParameter ("dly")) p->setValueNotifyingHost (1.0f);
        a.flush();
        expect (a.isTouched ("gain") && a.isTouched ("dly") && a.isTouched ("rig"), "changes marked for recall");
        expect (! a.isTouched ("bass"), "untouched knobs left alone");
        juce::MemoryBlock state;
        a.getStateInformation (state);

        PlayerLinkProcessor b;
        b.port.closePorts();
        b.setStateInformation (state.getData(), (int) state.getSize());
        expect (b.getRig() == 11, "rig restored");
        expect (b.channel == 5 && ! b.sendClock, "settings restored");
        expect (b.getRigName (11) == "Plexi Crunch", "name restored");
        expect (b.isTouched ("rig"), "rig recalled");
        expect (std::abs (b.params.getParameter ("gain")->getValue() - 0.8f) < 0.001f, "gain restored");
        expect (b.isTouched ("gain") && ! b.isTouched ("bass"), "recall list restored");
    }

    std::cout << (failures == 0 ? "Self test passed" : "Self test FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1 && juce::String (argv[1]) == "selftest")
        return selfTest();

    const juce::File out (argc > 1 ? juce::String (argv[1]) : juce::String ("panel.png"));
    const juce::String page (argc > 2 ? argv[2] : "");

    PlayerLinkProcessor proc;
    proc.port.closePorts();
    const char* demo[] = { "Plexi Crunch", "Bassman Edge", "AC30 Chime", "Dumble Lead", "Clean Strat Verb" };
    for (int i = 0; i < 5; ++i) proc.setRigName (10 + i, demo[i]);
    proc.setRigName (0, "Studio Clean");
    proc.setRigName (1, "Push Crunch");
    proc.selectRig (12);
    for (auto* id : { "gain", "dlymix", "revmix" })
        if (auto* p = proc.params.getParameter (id)) p->setValueNotifyingHost (0.62f);
    if (auto* p = proc.params.getParameter ("dly")) p->setValueNotifyingHost (1.0f);
    if (auto* p = proc.params.getParameter ("fx1")) p->setValueNotifyingHost (1.0f);
    // Let the processor see the changes as if its timer had run.
    proc.recallNow();
    proc.flush();
    proc.setRigName (12, "AC30 Chime");

    PlayerLinkEditor ed (proc);
    if (page == "browser") ed.showBrowser (true);
    if (page == "setup")   ed.showSetup (true);
    auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 2.0f);
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::cout << "Wrote " << out.getFullPathName() << std::endl;
    return 0;
}
