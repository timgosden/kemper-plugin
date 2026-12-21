#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Shared by every Player Link in Logic, so two tracks don't send clock twice and
    // playback doesn't reload a rig that's already loaded.
    std::atomic<PlayerLinkProcessor*> clockOwner { nullptr };
    std::atomic<PlayerLinkProcessor*> lastRecaller { nullptr };
    std::atomic<int> rigOnPlayer { -1 };

    juce::uint32 nowMs() { return juce::Time::getMillisecondCounter(); }
    bool due (juce::uint32& at)
    {
        if (at == 0 || (juce::int32) (nowMs() - at) < 0)
            return false;
        at = 0;
        return true;
    }
}

juce::String PlayerLinkProcessor::paramIdForKnob (int i)   { return Kemper::knobs()[(size_t) i].id; }
juce::String PlayerLinkProcessor::paramIdForSwitch (int i) { return Kemper::switches()[(size_t) i].id; }

juce::AudioProcessorValueTreeState::ParameterLayout PlayerLinkProcessor::makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "rig", 1 }, "Rig", 1, Kemper::numRigs, 1,
        juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return Kemper::rigLabel (v - 1); })));

    for (auto& k : Kemper::knobs())
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { k.id, 1 }, juce::String (k.name).toLowerCase().replace ("dly", "delay").replace ("rev", "reverb"),
            juce::NormalisableRange<float> (0.0f, 1.0f), k.defaultValue,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v * 10.0f, 1); })));

    for (auto& s : Kemper::switches())
        if (! s.momentary)
            layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { s.id, 1 }, s.name, false));

    return layout;
}

PlayerLinkProcessor::PlayerLinkProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "PARAMS", makeLayout())
{
    for (auto& k : Kemper::knobs())
        addresses.push_back ({ k.route, k.cc, k.page, k.param, false });

    for (auto* p : getParameters())
        if (auto* wp = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
            lastSent[wp->paramID] = wp->getValue();

    port.onMessage = [this] (const juce::MidiMessage& m) { handleIncoming (m); };
    port.onStatus  = [this] (const juce::String& s) { status (s); };
    port.openPorts ({}, {});
    startTimerHz (30);
}

PlayerLinkProcessor::~PlayerLinkProcessor()
{
    stopTimer();
    auto* self = this;
    clockOwner.compare_exchange_strong (self, nullptr);
    self = this;
    lastRecaller.compare_exchange_strong (self, nullptr);
}

bool PlayerLinkProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
        && layouts.getMainInputChannelSet() == out;
}

void PlayerLinkProcessor::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    lastClockPpq = -1.0;
}

void PlayerLinkProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    // Audio passes straight through.
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    juce::Optional<juce::AudioPlayHead::PositionInfo> pos;
    if (auto* ph = getPlayHead())
        pos = ph->getPosition();

    const bool playing = pos.hasValue() && pos->getIsPlaying();
    if (playing && ! wasPlaying)
        playStarted = true;
    wasPlaying = playing;

    // MIDI clock, so the Player's tempo-synced delays follow the song.
    if (! sendClock)
    {
        auto* self = this;
        clockOwner.compare_exchange_strong (self, nullptr);
        return;
    }
    PlayerLinkProcessor* none = nullptr;
    clockOwner.compare_exchange_strong (none, this);
    if (clockOwner.load() != this)
        return;

    clockBuffer.clear();
    const int n = buffer.getNumSamples();
    const auto ppq = pos.hasValue() ? pos->getPpqPosition() : juce::Optional<double>();
    const auto bpm = pos.hasValue() ? pos->getBpm() : juce::Optional<double>();

    if (playing && ppq.hasValue() && bpm.hasValue() && *bpm > 0.0)
    {
        const double ppqPerSample = *bpm / 60.0 / sampleRate;
        const double start = *ppq, end = start + n * ppqPerSample;

        if (! clockRunning || std::abs (start - lastClockPpq) > 0.5)
        {
            clockBuffer.addEvent (juce::MidiMessage::midiStart(), 0);
            clockRunning = true;
        }
        for (double t = std::ceil (start * 24.0 - 1.0e-6); t / 24.0 < end; t += 1.0)
        {
            const int offset = juce::jlimit (0, n - 1, (int) ((t / 24.0 - start) / ppqPerSample));
            clockBuffer.addEvent (juce::MidiMessage::midiClock(), offset);
        }
        lastClockPpq = end;
    }
    else if (clockRunning)
    {
        clockBuffer.addEvent (juce::MidiMessage::midiStop(), 0);
        clockRunning = false;
    }

    port.sendBlock (clockBuffer, sampleRate);
}

// ---------------------------------------------------------------------------------------------

float PlayerLinkProcessor::paramValue (const juce::String& id) const
{
    if (auto* p = params.getParameter (id))
        return p->getValue();
    return 0.0f;
}

void PlayerLinkProcessor::setParamQuietly (const juce::String& id, float plain)
{
    if (auto* p = params.getParameter (id))
    {
        const float norm = p->convertTo0to1 (plain);
        lastSent[id] = norm;
        p->setValueNotifyingHost (norm);
        lastSent[id] = p->getValue();
    }
}

int PlayerLinkProcessor::getRig() const
{
    if (auto* p = params.getParameter ("rig"))
        return juce::roundToInt (p->convertFrom0to1 (p->getValue())) - 1;
    return 0;
}

void PlayerLinkProcessor::selectRig (int rig)
{
    if (auto* p = params.getParameter ("rig"))
    {
        const float norm = p->convertTo0to1 ((float) (juce::jlimit (0, Kemper::numRigs - 1, rig) + 1));
        if (std::abs (norm - p->getValue()) < 1.0e-6f)
            lastSent.erase ("rig"); // same rig again: load it again (resets the Player's tweaks)
        p->beginChangeGesture();
        p->setValueNotifyingHost (norm);
        p->endChangeGesture();
        sendChanges();
    }
}

juce::String PlayerLinkProcessor::getRigName (int rig) const
{
    return names[(size_t) juce::jlimit (0, Kemper::numRigs - 1, rig)];
}

void PlayerLinkProcessor::setRigName (int rig, const juce::String& name)
{
    names[(size_t) juce::jlimit (0, Kemper::numRigs - 1, rig)] = name.substring (0, 40);
    if (onChange) onChange();
}

void PlayerLinkProcessor::forget (const juce::String& id)
{
    touched.removeString (id);
    if (onChange) onChange();
}

void PlayerLinkProcessor::tap()
{
    for (auto& s : Kemper::switches())
        if (s.momentary)
        {
            port.send (Kemper::controller (channel, s.cc, 127));
            port.send (Kemper::controller (channel, s.cc, 0));
        }
}

void PlayerLinkProcessor::resetAddress (int i)
{
    const auto& k = Kemper::knobs()[(size_t) i];
    addresses[(size_t) i] = { k.route, k.cc, k.page, k.param, false };
    if (onChange) onChange();
}

juce::String PlayerLinkProcessor::describe (const Address& a)
{
    juce::String s = a.route == Kemper::Route::CC ? "CC " + juce::String (a.cc)
                                                  : "NRPN page " + juce::String (a.page) + ", param " + juce::String (a.param);
    return a.learned ? s + " (learned)" : s;
}

void PlayerLinkProcessor::reconnect (const juce::String& outId, const juce::String& inId)
{
    port.openPorts (outId, inId);
}

void PlayerLinkProcessor::status (const juce::String& s)
{
    statusText = s;
    if (onChange) onChange();
}

// ---------------------------------------------------------------------------------------------

void PlayerLinkProcessor::sendKnob (int i, float v)
{
    const auto& a = addresses[(size_t) i];
    if (a.route == Kemper::Route::CC)
        port.send (Kemper::controller (channel, a.cc, juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 127.0f)));
    else
        for (auto& m : Kemper::nrpn (channel, a.page, a.param, juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 16383.0f)))
            port.send (m);
}

void PlayerLinkProcessor::sendSwitch (int i, bool on)
{
    port.send (Kemper::controller (channel, Kemper::switches()[(size_t) i].cc, on ? 127 : 0));
}

// Sends whatever changed since last time (panel, automation or a recalled project).
void PlayerLinkProcessor::sendChanges()
{
    if (isScanning())
        return;

    const float rigNorm = paramValue ("rig");
    if (auto it = lastSent.find ("rig"); it == lastSent.end() || std::abs (it->second - rigNorm) > 1.0e-6f)
    {
        lastSent["rig"] = rigNorm;
        const int rig = getRig();
        port.send (Kemper::programChange (channel, rig));
        rigOnPlayer = rig;
        lastRecaller = this;
        // A new rig brings its own effects and knobs, so the old ones aren't recalled any more.
        touched.clear();
        touched.add ("rig");
        nameRig = rig;
        nameAt = nowMs() + 400;
        knobReadAt = nowMs() + 450;
        if (onChange) onChange();
    }

    const auto& ks = Kemper::knobs();
    for (int i = 0; i < (int) ks.size(); ++i)
    {
        const juce::String id = ks[(size_t) i].id;
        const float v = paramValue (id);
        if (std::abs (lastSent[id] - v) > 1.0e-6f)
        {
            lastSent[id] = v;
            sendKnob (i, v);
            if (! touched.contains (id)) { touched.add (id); if (onChange) onChange(); }
        }
    }

    const auto& ss = Kemper::switches();
    for (int i = 0; i < (int) ss.size(); ++i)
    {
        if (ss[(size_t) i].momentary)
            continue;
        const juce::String id = ss[(size_t) i].id;
        const float v = paramValue (id);
        if (std::abs (lastSent[id] - v) > 1.0e-6f)
        {
            lastSent[id] = v;
            sendSwitch (i, v > 0.5f);
            if (! touched.contains (id)) { touched.add (id); if (onChange) onChange(); }
        }
    }
}

void PlayerLinkProcessor::recallNow()
{
    if (! port.isOutputOpen())
        return;
    lastRecaller = this;
    if (touched.contains ("rig"))
    {
        const int rig = getRig();
        port.send (Kemper::programChange (channel, rig));
        rigOnPlayer = rig;
        lastSent["rig"] = paramValue ("rig");
        nameRig = rig;
        nameAt = nowMs() + 400;
        controlsAt = nowMs() + 500; // give the rig time to load
    }
    else
    {
        controlsAt = nowMs();
    }
    status ("Recalled " + (touched.contains ("rig") ? Kemper::rigLabel (getRig()) : juce::String ("settings")));
}

void PlayerLinkProcessor::requestName (int rig)
{
    nameRig = rig;
    port.sendSysEx (Kemper::sysexRequestString (Kemper::rigNamePage, Kemper::rigNameParam));
}

void PlayerLinkProcessor::requestKnobValues()
{
    for (auto& a : addresses)
        if (a.route == Kemper::Route::NRPN)
            port.sendSysEx (Kemper::sysexRequestParam (a.page, a.param));
}

void PlayerLinkProcessor::startNameScan()
{
    if (! port.isOutputOpen() || ! port.isInputOpen())
    {
        status ("Names need MIDI both ways. Check the Player's ports in SETUP.");
        return;
    }
    scanReturnRig = getRig();
    scanRig = 0;
    scanAsked = false;
    scanNextAt = nowMs();
    status ("Reading rig names...");
}

void PlayerLinkProcessor::timerCallback()
{
    // Rig names: load each rig, ask its name, move on, then go back to the song's rig.
    if (scanRig >= 0)
    {
        if (due (scanNextAt))
        {
            if (! scanAsked)
            {
                port.send (Kemper::programChange (channel, scanRig));
                scanAsked = true;
                scanNextAt = nowMs() + 350;
            }
            else
            {
                requestName (scanRig);
                scanAsked = false;
                if (++scanRig >= Kemper::numRigs)
                {
                    scanRig = -1;
                    port.send (Kemper::programChange (channel, scanReturnRig));
                    rigOnPlayer = scanReturnRig;
                    nameAt = 0;
                    status ("Rig names read. Back on " + Kemper::rigLabel (scanReturnRig));
                }
                else
                {
                    scanNextAt = nowMs() + 250;
                    status ("Reading rig names " + juce::String (scanRig) + "/" + juce::String (Kemper::numRigs));
                }
            }
        }
        return;
    }

    if (due (recallAt))
        recallNow();

    if (playStarted.exchange (false) && sendOnPlay && touched.size() > 0)
        if (lastRecaller.load() != this || rigOnPlayer.load() != getRig() || ! touched.contains ("rig"))
            recallNow();

    if (due (controlsAt))
    {
        const auto& ks = Kemper::knobs();
        for (int i = 0; i < (int) ks.size(); ++i)
            if (touched.contains (ks[(size_t) i].id))
                sendKnob (i, paramValue (ks[(size_t) i].id));
        const auto& ss = Kemper::switches();
        for (int i = 0; i < (int) ss.size(); ++i)
            if (! ss[(size_t) i].momentary && touched.contains (ss[(size_t) i].id))
                sendSwitch (i, paramValue (ss[(size_t) i].id) > 0.5f);
    }

    if (due (nameAt))
        requestName (nameRig);
    if (due (knobReadAt))
        requestKnobValues();

    sendChanges();
}

// ---------------------------------------------------------------------------------------------

void PlayerLinkProcessor::applyIncomingKnob (int i, float v)
{
    setParamQuietly (Kemper::knobs()[(size_t) i].id, v);
}

void PlayerLinkProcessor::handleIncoming (const juce::MidiMessage& m)
{
    const auto& ks = Kemper::knobs();

    auto onParam = [&] (const Kemper::ParamReply& r, bool fromPlayerKnob)
    {
        if (learning >= 0 && fromPlayerKnob)
        {
            addresses[(size_t) learning] = { Kemper::Route::NRPN, 0, r.page, r.param, true };
            status (juce::String (ks[(size_t) learning].name) + " learned: " + describe (addresses[(size_t) learning]));
            learning = -1;
            return;
        }
        if (! followPlayer)
            return;
        for (int i = 0; i < (int) ks.size(); ++i)
        {
            const auto& a = addresses[(size_t) i];
            if (a.route == Kemper::Route::NRPN && a.page == r.page && a.param == r.param)
            {
                applyIncomingKnob (i, juce::jlimit (0, 16383, r.value) / 16383.0f);
                if (fromPlayerKnob && ! touched.contains (ks[(size_t) i].id))
                    touched.add (ks[(size_t) i].id);
                if (onChange) onChange();
            }
        }
    };

    if (m.isSysEx())
    {
        const auto* d = m.getSysExData();
        const int n = m.getSysExDataSize();
        Kemper::StringReply s;
        Kemper::ParamReply p;
        if (Kemper::parseString (d, n, s))
        {
            if (s.page == Kemper::rigNamePage && s.param == Kemper::rigNameParam && nameRig >= 0 && s.text.isNotEmpty())
            {
                names[(size_t) nameRig] = s.text;
                if (onChange) onChange();
            }
        }
        else if (Kemper::parseParam (d, n, p))
        {
            onParam (p, false);
        }
        return;
    }

    if (m.isProgramChange())
    {
        const int rig = m.getProgramChangeNumber();
        if (followPlayer && rig < Kemper::numRigs && ! isScanning())
        {
            setParamQuietly ("rig", (float) (rig + 1));
            rigOnPlayer = rig;
            touched.clear();
            touched.add ("rig");
            nameRig = rig;
            nameAt = nowMs() + 300;
            knobReadAt = nowMs() + 350;
            if (onChange) onChange();
        }
        return;
    }

    if (! m.isController())
        return;

    Kemper::ParamReply r;
    const int cc = m.getControllerNumber();
    if (cc == 99 || cc == 98 || cc == 6 || cc == 38)
    {
        if (nrpnReader.feed (m, r))
            onParam (r, true);
        return;
    }

    if (learning >= 0)
    {
        if (cc != 0 && cc != 32 && ! (cc >= 47 && cc <= 54))
        {
            addresses[(size_t) learning] = { Kemper::Route::CC, cc, 0, 0, true };
            status (juce::String (ks[(size_t) learning].name) + " learned: " + describe (addresses[(size_t) learning]));
            learning = -1;
        }
        return;
    }

    if (! followPlayer)
        return;

    const auto& ss = Kemper::switches();
    for (int i = 0; i < (int) ss.size(); ++i)
        if (! ss[(size_t) i].momentary && ss[(size_t) i].cc == cc)
        {
            setParamQuietly (ss[(size_t) i].id, m.getControllerValue() >= 64 ? 1.0f : 0.0f);
            if (! touched.contains (ss[(size_t) i].id)) touched.add (ss[(size_t) i].id);
            if (onChange) onChange();
        }

    for (int i = 0; i < (int) ks.size(); ++i)
    {
        const auto& a = addresses[(size_t) i];
        if (a.route == Kemper::Route::CC && a.cc == cc)
        {
            applyIncomingKnob (i, m.getControllerValue() / 127.0f);
            if (! touched.contains (ks[(size_t) i].id)) touched.add (ks[(size_t) i].id);
            if (onChange) onChange();
        }
    }
}

// ---------------------------------------------------------------------------------------------

void PlayerLinkProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("PlayerLink");
    root.setAttribute ("version", 1);
    if (auto xml = params.copyState().createXml())
        root.addChildElement (xml.release());

    auto* settings = root.createNewChildElement ("Settings");
    settings->setAttribute ("channel", channel);
    settings->setAttribute ("sendOnLoad", sendOnLoad);
    settings->setAttribute ("sendOnPlay", sendOnPlay);
    settings->setAttribute ("clock", sendClock);
    settings->setAttribute ("follow", followPlayer);
    settings->setAttribute ("midiOut", port.getOutputId());
    settings->setAttribute ("midiIn", port.getInputId());

    root.createNewChildElement ("Touched")->addTextElement (touched.joinIntoString (","));

    auto* nameList = root.createNewChildElement ("Names");
    for (int i = 0; i < Kemper::numRigs; ++i)
        if (names[(size_t) i].isNotEmpty())
        {
            auto* e = nameList->createNewChildElement ("Rig");
            e->setAttribute ("index", i);
            e->setAttribute ("name", names[(size_t) i]);
        }

    auto* addr = root.createNewChildElement ("Learned");
    for (int i = 0; i < (int) addresses.size(); ++i)
        if (addresses[(size_t) i].learned)
        {
            const auto& a = addresses[(size_t) i];
            auto* e = addr->createNewChildElement ("Knob");
            e->setAttribute ("id", Kemper::knobs()[(size_t) i].id);
            e->setAttribute ("route", a.route == Kemper::Route::CC ? "cc" : "nrpn");
            e->setAttribute ("cc", a.cc);
            e->setAttribute ("page", a.page);
            e->setAttribute ("param", a.param);
        }

    copyXmlToBinary (root, dest);
}

void PlayerLinkProcessor::setStateInformation (const void* data, int size)
{
    auto root = getXmlFromBinary (data, size);
    if (root == nullptr || ! root->hasTagName ("PlayerLink"))
        return;

    if (auto* p = root->getChildByName (params.state.getType()))
        params.replaceState (juce::ValueTree::fromXml (*p));

    // What's restored is what the Player should get, so don't treat it as a fresh change.
    for (auto* p : getParameters())
        if (auto* wp = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
            lastSent[wp->paramID] = wp->getValue();

    juce::String outId, inId;
    if (auto* s = root->getChildByName ("Settings"))
    {
        channel = juce::jlimit (1, 16, s->getIntAttribute ("channel", 1));
        sendOnLoad = s->getBoolAttribute ("sendOnLoad", true);
        sendOnPlay = s->getBoolAttribute ("sendOnPlay", true);
        sendClock = s->getBoolAttribute ("clock", true);
        followPlayer = s->getBoolAttribute ("follow", true);
        outId = s->getStringAttribute ("midiOut");
        inId = s->getStringAttribute ("midiIn");
    }

    touched.clear();
    if (auto* t = root->getChildByName ("Touched"))
        touched.addTokens (t->getAllSubText(), ",", {});
    touched.removeEmptyStrings();

    names.fill ({});
    if (auto* n = root->getChildByName ("Names"))
        for (auto* e : n->getChildIterator())
        {
            const int i = e->getIntAttribute ("index", -1);
            if (i >= 0 && i < Kemper::numRigs)
                names[(size_t) i] = e->getStringAttribute ("name");
        }

    for (int i = 0; i < (int) addresses.size(); ++i)
    {
        const auto& k = Kemper::knobs()[(size_t) i];
        addresses[(size_t) i] = { k.route, k.cc, k.page, k.param, false };
    }
    if (auto* l = root->getChildByName ("Learned"))
        for (auto* e : l->getChildIterator())
            for (int i = 0; i < (int) addresses.size(); ++i)
                if (e->getStringAttribute ("id") == Kemper::knobs()[(size_t) i].id)
                    addresses[(size_t) i] = { e->getStringAttribute ("route") == "cc" ? Kemper::Route::CC : Kemper::Route::NRPN,
                                              e->getIntAttribute ("cc"), e->getIntAttribute ("page"), e->getIntAttribute ("param"), true };

    if (outId != port.getOutputId() || inId != port.getInputId())
        port.openPorts (outId, inId);

    if (sendOnLoad && touched.size() > 0)
        recallAt = nowMs() + 800;
    if (onChange) onChange();
}

juce::AudioProcessorEditor* PlayerLinkProcessor::createEditor() { return new PlayerLinkEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PlayerLinkProcessor(); }
