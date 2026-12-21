#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

// Talks to the Player directly through CoreMIDI (USB), because Logic doesn't let plugins
// send MIDI to hardware. Ports change on the message thread; the audio thread only
// try-locks. Incoming messages are queued and handed over on the message thread.
class PlayerPort : private juce::MidiInputCallback,
                   private juce::Timer
{
public:
    PlayerPort();
    ~PlayerPort() override;

    // Empty ids = pick the first port whose name looks like the Player.
    void openPorts (const juce::String& outputId, const juce::String& inputId);
    void closePorts();
    juce::String getOutputId() const   { return outputId; }
    juce::String getInputId() const    { return inputId; }
    juce::String getOutputName() const { return outputName; }
    bool isOutputOpen() const;
    bool isInputOpen() const;

    static juce::String findPlayer (const juce::Array<juce::MidiDeviceInfo>& devices);

    // Message thread or audio thread (never blocks).
    void send (const juce::MidiMessage& m);
    void sendSysEx (const juce::MemoryBlock& bytesNoFraming);
    void sendBlock (const juce::MidiBuffer& buffer, double sampleRate);

    // Message thread: every incoming message, in order.
    std::function<void (const juce::MidiMessage&)> onMessage;
    std::function<void (const juce::String&)> onStatus;

    // Last incoming and outgoing messages, newest last, for the monitor in SETUP.
    juce::StringArray getMonitor() const;

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void timerCallback() override;
    void status (const juce::String& s);
    void log (const juce::String& prefix, const juce::MidiMessage& m);

    juce::SpinLock portLock;
    std::unique_ptr<juce::MidiOutput> output;
    std::unique_ptr<juce::MidiInput> input;
    juce::String outputId, inputId, outputName;

    juce::CriticalSection queueLock;
    std::vector<juce::MidiMessage> queue;

    juce::CriticalSection monitorLock;
    juce::StringArray monitor;

    JUCE_DECLARE_WEAK_REFERENCEABLE (PlayerPort)
    JUCE_DECLARE_NON_COPYABLE (PlayerPort)
};
