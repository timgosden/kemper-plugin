#pragma once
#include "PluginProcessor.h"
#include "PlayerLook.h"

class PlayerLinkEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit PlayerLinkEditor (PlayerLinkProcessor&);
    ~PlayerLinkEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

    // For the preview tool.
    void showBrowser (bool);
    void showSetup (bool);

    static constexpr int width = 940, height = 480;

private:
    struct KnobSlider : juce::Slider
    {
        std::function<void()> onMenu;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; }
            juce::Slider::mouseDown (e);
        }
    };

    struct Footswitch : juce::Button
    {
        Footswitch (const juce::String& n) : juce::Button (n) {}
        bool touched = false;
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };

    class Browser;
    class Setup;

    void timerCallback() override;
    void refresh();
    void knobMenu (int i);
    juce::Rectangle<int> displayArea() const { return { 24, 58, 400, 160 }; }
    juce::Rectangle<int> nameArea() const    { return displayArea().reduced (16, 0).withTrimmedTop (52).withHeight (46); }

    PlayerLinkProcessor& proc;
    PlayerLook look;
    juce::TooltipWindow tooltips { this, 600 };

    juce::TextButton bankDown { "<" }, bankUp { ">" }, setupButton { "SETUP" }, rigsButton { "RIGS" };
    std::array<juce::TextButton, Kemper::slotsPerBank> slotButtons;
    std::vector<std::unique_ptr<KnobSlider>> knobs;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> knobAttachments;
    std::vector<std::unique_ptr<Footswitch>> switches;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> switchAttachments;

    std::unique_ptr<Browser> browser;
    std::unique_ptr<Setup> setup;

    int shownBank = 0;
    int lastRig = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlayerLinkEditor)
};
