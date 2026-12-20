#include "PluginEditor.h"
#include "BinaryData.h"
#include <complex>
#include <iterator>

using namespace omui;

#define U8(literal) juce::String (juce::CharPointer_UTF8 (literal))

#ifndef OM_VERSION_STRING
 #define OM_VERSION_STRING "0.2.0"
#endif

namespace
{
    const juce::String dash = U8 ("\xe2\x80\x94");
    const juce::String dot = U8 ("  \xc2\xb7  ");

    struct Typefaces
    {
        Typefaces()
        {
            regular  = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_otf,  BinaryData::InterRegular_otfSize);
            semibold = juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_otf, BinaryData::InterSemiBold_otfSize);
            bold     = juce::Typeface::createSystemTypefaceFor (BinaryData::InterBold_otf,     BinaryData::InterBold_otfSize);
        }
        juce::Typeface::Ptr regular, semibold, bold;
    };

    juce::String signedDb (float v, int decimals = 1)
    {
        const auto s = juce::String (std::abs (v) < 0.05f ? 0.0f : v, decimals);
        return v >= 0.05f ? "+" + s : s;
    }

    juce::String fmtOrDash (float v, int decimals, float invalidBelow = -99.0f)
    {
        return v <= invalidBelow ? dash : juce::String (v, decimals);
    }

    /** Small icon buttons for the top bar. */
    class IconButton : public juce::Button
    {
    public:
        enum class Icon { menu, prev, next };
        explicit IconButton (Icon i) : juce::Button ({}), icon (i) {}

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (down ? panelHi.brighter (0.1f) : (highlighted ? panelHi : panel));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (line);
            g.drawRoundedRectangle (r, 5.0f, 1.0f);

            g.setColour (highlighted ? omui::text : omui::dim);
            const auto c = r.getCentre();
            juce::Path p;
            if (icon == Icon::menu)
            {
                for (int k = -1; k <= 1; ++k)
                    p.addRoundedRectangle (c.x - 7.0f, c.y + (float) k * 5.0f - 1.0f, 14.0f, 2.0f, 1.0f);
            }
            else
            {
                const float s = icon == Icon::prev ? -1.0f : 1.0f;
                p.startNewSubPath (c.x - 2.5f * s, c.y - 5.0f);
                p.lineTo (c.x + 2.5f * s, c.y);
                p.lineTo (c.x - 2.5f * s, c.y + 5.0f);
                g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }
            g.fillPath (p);
        }

    private:
        Icon icon;
    };

    void drawStatusIcon (juce::Graphics& g, juce::Rectangle<float> r, int state) // 0 good, 1 warn, 2 bad
    {
        const auto colour = state == 0 ? good : (state == 1 ? warn : bad);
        g.setColour (colour.withAlpha (0.18f));
        g.fillEllipse (r);
        g.setColour (colour);
        juce::Path p;
        const auto c = r.getCentre();
        const float s = r.getWidth() * 0.22f;
        if (state == 0)
        {
            p.startNewSubPath (c.x - s, c.y);
            p.lineTo (c.x - s * 0.3f, c.y + s * 0.8f);
            p.lineTo (c.x + s * 1.1f, c.y - s * 0.8f);
        }
        else
        {
            p.startNewSubPath (c.x, c.y - s * 1.1f);
            p.lineTo (c.x, c.y + s * 0.2f);
            p.startNewSubPath (c.x, c.y + s * 0.9f);
            p.lineTo (c.x, c.y + s * 1.0f);
        }
        g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

//==============================================================================
juce::Font omui::font (float height, Weight weight)
{
    juce::SharedResourcePointer<Typefaces> faces;
    auto tf = weight == Weight::bold ? faces->bold : (weight == Weight::semibold ? faces->semibold : faces->regular);
    return juce::Font (juce::FontOptions (tf).withHeight (height));
}

void omui::drawCaps (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, juce::Justification j,
                     float height, juce::Colour colour, Weight weight)
{
    g.setColour (colour);
    g.setFont (font (height, weight).withExtraKerningFactor (0.08f));
    g.drawText (s.toUpperCase(), r, j, false);
}

//==============================================================================
OMLookAndFeel::OMLookAndFeel()
{
    juce::SharedResourcePointer<Typefaces> faces;
    setDefaultSansSerifTypeface (faces->regular);

    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::textBoxTextColourId, dim);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, accent.withAlpha (0.35f));
    setColour (juce::TextButton::buttonColourId, panel);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, background);
    setColour (juce::ToggleButton::textColourId, dim);
    setColour (juce::ComboBox::backgroundColourId, panel);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, panelHi);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::headerTextColourId, accent);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.9f));
    setColour (juce::PopupMenu::highlightedTextColourId, background);
    setColour (juce::TextEditor::backgroundColourId, panelHi);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.35f));
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::TooltipWindow::backgroundColourId, panelHi);
    setColour (juce::TooltipWindow::textColourId, text);
}

void OMLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                      float sliderPos, float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const float ringR = radius - 2.0f;
    const float ringW = juce::jmax (2.5f, radius * 0.075f);
    const bool hover = slider.isMouseOverOrDragging();

    // track
    juce::Path track;
    track.addCentredArc (c.x, c.y, ringR, ringR, 0.0f, startAngle, endAngle, true);
    g.setColour (line);
    g.strokePath (track, juce::PathStrokeType (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // value arc (bipolar parameters grow from the centre)
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float from = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;
    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, ringR, ringR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (accent.withAlpha (0.25f));
        g.strokePath (arc, juce::PathStrokeType (ringW * 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (arc, juce::PathStrokeType (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // body
    const float bodyR = ringR - ringW - 4.0f;
    juce::Rectangle<float> body (c.x - bodyR, c.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (body.translated (0.0f, 2.5f).expanded (1.0f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a404a), c.x, body.getY(),
                                             juce::Colour (0xff181b21), c.x, body.getBottom(), false));
    g.fillEllipse (body);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c313a), c.x, body.getY() + bodyR * 0.3f,
                                             juce::Colour (0xff1c1f25), c.x, body.getBottom(), false));
    g.fillEllipse (body.reduced (bodyR * 0.12f));
    g.setColour (hover ? accent.withAlpha (0.6f) : juce::Colour (0xff3d434d));
    g.drawEllipse (body, 1.0f);

    // indicator
    const float inner = bodyR * 0.35f, outer = bodyR * 0.82f;
    const juce::Point<float> a (c.x + inner * std::sin (angle), c.y - inner * std::cos (angle));
    const juce::Point<float> b (c.x + outer * std::sin (angle), c.y - outer * std::cos (angle));
    g.setColour (text);
    g.drawLine ({ a, b }, juce::jmax (2.0f, bodyR * 0.09f));
}

void OMLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float, float,
                                      juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto r = juce::Rectangle<float> ((float) x, (float) y + (float) height * 0.5f - 3.0f, (float) width, 6.0f);
    g.setColour (well);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (line);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
    g.setColour (accent);
    g.fillRoundedRectangle (r.withRight (sliderPos), 3.0f);
    const float thumb = 13.0f;
    g.setColour (slider.isMouseOverOrDragging() ? text : juce::Colour (0xffc9ced6));
    g.fillEllipse (sliderPos - thumb * 0.5f, r.getCentreY() - thumb * 0.5f, thumb, thumb);
}

void OMLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const float h = juce::jmin (16.0f, bounds.getHeight() - 4.0f);
    const float w = h * 1.85f;
    const juce::Rectangle<float> pill (bounds.getX() + 1.0f, bounds.getCentreY() - h * 0.5f, w, h);
    const bool on = button.getToggleState();

    g.setColour (on ? accent : (highlighted ? line.brighter (0.2f) : line));
    g.fillRoundedRectangle (pill, h * 0.5f);
    const float d = h - 4.0f;
    g.setColour (on ? background : dim);
    g.fillEllipse (on ? pill.getRight() - d - 2.0f : pill.getX() + 2.0f, pill.getY() + 2.0f, d, d);

    if (button.getButtonText().isNotEmpty())
        drawCaps (g, button.getButtonText(), button.getLocalBounds().withTrimmedLeft ((int) w + 9),
                  juce::Justification::centredLeft, 11.0f, on ? text : dim);
}

void OMLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool highlighted, bool down)
{
    const auto r = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = button.getToggleState();
    const bool primary = button.getProperties().getWithDefault ("primary", false);

    juce::Colour fill = on ? accent : (primary ? accentDeep : panel);
    if (down)
        fill = fill.darker (0.15f);
    else if (highlighted)
        fill = fill.brighter (on || primary ? 0.1f : 0.25f);

    g.setColour (fill);
    g.fillRoundedRectangle (r, 5.0f);
    if (! on && ! primary)
    {
        g.setColour (highlighted ? faint : line);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }
}

void OMLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const bool on = button.getToggleState();
    const bool used = button.getProperties().getWithDefault ("used", true);
    const bool dropdown = button.getProperties().getWithDefault ("dropdown", false);
    auto r = button.getLocalBounds();

    juce::Colour colour = on ? background : (used ? text : faint);
    if (button.getProperties().getWithDefault ("primary", false))
        colour = juce::Colours::white;

    if (dropdown)
    {
        auto arrowArea = r.removeFromRight (26).toFloat();
        juce::Path p;
        const auto c = arrowArea.getCentre();
        p.addTriangle (c.x - 4.0f, c.y - 2.0f, c.x + 4.0f, c.y - 2.0f, c.x, c.y + 3.0f);
        g.setColour (accent);
        g.fillPath (p);
        r.removeFromLeft (26);
    }

    g.setColour (colour);
    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.drawFittedText (button.getButtonText(), r.reduced (4, 0), juce::Justification::centred, 1);
}

void OMLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    g.setColour (box.isMouseOver (true) ? panelHi : panel);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (line);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    juce::Path p;
    const float cx = (float) width - 14.0f, cy = (float) height * 0.5f;
    p.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.setColour (accent);
    g.fillPath (p);
}

juce::Font OMLookAndFeel::getComboBoxFont (juce::ComboBox&)   { return font (13.0f, Weight::semibold); }
juce::Font OMLookAndFeel::getPopupMenuFont()                  { return font (14.0f); }
juce::Font OMLookAndFeel::getTextButtonFont (juce::TextButton& b, int)
{
    return font ((float) b.getProperties().getWithDefault ("fontSize", 13.0), Weight::semibold);
}

juce::Label* OMLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (slider);
    l->setFont (font (12.0f, Weight::semibold));
    l->setColour (juce::Label::textColourId, dim);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineWhenEditingColourId, accent);
    l->setColour (juce::Label::backgroundWhenEditingColourId, panelHi);
    return l;
}

void OMLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (panelHi);
    g.setColour (line);
    g.drawRect (0, 0, width, height);
}

//==============================================================================
Knob::Knob (OpenMasterProcessor& p, const juce::String& id, Size s, const juce::String& labelOverride)
    : proc (p), paramId (id), size (s)
{
    auto* param = proc.apvts.getParameter (id);
    jassert (param != nullptr);
    labelText = labelOverride.isNotEmpty() ? labelOverride : param->getName (32);

    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    const int boxH = 16;
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, boxH);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.22f, juce::MathConstants<float>::pi * 2.78f, true);
    slider.setMouseDragSensitivity (220);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxTextColourId, dim);
    slider.setVelocityModeParameters (0.8, 1, 0.09, true, juce::ModifierKeys::shiftModifier);
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, slider);
    slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (size == Size::large ? 20 : 17);
    slider.setBounds (r);
}

void Knob::paint (juce::Graphics& g)
{
    drawCaps (g, labelText, getLocalBounds().removeFromTop (size == Size::large ? 18 : 15), juce::Justification::centred,
              size == Size::large ? 12.0f : 10.5f, slider.isMouseOverOrDragging() ? text : dim);
}

juce::String Knob::getStatusText() const
{
    auto* param = proc.apvts.getParameter (paramId);
    const int module = om::moduleOfParameter (paramId);
    juce::String s = module >= 0 ? juce::String (om::moduleName (module)) + dot : juce::String ("Macro") + dot;
    if (paramId == "inGain" || paramId == "outGain")
        s = "Global" + dot;
    s << labelText << ": " << param->getCurrentValueAsText();
    const juce::String help = om::parameterHelp (paramId);
    if (help.isNotEmpty())
        s << "   " << dash << "   " << help;
    return s;
}

//==============================================================================
const AnalyserView::Node AnalyserView::nodes[4] = {
    { "Low Cut",    "eqLowCut",   nullptr },
    { "Low Shelf",  "eqLowFreq",  "eqLowGain" },
    { "Bell",       "eqMidFreq",  "eqMidGain" },
    { "High Shelf", "eqHighFreq", "eqHighGain" },
};

AnalyserView::AnalyserView (OpenMasterProcessor& p) : proc (p)
{
    fftData.assign ((size_t) fftSize * 2, 0.0f);
    specIn.assign ((size_t) fftSize / 2, -120.0f);
    specOut.assign ((size_t) fftSize / 2, -120.0f);
}

juce::Rectangle<float> AnalyserView::plotArea() const
{
    return getLocalBounds().toFloat().withTrimmedTop (30.0f).withTrimmedBottom (20.0f).withTrimmedLeft (14.0f).withTrimmedRight (40.0f);
}

float AnalyserView::freqToX (float f) const
{
    const auto a = plotArea();
    return a.getX() + a.getWidth() * std::log (juce::jlimit (20.0f, 20000.0f, f) / 20.0f) / std::log (1000.0f);
}

float AnalyserView::xToFreq (float x) const
{
    const auto a = plotArea();
    return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - a.getX()) / a.getWidth()));
}

float AnalyserView::specDbToY (float db) const
{
    const auto a = plotArea();
    const float top = -12.0f, bottom = -90.0f;
    return a.getY() + a.getHeight() * juce::jlimit (0.0f, 1.0f, (top - db) / (top - bottom));
}

float AnalyserView::eqDbToY (float db) const
{
    const auto a = plotArea();
    return a.getCentreY() - db / 15.0f * a.getHeight() * 0.46f;
}

float AnalyserView::yToEqDb (float y) const
{
    const auto a = plotArea();
    return (a.getCentreY() - y) / (a.getHeight() * 0.46f) * 15.0f;
}

void AnalyserView::analyse (om::AnalyserFeed& feed, std::vector<float>& smoothed)
{
    std::fill (fftData.begin(), fftData.end(), 0.0f);
    feed.copyLatest (fftData.data(), fftSize);
    window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
    fft.performFrequencyOnlyForwardTransform (fftData.data());

    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const float norm = 4.0f / (float) fftSize;
    for (int b = 1; b < fftSize / 2; ++b)
    {
        const float f = (float) (b * rate / fftSize);
        float db = 20.0f * std::log10 (fftData[(size_t) b] * norm + 1.0e-9f);
        db += 4.5f * std::log2 (juce::jmax (1.0f, f) / 1000.0f); // slope compensation, like most mastering analysers
        auto& s = smoothed[(size_t) b];
        s = db > s ? 0.55f * db + 0.45f * s : juce::jmax (db, s - 1.4f);
    }
}

void AnalyserView::update()
{
    analyse (proc.analyserIn, specIn);
    analyse (proc.analyserOut, specOut);
    repaint();
}

juce::Path AnalyserView::spectrumPath (const std::vector<float>& bins, bool closed) const
{
    const auto a = plotArea();
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const float binPerHz = (float) (fftSize / rate);

    juce::Path p;
    bool first = true;
    for (float x = a.getX(); x <= a.getRight(); x += 2.0f)
    {
        const float b0 = xToFreq (x) * binPerHz;
        const float b1 = xToFreq (x + 2.0f) * binPerHz;
        float v;
        if (b1 - b0 < 1.0f)
        {
            const int i = juce::jlimit (1, fftSize / 2 - 2, (int) b0);
            const float frac = juce::jlimit (0.0f, 1.0f, b0 - (float) i);
            v = bins[(size_t) i] + frac * (bins[(size_t) i + 1] - bins[(size_t) i]);
        }
        else
        {
            v = -200.0f;
            for (int i = juce::jmax (1, (int) b0); i <= juce::jmin (fftSize / 2 - 1, (int) b1); ++i)
                v = juce::jmax (v, bins[(size_t) i]);
        }
        const float y = specDbToY (v);
        if (first)
        {
            if (closed)
            {
                p.startNewSubPath (x, a.getBottom());
                p.lineTo (x, y);
            }
            else
                p.startNewSubPath (x, y);
            first = false;
        }
        else
            p.lineTo (x, y);
    }
    if (closed)
    {
        p.lineTo (a.getRight(), a.getBottom());
        p.closeSubPath();
    }
    return p;
}

float AnalyserView::eqResponseDb (float freq) const
{
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const float nyq = (float) rate * 0.45f;
    const double w = juce::MathConstants<double>::twoPi * freq / rate;
    const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;

    auto magDb = [&] (const std::array<float, 6>& c)
    {
        const auto num = (double) c[0] + (double) c[1] * z1 + (double) c[2] * z2;
        const auto den = (double) c[3] + (double) c[4] * z1 + (double) c[5] * z2;
        return 20.0 * std::log10 (std::abs (num / den) + 1.0e-12);
    };

    using AC = juce::dsp::IIR::ArrayCoefficients<float>;
    auto v = [this] (const char* id) { return proc.getParameterValue (id); };
    double total = 0.0;

    if (v ("eqOn") >= 0.5f)
    {
        if (v ("eqLowCut") > 10.5f)
            total += magDb (AC::makeHighPass (rate, juce::jmin (v ("eqLowCut"), nyq), 0.7071f));
        total += magDb (AC::makeLowShelf (rate, juce::jmin (v ("eqLowFreq"), nyq), 0.7071f, om::dbToGain (v ("eqLowGain"))));
        total += magDb (AC::makePeakFilter (rate, juce::jmin (v ("eqMidFreq"), nyq), v ("eqMidQ"), om::dbToGain (v ("eqMidGain"))));
        total += magDb (AC::makeHighShelf (rate, juce::jmin (v ("eqHighFreq"), nyq), 0.7071f, om::dbToGain (v ("eqHighGain"))));
    }

    const float tone = v ("mTone") * 0.01f;
    if (std::abs (tone) > 0.005f)
    {
        total += magDb (AC::makeLowShelf (rate, 250.0f, 0.6f, om::dbToGain (-2.0f * tone)));
        total += magDb (AC::makeHighShelf (rate, juce::jmin (4000.0f, nyq), 0.6f, om::dbToGain (2.0f * tone)));
    }
    return (float) total;
}

juce::Point<float> AnalyserView::nodePosition (int node) const
{
    const auto& n = nodes[node];
    const float f = proc.getParameterValue (n.freqId);
    const float x = freqToX (node == 0 ? juce::jmax (20.0f, f) : f);
    const float y = n.gainId != nullptr ? eqDbToY (proc.getParameterValue (n.gainId)) : eqDbToY (0.0f);
    return { x, y };
}

int AnalyserView::nodeAt (juce::Point<float> p) const
{
    for (int i = 3; i >= 0; --i)
        if (nodePosition (i).getDistanceFrom (p) < 11.0f)
            return i;
    return -1;
}

void AnalyserView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (line);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    const auto a = plotArea();

    // grid
    const float freqs[] = { 30, 50, 100, 200, 300, 500, 1000, 2000, 3000, 5000, 10000, 20000 };
    g.setFont (font (10.0f, Weight::semibold));
    for (float f : freqs)
    {
        const float x = freqToX (f);
        const int fi = juce::roundToInt (f);
        const bool major = fi == 100 || fi == 1000 || fi == 10000;
        g.setColour (line.withAlpha (major ? 0.9f : 0.45f));
        g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
        g.setColour (faint);
        const auto label = f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f);
        g.drawText (label, juce::Rectangle<float> (x - 20.0f, a.getBottom() + 3.0f, 40.0f, 14.0f), juce::Justification::centred);
    }
    for (int db = -12; db <= 12; db += 6)
    {
        const float y = eqDbToY ((float) db);
        g.setColour (line.withAlpha (db == 0 ? 0.9f : 0.4f));
        g.drawHorizontalLine ((int) y, a.getX(), a.getRight());
        g.setColour (faint);
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (a.getRight() + 4.0f, y - 7.0f, 32.0f, 14.0f),
                    juce::Justification::centredLeft);
    }

    // spectra
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (a.toNearestInt());

        auto outFill = spectrumPath (specOut, true);
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.38f), 0.0f, a.getY(), accentDeep.withAlpha (0.04f), 0.0f, a.getBottom(), false));
        g.fillPath (outFill);
        g.setColour (accent.withAlpha (0.75f));
        g.strokePath (spectrumPath (specOut, false), juce::PathStrokeType (1.3f));

        g.setColour (dim.withAlpha (0.45f));
        g.strokePath (spectrumPath (specIn, false), juce::PathStrokeType (1.0f));
    }

    // EQ curve
    const bool eqOn = proc.getParameterValue ("eqOn") >= 0.5f;
    juce::Path curve;
    bool firstPoint = true;
    for (float x = a.getX(); x <= a.getRight(); x += 2.0f)
    {
        const float y = juce::jlimit (a.getY(), a.getBottom(), eqDbToY (eqResponseDb (xToFreq (x))));
        if (firstPoint) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
        firstPoint = false;
    }
    g.setColour (orange.withAlpha (eqOn ? 0.22f : 0.08f));
    g.strokePath (curve, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved));
    g.setColour (eqOn ? orange : faint);
    g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));

    // nodes
    for (int i = 0; i < 4; ++i)
    {
        const auto p = nodePosition (i);
        const bool active = i == dragNode || i == hoverNode;
        const float r = active ? 9.0f : 7.5f;
        g.setColour (background.withAlpha (0.9f));
        g.fillEllipse (p.x - r - 1.0f, p.y - r - 1.0f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
        g.setColour (eqOn ? orange : faint);
        g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);
        g.setColour (background);
        g.setFont (font (10.0f, Weight::bold));
        g.drawText (juce::String (i + 1), juce::Rectangle<float> (p.x - r, p.y - r, r * 2.0f, r * 2.0f), juce::Justification::centred);
    }

    // header
    drawCaps (g, "Spectrum  /  EQ", getLocalBounds().withTrimmedLeft (16).withHeight (28), juce::Justification::centredLeft, 11.0f, dim);
    auto legend = getLocalBounds().withHeight (28).withTrimmedRight (16);
    auto drawKey = [&] (const juce::String& name, juce::Colour c)
    {
        auto area = legend.removeFromRight (72);
        g.setColour (c);
        g.fillRoundedRectangle ((float) area.getX(), (float) area.getCentreY() - 1.5f, 14.0f, 3.0f, 1.5f);
        drawCaps (g, name, area.withTrimmedLeft (20), juce::Justification::centredLeft, 10.0f, dim);
    };
    drawKey ("EQ", orange);
    drawKey ("Output", accent);
    drawKey ("Input", dim);
}

juce::String AnalyserView::getStatusText() const
{
    const int n = dragNode >= 0 ? dragNode : hoverNode;
    if (n < 0)
        return "Analyser: input (grey) and output (blue) spectrum with 4.5 dB/oct slope. Drag the numbered points to shape the EQ.";

    const auto& node = nodes[n];
    juce::String s = juce::String ("EQ") + dot + node.name + ": " + proc.apvts.getParameter (node.freqId)->getCurrentValueAsText();
    if (node.gainId != nullptr)
        s << ", " << proc.apvts.getParameter (node.gainId)->getCurrentValueAsText();
    if (n == 2)
        s << ", Q " << proc.apvts.getParameter ("eqMidQ")->getCurrentValueAsText() << "   (mouse wheel: Q)";
    s << "   (double-click: reset)";
    return s;
}

void AnalyserView::mouseMove (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);
    if (n != hoverNode)
    {
        hoverNode = n;
        setMouseCursor (n >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void AnalyserView::mouseExit (const juce::MouseEvent&)
{
    hoverNode = -1;
    repaint();
}

void AnalyserView::mouseDown (const juce::MouseEvent& e)
{
    dragNode = nodeAt (e.position);
    if (dragNode < 0)
        return;

    if (proc.getParameterValue ("eqOn") < 0.5f)
        proc.setParameterValue ("eqOn", 1.0f);

    proc.apvts.getParameter (nodes[dragNode].freqId)->beginChangeGesture();
    if (nodes[dragNode].gainId != nullptr)
        proc.apvts.getParameter (nodes[dragNode].gainId)->beginChangeGesture();
}

void AnalyserView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragNode < 0)
        return;

    const auto& n = nodes[dragNode];
    auto* fp = proc.apvts.getParameter (n.freqId);
    float f = xToFreq (e.position.x);
    if (dragNode == 0 && f < 21.0f)
        f = 10.0f; // fully left = low cut off
    fp->setValueNotifyingHost (fp->convertTo0to1 (f));

    if (n.gainId != nullptr)
    {
        auto* gp = proc.apvts.getParameter (n.gainId);
        gp->setValueNotifyingHost (gp->convertTo0to1 (juce::jlimit (-12.0f, 12.0f, yToEqDb (e.position.y))));
    }
    repaint();
}

void AnalyserView::mouseUp (const juce::MouseEvent&)
{
    if (dragNode >= 0)
    {
        proc.apvts.getParameter (nodes[dragNode].freqId)->endChangeGesture();
        if (nodes[dragNode].gainId != nullptr)
            proc.apvts.getParameter (nodes[dragNode].gainId)->endChangeGesture();
    }
    dragNode = -1;
}

void AnalyserView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);
    if (n < 0)
        return;
    if (nodes[n].gainId != nullptr)
        proc.setParameterValue (nodes[n].gainId, 0.0f);
    else
        proc.setParameterValue (nodes[n].freqId, 10.0f);
}

void AnalyserView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (nodeAt (e.position) != 2)
        return;
    const float q = proc.getParameterValue ("eqMidQ");
    proc.setParameterValue ("eqMidQ", juce::jlimit (0.3f, 5.0f, q * (wheel.deltaY > 0 ? 1.12f : 1.0f / 1.12f)));
}

//==============================================================================
ChainStrip::ChainStrip (OpenMasterProcessor& p) : proc (p) {}

float ChainStrip::tileWidth() const
{
    const float gap = 14.0f;
    return ((float) getWidth() - gap * (float) (om::NumModules - 1)) / (float) om::NumModules;
}

juce::Rectangle<float> ChainStrip::tileBounds (int position) const
{
    const float w = tileWidth();
    return { (float) position * (w + 14.0f), 0.0f, w, (float) getHeight() };
}

juce::Rectangle<float> ChainStrip::powerBounds (int position) const
{
    const auto t = tileBounds (position);
    return { t.getX() + 8.0f, t.getY() + 8.0f, 18.0f, 18.0f };
}

int ChainStrip::positionAt (juce::Point<float> p) const
{
    const float stride = tileWidth() + 14.0f;
    return juce::jlimit (0, om::NumModules - 1, (int) (p.x / stride));
}

void ChainStrip::paint (juce::Graphics& g)
{
    const auto ord = proc.getOrder();

    auto summary = [this] (int m) -> std::pair<juce::String, float> // text, gain reduction (dB, <= 0) or 1 for "no meter"
    {
        auto v = [this] (const char* id) { return proc.getParameterValue (id); };
        switch (m)
        {
            case om::ModGate:   return { signedDb (proc.meters.gateGr.load()) + " dB", proc.meters.gateGr.load() };
            case om::ModEQ:
            {
                int moves = 0;
                for (auto* id : { "eqLowGain", "eqMidGain", "eqHighGain" })
                    if (std::abs (v (id)) > 0.05f) ++moves;
                if (v ("eqLowCut") > 10.5f) ++moves;
                return { moves == 0 ? juce::String ("flat") : juce::String (moves) + (moves == 1 ? " band" : " bands"), 1.0f };
            }
            case om::ModComp:   return { signedDb (proc.meters.compGr.load()) + " dB", proc.meters.compGr.load() };
            case om::ModMulti:
            {
                float worst = 0.0f;
                for (auto& b : proc.meters.mbGr) worst = juce::jmin (worst, b.load());
                return { signedDb (worst) + " dB", worst };
            }
            case om::ModSat:    return { signedDb (v ("satDrive")) + " dB", 1.0f };
            case om::ModReverb: return { juce::String (v ("rvMix"), 1) + "%", 1.0f };
            case om::ModStereo: return { juce::String (juce::roundToInt (v ("stWidth") * (1.0f + 0.005f * v ("mWidth")))) + "%", 1.0f };
            case om::ModClip:   return { signedDb (v ("clipDrive")) + " dB", 1.0f };
            case om::ModLimit:  return { signedDb (proc.meters.limiterGr.load()) + " dB", proc.meters.limiterGr.load() };
            default:            return { {}, 1.0f };
        }
    };

    auto drawTile = [&] (int module, juce::Rectangle<float> t, int position, float alpha)
    {
        const bool on = proc.getParameterValue (om::moduleEnableId (module)) >= 0.5f;
        const bool sel = module == selected;
        const bool hov = module == hoverModule;

        g.setColour ((sel ? panelHi : panel).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (t, 7.0f);
        g.setColour ((sel ? accent : (hov ? faint : line)).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (t.reduced (0.5f), 7.0f, sel ? 1.6f : 1.0f);
        if (sel)
        {
            g.setColour (accent.withAlpha (0.9f * alpha));
            g.fillRoundedRectangle (t.getX() + 14.0f, t.getBottom() - 3.0f, t.getWidth() - 28.0f, 3.0f, 1.5f);
        }

        // power LED
        const auto led = juce::Rectangle<float> (t.getX() + 10.0f, t.getY() + 11.0f, 10.0f, 10.0f);
        if (on)
        {
            g.setColour (accent.withAlpha (0.3f * alpha));
            g.fillEllipse (led.expanded (3.0f));
        }
        g.setColour ((on ? accent : faint).withMultipliedAlpha (alpha));
        g.fillEllipse (led);

        g.setColour (faint.withMultipliedAlpha (alpha));
        g.setFont (font (10.0f, Weight::semibold));
        g.drawText (juce::String (position + 1), t.withTrimmedRight (10.0f).withHeight (32.0f), juce::Justification::centredRight);

        drawCaps (g, om::moduleShortName (module), t.withTrimmedTop (26.0f).withHeight (20.0f).toNearestInt(),
                  juce::Justification::centred, 12.5f, (on ? text : dim).withMultipliedAlpha (alpha), Weight::bold);

        const auto [label, gr] = summary (module);
        auto bottom = t.withTrimmedTop (48.0f).withTrimmedBottom (8.0f).reduced (10.0f, 0.0f);
        if (gr <= 0.0f && on)
        {
            auto meter = bottom.removeFromBottom (4.0f);
            g.setColour (well.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (meter, 2.0f);
            g.setColour (orange.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * juce::jlimit (0.0f, 1.0f, -gr / 12.0f)), 2.0f);
        }
        g.setColour ((on ? dim : faint).withMultipliedAlpha (alpha));
        g.setFont (font (11.0f, Weight::semibold));
        g.drawText (on ? label : juce::String ("bypassed"), bottom.toNearestInt(), juce::Justification::centred);
    };

    for (int pos = 0; pos < om::NumModules; ++pos)
    {
        const int module = om::orderAt (ord, pos);
        const auto t = tileBounds (pos);

        if (pos < om::NumModules - 1)
        {
            const float ax = t.getRight() + 7.0f, ay = t.getCentreY();
            juce::Path arrow;
            arrow.startNewSubPath (ax - 3.0f, ay - 4.0f);
            arrow.lineTo (ax + 2.0f, ay);
            arrow.lineTo (ax - 3.0f, ay + 4.0f);
            g.setColour (faint);
            g.strokePath (arrow, juce::PathStrokeType (1.5f));
        }

        if (dragging && module == pressedModule)
        {
            g.setColour (line);
            g.drawRoundedRectangle (t.reduced (1.0f), 7.0f, 1.0f);
            continue;
        }
        drawTile (module, t, pos, 1.0f);
    }

    if (dragging && pressedModule >= 0)
    {
        const auto target = tileBounds (dragInsert);
        g.setColour (accent);
        g.drawRoundedRectangle (target.reduced (1.0f), 7.0f, 2.0f);
        auto t = tileBounds (0).withX (juce::jlimit (0.0f, (float) getWidth() - tileWidth(), dragX - tileWidth() * 0.5f)).translated (0.0f, -4.0f);
        drawTile (pressedModule, t, dragInsert, 0.92f);
    }
}

juce::String ChainStrip::getStatusText() const
{
    if (hoverModule < 0)
        return {};
    return juce::String (om::moduleName (hoverModule)) + dot + om::moduleDescription (hoverModule)
         + "   (click: edit, dot: bypass, drag: reorder)";
}

void ChainStrip::mouseMove (const juce::MouseEvent& e)
{
    const int m = om::orderAt (proc.getOrder(), positionAt (e.position));
    if (m != hoverModule)
    {
        hoverModule = m;
        repaint();
    }
}

void ChainStrip::mouseExit (const juce::MouseEvent&)
{
    hoverModule = -1;
    repaint();
}

void ChainStrip::mouseDown (const juce::MouseEvent& e)
{
    const int pos = positionAt (e.position);
    const int module = om::orderAt (proc.getOrder(), pos);

    if (powerBounds (pos).expanded (4.0f).contains (e.position))
    {
        const bool on = proc.getParameterValue (om::moduleEnableId (module)) >= 0.5f;
        proc.setParameterValue (om::moduleEnableId (module), on ? 0.0f : 1.0f);
        pressedModule = -1;
        repaint();
        return;
    }

    pressedModule = module;
    dragInsert = pos;
    dragging = false;
    if (onSelect)
        onSelect (module);
}

void ChainStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (pressedModule < 0)
        return;
    if (! dragging && e.getDistanceFromDragStart() > 6)
        dragging = true;
    if (dragging)
    {
        dragX = e.position.x;
        dragInsert = positionAt (e.position);
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        repaint();
    }
}

void ChainStrip::mouseUp (const juce::MouseEvent&)
{
    if (dragging && pressedModule >= 0)
        proc.moveModuleTo (pressedModule, dragInsert);
    dragging = false;
    pressedModule = -1;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

//==============================================================================
ModulePanel::ModulePanel (OpenMasterProcessor& p) : proc (p)
{
    addAndMakeVisible (power);
}

void ModulePanel::showModule (int m)
{
    if (m == module)
        return;
    module = m;
    powerAttachment.reset();
    powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, om::moduleEnableId (module), power);
    power.getProperties().set ("help", juce::String ("Enable or bypass the ") + om::moduleName (module) + ".");

    knobs.clear();
    for (const auto* id : om::moduleParamIds (module))
    {
        knobs.push_back (std::make_unique<Knob> (proc, id, Knob::Size::medium));
        addAndMakeVisible (*knobs.back());
    }
    resized();
    repaint();
}

void ModulePanel::resized()
{
    auto r = getLocalBounds().reduced (20, 14);
    auto header = r.removeFromTop (46);
    power.setBounds (header.removeFromRight (40).withSizeKeepingCentre (40, 24));

    const bool hasMeter = module == om::ModGate || module == om::ModComp || module == om::ModMulti || module == om::ModLimit;
    meterArea = hasMeter ? r.removeFromRight (120).reduced (0, 8) : juce::Rectangle<int>();
    if (hasMeter)
        r.removeFromRight (10);

    const int count = (int) knobs.size();
    if (count == 0)
        return;
    const int w = juce::jmin (100, r.getWidth() / count);
    const int h = juce::jmin (124, r.getHeight());
    const int total = w * count;
    int x = r.getX() + (r.getWidth() - total) / 2;
    for (auto& k : knobs)
    {
        k->setBounds (x, r.getY() + (r.getHeight() - h) / 2, w, h);
        x += w;
    }
}

void ModulePanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, 0.0f, panel, 0.0f, bounds.getHeight(), false));
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (line);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    if (module < 0)
        return;

    auto r = getLocalBounds().reduced (20, 14);
    auto header = r.removeFromTop (46);
    header.removeFromRight (50);
    g.setColour (text);
    g.setFont (font (20.0f, Weight::bold));
    g.drawText (om::moduleName (module), header.removeFromTop (24), juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (font (12.5f));
    g.drawText (om::moduleDescription (module), header, juce::Justification::centredLeft);

    if (meterArea.isEmpty())
        return;

    // gain-reduction meters
    std::vector<std::pair<juce::String, float>> bars;
    if (module == om::ModGate)  bars.push_back ({ "GR", proc.meters.gateGr.load() });
    if (module == om::ModComp)  bars.push_back ({ "GR", proc.meters.compGr.load() });
    if (module == om::ModLimit) bars.push_back ({ "GR", proc.meters.limiterGr.load() });
    if (module == om::ModMulti)
    {
        bars.push_back ({ "LOW", proc.meters.mbGr[0].load() });
        bars.push_back ({ "MID", proc.meters.mbGr[1].load() });
        bars.push_back ({ "HIGH", proc.meters.mbGr[2].load() });
    }

    auto area = meterArea;
    const int bw = juce::jmin (26, area.getWidth() / (int) bars.size() - 8);
    int x = area.getCentreX() - ((bw + 8) * (int) bars.size() - 8) / 2;
    for (const auto& [name, gr] : bars)
    {
        juce::Rectangle<int> col (x, area.getY(), bw, area.getHeight());
        auto label = col.removeFromBottom (16);
        auto value = col.removeFromTop (16);
        drawCaps (g, name, label.expanded (14, 0), juce::Justification::centred, 9.5f);
        g.setColour (text);
        g.setFont (font (10.5f, Weight::semibold));
        g.drawText (juce::String (gr, 1), value.expanded (14, 0), juce::Justification::centred);

        const auto meter = col.reduced (0, 4).toFloat();
        g.setColour (well);
        g.fillRoundedRectangle (meter, 3.0f);
        const float prop = juce::jlimit (0.0f, 1.0f, -gr / 12.0f);
        g.setGradientFill (juce::ColourGradient (orange, 0.0f, meter.getY(), orange.darker (0.5f), 0.0f, meter.getBottom(), false));
        g.fillRoundedRectangle (meter.withHeight (meter.getHeight() * prop), 3.0f);
        x += bw + 8;
    }
}

//==============================================================================
LoudnessPanel::LoudnessPanel (OpenMasterProcessor& p) : proc (p)
{
    const auto& targets = om::deliveryTargets();
    for (int i = 0; i < (int) targets.size(); ++i)
        targetBox.addItem (targets[(size_t) i].name, i + 1);
    targetBox.setTextWhenNothingSelected ("Choose a delivery target...");
    targetBox.onChange = [this]
    {
        const int id = targetBox.getSelectedId();
        if (id > 0)
            proc.applyDeliveryTarget (id - 1);
    };
    targetBox.getProperties().set ("help", "Sets the loudness target and true-peak ceiling from a platform or broadcast specification.");
    addAndMakeVisible (targetBox);

    targetSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    targetSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 76, 20);
    targetSlider.setColour (juce::Slider::textBoxOutlineColourId, line);
    targetSlider.setColour (juce::Slider::textBoxBackgroundColourId, well);
    targetSlider.setColour (juce::Slider::textBoxTextColourId, text);
    targetAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "tgtLufs", targetSlider);
    targetSlider.getProperties().set ("help", om::parameterHelp ("tgtLufs"));
    addAndMakeVisible (targetSlider);

    learnButton.getProperties().set ("primary", true);
    learnButton.getProperties().set ("fontSize", 14.0);
    learnButton.getProperties().set ("help", "Learn: play the song for ~20 s. Sets compressor thresholds for the preset's goal and the limiter gain for the target loudness.");
    learnButton.onClick = [this]
    {
        if (proc.getLearnState() == OpenMasterProcessor::LearnState::listening)
            proc.cancelLearn();
        else
            proc.startLearn();
        refresh();
    };
    addAndMakeVisible (learnButton);
}

void LoudnessPanel::resized()
{
    auto r = getLocalBounds().reduced (16, 12);
    headArea = r.removeFromTop (78);
    barArea = r.removeFromTop (54);
    r.removeFromTop (6);
    statArea = r.removeFromTop (100);
    r.removeFromTop (12);

    deliveryArea = r.removeFromTop (94);
    auto d = deliveryArea;
    d.removeFromTop (18);
    targetBox.setBounds (d.removeFromTop (28));
    d.removeFromTop (6);
    auto row = d.removeFromTop (28);
    learnButton.setBounds (row.removeFromRight (96));
    row.removeFromRight (8);
    targetSlider.setBounds (row);
    learnInfoArea = d;

    r.removeFromTop (8);
    platformArea = r.removeFromTop (114);
    r.removeFromTop (8);
    versionArea = r.removeFromBottom (86);
    checkArea = r;
}

void LoudnessPanel::refresh()
{
    const bool listening = proc.getLearnState() == OpenMasterProcessor::LearnState::listening;
    learnButton.setButtonText (listening ? "STOP" : "LEARN");
    learnButton.setToggleState (listening, juce::dontSendNotification);

    // reflect the current target/ceiling in the combo box if it matches one of the presets
    const float tgt = proc.getParameterValue ("tgtLufs"), ceil = proc.getParameterValue ("limCeiling");
    int match = 0;
    const auto& targets = om::deliveryTargets();
    for (int i = 0; i < (int) targets.size(); ++i)
        if (std::abs (targets[(size_t) i].lufs - tgt) < 0.05f && std::abs (targets[(size_t) i].ceiling - ceil) < 0.05f)
        {
            match = i + 1;
            break;
        }
    if (targetBox.getSelectedId() != match)
    {
        if (match > 0)
            targetBox.setSelectedId (match, juce::dontSendNotification);
        else
            targetBox.setText ("Custom: " + juce::String (tgt, 1) + " LUFS / " + juce::String (ceil, 1) + " dBTP", juce::dontSendNotification);
    }
    repaint();
}

void LoudnessPanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (line);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    const auto& m = proc.meters;
    const float integrated = m.integrated.load();
    const float target = proc.getParameterValue ("tgtLufs");
    const float ceiling = proc.getParameterValue ("limCeiling");
    const float tp = m.truePeak.load();
    const bool valid = integrated > -99.0f;

    // ---- headline
    {
        auto r = headArea;
        drawCaps (g, "Integrated loudness", r.removeFromTop (16), juce::Justification::centredLeft);
        auto big = r.removeFromTop (40);
        g.setColour (text);
        g.setFont (font (36.0f, Weight::bold));
        const auto value = valid ? juce::String (integrated, 1) : dash;
        g.drawText (value, big, juce::Justification::centredLeft);
        const int vw = (int) std::ceil (juce::GlyphArrangement::getStringWidth (font (36.0f, Weight::bold), value));
        g.setColour (dim);
        g.setFont (font (14.0f, Weight::semibold));
        g.drawText ("LUFS", big.withTrimmedLeft (vw + 6).withTrimmedTop (12), juce::Justification::centredLeft);

        if (valid)
        {
            const float diff = integrated - target;
            const auto colour = std::abs (diff) <= 1.0f ? good : (std::abs (diff) <= 2.0f ? warn : bad);
            auto pill = big.removeFromRight (104).withSizeKeepingCentre (104, 24).toFloat();
            g.setColour (colour.withAlpha (0.15f));
            g.fillRoundedRectangle (pill, 12.0f);
            g.setColour (colour);
            g.setFont (font (12.0f, Weight::bold));
            g.drawText (signedDb (diff) + " LU", pill, juce::Justification::centred);
        }

        g.setColour (dim);
        g.setFont (font (12.0f));
        g.drawText ("Target " + juce::String (target, 1) + " LUFS" + dot + "Ceiling " + juce::String (ceiling, 1) + " dBTP",
                    r, juce::Justification::centredLeft);
    }

    // ---- momentary / short-term bars
    {
        auto r = barArea;
        auto drawBar = [&] (const juce::String& name, float lufs)
        {
            auto row = r.removeFromTop (25);
            drawCaps (g, name, row.removeFromLeft (28), juce::Justification::centredLeft, 10.0f);
            auto valueArea = row.removeFromRight (52);
            g.setColour (text);
            g.setFont (font (12.0f, Weight::semibold));
            g.drawText (fmtOrDash (lufs, 1), valueArea, juce::Justification::centredRight);

            const auto bar = row.reduced (4, 8).toFloat();
            g.setColour (well);
            g.fillRoundedRectangle (bar, 3.0f);
            const float minL = -36.0f, maxL = 0.0f;
            const float prop = juce::jlimit (0.0f, 1.0f, (lufs - minL) / (maxL - minL));
            if (prop > 0.0f)
            {
                g.setGradientFill (juce::ColourGradient (accentDeep, bar.getX(), 0.0f, accent, bar.getRight(), 0.0f, false));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * prop), 3.0f);
            }
            const float tx = bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (target - minL) / (maxL - minL));
            g.setColour (orange);
            g.fillRect (tx - 1.0f, bar.getY() - 4.0f, 2.0f, bar.getHeight() + 8.0f);
        };
        drawBar ("M", m.momentary.load());
        drawBar ("S", m.shortTerm.load());
    }

    // ---- stat tiles
    {
        const float lra = m.lra.load();
        grDisplay = m.limiterGr.load() < grDisplay ? m.limiterGr.load() : grDisplay * 0.85f + m.limiterGr.load() * 0.15f;
        struct Tile { const char* label; juce::String value; juce::Colour colour; };
        const float corr = m.correlation.load();
        const Tile tiles[] = {
            { "True peak",   valid ? juce::String (tp, 1) + " dBTP" : dash, ! valid ? text : (tp > ceiling + 0.1f ? bad : text) },
            { "PLR",         valid ? juce::String (m.plr.load(), 1) + " dB" : dash, text },
            { "LRA",         lra > 0.0f ? juce::String (lra, 1) + " LU" : dash, text },
            { "Width",       juce::String (juce::roundToInt (m.width.load())) + "%", text },
            { "Correlation", juce::String (corr, 2), corr < 0.0f ? bad : text },
            { "Limiter",     (grDisplay > -0.05f ? juce::String ("0.0") : juce::String (grDisplay, 1)) + " dB", grDisplay < -6.0f ? warn : orange },
        };
        const int cols = 3, gap = 6;
        const int tw = (statArea.getWidth() - gap * (cols - 1)) / cols;
        const int th = (statArea.getHeight() - gap) / 2;
        for (int i = 0; i < 6; ++i)
        {
            juce::Rectangle<int> t (statArea.getX() + (i % cols) * (tw + gap), statArea.getY() + (i / cols) * (th + gap), tw, th);
            g.setColour (panelHi);
            g.fillRoundedRectangle (t.toFloat(), 6.0f);
            auto in = t.reduced (9, 6);
            drawCaps (g, tiles[i].label, in.removeFromTop (13), juce::Justification::centredLeft, 9.5f);
            g.setColour (tiles[i].colour);
            g.setFont (font (15.0f, Weight::bold));
            g.drawText (tiles[i].value, in, juce::Justification::centredLeft);
        }
    }

    // ---- delivery & learn
    drawCaps (g, "Delivery target", deliveryArea.withHeight (16), juce::Justification::centredLeft);
    {
        auto r = learnInfoArea.withTrimmedTop (4);
        const float progress = proc.getLearnProgress();
        if (proc.getLearnState() == OpenMasterProcessor::LearnState::listening)
        {
            auto bar = r.removeFromTop (4).toFloat();
            g.setColour (well);
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (accent);
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * progress)), 2.0f);
        }
        g.setColour (proc.getLearnState() == OpenMasterProcessor::LearnState::done ? good : dim);
        g.setFont (font (11.5f));
        g.drawFittedText (proc.getLearnMessage(), r, juce::Justification::centredLeft, 1);
    }

    // ---- platform playback preview
    {
        auto r = platformArea;
        drawCaps (g, "Streaming playback (approx.)", r.removeFromTop (18), juce::Justification::centredLeft);
        for (const auto& p : om::platforms())
        {
            auto row = r.removeFromTop (16);
            g.setColour (dim);
            g.setFont (font (12.0f));
            g.drawText (p.name, row.removeFromLeft (92), juce::Justification::centredLeft);

            juce::String label = dash;
            float gainDb = 0.0f;
            if (valid)
            {
                gainDb = p.reference - integrated;
                if (gainDb > 0.0f)
                    gainDb = p.boostsQuiet ? juce::jmax (0.0f, juce::jmin (gainDb, -1.0f - tp)) : 0.0f;
                label = signedDb (gainDb) + " dB";
            }
            auto valueArea = row.removeFromRight (64);
            g.setColour (text);
            g.setFont (font (12.0f, Weight::semibold));
            g.drawText (label, valueArea, juce::Justification::centredRight);

            const auto bar = row.reduced (6, 7).toFloat();
            g.setColour (well);
            g.fillRoundedRectangle (bar, 2.0f);
            const float centre = bar.getX() + bar.getWidth() * 0.6f;
            const float px = juce::jlimit (bar.getX(), bar.getRight(), centre + gainDb / 12.0f * bar.getWidth() * 0.6f);
            g.setColour (gainDb < -0.05f ? orange : good);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (centre, px), bar.getY(), juce::jmax (centre, px), bar.getBottom()));
            g.setColour (faint);
            g.fillRect (centre - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
        }
    }

    // ---- versions A-F
    {
        auto r = versionArea;
        drawCaps (g, "Versions", r.removeFromTop (18), juce::Justification::centredLeft);
        const int cols = 3, gap = 5;
        const int cw = (r.getWidth() - gap * (cols - 1)) / cols;
        const int chh = (r.getHeight() - gap) / 2;
        for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
        {
            juce::Rectangle<int> cell (r.getX() + (i % cols) * (cw + gap), r.getY() + (i / cols) * (chh + gap), cw, chh);
            const bool isActive = i == proc.getActiveSlot();
            const bool used = proc.isSlotUsed (i);
            const auto& st = proc.slotStats[(size_t) i];
            g.setColour (isActive ? accent.withAlpha (0.14f) : panelHi);
            g.fillRoundedRectangle (cell.toFloat(), 5.0f);
            if (isActive)
            {
                g.setColour (accent.withAlpha (0.7f));
                g.drawRoundedRectangle (cell.toFloat().reduced (0.5f), 5.0f, 1.0f);
            }
            auto in = cell.reduced (8, 0);
            g.setColour (isActive ? accent : (used ? text : faint));
            g.setFont (font (13.0f, Weight::bold));
            g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + i)), in.removeFromLeft (14), juce::Justification::centredLeft);
            g.setColour (used ? dim : faint);
            g.setFont (font (11.0f, Weight::semibold));
            g.drawFittedText (! used ? juce::String ("empty") : (st.valid ? juce::String (st.lufsI, 1) + " / " + juce::String (st.truePeak, 1) : dash),
                              in, juce::Justification::centredRight, 1);
        }
    }

    // ---- compliance checks
    {
        auto r = checkArea;
        drawCaps (g, "Checks", r.removeFromTop (16), juce::Justification::centredLeft);

        auto item = [&] (int state, const juce::String& s)
        {
            auto row = r.removeFromTop (17);
            drawStatusIcon (g, row.removeFromLeft (15).withSizeKeepingCentre (14, 14).toFloat(), state);
            row.removeFromLeft (7);
            g.setColour (state == 0 ? dim : text);
            g.setFont (font (11.5f));
            g.drawFittedText (s, row, juce::Justification::centredLeft, 1);
        };

        if (! valid)
        {
            g.setColour (dim);
            g.setFont (font (12.0f));
            g.drawFittedText ("Play the song to analyse it. Measurements follow ITU-R BS.1770 / EBU R128.", r.removeFromTop (34),
                              juce::Justification::topLeft, 2);
            return;
        }

        item (tp <= ceiling + 0.1f ? 0 : 2, "True peak " + juce::String (tp, 1) + " dBTP (ceiling " + juce::String (ceiling, 1) + ")");
        const float diff = std::abs (integrated - target);
        item (diff <= 1.0f ? 0 : 1, "Loudness " + juce::String (integrated, 1) + " LUFS (target " + juce::String (target, 1) + ")");
        if (integrated > -14.0f)
            item (tp <= -2.0f ? 0 : 1, "Louder than -14 LUFS: Spotify advises TP below -2 dBTP");
        item (m.correlation.load() >= 0.0f ? 0 : 2, m.correlation.load() >= 0.0f ? "Mono compatible (correlation above 0)"
                                                                                  : "Phase problem: correlation below 0");
        const float plr = m.plr.load();
        item (plr >= 8.0f ? 0 : (plr >= 6.0f ? 1 : 2), plr >= 8.0f ? "Healthy dynamics (PLR " + juce::String (plr, 1) + " dB)"
                                                                   : "Heavily limited (PLR " + juce::String (plr, 1) + " dB)");
    }
}

//==============================================================================
void OpenMasterEditor::Content::paint (juce::Graphics& g)
{
    auto& o = owner;
    g.fillAll (background);

    // top bar
    g.setGradientFill (juce::ColourGradient (bar.brighter (0.06f), 0.0f, 0.0f, bar, 0.0f, (float) o.topBar.getBottom(), false));
    g.fillRect (o.topBar);
    g.setColour (line);
    g.drawHorizontalLine (o.topBar.getBottom() - 1, 0.0f, (float) getWidth());

    auto logo = o.topBar.withTrimmedLeft (64).withWidth (200);
    g.setFont (font (20.0f, Weight::bold).withExtraKerningFactor (0.06f));
    g.setColour (text);
    g.drawText ("OPEN", logo, juce::Justification::centredLeft);
    const int w = (int) std::ceil (juce::GlyphArrangement::getStringWidth (font (20.0f, Weight::bold).withExtraKerningFactor (0.06f), "OPEN"));
    g.setColour (accent);
    g.setFont (font (20.0f, Weight::regular).withExtraKerningFactor (0.06f));
    g.drawText ("MASTER", logo.withTrimmedLeft (w + 2), juce::Justification::centredLeft);

    // section captions
    drawCaps (g, "Signal chain", o.chainArea.withY (o.chainArea.getY() - 1).withHeight (1).translated (0, -12).withHeight (12),
              juce::Justification::centredLeft, 9.5f, faint);

    // macro bar
    const auto macro = o.macroArea.toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (macro, 8.0f);
    g.setColour (line);
    g.drawRoundedRectangle (macro.reduced (0.5f), 8.0f, 1.0f);
    drawCaps (g, "Macros", o.macroArea.withTrimmedLeft (18).withHeight (26), juce::Justification::centredLeft, 10.5f, accent);
    drawCaps (g, "Gain", o.macroArea.withTrimmedLeft (o.macroArea.getWidth() - 236).withHeight (26), juce::Justification::centredLeft, 10.5f, accent);
    const int divX = o.macroArea.getRight() - 250;
    g.setColour (line);
    g.drawVerticalLine (divX, (float) o.macroArea.getY() + 12.0f, (float) o.macroArea.getBottom() - 12.0f);

    // status bar
    g.setColour (bar);
    g.fillRect (o.statusArea);
    g.setColour (line);
    g.drawHorizontalLine (o.statusArea.getY(), 0.0f, (float) getWidth());

    auto status = o.statusArea.reduced (16, 0);
    const double rate = o.proc.getSampleRate();
    const juce::String info = "Latency " + juce::String (rate > 0 ? 1000.0 * o.proc.getLatencySamples() / rate : 0.0, 1) + " ms"
                            + dot + juce::String (rate > 0 ? rate / 1000.0 : 48.0, 1) + " kHz" + dot + "OpenMaster " + juce::String (OM_VERSION_STRING);
    g.setColour (faint);
    g.setFont (font (11.5f, Weight::semibold));
    g.drawText (info, status.removeFromRight (300), juce::Justification::centredRight);
    g.setColour (dim);
    g.setFont (font (12.0f));
    g.drawFittedText (o.statusText, status, juce::Justification::centredLeft, 1);
}

void OpenMasterEditor::Content::resized()
{
    owner.layoutContent();
}

//==============================================================================
OpenMasterEditor::OpenMasterEditor (OpenMasterProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      analyser (p), chain (p), modulePanel (p), loudness (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (content);

    // top-bar icon buttons
    auto* menuIcon = new IconButton (IconButton::Icon::menu);
    auto* prevIcon = new IconButton (IconButton::Icon::prev);
    auto* nextIcon = new IconButton (IconButton::Icon::next);
    menuIcon->setComponentID ("menu");
    prevIcon->setComponentID ("prev");
    nextIcon->setComponentID ("next");
    menuIcon->getProperties().set ("help", "Menu: save or load chains, reset statistics, about.");
    prevIcon->getProperties().set ("help", "Previous preset.");
    nextIcon->getProperties().set ("help", "Next preset.");
    menuIcon->onClick = [this] { showMainMenu(); };
    prevIcon->onClick = [this] { stepPreset (-1); };
    nextIcon->onClick = [this] { stepPreset (+1); };
    for (auto* b : { menuIcon, prevIcon, nextIcon })
        content.addAndMakeVisible (b);
    ownedIcons.add (menuIcon);
    ownedIcons.add (prevIcon);
    ownedIcons.add (nextIcon);

    presetName.getProperties().set ("dropdown", true);
    presetName.getProperties().set ("fontSize", 14.0);
    presetName.getProperties().set ("help", "Preset browser: genre and delivery presets tuned to mastering norms. Use Learn afterwards to fit your mix.");
    presetName.onClick = [this] { showPresetMenu(); };
    content.addAndMakeVisible (presetName);

    for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
    {
        auto& b = versionButtons[(size_t) i];
        b.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + i)));
        b.getProperties().set ("fontSize", 13.0);
        b.onClick = [this, i] { proc.switchToSlot (i); refresh(); };
        b.getProperties().set ("version", i);
        content.addAndMakeVisible (b);
    }

    levelMatchAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "lvlMatch", levelMatch);
    levelMatch.getProperties().set ("help", om::parameterHelp ("lvlMatch"));
    content.addAndMakeVisible (levelMatch);

    content.addAndMakeVisible (analyser);
    content.addAndMakeVisible (chain);
    content.addAndMakeVisible (modulePanel);
    content.addAndMakeVisible (loudness);
    chain.onSelect = [this] (int m) { selectModule (m); };

    for (auto* id : { "mTone", "mPunch", "mGlue", "mWidth" })
    {
        macroKnobs.push_back (std::make_unique<Knob> (proc, id, Knob::Size::large));
        content.addAndMakeVisible (*macroKnobs.back());
    }
    for (auto* id : { "inGain", "outGain" })
    {
        macroKnobs.push_back (std::make_unique<Knob> (proc, id, Knob::Size::large));
        content.addAndMakeVisible (*macroKnobs.back());
    }

    content.addMouseListener (this, true);

    selectModule (om::ModEQ);
    statusText = "Hover over any control for help. Pick a preset, press Learn, then fine-tune by ear.";

    constrainer.setFixedAspectRatio ((double) baseWidth / (double) baseHeight);
    constrainer.setSizeLimits (960, 600, 1920, 1200);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (1152, 720);

    refresh();
    startTimerHz (30);
}

OpenMasterEditor::~OpenMasterEditor()
{
    stopTimer();
    content.removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void OpenMasterEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
}

void OpenMasterEditor::resized()
{
    const float scale = (float) getWidth() / (float) baseWidth;
    content.setBounds (0, 0, baseWidth, baseHeight);
    content.setTransform (juce::AffineTransform::scale (scale));
}

void OpenMasterEditor::layoutContent()
{
    auto r = content.getLocalBounds();
    topBar = r.removeFromTop (56);
    statusArea = r.removeFromBottom (28);
    r = r.reduced (14, 12);

    rightArea = r.removeFromRight (336);
    r.removeFromRight (12);
    analyserArea = r.removeFromTop (262);
    r.removeFromTop (24);
    chainArea = r.removeFromTop (72);
    r.removeFromTop (12);
    macroArea = r.removeFromBottom (136);
    r.removeFromBottom (12);
    moduleArea = r;

    analyser.setBounds (analyserArea);
    chain.setBounds (chainArea);
    modulePanel.setBounds (moduleArea);
    loudness.setBounds (rightArea);

    // top bar
    auto bar = topBar.reduced (14, 11);
    if (auto* c = content.findChildWithID ("menu"))
        c->setBounds (bar.removeFromLeft (34));

    auto right = bar.removeFromRight (420);
    levelMatch.setBounds (right.removeFromRight (140));
    right.removeFromRight (12);
    for (int i = OpenMasterProcessor::numSlots - 1; i >= 0; --i)
    {
        versionButtons[(size_t) i].setBounds (right.removeFromRight (34));
        right.removeFromRight (4);
    }

    auto centre = juce::Rectangle<int> (0, bar.getY(), 440, bar.getHeight()).withCentre ({ content.getWidth() / 2 - 40, bar.getCentreY() });
    if (auto* c = content.findChildWithID ("prev"))
        c->setBounds (centre.removeFromLeft (34));
    if (auto* c = content.findChildWithID ("next"))
        c->setBounds (centre.removeFromRight (34));
    centre.reduce (6, 0);
    presetName.setBounds (centre);

    // macro bar knobs: 4 macros left, input/output right
    auto m = macroArea.reduced (18, 6);
    m.removeFromTop (16);
    auto gains = m.removeFromRight (232);
    m.removeFromRight (30);
    const int mw = juce::jmin (130, m.getWidth() / 4);
    int x = m.getX() + 70;
    for (int i = 0; i < 4; ++i)
    {
        macroKnobs[(size_t) i]->setBounds (x, m.getY(), mw, m.getHeight());
        x += mw + 6;
    }
    macroKnobs[4]->setBounds (gains.removeFromLeft (116).withTrimmedLeft (4));
    macroKnobs[5]->setBounds (gains.removeFromLeft (116));
}

void OpenMasterEditor::selectModule (int module)
{
    chain.selected = module;
    modulePanel.showModule (module);
    chain.repaint();
}

juce::String OpenMasterEditor::presetTitle() const
{
    const int idx = proc.getCurrentPreset();
    const auto& list = om::presets();
    if (! juce::isPositiveAndBelow (idx, (int) list.size()))
        return "Custom chain";
    return juce::String (list[(size_t) idx].category) + dot + list[(size_t) idx].name;
}

void OpenMasterEditor::showPresetMenu()
{
    juce::PopupMenu menu;
    const auto& list = om::presets();
    for (const auto& category : om::presetCategories())
    {
        juce::PopupMenu sub;
        for (int i = 0; i < (int) list.size(); ++i)
            if (category == list[(size_t) i].category)
                sub.addItem (i + 1, list[(size_t) i].name, true, i == proc.getCurrentPreset());
        menu.addSubMenu (category, sub);
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetName).withMinimumWidth (presetName.getWidth()),
                        [this] (int result)
    {
        if (result > 0)
        {
            proc.applyPreset (result - 1);
            refresh();
        }
    });
}

void OpenMasterEditor::stepPreset (int delta)
{
    const int count = (int) om::presets().size();
    const int current = proc.getCurrentPreset();
    const int next = current < 0 ? (delta > 0 ? 0 : count - 1) : (current + delta + count) % count;
    proc.applyPreset (next);
    refresh();
}

void OpenMasterEditor::showMainMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("OpenMaster");
    menu.addItem (1, "Save chain...");
    menu.addItem (2, "Load chain...");
    menu.addSeparator();
    menu.addItem (3, "Reset loudness statistics");
    menu.addItem (4, "Clear other versions");
    menu.addSeparator();
    menu.addItem (5, "About OpenMaster");

    juce::Component* target = content.findChildWithID ("menu");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [this] (int result)
    {
        switch (result)
        {
            case 1: saveChain(); break;
            case 2: loadChain(); break;
            case 3:
                proc.slotStats[(size_t) proc.getActiveSlot()] = {};
                proc.requestStatsReset();
                break;
            case 4:
                for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
                    proc.clearSlot (i);
                break;
            case 5:
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "OpenMaster " OM_VERSION_STRING,
                    "Mastering chain with ITU-R BS.1770 / EBU R128 metering, a true-peak limiter and delivery targets for "
                    "streaming, CD, vinyl and broadcast.");
                break;
            default: break;
        }
    });
}

void OpenMasterEditor::saveChain()
{
    chooser = std::make_unique<juce::FileChooser> ("Save chain",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("My chain.omchain"), "*.omchain");

    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;
        file = file.withFileExtension ("omchain");
        if (auto xml = proc.captureChain().createXml())
            xml->writeTo (file);
    });
}

void OpenMasterEditor::loadChain()
{
    chooser = std::make_unique<juce::FileChooser> ("Load chain",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.omchain");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (! file.existsAsFile())
            return;
        if (auto xml = juce::XmlDocument::parse (file))
        {
            proc.applyChain (juce::ValueTree::fromXml (*xml));
            proc.requestStatsReset();
            refresh();
        }
    });
}

//==============================================================================
void OpenMasterEditor::updateStatus (juce::Component* hovered)
{
    hoveredComponent = hovered;
    juce::String s;

    for (auto* c = hovered; c != nullptr && c != &content; c = c->getParentComponent())
    {
        if (auto* k = dynamic_cast<Knob*> (c))         { s = k->getStatusText(); break; }
        if (auto* a = dynamic_cast<AnalyserView*> (c)) { s = a->getStatusText(); break; }
        if (auto* ch = dynamic_cast<ChainStrip*> (c))  { s = ch->getStatusText(); break; }
        if (c->getProperties().contains ("version"))
        {
            const int i = c->getProperties()["version"];
            const auto& st = proc.slotStats[(size_t) i];
            s = "Version " + juce::String::charToString ((juce::juce_wchar) ('A' + i)) + dot;
            if (! proc.isSlotUsed (i))
                s << "empty: click to copy the current chain here and compare.";
            else if (st.valid)
                s << juce::String (st.lufsI, 1) << " LUFS, TP " << juce::String (st.truePeak, 1) << " dBTP, PLR "
                  << juce::String (st.plr, 1) << " dB, LRA " << juce::String (st.lra, 1) << " LU";
            else
                s << "no measurement yet.";
            break;
        }
        if (c->getProperties().contains ("help"))      { s = c->getProperties()["help"].toString(); break; }
    }

    if (s.isEmpty())
        s = "Hover over any control for help. Pick a preset, press Learn, then fine-tune by ear.";

    if (s != statusText)
    {
        statusText = s;
        content.repaint (statusArea);
    }
}

void OpenMasterEditor::mouseMove (const juce::MouseEvent& e) { updateStatus (e.eventComponent); }
void OpenMasterEditor::mouseDrag (const juce::MouseEvent& e) { updateStatus (e.eventComponent); }
void OpenMasterEditor::mouseExit (const juce::MouseEvent&)   { }

void OpenMasterEditor::refresh()
{
    const int active = proc.getActiveSlot();
    auto& st = proc.slotStats[(size_t) active];
    const float integrated = proc.meters.integrated.load();
    st.valid = integrated > -99.0f;
    if (st.valid)
    {
        st.lufsI = integrated;
        st.plr = proc.meters.plr.load();
        st.lra = proc.meters.lra.load();
        st.width = proc.meters.width.load();
        st.truePeak = proc.meters.truePeak.load();
    }

    for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
    {
        auto& b = versionButtons[(size_t) i];
        b.setToggleState (i == active, juce::dontSendNotification);
        b.getProperties().set ("used", proc.isSlotUsed (i));
    }

    const auto title = presetTitle();
    if (presetName.getButtonText() != title)
        presetName.setButtonText (title);

    analyser.update();
    chain.repaint();
    modulePanel.repaint();
    loudness.refresh();
    for (auto& b : versionButtons)
        b.repaint();

    if (hoveredComponent != nullptr)
        updateStatus (hoveredComponent.getComponent());
    content.repaint (statusArea);
}
