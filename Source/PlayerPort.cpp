#include "PlayerPort.h"
#include "KemperProtocol.h"

PlayerPort::PlayerPort()  { startTimerHz (60); }
PlayerPort::~PlayerPort() { stopTimer(); closePorts(); }

juce::String PlayerPort::findPlayer (const juce::Array<juce::MidiDeviceInfo>& devices)
{
    for (auto* word : { "player", "profiler", "kemper" })
        for (auto& d : devices)
            if (d.name.containsIgnoreCase (word))
                return d.identifier;
    return {};
}

void PlayerPort::openPorts (const juce::String& wantedOut, const juce::String& wantedIn)
{
    closePorts();

    const auto outs = juce::MidiOutput::getAvailableDevices();
    const auto ins  = juce::MidiInput::getAvailableDevices();

    auto pick = [] (const juce::Array<juce::MidiDeviceInfo>& list, const juce::String& wanted)
    {
        if (wanted == "none")
            return juce::String(); // picked "(none)" in SETUP
        for (auto& d : list)
            if (d.identifier == wanted)
                return d.identifier;
        return findPlayer (list);
    };

    const auto outId = pick (outs, wantedOut);
    const auto inId  = pick (ins, wantedIn);

    std::unique_ptr<juce::MidiOutput> newOut;
    std::unique_ptr<juce::MidiInput> newIn;
    if (outId.isNotEmpty()) newOut = juce::MidiOutput::openDevice (outId);
    if (inId.isNotEmpty())  newIn  = juce::MidiInput::openDevice (inId, this);
    if (newOut != nullptr)  newOut->startBackgroundThread(); // for timed blocks (MIDI clock)
    if (newIn != nullptr)   newIn->start();

    {
        const juce::SpinLock::ScopedLockType sl (portLock);
        output = std::move (newOut);
        input = std::move (newIn);
        outputId = output != nullptr ? outId : wantedOut;
        inputId = input != nullptr ? inId : wantedIn;
        outputName = output != nullptr ? output->getName() : juce::String();
    }

    if (output == nullptr)
        status ("Player not found. Plug it in by USB, or pick its port in SETUP.");
    else if (input == nullptr)
        status ("Connected to " + outputName + " (send only)");
    else
        status ("Connected to " + outputName);
}

void PlayerPort::closePorts()
{
    std::unique_ptr<juce::MidiOutput> oldOut;
    std::unique_ptr<juce::MidiInput> oldIn;
    {
        const juce::SpinLock::ScopedLockType sl (portLock);
        oldOut = std::move (output);
        oldIn = std::move (input);
    }
    if (oldIn != nullptr)  oldIn->stop();
    if (oldOut != nullptr) oldOut->stopBackgroundThread();
}

bool PlayerPort::isOutputOpen() const { return output != nullptr; }
bool PlayerPort::isInputOpen() const  { return input != nullptr; }

void PlayerPort::send (const juce::MidiMessage& m)
{
    {
        const juce::SpinLock::ScopedTryLockType sl (portLock);
        if (! sl.isLocked() || output == nullptr)
            return;
        output->sendMessageNow (m);
    }
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        log ("OUT", m);
}

void PlayerPort::sendSysEx (const juce::MemoryBlock& b)
{
    if (! b.isEmpty())
        send (juce::MidiMessage::createSysExMessage (b.getData(), (int) b.getSize()));
}

void PlayerPort::sendBlock (const juce::MidiBuffer& buffer, double sampleRate)
{
    if (buffer.isEmpty())
        return;
    const juce::SpinLock::ScopedTryLockType sl (portLock);
    if (sl.isLocked() && output != nullptr)
        output->sendBlockOfMessages (buffer, juce::Time::getMillisecondCounterHiRes(), sampleRate);
}

// MIDI input thread.
void PlayerPort::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (m.isActiveSense() || m.isMidiClock())
        return; // the Player sends active sensing all the time
    const juce::ScopedLock sl (queueLock);
    if (queue.size() < 2048)
        queue.push_back (m);
}

void PlayerPort::timerCallback()
{
    std::vector<juce::MidiMessage> got;
    {
        const juce::ScopedLock sl (queueLock);
        got.swap (queue);
    }
    for (auto& m : got)
    {
        log ("IN ", m);
        if (onMessage)
            onMessage (m);
    }
}

void PlayerPort::log (const juce::String& prefix, const juce::MidiMessage& m)
{
    const juce::ScopedLock sl (monitorLock);
    monitor.add (prefix + "  " + Kemper::toHex (m));
    while (monitor.size() > 14)
        monitor.remove (0);
}

juce::StringArray PlayerPort::getMonitor() const
{
    const juce::ScopedLock sl (monitorLock);
    return monitor;
}

void PlayerPort::status (const juce::String& s)
{
    juce::MessageManager::callAsync ([weak = juce::WeakReference<PlayerPort> (this), s]
    {
        if (auto* self = weak.get())
            if (self->onStatus)
                self->onStatus (s);
    });
}
