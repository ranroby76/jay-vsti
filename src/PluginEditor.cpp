// Jay - main editor
#include "PluginEditor.h"
#include "Version.h"
#include "BinaryData.h"

namespace
{
    constexpr int headerH = 58;
    constexpr int jayLogoH = 44;   // 10% under the first size (49)
    constexpr int statusX = 146;   // the status line sits between the Fanan logo and the tabs
    constexpr int keyboardH = 70;

    juce::File editorSizeFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("window width.txt");
    }

    // Jay's logo: cropped to its artwork, scaled down in halves (sharp at header size) and given a
    // thin light outline so the dark blue reads on the dark header. Made at 2x for HiDPI screens.
    juce::Image makeJayLogo (int heightOnScreen)
    {
        auto src = juce::ImageCache::getFromMemory (BinaryData::jay_png, BinaryData::jay_pngSize);
        if (! src.isValid()) return {};
        src = src.convertedToFormat (juce::Image::ARGB);

        int x0 = src.getWidth(), y0 = src.getHeight(), x1 = -1, y1 = -1;
        {
            const juce::Image::BitmapData bd (src, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < src.getHeight(); ++y)
                for (int x = 0; x < src.getWidth(); ++x)
                    if (bd.getPixelColour (x, y).getAlpha() > 8)
                    {
                        x0 = juce::jmin (x0, x); x1 = juce::jmax (x1, x);
                        y0 = juce::jmin (y0, y); y1 = juce::jmax (y1, y);
                    }
        }
        if (x1 >= x0) src = src.getClippedImage ({ x0, y0, x1 - x0 + 1, y1 - y0 + 1 }).createCopy();

        const int pad = 4;   // outline width, in 2x pixels
        const int targetH = heightOnScreen * 2 - 2 * pad;
        while (src.getHeight() > targetH * 2)
            src = src.rescaled (src.getWidth() / 2, src.getHeight() / 2, juce::Graphics::highResamplingQuality);
        src = src.rescaled (juce::roundToInt (src.getWidth() * (double) targetH / src.getHeight()), targetH,
                            juce::Graphics::highResamplingQuality);

        juce::Image out (juce::Image::ARGB, src.getWidth() + 2 * pad, src.getHeight() + 2 * pad, true);
        juce::Graphics g (out);
        g.setColour (juce::Colour (0xffe6edf7));
        for (int i = 0; i < 24; ++i)
        {
            const double a = juce::MathConstants<double>::twoPi * i / 24.0;
            g.drawImageAt (src, pad + juce::roundToInt (std::cos (a) * pad), pad + juce::roundToInt (std::sin (a) * pad), true);
        }
        g.drawImageAt (src, pad, pad);
        return out;
    }
}

JayEditor::JayEditor (JayProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      captureTab (p), playTab (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&lnf);
    logo = juce::ImageCache::getFromMemory (BinaryData::fanan_logo_png, BinaryData::fanan_logo_pngSize);
    jayLogo = makeJayLogo (jayLogoH);

    addAndMakeVisible (content);

    auto setupTab = [this] (juce::TextButton& b, int tab)
    {
        b.onClick = [this, tab] { showTab (tab); };
        content.addAndMakeVisible (b);
    };
    setupTab (captureTabBtn, 0);
    setupTab (playTabBtn, 1);
    captureTabBtn.setTooltip ("The synths and the capture. Your MIDI plays the synths live.");
    playTabBtn.setTooltip ("The sampled instrument. Your MIDI plays the sampler.");

    manualBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2a2a));
    manualBtn.setColour (juce::TextButton::textColourOffId, jay::colours::gold);
    manualBtn.onClick = [this] { showManual(); };
    content.addAndMakeVisible (manualBtn);

    registerBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2a2a));
    registerBtn.setColour (juce::TextButton::textColourOffId, jay::colours::gold);
    registerBtn.onClick = [this] { showRegistration(); };
    content.addAndMakeVisible (registerBtn);

    statusLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    statusLabel.setColour (juce::Label::textColourId, jay::colours::gold);
    statusLabel.setJustificationType (juce::Justification::centredLeft);
    statusLabel.setMinimumHorizontalScale (0.7f);
    content.addAndMakeVisible (statusLabel);

    content.addChildComponent (captureTab);
    content.addChildComponent (playTab);

    keyboard.setAvailableRange (21, 108);
    content.addAndMakeVisible (keyboard);

    proc.addChangeListener (this);
    proc.onCaptureFinished = [this] { showTab (1); };

    // Size: remembered width, fixed aspect ratio
    int w = 1150;
    if (editorSizeFile().existsAsFile()) w = juce::jlimit (designW / 2, designW * 2, editorSizeFile().loadFileAsString().getIntValue());
    setResizable (true, true);
    setResizeLimits (designW / 2, designH / 2, designW * 2, designH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) designW / (double) designH);
    setSize (w, juce::roundToInt ((double) w * designH / designW));

    showTab (proc.editorTab);
    statusLabel.setText (proc.getStatus(), juce::dontSendNotification);
}

JayEditor::~JayEditor()
{
    registration.reset();
    manual.reset();
    proc.onCaptureFinished = nullptr;
    proc.removeChangeListener (this);
    editorSizeFile().getParentDirectory().createDirectory();
    editorSizeFile().replaceWithText (juce::String (getWidth()));
    setLookAndFeel (nullptr);
}

void JayEditor::showTab (int tab)
{
    currentTab = juce::jlimit (0, 1, tab);
    if (! proc.capture.running()) proc.setTab (currentTab);   // the tab decides what is heard
    else proc.editorTab = currentTab;
    proc.keyboardState.allNotesOff (0);

    captureTab.setVisible (currentTab == 0);
    playTab.setVisible (currentTab == 1);

    auto style = [] (juce::TextButton& b, bool on)
    {
        b.setColour (juce::TextButton::buttonColourId, on ? jay::colours::green : juce::Colour (0xff333333));
        b.setColour (juce::TextButton::textColourOffId, on ? juce::Colours::white : jay::colours::textDim);
    };
    style (captureTabBtn, currentTab == 0);
    style (playTabBtn, currentTab == 1);
    if (currentTab == 1) playTab.refreshFromProcessor();
}

void JayEditor::showManual()
{
    if (manual == nullptr)
        manual = std::make_unique<jay::ManualWindow> ([sp = juce::Component::SafePointer<JayEditor> (this)]
        {
            if (sp != nullptr) sp->manual.reset();
        });
    manual->setMinimised (false);
    manual->setVisible (true);
    manual->toFront (true);
}

void JayEditor::showRegistration()
{
    if (registration == nullptr)
    {
        registration = std::make_unique<jay::RegistrationWindow> ([sp = juce::Component::SafePointer<JayEditor> (this)]
        {
            if (sp != nullptr) sp->registration.reset();
        });
        registration->onRegistered = [this] { registerBtn.repaint(); captureTab.loadSettingsIntoUi(); };   // Bars comes back
    }
    registration->setVisible (true);
    registration->toFront (true);
}

void JayEditor::RegisterButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const bool reg = jay::Registration::get().isRegistered();
    setButtonText (reg ? "REGISTERED" : "REGISTER");
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), over, down);
    g.setColour (findColour (juce::TextButton::textColourOffId));
    g.setFont (lf.getTextButtonFont (*this, getHeight()));
    g.drawFittedText (getButtonText(), getLocalBounds().withTrimmedLeft (28).withTrimmedRight (8), juce::Justification::centred, 1);

    const float d = 9.0f;
    const juce::Rectangle<float> led (12.0f, (getHeight() - d) * 0.5f, d, d);
    const auto on = reg ? juce::Colour (0xff4cdf50) : juce::Colour (0xffff3a2a);
    g.setColour (on.withAlpha (0.35f));
    g.fillEllipse (led.expanded (3.0f));
    g.setColour (juce::Colours::black);
    g.fillEllipse (led.expanded (1.0f));
    g.setColour (on);
    g.fillEllipse (led);
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.fillEllipse (led.reduced (2.5f).translated (-1.0f, -1.0f));
}

void JayEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    statusLabel.setText (proc.getStatus(), juce::dontSendNotification);
    playTab.refreshFromProcessor();
}

void JayEditor::paint (juce::Graphics& g)
{
    g.fillAll (jay::colours::background);
}

void JayEditor::resized()
{
    content.setBounds (0, 0, designW, designH);
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) designW,
                                                        (float) getHeight() / (float) designH));
}

// =============================================================================
void JayEditor::Content::paint (juce::Graphics& g)
{
    g.fillAll (jay::colours::background);
    g.setColour (jay::colours::header);
    g.fillRect (0, 0, getWidth(), headerH);
    g.setColour (jay::colours::green);
    g.fillRect (0, headerH - 3, getWidth(), 3);

    if (editor.logo.isValid())
        g.drawImageWithin (editor.logo, 14, 8, 120, headerH - 18, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid);

    // Jay's logo on the right, with the version to its left
    int textRight = getWidth() - 14;
    if (editor.jayLogo.isValid())
    {
        const int h = jayLogoH, w = juce::roundToInt (editor.jayLogo.getWidth() * (double) h / editor.jayLogo.getHeight());
        const int x = getWidth() - 12 - w, y = (headerH - 3 - h) / 2;
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (editor.jayLogo, { (float) x, (float) y, (float) w, (float) h });
        textRight = x - 8;
    }
    else
    {
        g.setColour (jay::colours::greenBright);
        g.setFont (juce::Font (juce::FontOptions (34.0f, juce::Font::bold)));
        g.drawText ("Jay", textRight - 64, 4, 64, headerH - 8, juce::Justification::centredRight);
        textRight -= 72;
    }
    g.setColour (jay::colours::textDim);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("v" JAY_VERSION, textRight - 100, 13, 100, 14, juce::Justification::centredRight);
    g.drawText ("capture sampler", textRight - 100, 27, 100, 14, juce::Justification::centredRight);
}

void JayEditor::Content::resized()
{
    auto& e = editor;
    auto r = getLocalBounds();
    auto head = r.removeFromTop (headerH).reduced (8, 12);
    head.removeFromBottom (2);

    // CAPTURE, PLAY, MANUAL and REGISTER centred on the window, the same gap between each
    constexpr int tabW = 130, tabGap = 8, manualGap = tabGap;
    const int tabsX = (getWidth() - (4 * tabW + 3 * tabGap)) / 2;
    e.captureTabBtn.setBounds (tabsX, head.getY(), tabW, head.getHeight());
    e.playTabBtn.setBounds (e.captureTabBtn.getRight() + tabGap, head.getY(), tabW, head.getHeight());
    e.manualBtn.setBounds (e.playTabBtn.getRight() + manualGap, head.getY(), tabW, head.getHeight());
    e.registerBtn.setBounds (e.manualBtn.getRight() + tabGap, head.getY(), tabW, head.getHeight());

    e.statusLabel.setBounds (juce::Rectangle<int>::leftTopRightBottom (statusX, 4, tabsX - 14, headerH - 7));

    e.keyboard.setBounds (r.removeFromBottom (keyboardH).reduced (6, 4));
    e.keyboard.setLowestVisibleKey (21);
    e.keyboard.setKeyWidth ((float) e.keyboard.getWidth() / 52.0f);   // A0..C8 = 52 white keys
    e.captureTab.setBounds (r);
    e.playTab.setBounds (r);
}
