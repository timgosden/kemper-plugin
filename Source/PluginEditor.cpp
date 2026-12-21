#include "PluginEditor.h"

using namespace PlayerColours;

// ---------------------------------------------------------------------------------------------
// Rig browser: all 50 rigs, by bank, with the names read from the Player.
class PlayerLinkEditor::Browser : public juce::Component
{
public:
    explicit Browser (PlayerLinkProcessor& p) : proc (p)
    {
        for (int i = 0; i < Kemper::numRigs; ++i)
        {
            auto* b = cells.add (new juce::TextButton());
            b->setClickingTogglesState (false);
            b->onClick = [this, i] { proc.selectRig (i); if (onClose) onClose(); };
            addAndMakeVisible (b);
        }
        readNames.setTooltip ("Loads every rig on the Player in turn to read its name (about 30 seconds), then goes back to this song's rig.");
        readNames.onClick = [this] { proc.startNameScan(); };
        close.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (readNames);
        addAndMakeVisible (close);
        refresh();
    }

    std::function<void()> onClose;

    void refresh()
    {
        const int current = proc.getRig();
        for (int i = 0; i < Kemper::numRigs; ++i)
        {
            const auto name = proc.getRigName (i);
            auto* b = cells[i];
            b->setButtonText (juce::String (Kemper::slotOf (i) + 1) + "   " + (name.isNotEmpty() ? name : juce::String ("-")));
            b->setToggleState (i == current, juce::dontSendNotification);
        }
        readNames.setEnabled (! proc.isScanning());
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (body);
        g.setFont (PlayerLook::font (13.0f));
        g.setColour (legend);
        g.drawText ("RIGS ON THE PLAYER", 24, 10, 300, 24, juce::Justification::centredLeft);
        g.setFont (PlayerLook::font (11.0f));
        for (int b = 0; b < Kemper::numBanks; ++b)
        {
            g.setColour (dim);
            g.drawText ("BANK " + juce::String (b + 1), 24, 44 + b * 35, 64, 30, juce::Justification::centredLeft);
        }
    }

    void resized() override
    {
        const int cellW = (getWidth() - 24 - 90) / Kemper::slotsPerBank;
        for (int i = 0; i < Kemper::numRigs; ++i)
            cells[i]->setBounds (90 + Kemper::slotOf (i) * cellW, 44 + Kemper::bankOf (i) * 35, cellW - 6, 30);
        close.setBounds (getWidth() - 24 - 80, 8, 80, 28);
        readNames.setBounds (close.getX() - 10 - 160, 8, 160, 28);
    }

private:
    PlayerLinkProcessor& proc;
    juce::OwnedArray<juce::TextButton> cells;
    juce::TextButton readNames { "READ NAMES" }, close { "CLOSE" };
};

// ---------------------------------------------------------------------------------------------
class PlayerLinkEditor::Setup : public juce::Component, private juce::Timer
{
public:
    explicit Setup (PlayerLinkProcessor& p) : proc (p)
    {
        for (auto* c : { &outBox, &inBox, &channelBox })
            addAndMakeVisible (c);
        for (int ch = 1; ch <= 16; ++ch)
            channelBox.addItem (juce::String (ch), ch);
        channelBox.setSelectedId (proc.channel, juce::dontSendNotification);
        channelBox.onChange = [this] { proc.channel = channelBox.getSelectedId(); };

        auto toggle = [this] (juce::ToggleButton& b, bool& flag, const juce::String& tip)
        {
            b.setToggleState (flag, juce::dontSendNotification);
            b.setTooltip (tip);
            b.onClick = [&b, &flag] { flag = b.getToggleState(); };
            addAndMakeVisible (b);
        };
        toggle (onLoad, proc.sendOnLoad, "When the project opens, send the song's rig, effects and changed knobs to the Player.");
        toggle (onPlay, proc.sendOnPlay, "When playback starts, send them again if another song or track changed the Player.");
        toggle (clock, proc.sendClock, "Send MIDI clock while Logic plays, so tempo-synced delays follow the song.");
        toggle (follow, proc.followPlayer, "When you change rigs, effects or knobs on the Player, the plugin follows and remembers them.");

        refreshPorts();
        outBox.onChange = inBox.onChange = [this] { applyPorts(); };
        rescan.onClick = [this] { refreshPorts(); proc.reconnect (proc.port.getOutputId(), proc.port.getInputId()); };
        recall.onClick = [this] { proc.recallNow(); };
        close.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : { &rescan, &recall, &close })
            addAndMakeVisible (b);
        startTimerHz (5);
    }

    std::function<void()> onClose;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (body);
        g.setColour (legend);
        g.setFont (PlayerLook::font (13.0f));
        g.drawText ("SETUP", 24, 10, 200, 24, juce::Justification::centredLeft);
        g.setFont (PlayerLook::font (11.0f));
        g.setColour (dim);
        g.drawText ("MIDI OUT (TO PLAYER)", 24, 48, 300, 16, juce::Justification::centredLeft);
        g.drawText ("MIDI IN (FROM PLAYER)", 24, 104, 300, 16, juce::Justification::centredLeft);
        g.drawText ("CHANNEL", 24, 160, 100, 16, juce::Justification::centredLeft);

        // Monitor, so we can see what the Player really sends and answers.
        auto mon = juce::Rectangle<int> (470, 48, getWidth() - 494, getHeight() - 72);
        g.drawText ("MIDI MONITOR", mon.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (lcd);
        g.fillRoundedRectangle (mon.toFloat(), 4.0f);
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain)));
        auto lines = proc.port.getMonitor();
        if (lines.isEmpty())
            lines.add ("Nothing yet. Pick a rig or move a knob on the Player.");
        int y = mon.getY() + 8;
        for (auto& l : lines)
        {
            g.setColour (l.startsWith ("IN") ? lcdHi : lcdDim);
            g.drawText (l, mon.getX() + 10, y, mon.getWidth() - 20, 16, juce::Justification::centredLeft, true);
            y += 17;
        }
        g.setColour (dim);
        g.setFont (PlayerLook::font (10.5f, false));
        g.drawFittedText ("Tip: on the Player, turn on the MIDI option that sends its own changes out (\"UI to MIDI\") so the plugin can follow it and Learn works.",
                          24, 396, 420, 36, juce::Justification::topLeft, 3);
    }

    void resized() override
    {
        outBox.setBounds (24, 66, 420, 28);
        inBox.setBounds (24, 122, 420, 28);
        channelBox.setBounds (24, 178, 90, 28);
        rescan.setBounds (130, 178, 110, 28);
        onLoad.setBounds (24, 222, 300, 24);
        onPlay.setBounds (24, 250, 300, 24);
        clock.setBounds (24, 278, 300, 24);
        follow.setBounds (24, 306, 300, 24);
        recall.setBounds (24, 344, 180, 30);
        close.setBounds (getWidth() - 24 - 80, 8, 80, 28);
    }

private:
    void timerCallback() override { repaint(); }

    void refreshPorts()
    {
        outs = juce::MidiOutput::getAvailableDevices();
        ins = juce::MidiInput::getAvailableDevices();
        outBox.clear (juce::dontSendNotification);
        inBox.clear (juce::dontSendNotification);
        outBox.addItem ("(none)", 1);
        inBox.addItem ("(none)", 1);
        for (int i = 0; i < outs.size(); ++i) outBox.addItem (outs[i].name, i + 2);
        for (int i = 0; i < ins.size(); ++i)  inBox.addItem (ins[i].name, i + 2);
        int o = 1, n = 1;
        for (int i = 0; i < outs.size(); ++i) if (outs[i].identifier == proc.port.getOutputId()) o = i + 2;
        for (int i = 0; i < ins.size(); ++i)  if (ins[i].identifier == proc.port.getInputId()) n = i + 2;
        outBox.setSelectedId (o, juce::dontSendNotification);
        inBox.setSelectedId (n, juce::dontSendNotification);
    }

    void applyPorts()
    {
        const int o = outBox.getSelectedId() - 2, n = inBox.getSelectedId() - 2;
        // "(none)" is kept as a marker id so it isn't replaced by auto-detect next time.
        proc.reconnect (o >= 0 ? outs[o].identifier : juce::String ("none"),
                        n >= 0 ? ins[n].identifier : juce::String ("none"));
    }

    PlayerLinkProcessor& proc;
    juce::Array<juce::MidiDeviceInfo> outs, ins;
    juce::ComboBox outBox, inBox, channelBox;
    juce::ToggleButton onLoad { "Send when the project opens" }, onPlay { "Send when playback starts" },
                       clock { "Send MIDI clock" }, follow { "Follow the Player" };
    juce::TextButton rescan { "RESCAN" }, recall { "SEND TO PLAYER NOW" }, close { "CLOSE" };
};

// ---------------------------------------------------------------------------------------------
void PlayerLinkEditor::Footswitch::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat();
    const auto c = juce::Point<float> (r.getCentreX(), 40.0f);
    const bool on = getToggleState();

    // LED ring
    g.setColour (on ? accent : accentOff);
    g.drawEllipse (c.x - 30, c.y - 30, 60, 60, 4.0f);
    if (on)
    {
        g.setColour (accent.withAlpha (0.18f));
        g.drawEllipse (c.x - 33, c.y - 33, 66, 66, 4.0f);
    }
    // Metal cap
    juce::ColourGradient grad (juce::Colour (0xffc9ccd1), c.x, c.y - 22, juce::Colour (0xff6d7177), c.x, c.y + 22, false);
    g.setGradientFill (grad);
    g.fillEllipse (c.x - 22, c.y - 22, 44, 44);
    g.setColour (juce::Colour (0xff4a4d52));
    g.drawEllipse (c.x - 22, c.y - 22, 44, 44, 1.0f);
    if (down || over)
    {
        g.setColour (juce::Colours::white.withAlpha (down ? 0.25f : 0.1f));
        g.fillEllipse (c.x - 22, c.y - 22, 44, 44);
    }
    g.setColour (touched || getClickingTogglesState() == false ? legend : dim);
    g.setFont (PlayerLook::font (11.5f));
    g.drawText (getName(), r.withTop (78).withHeight (18), juce::Justification::centred);
}

PlayerLinkEditor::PlayerLinkEditor (PlayerLinkProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look);

    shownBank = Kemper::bankOf (proc.getRig());

    bankDown.onClick = [this] { shownBank = (shownBank + Kemper::numBanks - 1) % Kemper::numBanks; refresh(); };
    bankUp.onClick   = [this] { shownBank = (shownBank + 1) % Kemper::numBanks; refresh(); };
    bankDown.setTooltip ("Previous bank");
    bankUp.setTooltip ("Next bank");
    for (int s = 0; s < Kemper::slotsPerBank; ++s)
    {
        auto& b = slotButtons[(size_t) s];
        b.setButtonText (juce::String (s + 1));
        b.onClick = [this, s] { proc.selectRig (Kemper::rigIndex (shownBank, s)); refresh(); };
        addAndMakeVisible (b);
    }
    setupButton.onClick = [this] { showSetup (setup == nullptr); };
    rigsButton.onClick = [this] { showBrowser (browser == nullptr); };
    for (auto* b : { &bankDown, &bankUp, &setupButton, &rigsButton })
        addAndMakeVisible (b);

    const auto& ks = Kemper::knobs();
    for (int i = 0; i < (int) ks.size(); ++i)
    {
        auto k = std::make_unique<KnobSlider>();
        k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        k->setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
        k->setDoubleClickReturnValue (true, ks[(size_t) i].defaultValue);
        k->onMenu = [this, i] { knobMenu (i); };
        addAndMakeVisible (*k);
        knobAttachments.push_back (std::make_unique<juce::SliderParameterAttachment> (*proc.params.getParameter (ks[(size_t) i].id), *k));
        knobs.push_back (std::move (k));
    }

    for (auto& s : Kemper::switches())
    {
        auto f = std::make_unique<Footswitch> (s.name);
        f->setTooltip (s.help);
        addAndMakeVisible (*f);
        if (s.momentary)
            f->onClick = [this] { proc.tap(); };
        else
        {
            f->setClickingTogglesState (true);
            switchAttachments.push_back (std::make_unique<juce::ButtonParameterAttachment> (*proc.params.getParameter (s.id), *f));
        }
        switches.push_back (std::move (f));
    }

    proc.onChange = [this] { refresh(); };
    setSize (width, height);
    refresh();
    startTimerHz (15);
}

PlayerLinkEditor::~PlayerLinkEditor()
{
    proc.onChange = nullptr;
    setLookAndFeel (nullptr);
}

void PlayerLinkEditor::showBrowser (bool show)
{
    setup.reset();
    if (! show) { browser.reset(); return; }
    browser = std::make_unique<Browser> (proc);
    browser->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<PlayerLinkEditor> (this)] { if (sp) sp->showBrowser (false); }); };
    addAndMakeVisible (*browser);
    browser->setBounds (0, 44, width, height - 44);
}

void PlayerLinkEditor::showSetup (bool show)
{
    browser.reset();
    if (! show) { setup.reset(); return; }
    setup = std::make_unique<Setup> (proc);
    setup->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<PlayerLinkEditor> (this)] { if (sp) sp->showSetup (false); }); };
    addAndMakeVisible (*setup);
    setup->setBounds (0, 44, width, height - 44);
}

void PlayerLinkEditor::timerCallback()
{
    const int rig = proc.getRig();
    if (rig != lastRig)
    {
        lastRig = rig;
        shownBank = Kemper::bankOf (rig);
        refresh();
    }
}

void PlayerLinkEditor::refresh()
{
    const int rig = proc.getRig();
    for (int s = 0; s < Kemper::slotsPerBank; ++s)
        slotButtons[(size_t) s].setToggleState (proc.isTouched ("rig") && Kemper::rigIndex (shownBank, s) == rig, juce::dontSendNotification);

    const auto& ks = Kemper::knobs();
    for (int i = 0; i < (int) knobs.size(); ++i)
    {
        knobs[(size_t) i]->getProperties().set ("touched", proc.isTouched (ks[(size_t) i].id));
        knobs[(size_t) i]->setTooltip (juce::String (ks[(size_t) i].help) + ". Right-click for Learn.");
        knobs[(size_t) i]->repaint();
    }
    const auto& ss = Kemper::switches();
    for (int i = 0; i < (int) switches.size(); ++i)
    {
        switches[(size_t) i]->touched = proc.isTouched (ss[(size_t) i].id);
        switches[(size_t) i]->repaint();
    }
    if (browser) browser->refresh();
    repaint();
}

void PlayerLinkEditor::knobMenu (int i)
{
    const auto& k = Kemper::knobs()[(size_t) i];
    const auto addr = proc.getAddress (i);
    juce::PopupMenu m;
    m.addSectionHeader (juce::String (k.name) + ": " + PlayerLinkProcessor::describe (addr) + (k.verified || addr.learned ? "" : ", unchecked"));
    m.addItem (1, "Learn from the Player (then move that knob on the pedal)");
    m.addItem (2, "Don't recall this knob", proc.isTouched (k.id));
    m.addItem (3, "Back to the default address", addr.learned);
    if (proc.getLearning() >= 0)
        m.addItem (4, "Cancel Learn");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (knobs[(size_t) i].get()),
                     [this, i, id = juce::String (k.id)] (int r)
                     {
                         if (r == 1) proc.startLearn (i);
                         if (r == 2) proc.forget (id);
                         if (r == 3) proc.resetAddress (i);
                         if (r == 4) proc.cancelLearn();
                         refresh();
                     });
}

void PlayerLinkEditor::mouseUp (const juce::MouseEvent& e)
{
    if (displayArea().contains (e.getPosition()) && browser == nullptr && setup == nullptr)
        showBrowser (true); // clicking the rig name opens the browser, as in the other Link plugins
}

void PlayerLinkEditor::paint (juce::Graphics& g)
{
    g.fillAll (body);

    // Header
    g.setColour (plate);
    g.fillRect (0, 0, width, 44);
    g.setColour (legend);
    g.setFont (PlayerLook::font (17.0f));
    g.drawText ("PLAYER LINK", 24, 0, 200, 44, juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (PlayerLook::font (10.0f));
    g.drawText ("NORCOAST AUDIO", 150, 2, 140, 44, juce::Justification::centredLeft);
    g.setColour (legend.withAlpha (0.8f));
    g.setFont (PlayerLook::font (12.0f));
    g.drawText ("PROFILER PLAYER", width - 24 - 90 - 90 - 10 - 160, 0, 150, 44, juce::Justification::centredRight);

    // Display
    const int rig = proc.getRig();
    const bool hasRig = proc.isTouched ("rig");
    auto d = displayArea().toFloat();
    g.setColour (frame);
    g.fillRoundedRectangle (d.expanded (3.0f), 7.0f);
    g.setColour (lcd);
    g.fillRoundedRectangle (d, 5.0f);

    auto inner = displayArea().reduced (16, 12);
    g.setFont (PlayerLook::font (12.0f));
    g.setColour (lcdDim);
    g.drawText ("BANK " + juce::String (shownBank + 1), inner.removeFromTop (18), juce::Justification::centredLeft);
    g.drawText (hasRig ? Kemper::rigLabel (rig) : juce::String ("NO RIG CHOSEN"), displayArea().reduced (16, 12).removeFromTop (18), juce::Justification::centredRight);

    // Slot pills for the bank on show
    for (int s = 0; s < Kemper::slotsPerBank; ++s)
    {
        auto pill = juce::Rectangle<float> ((float) inner.getX() + s * 30.0f, (float) inner.getY() + 4.0f, 24.0f, 6.0f);
        g.setColour (hasRig && Kemper::rigIndex (shownBank, s) == rig ? lcdHi : lcdDim.withAlpha (0.3f));
        g.fillRoundedRectangle (pill, 3.0f);
    }

    const auto name = proc.getRigName (rig);
    g.setColour (lcdText);
    g.setFont (PlayerLook::font (26.0f));
    g.drawFittedText (hasRig ? (name.isNotEmpty() ? name : Kemper::rigLabel (rig)) : juce::String ("Pick a rig"),
                      nameArea(), juce::Justification::centredLeft, 1);

    g.setFont (PlayerLook::font (11.0f, false));
    g.setColour (lcdDim);
    auto statusText = proc.getStatus();
    if (proc.getLearning() >= 0)
        statusText = "LEARN: move the " + juce::String (Kemper::knobs()[(size_t) proc.getLearning()].name) + " knob on the Player";
    g.drawFittedText (statusText, displayArea().reduced (16, 12).removeFromBottom (32), juce::Justification::bottomLeft, 2);

    // Knob sections
    const auto& ks = Kemper::knobs();
    g.setFont (PlayerLook::font (11.0f));
    g.setColour (dim);
    g.drawText ("AMP", 452, 52, 100, 16, juce::Justification::centredLeft);
    g.drawText ("PEDALS  /  DELAY  /  REVERB", 452, 160, 300, 16, juce::Justification::centredLeft);
    for (int i = 0; i < (int) knobs.size(); ++i)
    {
        auto kb = knobs[(size_t) i]->getBounds();
        const bool live = proc.isTouched (ks[(size_t) i].id);
        g.setColour (live ? legend : dim);
        g.setFont (PlayerLook::font (10.5f));
        g.drawText (ks[(size_t) i].name, kb.getX() - 10, kb.getBottom(), kb.getWidth() + 20, 14, juce::Justification::centred);
        g.setFont (PlayerLook::font (10.0f, false));
        g.drawText (live ? juce::String (knobs[(size_t) i]->getValue() * 10.0, 1) : juce::String ("rig"),
                    kb.getX() - 10, kb.getBottom() + 13, kb.getWidth() + 20, 13, juce::Justification::centred);
    }

    // Footswitch strip
    g.setColour (plate);
    g.fillRoundedRectangle (16.0f, 306.0f, (float) width - 32.0f, 160.0f, 8.0f);
    g.setColour (dim);
    g.setFont (PlayerLook::font (10.0f, false));
    g.drawText ("Lit names are saved with this song. Grey ones are left as the rig has them.",
                24, 444, width - 48, 16, juce::Justification::centred);
}

void PlayerLinkEditor::resized()
{
    setupButton.setBounds (width - 24 - 90, 8, 90, 28);
    rigsButton.setBounds (setupButton.getX() - 10 - 90, 8, 90, 28);

    bankDown.setBounds (24, 232, 40, 36);
    for (int s = 0; s < Kemper::slotsPerBank; ++s)
        slotButtons[(size_t) s].setBounds (70 + s * 62, 232, 56, 36);
    bankUp.setBounds (384, 232, 40, 36);

    // Amp row: 5 knobs, effects row: 6 knobs.
    for (int i = 0; i < (int) knobs.size(); ++i)
    {
        const bool amp = i < 5;
        const int col = amp ? i : i - 5;
        const int colW = amp ? 92 : 77;
        const int x = 452 + col * colW + (colW - 56) / 2;
        knobs[(size_t) i]->setBounds (x, amp ? 70 : 178, 56, 56);
    }

    const int n = (int) switches.size();
    const int sw = (width - 48) / juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
        switches[(size_t) i]->setBounds (24 + i * sw, 330, sw, 100);

    if (browser) browser->setBounds (0, 44, width, height - 44);
    if (setup) setup->setBounds (0, 44, width, height - 44);
}
