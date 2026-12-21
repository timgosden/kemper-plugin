#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "KemperProtocol.h"
#include "PlayerPort.h"

// Player Link: remembers which rig, effects and knob settings a song uses on the Kemper
// Profiler Player, and sends them when the project opens or playback starts.
// Audio passes straight through for now (the reamp insert comes next).
class PlayerLinkProcessor : public juce::AudioProcessor,
                            private juce::Timer
{
public:
    PlayerLinkProcessor();
    ~PlayerLinkProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Player Link"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- used by the editor (message thread) ----
    juce::AudioProcessorValueTreeState params;
    PlayerPort port;

    int getRig() const;
    void selectRig (int rig);
    juce::String getRigName (int rig) const;
    void setRigName (int rig, const juce::String& name);

    bool isTouched (const juce::String& id) const { return touched.contains (id); }
    void forget (const juce::String& id); // stop recalling this control
    void tap();

    // Where each knob goes. Starts from Kemper::knobs(); Learn can change it.
    struct Address { Kemper::Route route; int cc, page, param; bool learned; };
    Address getAddress (int knobIndex) const { return addresses[(size_t) knobIndex]; }
    void startLearn (int knobIndex) { learning = knobIndex; status ("Learn: move that knob on the Player now"); }
    void cancelLearn() { learning = -1; }
    int getLearning() const { return learning; }
    void resetAddress (int knobIndex);
    static juce::String describe (const Address&);

    void flush() { sendChanges(); } // send what changed now, without waiting for the timer
    void recallNow();          // send rig, effects and changed knobs
    void startNameScan();      // load every rig in turn to read its name
    bool isScanning() const { return scanRig >= 0; }
    void reconnect (const juce::String& outId, const juce::String& inId);

    // Settings, saved with the project.
    int channel = 1;
    bool sendOnLoad = true, sendOnPlay = true, sendClock = true, followPlayer = true;

    juce::String getStatus() const { return statusText; }
    std::function<void()> onChange; // names, status or settings changed

    static juce::String paramIdForKnob (int i);
    static juce::String paramIdForSwitch (int i);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    void timerCallback() override;
    void sendChanges();
    void sendKnob (int i, float value);
    void sendSwitch (int i, bool on);
    void handleIncoming (const juce::MidiMessage&);
    void applyIncomingKnob (int i, float value);
    void requestName (int rig);
    void requestKnobValues();
    void status (const juce::String&);
    float paramValue (const juce::String& id) const;
    void setParamQuietly (const juce::String& id, float plainValue);

    std::array<juce::String, Kemper::numRigs> names;
    std::vector<Address> addresses;
    juce::StringArray touched;
    std::map<juce::String, float> lastSent;
    juce::String statusText;
    int learning = -1;
    Kemper::NrpnReader nrpnReader;

    // Timed jobs on the message thread, in milliseconds since startup.
    juce::uint32 recallAt = 0, controlsAt = 0, nameAt = 0, knobReadAt = 0;
    int nameRig = -1;
    int scanRig = -1, scanReturnRig = 0;
    juce::uint32 scanNextAt = 0;
    bool scanAsked = false;

    // Audio thread to message thread.
    std::atomic<bool> playStarted { false };
    bool wasPlaying = false;

    // MIDI clock (only one Player Link instance sends it).
    double sampleRate = 44100.0;
    double lastClockPpq = -1.0;
    bool clockRunning = false;
    juce::MidiBuffer clockBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlayerLinkProcessor)
};
