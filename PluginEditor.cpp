#include "PluginEditor.h"
#include "BinaryData.h"
#include <complex>
#include <iterator>
#include <map>

using namespace omui;

/** Shared, lazily built resources of the skin: embedded typefaces, a font cache and
    pre-rendered dial bodies. Held by the look-and-feel for as long as the editor exists. */
struct omui::TypefaceCache
{
    TypefaceCache()
    {
        regular  = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_otf,  BinaryData::InterRegular_otfSize);
        semibold = juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_otf, BinaryData::InterSemiBold_otfSize);
        bold     = juce::Typeface::createSystemTypefaceFor (BinaryData::InterBold_otf,     BinaryData::InterBold_otfSize);
    }
    juce::Typeface::Ptr regular, semibold, bold;

    /** Every size/weight/kerning combination is built once and then copied. */
    juce::Font get (float height, omui::Weight weight, float kerning)
    {
        const auto key = juce::String (juce::roundToInt (height * 100.0f)) + "/" + juce::String ((int) weight)
                       + "/" + juce::String (juce::roundToInt (kerning * 1000.0f));
        if (auto it = cache.find (key); it != cache.end())
            return it->second;

        auto tf = weight == omui::Weight::bold ? bold : (weight == omui::Weight::semibold ? semibold : regular);
        auto f = juce::Font (juce::FontOptions (tf).withHeight (height));
        if (std::abs (kerning) > 1.0e-6f)
            f = f.withExtraKerningFactor (kerning);
        return cache.emplace (key, f).first->second;
    }

    std::map<juce::String, juce::Font> cache;
    std::map<int, juce::Image> dials;
};

#define U8(literal) juce::String (juce::CharPointer_UTF8 (literal))

#ifndef OM_VERSION_STRING
 #define OM_VERSION_STRING "0.3.0"
#endif

//==============================================================================
// Skin: materials from the OPENMASTER 3D design spec (lacquer, smoked glass, keys, titanium dials, readouts)
namespace skin
{
    using juce::Colour;
    namespace Colours = juce::Colours;

    juce::ColourGradient css (juce::Rectangle<float> r, float deg, std::initializer_list<std::pair<float, Colour>> stops)
    {
        const float a = juce::degreesToRadians (deg);
        const juce::Point<float> dir (std::sin (a), -std::cos (a));
        const float len = std::abs (r.getWidth() * std::sin (a)) + std::abs (r.getHeight() * std::cos (a));
        const auto c = r.getCentre();
        juce::ColourGradient grad (stops.begin()->second, c - dir * (len * 0.5f),
                                   (stops.end() - 1)->second, c + dir * (len * 0.5f), false);
        for (const auto& [pos, col] : stops)
            if (pos > 0.0f && pos < 1.0f)
                grad.addColour ((double) pos, col);
        return grad;
    }

    juce::Path rounded (juce::Rectangle<float> r, float radius)
    {
        juce::Path p;
        p.addRoundedRectangle (r, radius);
        return p;
    }

    /** CSS-style inset highlight on the top edge and inset shadow on the bottom edge. */
    void bevel (juce::Graphics& g, juce::Rectangle<float> r, float radius, float topAlpha, float bottomAlpha)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (rounded (r, radius));
        const auto outline = rounded (r.reduced (0.5f), radius);
        g.setGradientFill (juce::ColourGradient (Colours::white.withAlpha (topAlpha), 0.0f, r.getY(),
                                                 Colours::white.withAlpha (0.0f), 0.0f, r.getY() + 4.0f, false));
        g.strokePath (outline, juce::PathStrokeType (2.0f));
        g.setGradientFill (juce::ColourGradient (Colours::black.withAlpha (0.0f), 0.0f, r.getBottom() - 5.0f,
                                                 Colours::black.withAlpha (bottomAlpha), 0.0f, r.getBottom(), false));
        g.strokePath (outline, juce::PathStrokeType (3.0f));
    }

    void cheapShadow (juce::Graphics& g, juce::Rectangle<float> r, float radius, float offsetY, float alpha)
    {
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (Colours::black.withAlpha (alpha * 0.3f));
            g.fillRoundedRectangle (r.translated (0.0f, offsetY).expanded ((float) i), radius + (float) i);
        }
    }

    /** Piano-black lacquer panel with a titanium chamfer (expensive: used for the cached background). */
    void lacquer (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool shadow = true)
    {
        const auto path = rounded (r, radius);
        if (shadow)
            juce::DropShadow (Colour (0xbb000000), 8, { 0, 5 }).drawForPath (g, path);

        g.setGradientFill (css (r, 155.0f, { { 0.0f, Colour (0xff33393d) }, { 0.54f, Colour (0xff101417) }, { 1.0f, Colour (0xff080a0c) } }));
        g.fillPath (path);

        {
            // soft studio highlight: radial ellipse at 24% / -15%
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (path);
            const juce::Point<float> c (r.getX() + r.getWidth() * 0.24f, r.getY() - r.getHeight() * 0.15f);
            const float rx = r.getWidth() * 0.606f, ry = r.getHeight() * 0.606f;
            juce::ColourGradient rad (Colour (0xff5a6167).withAlpha (0.85f), c.x, c.y, Colour (0xff5a6167).withAlpha (0.0f), c.x + rx, c.y, true);
            juce::FillType fill (rad);
            fill.transform = juce::AffineTransform::scale (1.0f, ry / rx, c.x, c.y);
            g.setFillType (fill);
            g.fillRect (r);
        }

        bevel (g, r, radius, 0.44f, 1.0f);
        g.setGradientFill (juce::ColourGradient (Colour (0xff929ca1), 0.0f, r.getY(), Colour (0xff3a4145), 0.0f, r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    /** Smoked optical glass well, drawn below the analyser content. */
    void glassBase (juce::Graphics& g, juce::Rectangle<float> r, float radius)
    {
        const auto outer = rounded (r.expanded (3.0f), radius + 3.0f);
        juce::DropShadow (Colour (0xff000000), 8, { 0, 4 }).drawForPath (g, outer);
        g.setColour (Colour (0xff07090a));
        g.fillPath (outer);

        const auto path = rounded (r, radius);
        g.setGradientFill (css (r, 180.0f, { { 0.0f, Colour (0xff07181f) }, { 0.6f, Colour (0xff01090e) }, { 1.0f, Colour (0xff081c21) } }));
        g.fillPath (path);

        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (path);
        for (int i = 0; i < 6; ++i)
        {
            g.setColour (Colours::black.withAlpha (0.16f - 0.025f * (float) i));
            g.drawRoundedRectangle (r.reduced (1.5f + 2.6f * (float) i), juce::jmax (2.0f, radius - 2.6f * (float) i), 2.8f);
        }
    }

    /** Diagonal reflection and polished edge, drawn above the analyser content. */
    void glassOverlay (juce::Graphics& g, juce::Rectangle<float> r, float radius)
    {
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (rounded (r, radius));
            g.setGradientFill (css (r, 142.0f, { { 0.0f, Colour (0x66e7f5ff) }, { 0.13f, Colour (0x24bcddf5) },
                                                 { 0.133f, Colour (0x00bcddf5) }, { 1.0f, Colour (0x00bcddf5) } }));
            g.fillRect (r);
        }
        bevel (g, r, radius, 0.65f, 0.5f);
        g.setColour (Colour (0xff758990));
        g.drawRoundedRectangle (r.reduced (1.0f), radius, 2.0f);
    }

    /** Tactile key. */
    void key (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool selected, bool hover = false, bool down = false)
    {
        cheapShadow (g, r, radius, 3.5f, 0.8f);
        g.setGradientFill (css (r, 155.0f, { { 0.0f, Colour (0xff464a4d) }, { 0.47f, Colour (0xff16191c) }, { 1.0f, Colour (0xff080a0c) } }));
        g.fillRoundedRectangle (r, radius);
        if (hover || down)
        {
            g.setColour (Colours::white.withAlpha (down ? 0.02f : 0.05f));
            g.fillRoundedRectangle (r, radius);
        }
        bevel (g, r, radius, down ? 0.2f : 0.53f, 0.6f);

        if (selected)
        {
            {
                juce::Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (rounded (r, radius));
                for (int i = 0; i < 4; ++i)
                {
                    g.setColour (cyan.withAlpha (0.22f - 0.05f * (float) i));
                    g.drawRoundedRectangle (r.reduced (1.5f + 2.0f * (float) i), juce::jmax (1.0f, radius - 2.0f * (float) i), 2.5f);
                }
            }
            g.setColour (cyan.withAlpha (0.25f));
            g.drawRoundedRectangle (r.expanded (1.5f), radius + 1.5f, 2.0f);
            g.setColour (cyan);
            g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.2f);
        }
        else
        {
            g.setColour (Colour (0xff92999e).withAlpha (hover ? 0.95f : 0.7f));
            g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
        }
    }

    void readout (juce::Graphics& g, juce::Rectangle<float> r, float radius = 6.0f)
    {
        g.setColour (Colour (0xff080e10));
        g.fillRoundedRectangle (r, radius);
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (rounded (r, radius));
        g.setGradientFill (juce::ColourGradient (Colours::black.withAlpha (0.8f), 0.0f, r.getY(), Colours::black.withAlpha (0.0f), 0.0f, r.getY() + 5.0f, false));
        g.fillRect (r.withHeight (5.0f));
        g.setColour (Colour (0xff1c272b));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
        g.setColour (Colours::white.withAlpha (0.05f));
        g.drawHorizontalLine ((int) r.getBottom() - 1, r.getX() + radius, r.getRight() - radius);
    }

    void track (juce::Graphics& g, juce::Rectangle<float> r, float fillProportion, float targetProportion = -1.0f)
    {
        g.setColour (Colour (0xff020406));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        if (fillProportion > 0.0f)
        {
            const auto f = r.withWidth (r.getWidth() * juce::jlimit (0.0f, 1.0f, fillProportion));
            juce::ColourGradient grad (Colour (0xff60f8ff), 0.0f, r.getY(), Colour (0xff009eb9), 0.0f, r.getBottom(), false);
            grad.addColour (0.5, Colour (0xff00dff5));
            g.setColour (cyan.withAlpha (0.25f));
            g.fillRoundedRectangle (f.expanded (0.0f, 2.0f), r.getHeight() * 0.5f + 2.0f);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (f, r.getHeight() * 0.5f);
        }
        if (targetProportion >= 0.0f)
        {
            const float x = r.getX() + r.getWidth() * juce::jlimit (0.0f, 1.0f, targetProportion);
            g.setColour (amber);
            g.fillRoundedRectangle (x - 1.25f, r.getY() - 4.0f, 2.5f, r.getHeight() + 8.0f, 1.0f);
        }
    }

    void led (juce::Graphics& g, juce::Point<float> c, float radius, bool on)
    {
        if (on)
        {
            g.setColour (cyan.withAlpha (0.18f));
            g.fillEllipse (c.x - radius * 2.6f, c.y - radius * 2.6f, radius * 5.2f, radius * 5.2f);
            g.setColour (cyan.withAlpha (0.35f));
            g.fillEllipse (c.x - radius * 1.7f, c.y - radius * 1.7f, radius * 3.4f, radius * 3.4f);
        }
        g.setColour (Colours::black.withAlpha (0.6f));
        g.fillEllipse (c.x - radius - 1.0f, c.y - radius - 0.5f, radius * 2.0f + 2.0f, radius * 2.0f + 2.0f);
        g.setColour (on ? cyan : Colour (0xff565c60));
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (Colours::white.withAlpha (on ? 0.7f : 0.25f));
        g.fillEllipse (c.x - radius * 0.55f, c.y - radius * 0.65f, radius * 0.7f, radius * 0.6f);
    }

    /** Radially brushed titanium dial with knurled edge and polished rim, rendered once per size. */
    juce::Image dialBody (omui::TypefaceCache& cache, float radius, float& padOut)
    {
        constexpr float pad = 16.0f, scale = 3.0f;
        padOut = pad;
        const int keyValue = juce::roundToInt (radius * 10.0f);
        if (auto it = cache.dials.find (keyValue); it != cache.dials.end())
            return it->second;

        const int size = (int) std::ceil ((radius + pad) * 2.0f * scale);
        juce::Image img (juce::Image::ARGB, size, size, true);
        {
            juce::Graphics g (img);
            g.addTransform (juce::AffineTransform::scale (scale));
            const juce::Point<float> c (radius + pad, radius + pad);
            auto circle = [c] (float r) { return juce::Rectangle<float> (c.x - r, c.y - r, r * 2.0f, r * 2.0f); };
            auto ring = [&] (float outer, float inner)
            {
                juce::Path p;
                p.addEllipse (circle (outer));
                p.addEllipse (circle (inner));
                p.setUsingNonZeroWinding (false);
                return p;
            };

            juce::Path disc;
            disc.addEllipse (circle (radius));
            juce::DropShadow (Colour (0xdd000000), 9, { 3, 7 }).drawForPath (g, disc);

            // knurled edge (repeating 1-degree teeth)
            g.setColour (Colour (0xff18191a));
            g.fillEllipse (circle (radius));
            juce::Path teeth;
            const float inner = (radius - 4.0f) / radius;
            for (int i = 0; i < 180; ++i)
            {
                const float a0 = juce::degreesToRadians ((float) i * 2.0f + 1.0f);
                teeth.addPieSegment (circle (radius), a0, a0 + juce::degreesToRadians (1.0f), inner);
            }
            g.setColour (Colour (0xff616364));
            g.fillPath (teeth);
            g.setGradientFill (css (circle (radius), 135.0f, { { 0.0f, Colours::white.withAlpha (0.22f) }, { 0.5f, Colours::transparentBlack },
                                                               { 1.0f, Colours::black.withAlpha (0.5f) } }));
            g.fillPath (ring (radius, radius - 4.0f));

            // polished rim
            g.setGradientFill (css (circle (radius - 4.0f), 135.0f, { { 0.0f, Colour (0xffffffff) }, { 0.35f, Colour (0xff55595b) },
                                                                      { 0.58f, Colour (0xffc8cbcc) }, { 0.85f, Colour (0xff161719) },
                                                                      { 1.0f, Colour (0xff161719) } }));
            g.fillPath (ring (radius - 4.0f, radius - 6.0f));

            // face: conic gradient (radially brushed look)
            const float faceR = radius - 6.0f;
            const Colour stops[] = { Colour (0xff28282a), Colour (0xff77787c), Colour (0xff202023), Colour (0xff9b9b9c), Colour (0xff242527),
                                     Colour (0xff696a6d), Colour (0xff17191b), Colour (0xff919194), Colour (0xff28282a) };
            constexpr int slices = 180;
            for (int i = 0; i < slices; ++i)
            {
                const float t = ((float) i + 0.5f) / (float) slices;
                const float pos = t * 8.0f;
                const int k = juce::jlimit (0, 7, (int) pos);
                const auto col = stops[k].interpolatedWith (stops[k + 1], pos - (float) k);
                const float a0 = juce::degreesToRadians (15.0f + 360.0f * (float) i / (float) slices);
                juce::Path wedge;
                wedge.addPieSegment (circle (faceR), a0, a0 + juce::degreesToRadians (360.0f / (float) slices + 0.4f), 0.0f);
                g.setColour (col);
                g.fillPath (wedge);
            }

            juce::Random rnd (42);
            for (int i = 0; i < 420; ++i)
            {
                const float a = rnd.nextFloat() * juce::MathConstants<float>::twoPi;
                const float r0 = faceR * rnd.nextFloat() * 0.25f;
                g.setColour ((rnd.nextBool() ? Colours::white : Colours::black).withAlpha (0.04f));
                g.drawLine (c.x + r0 * std::sin (a), c.y - r0 * std::cos (a), c.x + faceR * std::sin (a), c.y - faceR * std::cos (a), 0.45f);
            }

            g.setGradientFill (juce::ColourGradient (Colours::transparentBlack, c.x, c.y, Colours::black.withAlpha (0.3f), c.x + faceR, c.y, true));
            g.fillEllipse (circle (faceR));
            g.setGradientFill (juce::ColourGradient (Colours::white.withAlpha (0.5f), 0.0f, c.y - faceR,
                                                     Colours::white.withAlpha (0.0f), 0.0f, c.y - faceR * 0.4f, false));
            g.drawEllipse (circle (faceR - 0.5f), 1.0f);
        }

        cache.dials[keyValue] = img;
        return img;
    }
}

namespace
{
    const juce::String dash = U8 ("\xe2\x80\x94");
    const juce::String dot = U8 ("  \xc2\xb7  ");

    juce::String signedDb (float v, int decimals = 1)
    {
        const auto s = juce::String (std::abs (v) < 0.05f ? 0.0f : v, decimals);
        return v >= 0.05f ? "+" + s : s;
    }

    juce::String fmtOrDash (float v, int decimals, float invalidBelow = -99.0f)
    {
        return v <= invalidBelow ? dash : juce::String (v, decimals);
    }

    /** Icon keys for the toolbar. */
    class IconButton : public juce::Button
    {
    public:
        enum class Icon { menu, prev, next, undo, redo };
        explicit IconButton (Icon i) : juce::Button ({}), icon (i) {}

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (2.0f, 3.0f);
            skin::key (g, r, 8.0f, false, highlighted && isEnabled(), down);

            g.setColour (! isEnabled() ? omui::faint : (highlighted ? omui::text : omui::secondary));
            const auto c = r.getCentre();
            juce::Path p;
            if (icon == Icon::menu)
            {
                for (int k = -1; k <= 1; ++k)
                    p.addRoundedRectangle (c.x - 9.0f, c.y + (float) k * 6.0f - 1.25f, 18.0f, 2.5f, 1.25f);
                g.fillPath (p);
                return;
            }
            if (icon == Icon::undo || icon == Icon::redo)
            {
                // curved arrow, mirrored for redo
                p.startNewSubPath (c.x - 7.0f, c.y - 2.5f);
                p.lineTo (c.x + 2.5f, c.y - 2.5f);
                p.addArc (c.x - 2.5f, c.y - 2.5f, 10.0f, 9.0f, 0.0f, juce::MathConstants<float>::pi);
                p.lineTo (c.x - 3.0f, c.y + 6.5f);
                p.startNewSubPath (c.x - 3.0f, c.y - 6.5f);
                p.lineTo (c.x - 7.0f, c.y - 2.5f);
                p.lineTo (c.x - 3.0f, c.y + 1.5f);
                if (icon == Icon::redo)
                    p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, c.x, c.y));
                g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }
            const float s = icon == Icon::prev ? -1.0f : 1.0f;
            p.startNewSubPath (c.x - 3.0f * s, c.y - 6.5f);
            p.lineTo (c.x + 3.0f * s, c.y);
            p.lineTo (c.x - 3.0f * s, c.y + 6.5f);
            g.strokePath (p, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
    juce::SharedResourcePointer<omui::TypefaceCache> faces;
    return faces->get (height, weight, 0.0f);
}

static juce::Font kernedFont (float height, omui::Weight weight, float kerning)
{
    juce::SharedResourcePointer<omui::TypefaceCache> faces;
    return faces->get (height, weight, kerning);
}

void omui::drawCaps (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, juce::Justification j,
                     float height, juce::Colour colour, Weight weight)
{
    g.setColour (colour);
    g.setFont (kernedFont (height, weight, 0.1f));
    g.drawText (s.toUpperCase(), r, j, false);
}

//==============================================================================
OMLookAndFeel::OMLookAndFeel()
{
    setDefaultSansSerifTypeface (typefaces->regular);

    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::textBoxTextColourId, secondary);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, cyan.withAlpha (0.35f));
    setColour (juce::TextButton::buttonColourId, panel);
    setColour (juce::TextButton::buttonOnColourId, cyan);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, cyan);
    setColour (juce::ToggleButton::textColourId, secondary);
    setColour (juce::ComboBox::backgroundColourId, panel);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, cyan);
    setColour (juce::PopupMenu::backgroundColourId, panelHi);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::headerTextColourId, cyan);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, cyan.withAlpha (0.9f));
    setColour (juce::PopupMenu::highlightedTextColourId, background);
    setColour (juce::TextEditor::backgroundColourId, well);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::highlightColourId, cyan.withAlpha (0.35f));
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, cyan);
    setColour (juce::CaretComponent::caretColourId, cyan);
    setColour (juce::TooltipWindow::backgroundColourId, panelHi);
    setColour (juce::TooltipWindow::textColourId, text);
}

void OMLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                      float sliderPos, float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 9.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const float arcR = radius + 6.5f;

    // groove
    juce::Path groove;
    groove.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff030607));
    g.strokePath (groove, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.strokePath (groove, juce::PathStrokeType (1.0f));

    // cyan value arc (bipolar parameters grow from the centre)
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float from = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;
    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (cyan.withAlpha (0.22f));
        g.strokePath (arc, juce::PathStrokeType (10.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (cyan.withAlpha (0.45f));
        g.strokePath (arc, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (cyan);
        g.strokePath (arc, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // titanium dial body (cached image)
    float pad = 0.0f;
    const auto body = skin::dialBody (*typefaces, radius, pad);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.setOpacity (1.0f); // drawImage uses the current colour's alpha
    g.drawImage (body, juce::Rectangle<float> (c.x - radius - pad, c.y - radius - pad, (radius + pad) * 2.0f, (radius + pad) * 2.0f));

    if (slider.isMouseOverOrDragging())
    {
        g.setColour (cyan.withAlpha (0.35f));
        g.drawEllipse (c.x - radius - 1.0f, c.y - radius - 1.0f, radius * 2.0f + 2.0f, radius * 2.0f + 2.0f, 1.2f);
    }

    // white inlaid pointer
    const float faceR = radius - 6.0f;
    const float r0 = faceR * 0.42f, r1 = faceR * 0.86f;
    const juce::Point<float> a (c.x + r0 * std::sin (angle), c.y - r0 * std::cos (angle));
    const juce::Point<float> b (c.x + r1 * std::sin (angle), c.y - r1 * std::cos (angle));
    juce::Path pointer;
    pointer.startNewSubPath (a);
    pointer.lineTo (b);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.strokePath (pointer, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::translation (0.8f, 1.2f));
    g.setColour (juce::Colours::white);
    g.strokePath (pointer, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void OMLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float, float,
                                      juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto area = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
    skin::readout (g, area.expanded (6.0f, 0.0f).withHeight (33.0f).withCentre (area.getCentre()), 6.0f);
    const auto r = juce::Rectangle<float> ((float) x + 2.0f, area.getCentreY() - 3.0f, (float) width - 4.0f, 6.0f);
    skin::track (g, r, (sliderPos - r.getX()) / r.getWidth());
    const float thumb = 15.0f;
    const auto t = juce::Rectangle<float> (sliderPos - thumb * 0.5f, r.getCentreY() - thumb * 0.5f, thumb, thumb);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (t.translated (0.0f, 1.5f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff4f6f8), t.getX(), t.getY(), juce::Colour (0xff7d858a), t.getRight(), t.getBottom(), false));
    g.fillEllipse (t);
    if (slider.isMouseOverOrDragging())
    {
        g.setColour (cyan);
        g.drawEllipse (t.expanded (1.5f), 1.2f);
    }
}

void OMLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();

    if (button.getProperties().getWithDefault ("keyStyle", false))
    {
        skin::key (g, bounds.reduced (1.5f), 8.0f, on, highlighted, down);
        skin::led (g, { bounds.getX() + 18.0f, bounds.getCentreY() }, 4.0f, on);
        drawCaps (g, button.getButtonText(), button.getLocalBounds().withTrimmedLeft (30).withTrimmedRight (8),
                  juce::Justification::centred, 12.0f, on ? cyan : text);
        return;
    }

    // pill switch
    const float h = juce::jmin (23.0f, bounds.getHeight());
    const float w = juce::jmin (bounds.getWidth(), h * 2.2f);
    const juce::Rectangle<float> pill (bounds.getRight() - w, bounds.getCentreY() - h * 0.5f, w, h);
    skin::readout (g, pill, h * 0.5f);
    if (on)
    {
        g.setColour (cyan.withAlpha (0.25f));
        g.fillRoundedRectangle (pill.reduced (2.0f), h * 0.5f - 2.0f);
    }
    const float d = h - 6.0f;
    const juce::Rectangle<float> knob (on ? pill.getRight() - d - 3.0f : pill.getX() + 3.0f, pill.getY() + 3.0f, d, d);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (knob.translated (0.0f, 1.5f));
    g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xffbff9ff) : juce::Colour (0xffc9ced2), knob.getX(), knob.getY(),
                                             on ? cyan : juce::Colour (0xff5d656a), knob.getRight(), knob.getBottom(), false));
    g.fillEllipse (knob);
    if (highlighted)
    {
        g.setColour (cyan.withAlpha (0.5f));
        g.drawRoundedRectangle (pill.expanded (1.0f), h * 0.5f + 1.0f, 1.0f);
    }
}

void OMLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool highlighted, bool down)
{
    const bool primary = button.getProperties().getWithDefault ("primary", false);
    skin::key (g, button.getLocalBounds().toFloat().reduced (1.5f), 8.0f, button.getToggleState() || (primary && highlighted), highlighted, down);
}

void OMLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const bool on = button.getToggleState();
    const bool used = button.getProperties().getWithDefault ("used", true);
    const bool dropdown = button.getProperties().getWithDefault ("dropdown", false);
    const bool primary = button.getProperties().getWithDefault ("primary", false);
    auto r = button.getLocalBounds();

    juce::Colour colour = on || primary ? cyan : (used ? text : faint);

    if (dropdown)
    {
        auto arrowArea = r.removeFromRight (36).toFloat();
        juce::Path p;
        const auto c = arrowArea.getCentre();
        p.addTriangle (c.x - 5.0f, c.y - 2.5f, c.x + 5.0f, c.y - 2.5f, c.x, c.y + 3.5f);
        g.setColour (cyan);
        g.fillPath (p);
        r.removeFromLeft (36);
    }

    g.setColour (colour);
    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.drawFittedText (button.getButtonText(), r.reduced (4, 0), juce::Justification::centred, 1);
}

void OMLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool down, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.5f);
    skin::key (g, r, 8.0f, false, box.isMouseOver (true), down);

    const juce::String caption = box.getProperties().getWithDefault ("caption", juce::String());
    if (caption.isNotEmpty())
        drawCaps (g, caption, juce::Rectangle<int> (16, 7, width - 60, 16), juce::Justification::centredLeft, 11.0f, secondary, Weight::bold);

    juce::Path p;
    const float cx = (float) width - 24.0f, cy = (float) height * 0.5f;
    p.addTriangle (cx - 5.0f, cy - 2.5f, cx + 5.0f, cy - 2.5f, cx, cy + 3.5f);
    g.setColour (cyan);
    g.fillPath (p);
}

void OMLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    const juce::String caption = box.getProperties().getWithDefault ("caption", juce::String());
    if (caption.isNotEmpty())
        label.setBounds (11, box.getHeight() / 2 - 4, box.getWidth() - 50, box.getHeight() / 2);
    else
        label.setBounds (8, 1, box.getWidth() - 40, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font OMLookAndFeel::getComboBoxFont (juce::ComboBox&)   { return font (15.0f, Weight::semibold); }
juce::Font OMLookAndFeel::getPopupMenuFont()                  { return font (14.5f); }
juce::Font OMLookAndFeel::getTextButtonFont (juce::TextButton& b, int)
{
    return font ((float) b.getProperties().getWithDefault ("fontSize", 14.0), Weight::semibold);
}

juce::Label* OMLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (slider);
    l->setFont (font (slider.getSliderStyle() == juce::Slider::LinearHorizontal ? 14.0f : 13.5f, Weight::semibold));
    l->setColour (juce::Label::textColourId, slider.getSliderStyle() == juce::Slider::LinearHorizontal ? text : secondary);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineWhenEditingColourId, cyan);
    l->setColour (juce::Label::backgroundWhenEditingColourId, well);
    return l;
}

void OMLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff22272b), 0.0f, 0.0f, juce::Colour (0xff0c0f11), 0.0f, (float) height, false));
    g.fillAll();
    g.setColour (juce::Colour (0xff5d666b));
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
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 110, 18);
    slider.setRotaryParameters (juce::degreesToRadians (220.0f), juce::degreesToRadians (500.0f), true);
    slider.setMouseDragSensitivity (220);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxTextColourId, secondary);
    slider.setVelocityModeParameters (0.8, 1, 0.09, true, juce::ModifierKeys::shiftModifier);
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, slider);
    slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (18);
    slider.setBounds (r);
}

void Knob::paint (juce::Graphics& g)
{
    drawCaps (g, labelText, getLocalBounds().removeFromTop (17), juce::Justification::centred,
              size == Size::large ? 13.5f : 12.5f, slider.isMouseOverOrDragging() ? cyan : text, Weight::semibold);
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
    { "High Band", "eqHighFreq", "eqHighGain" },
};

static const juce::Colour referenceColour { 0xffb99aff };

AnalyserView::~AnalyserView() { proc.monitorSoloHz = 0.0f; }

AnalyserView::AnalyserView (OpenMasterProcessor& p) : proc (p)
{
    samples.assign ((size_t) om::BandSpectrum::fftSize, 0.0f);
    power.assign ((size_t) numPoints, 0.0f);
    average.assign ((size_t) numPoints, 0.0);
    averageDb.assign ((size_t) numPoints, -120.0f);
    referenceDb.assign ((size_t) numPoints, -120.0f);
    specIn.assign ((size_t) numPoints, -120.0f);
    specOut.assign ((size_t) numPoints, -120.0f);
}

juce::Rectangle<float> AnalyserView::plotArea() const
{
    // from the design spec: glass [12, 81, 1132, 316], plot [38, 125, 1058, 237]
    return { 26.0f, 44.0f, (float) getWidth() - 74.0f, (float) getHeight() - 79.0f };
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

void AnalyserView::analyse (om::AnalyserFeed& feed, std::vector<float>& smoothed, bool addToAverage)
{
    feed.copyLatest (samples.data(), om::BandSpectrum::fftSize);
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const double total = bands.analyse (samples.data(), rate, power.data());

    for (size_t p = 0; p < smoothed.size(); ++p)
    {
        const float db = 10.0f * std::log10 (power[p] + 1.0e-20f);
        auto& s = smoothed[p];
        s = db > s ? 0.6f * db + 0.4f * s : juce::jmax (db, s - 0.9f);
    }

    // running average over about 15 seconds of music (pauses do not count)
    if (addToAverage && total > 1.0e-5)
    {
        averageCount = juce::jmin (averageCount + 1, 300);
        for (size_t p = 0; p < average.size(); ++p)
            average[p] += ((double) power[p] - average[p]) / averageCount;
    }
}

/** Puts the reference curve at the level of the master, so only the tonal balance is compared. */
void AnalyserView::compareWithReference()
{
    reference = proc.getReference();
    if (reference == nullptr || averageCount < 20)
        return;

    auto meanDifference = [this] (float from, float to)
    {
        double sum = 0.0;
        int count = 0;
        for (int p = 0; p < numPoints; ++p)
            if (const float f = om::BandSpectrum::frequency (p); f >= from && f < to)
            {
                sum += averageDb[(size_t) p] - referenceDb[(size_t) p];
                ++count;
            }
        return (float) (sum / juce::jmax (1, count));
    };

    for (size_t p = 0; p < averageDb.size(); ++p)
    {
        averageDb[p] = (float) (10.0 * std::log10 (average[p] + 1.0e-20));
        referenceDb[p] = reference->spectrumDb[p];
    }
    const float shift = meanDifference (60.0f, 12000.0f);
    for (auto& db : referenceDb)
        db += shift;

    const float edges[] = { 30.0f, 120.0f, 500.0f, 2000.0f, 6000.0f, 16000.0f };
    for (size_t b = 0; b < toneDifference.size(); ++b)
        toneDifference[b] = meanDifference (edges[b], edges[b + 1]);
}

void AnalyserView::paintReference (juce::Graphics& g)
{
    const auto a = plotArea();
    juce::String line;
    bool attention = false;

    if (proc.isReferenceLoading())
        line = "Reading the reference...";
    else if (const auto error = proc.getReferenceError(); error.isNotEmpty())
        line = error;
    else if (reference == nullptr)
        return;
    else if (averageCount < 20)
        line = "Reference: " + reference->name + ". Play your song to compare.";
    else
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (a.toNearestInt());

        // +/-3 dB around the reference
        juce::Path zone;
        for (int p = 0; p < numPoints; ++p)
        {
            const juce::Point<float> pt { freqToX (om::BandSpectrum::frequency (p)), specDbToY (referenceDb[(size_t) p] + 3.0f) };
            if (p == 0) zone.startNewSubPath (pt); else zone.lineTo (pt);
        }
        for (int p = numPoints; --p >= 0;)
            zone.lineTo (freqToX (om::BandSpectrum::frequency (p)), specDbToY (referenceDb[(size_t) p] - 3.0f));
        zone.closeSubPath();
        g.setColour (referenceColour.withAlpha (0.38f));
        g.fillPath (zone);
        g.setColour (text);
        g.strokePath (spectrumPath (averageDb, false), juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));

        const char* names[] = { "Lows", "Low mids", "Mids", "Presence", "Highs" };
        line = "Against the reference:";
        for (size_t b = 0; b < toneDifference.size(); ++b)
        {
            const float d = toneDifference[b];
            attention = attention || std::abs (d) > 3.0f;
            line << (b == 0 ? "  " : ",  ") << names[b] << " " << (d >= 0.05f ? "+" : "") << juce::String (d, 1);
        }
        line << " dB";
    }

    g.setFont (font (13.0f, Weight::semibold));
    const float width = juce::jmin (a.getWidth() - 16.0f, juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), line) + 24.0f);
    const juce::Rectangle<float> badge (a.getX() + 8.0f, a.getBottom() - 30.0f, width, 22.0f);
    g.setColour (juce::Colour (0xe0061014));
    g.fillRoundedRectangle (badge, 6.0f);
    g.setColour (attention ? warn : text);
    g.drawText (line, badge.reduced (10.0f, 0.0f), juce::Justification::centredLeft);
}

void AnalyserView::showDynamics (bool shouldShowDynamics)
{
    dynamics = shouldShowDynamics;
    dragNode = hoverNode = -1;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

void AnalyserView::update()
{
    if (! dynamics)
        analyse (proc.analyserIn, specIn, false);
    analyse (proc.analyserOut, specOut, true);
    compareWithReference();
    repaint();
}

juce::Path AnalyserView::spectrumPath (const std::vector<float>& points, bool closed) const
{
    const auto a = plotArea();
    std::vector<juce::Point<float>> pts;
    pts.reserve ((size_t) numPoints);
    for (int p = 0; p < numPoints; ++p)
    {
        const float f = 20.0f * std::pow (1000.0f, (float) p / (float) (numPoints - 1));
        pts.push_back ({ freqToX (f), specDbToY (points[(size_t) p]) });
    }

    juce::Path path;
    if (closed)
    {
        path.startNewSubPath (pts.front().x, a.getBottom());
        path.lineTo (pts.front());
    }
    else
        path.startNewSubPath (pts.front());

    // smooth curve through the points (quadratic segments between midpoints)
    for (size_t i = 1; i + 1 < pts.size(); ++i)
    {
        const auto mid = (pts[i] + pts[i + 1]) * 0.5f;
        path.quadraticTo (pts[i], mid);
    }
    path.lineTo (pts.back());

    if (closed)
    {
        path.lineTo (pts.back().x, a.getBottom());
        path.closeSubPath();
    }
    return path;
}

float AnalyserView::eqResponseDb (float freq) const
{
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    auto v = [this] (const char* id) { return proc.getParameterValue (id); };
    double total = 0.0;

    if (v ("eqOn") >= 0.5f)
    {
        // the very same filters the audio runs through
        using Shape = om::EqBand::Shape;
        auto add = [&] (Shape shape, float hz, float gainDb, float q)
        {
            total += om::EqBand::design (shape, rate, hz, gainDb, q).magnitudeDb (freq, rate);
        };
        if (v ("eqLowCut") > 10.5f)
            add (Shape::highPass, v ("eqLowCut"), 0.0f, 1.0f);
        add (Shape::lowShelf, v ("eqLowFreq"), v ("eqLowGain"), 1.0f);
        add (Shape::bell, v ("eqMidFreq"), v ("eqMidGain"), v ("eqMidQ"));
        add (v ("eqHighType") >= 0.5f ? Shape::air : Shape::highShelf, v ("eqHighFreq"), v ("eqHighGain"), 1.0f);
    }

    const float tone = v ("mTone") * 0.01f;
    if (std::abs (tone) > 0.005f)
    {
        // first-order tilt around 700 Hz (matches the processor)
        const double wc = 2.0 * juce::MathConstants<double>::pi * 700.0;
        const std::complex<double> s (0.0, 2.0 * juce::MathConstants<double>::pi * freq);
        const double g = std::pow (10.0, 3.0 * tone / 20.0);
        const auto low = (s + wc / g) / (s + wc);
        const auto high = (g * s + wc) / (s + wc);
        total += 20.0 * std::log10 (std::abs (low * high));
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
    if (dynamics)
        return -1;
    for (int i = 3; i >= 0; --i)
        if (nodePosition (i).getDistanceFrom (p) < 11.0f)
            return i;
    return -1;
}

void AnalyserView::paintDynamics (juce::Graphics& g)
{
    const auto a = plotArea();
    const juce::Colour grid (0xff33515d);
    constexpr float range = 24.0f; // one dB scale for level and gain reduction, 0 dB on top
    auto toY = [&] (float db) { return a.getY() + a.getHeight() * juce::jlimit (0.0f, 1.0f, -db / range); };

    g.setFont (font (12.0f, Weight::semibold));
    for (int db = 0; db >= -24; db -= 3)
    {
        const float y = toY ((float) db);
        g.setColour (grid.withAlpha (db % 6 == 0 ? 0.8f : 0.35f));
        g.drawHorizontalLine ((int) y, a.getX(), a.getRight());
        if (db % 6 == 0)
        {
            g.setColour (secondary.withAlpha (0.8f));
            g.drawText (juce::String (db), juce::Rectangle<float> (a.getRight() + 6.0f, y - 8.0f, 34.0f, 16.0f), juce::Justification::centredLeft);
        }
    }

    constexpr int seconds = 10, count = seconds * om::HistoryFeed::framesPerSecond;
    for (int s = 0; s <= seconds; s += 2)
    {
        const float x = a.getRight() - a.getWidth() * (float) s / (float) seconds;
        g.setColour (grid.withAlpha (0.35f));
        g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
        g.setColour (secondary.withAlpha (0.8f));
        g.drawText (s == 0 ? juce::String ("now") : "-" + juce::String (s) + " s", juce::Rectangle<float> (x - 26.0f, a.getBottom() + 5.0f, 52.0f, 15.0f), juce::Justification::centred);
    }

    const int newest = proc.dynamicsHistory.getWritten();
    juce::Path level, reduction, reductionLine, shortTerm;
    level.preallocateSpace (count * 3 + 16);
    float deepest = 0.0f, sum = 0.0f;
    int active = 0;
    bool lufsStarted = false;
    for (int i = 0; i < count; ++i)
    {
        const auto f = proc.dynamicsHistory.get (newest, count - 1 - i);
        const float x = a.getX() + a.getWidth() * (float) i / (float) (count - 1);
        const float yLevel = toY (om::gainToDb (f.outPeak)), yGr = toY (f.limiterDb);
        if (i == 0)
        {
            level.startNewSubPath (x, a.getBottom());
            reduction.startNewSubPath (x, a.getY());
            reductionLine.startNewSubPath (x, yGr);
        }
        level.lineTo (x, yLevel);
        reduction.lineTo (x, yGr);
        reductionLine.lineTo (x, yGr);
        if (f.shortTerm > -60.0f)
        {
            if (lufsStarted) shortTerm.lineTo (x, toY (f.shortTerm)); else shortTerm.startNewSubPath (x, toY (f.shortTerm));
            lufsStarted = true;
        }
        deepest = juce::jmin (deepest, f.limiterDb);
        if (f.outPeak > 0.001f) { sum += f.limiterDb; ++active; }
    }
    level.lineTo (a.getRight(), a.getBottom());
    level.closeSubPath();
    reduction.lineTo (a.getRight(), a.getY());
    reduction.closeSubPath();

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (a.toNearestInt());

        g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.6f), 0.0f, a.getY(), cyan.withAlpha (0.08f), 0.0f, a.getBottom(), false));
        g.fillPath (level);
        g.setColour (juce::Colour (0xb0040b0e)); // keeps the amber clean where it covers the level
        g.fillPath (reduction);
        g.setGradientFill (juce::ColourGradient (amber.withAlpha (0.5f), 0.0f, a.getY(), amber.withAlpha (0.22f), 0.0f, a.getY() + a.getHeight() * 0.5f, false));
        g.fillPath (reduction);
        g.setColour (amber);
        g.strokePath (reductionLine, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved));

        g.setColour (text.withAlpha (0.9f));
        g.strokePath (shortTerm, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));

        // ceiling and loudness target
        const float dashes[] = { 6.0f, 5.0f };
        const float yCeiling = toY (proc.getParameterValue ("limCeiling")), yTarget = toY (proc.getParameterValue ("tgtLufs"));
        g.setColour (cyan);
        g.drawDashedLine ({ a.getX(), yCeiling, a.getRight(), yCeiling }, dashes, 2, 1.0f);
        g.setColour (text.withAlpha (0.55f));
        g.drawDashedLine ({ a.getX(), yTarget, a.getRight(), yTarget }, dashes, 2, 1.0f);
        g.setFont (font (11.5f, Weight::semibold));
        g.drawText ("Target " + juce::String (proc.getParameterValue ("tgtLufs"), 1) + " LUFS", juce::Rectangle<float> (a.getX() + 8.0f, yTarget + 2.0f, 160.0f, 15.0f), juce::Justification::centredLeft);
    }

    // summary of the visible window
    const float average = active > 0 ? sum / (float) active : 0.0f;
    const auto verdict = average < -4.0f ? juce::String ("heavy limiting") : (average < -2.0f ? juce::String ("moderate limiting") : juce::String ("light limiting"));
    const auto line = "Limiter  max " + juce::String (deepest, 1) + " dB,  average " + juce::String (average, 1) + " dB  " + dash + "  " + verdict;
    g.setColour (juce::Colour (0xd0061014));
    const juce::Rectangle<float> badge (a.getX() + 8.0f, a.getBottom() - 30.0f, 390.0f, 22.0f);
    g.fillRoundedRectangle (badge, 6.0f);
    g.setColour (average < -4.0f ? warn : text);
    g.setFont (font (13.0f, Weight::semibold));
    g.drawText (line, badge.reduced (10.0f, 0.0f), juce::Justification::centredLeft);
}

void AnalyserView::paint (juce::Graphics& g)
{
    // legend (the tabs and listening keys on the left are separate buttons)
    auto legend = juce::Rectangle<int> (0, 12, getWidth() - 34, 22);
    auto drawKey = [&] (const juce::String& name, juce::Colour c, int width)
    {
        auto area = legend.removeFromRight (width);
        g.setColour (c);
        g.fillRoundedRectangle ((float) area.getX(), (float) area.getCentreY() - 1.5f, 18.0f, 3.0f, 1.5f);
        drawCaps (g, name, area.withTrimmedLeft (25), juce::Justification::centredLeft, 11.5f, c, Weight::semibold);
    };

    if (dynamics)
    {
        drawKey ("Loudness", text, 122);
        drawKey ("Limiter", amber, 104);
        drawKey ("Output", cyan, 98);
        paintDynamics (g);
        skin::glassOverlay (g, getLocalBounds().toFloat(), 18.0f);
        return;
    }
    drawKey ("EQ", amber, 62);
    drawKey ("Output", cyan, 98);
    if (reference != nullptr)
    {
        drawKey ("Reference", referenceColour, 116);
        drawKey ("Average", text, 106);
    }
    else
        drawKey ("Input", juce::Colour (0xffa5adb2), 88);

    const auto bounds = getLocalBounds().toFloat();
    const auto a = plotArea();
    const juce::Colour grid (0xff33515d);

    // grid
    const float freqs[] = { 30, 50, 100, 200, 300, 500, 1000, 2000, 3000, 5000, 10000, 20000 };
    g.setFont (font (12.0f, Weight::semibold));
    for (float f : freqs)
    {
        const float x = freqToX (f);
        const int fi = juce::roundToInt (f);
        const bool major = fi == 100 || fi == 1000 || fi == 10000;
        g.setColour (grid.withAlpha (major ? 0.95f : 0.5f));
        g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
        g.setColour (secondary.withAlpha (0.8f));
        const auto label = f >= 1000 ? juce::String (fi / 1000) + "k" : juce::String (fi);
        g.drawText (label, juce::Rectangle<float> (x - 22.0f, a.getBottom() + 5.0f, 44.0f, 15.0f), juce::Justification::centred);
    }
    for (int db = -12; db <= 12; db += 6)
    {
        const float y = eqDbToY ((float) db);
        g.setColour (grid.withAlpha (db == 0 ? 1.0f : 0.5f));
        g.drawHorizontalLine ((int) y, a.getX(), a.getRight());
        g.setColour (secondary.withAlpha (0.8f));
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (a.getRight() + 6.0f, y - 8.0f, 34.0f, 16.0f),
                    juce::Justification::centredLeft);
    }

    // spectra
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (a.toNearestInt());

        if (reference == nullptr)
        {
            g.setColour (juce::Colour (0xffa5adb2).withAlpha (0.55f));
            g.strokePath (spectrumPath (specIn, false), juce::PathStrokeType (1.0f));
        }

        g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.53f), 0.0f, a.getY() + a.getHeight() * 0.25f,
                                                 cyan.withAlpha (0.0f), 0.0f, a.getBottom(), false));
        g.fillPath (spectrumPath (specOut, true));
        const auto trace = spectrumPath (specOut, false);
        g.setColour (cyan.withAlpha (0.3f));
        g.strokePath (trace, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved));
        g.setColour (cyan);
        g.strokePath (trace, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved));
    }

    paintReference (g);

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
    g.setColour (amber.withAlpha (eqOn ? 0.28f : 0.08f));
    g.strokePath (curve, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved));
    g.setColour (eqOn ? amber : faint);
    g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));

    // the band that is being auditioned
    if (const float solo = proc.monitorSoloHz.load(); solo > 0.0f)
    {
        const auto band = juce::Rectangle<float>::leftTopRightBottom (freqToX (solo * 0.8f), a.getY(), freqToX (solo * 1.25f), a.getBottom());
        g.setColour (text.withAlpha (0.16f));
        g.fillRect (band);
        g.setColour (text);
        g.setFont (font (13.0f, Weight::bold));
        g.drawText (solo >= 1000.0f ? juce::String (solo / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (solo)) + " Hz",
                    juce::Rectangle<float> (band.getCentreX() - 45.0f, a.getY() + 4.0f, 90.0f, 18.0f), juce::Justification::centred);
    }

    // numbered handles
    for (int i = 0; i < 4; ++i)
    {
        const auto p = nodePosition (i);
        const bool active = i == dragNode || i == hoverNode;
        const float r = active ? 13.5f : 12.0f;
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillEllipse (p.x - r, p.y - r + 2.0f, r * 2.0f, r * 2.0f);
        if (active)
        {
            g.setColour (amber.withAlpha (0.3f));
            g.fillEllipse (p.x - r - 4.0f, p.y - r - 4.0f, r * 2.0f + 8.0f, r * 2.0f + 8.0f);
        }
        const auto base = eqOn ? amber : faint;
        g.setGradientFill (juce::ColourGradient (base.brighter (0.45f), p.x, p.y - r, base.darker (0.35f), p.x, p.y + r, false));
        g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.drawEllipse (p.x - r + 0.5f, p.y - r + 0.5f, r * 2.0f - 1.0f, r * 2.0f - 1.0f, 1.0f);
        g.setColour (background);
        g.setFont (font (13.0f, Weight::bold));
        g.drawText (juce::String (i + 1), juce::Rectangle<float> (p.x - r, p.y - r, r * 2.0f, r * 2.0f), juce::Justification::centred);
    }

    skin::glassOverlay (g, bounds, 18.0f);
}

juce::String AnalyserView::getStatusText() const
{
    if (dynamics)
        return "Dynamics: output peaks (blue), limiter gain reduction from the top (amber) and short-term loudness (white), last 10 seconds.";

    const int n = dragNode >= 0 ? dragNode : hoverNode;
    if (n < 0 && reference != nullptr)
        return "Violet: reference +/-3 dB (" + reference->name + ", " + juce::String (reference->lufs, 1) + " LUFS, PLR " + juce::String (reference->plr, 1)
                 + "). White: average of your master. Differences above 3 dB deserve a listen.";
    if (n < 0)
        return "Analyser: input (grey) and output (blue) spectrum with 4.5 dB/oct slope. Drag the points to shape the EQ. Alt + drag: hear only that frequency range.";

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
    if (e.mods.isAltDown() && ! dynamics)
    {
        soloing = true;
        proc.monitorSoloHz = xToFreq (e.position.x);
        repaint();
        return;
    }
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
    if (soloing)
    {
        proc.monitorSoloHz = xToFreq (e.position.x);
        repaint();
        return;
    }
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
    soloing = false;
    proc.monitorSoloHz = 0.0f;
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

static constexpr float chainGap = 6.0f;

float ChainStrip::tileWidth() const
{
    return ((float) getWidth() - chainGap * (float) (om::NumModules - 1)) / (float) om::NumModules;
}

juce::Rectangle<float> ChainStrip::tileBounds (int position) const
{
    const float w = tileWidth();
    return { (float) position * (w + chainGap), 0.0f, w, (float) getHeight() };
}

juce::Rectangle<float> ChainStrip::powerBounds (int position) const
{
    const auto t = tileBounds (position);
    return { t.getX() + 6.0f, t.getY() + 6.0f, 22.0f, 22.0f };
}

int ChainStrip::positionAt (juce::Point<float> p) const
{
    const float stride = tileWidth() + chainGap;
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

    auto drawTile = [&] (int module, juce::Rectangle<float> t, int position, bool lifted)
    {
        const bool on = proc.getParameterValue (om::moduleEnableId (module)) >= 0.5f;
        const bool sel = module == selected;
        const bool hov = module == hoverModule;

        skin::key (g, t.reduced (1.0f), 8.0f, sel, hov || lifted);
        skin::led (g, { t.getX() + 17.0f, t.getY() + 17.0f }, 4.5f, on);

        g.setColour (secondary.withAlpha (0.6f));
        g.setFont (font (11.0f, Weight::semibold));
        g.drawText (juce::String (position + 1), t.withTrimmedRight (12.0f).withHeight (34.0f), juce::Justification::centredRight);

        drawCaps (g, om::moduleShortName (module), t.withTrimmedTop (24.0f).withHeight (24.0f).toNearestInt(),
                  juce::Justification::centred, 15.0f, on ? (sel ? cyan : text) : secondary.withAlpha (0.7f), Weight::bold);

        const auto [label, gr] = summary (module);
        auto bottom = t.withTrimmedTop (50.0f).withTrimmedBottom (8.0f).reduced (14.0f, 0.0f);
        if (gr <= 0.0f && on)
        {
            auto meter = bottom.removeFromBottom (3.0f);
            g.setColour (juce::Colour (0xff020406));
            g.fillRoundedRectangle (meter, 1.5f);
            g.setColour (amber);
            g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * juce::jlimit (0.0f, 1.0f, -gr / 12.0f)), 1.5f);
        }
        g.setColour (on ? secondary : secondary.withAlpha (0.45f));
        g.setFont (font (13.0f, Weight::semibold));
        g.drawText (on ? label : juce::String ("bypassed"), bottom.toNearestInt(), juce::Justification::centred);
    };

    for (int pos = 0; pos < om::NumModules; ++pos)
    {
        const int module = om::orderAt (ord, pos);
        const auto t = tileBounds (pos);

        if (dragging && module == pressedModule)
        {
            skin::readout (g, t.reduced (2.0f), 8.0f);
            continue;
        }
        drawTile (module, t, pos, false);
    }

    if (dragging && pressedModule >= 0)
    {
        const auto target = tileBounds (dragInsert);
        g.setColour (cyan.withAlpha (0.8f));
        g.drawRoundedRectangle (target.reduced (1.0f), 8.0f, 2.0f);
        auto t = tileBounds (0).withX (juce::jlimit (0.0f, (float) getWidth() - tileWidth(), dragX - tileWidth() * 0.5f)).translated (0.0f, -3.0f);
        drawTile (pressedModule, t, dragInsert, true);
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
    // from the design spec: section [12, 522, 1134, 211], toggle [1070, 546, 52, 23], knobs 124 x 137 from y = 585
    power.setBounds (getWidth() - 76, 24, 52, 23);

    const bool hasMeter = module == om::ModGate || module == om::ModComp || module == om::ModMulti || module == om::ModLimit;
    meterArea = hasMeter ? juce::Rectangle<int> (getWidth() - 150, 58, 128, getHeight() - 70) : juce::Rectangle<int>();

    const int count = (int) knobs.size();
    if (count == 0)
        return;

    const int available = (hasMeter ? meterArea.getX() - 12 : getWidth() - 24) - 24;
    const int stride = juce::jmin (130, available / count);
    const int w = juce::jmin (124, stride);
    const int total = stride * (count - 1) + w;
    int x = 24 + (available - total) / 2;
    for (auto& k : knobs)
    {
        k->setBounds (x, 63, w, 137);
        x += stride;
    }
}

void ModulePanel::repaintMeters()
{
    if (! meterArea.isEmpty())
        repaint (meterArea);
}

void ModulePanel::paint (juce::Graphics& g)
{
    if (module < 0)
        return;

    g.setColour (text);
    g.setFont (font (21.0f, Weight::bold));
    g.drawText (om::moduleName (module), juce::Rectangle<int> (24, 14, 600, 26), juce::Justification::centredLeft);
    g.setColour (secondary);
    g.setFont (font (14.0f));
    g.drawText (om::moduleDescription (module), juce::Rectangle<int> (24, 38, getWidth() - 120, 20), juce::Justification::centredLeft);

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

    skin::readout (g, meterArea.toFloat(), 8.0f);
    auto area = meterArea.reduced (10, 8);
    const int bw = juce::jmin (22, area.getWidth() / (int) bars.size() - 10);
    int x = area.getCentreX() - ((bw + 10) * (int) bars.size() - 10) / 2;
    for (const auto& [name, gr] : bars)
    {
        juce::Rectangle<int> col (x, area.getY(), bw, area.getHeight());
        auto label = col.removeFromBottom (15);
        auto value = col.removeFromTop (15);
        drawCaps (g, name, label.expanded (14, 0), juce::Justification::centred, 10.0f, secondary);
        g.setColour (text);
        g.setFont (font (11.5f, Weight::semibold));
        g.drawText (juce::String (gr, 1), value.expanded (16, 0), juce::Justification::centred);

        const auto meter = col.reduced (0, 4).toFloat();
        g.setColour (juce::Colour (0xff020406));
        g.fillRoundedRectangle (meter, 3.0f);
        const float prop = juce::jlimit (0.0f, 1.0f, -gr / 12.0f);
        if (prop > 0.0f)
        {
            g.setGradientFill (juce::ColourGradient (amber.brighter (0.3f), 0.0f, meter.getY(), amber.darker (0.4f), 0.0f, meter.getBottom(), false));
            g.fillRoundedRectangle (meter.withHeight (meter.getHeight() * prop), 3.0f);
        }
        x += bw + 10;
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
    targetBox.getProperties().set ("caption", "Delivery target");
    targetBox.getProperties().set ("help", "Sets the loudness target and true-peak ceiling from a platform or broadcast specification.");
    addAndMakeVisible (targetBox);

    targetSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    targetSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 86, 33);
    targetSlider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    targetSlider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    targetSlider.setColour (juce::Slider::textBoxTextColourId, text);
    targetAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "tgtLufs", targetSlider);
    targetSlider.getProperties().set ("help", om::parameterHelp ("tgtLufs"));
    addAndMakeVisible (targetSlider);

    learnButton.getProperties().set ("primary", true);
    learnButton.getProperties().set ("fontSize", 15.0);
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
    // from the design spec (metering column at [1158, 81, 415, 842])
    headArea     = { 20, 12, 380, 95 };
    barArea      = { 20, 111, 380, 56 };
    statArea     = { 23, 178, 376, 114 };
    deliveryArea = { 22, 303, 377, 58 };
    targetBox.setBounds (deliveryArea);
    targetSlider.setBounds (28, 370, 236, 33);
    learnButton.setBounds (282, 370, 117, 33);
    learnInfoArea = { 22, 406, 377, 18 };
    platformArea  = { 22, 430, 377, 136 };
    checkArea     = { 22, 572, 377, 120 };
    versionArea   = { 22, 698, 380, 116 };
}

juce::Rectangle<int> LoudnessPanel::versionCell (int i) const
{
    return { versionArea.getX() + (i % 3) * 129, versionArea.getY() + 22 + (i / 3) * 47, 122, 39 };
}

void LoudnessPanel::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
        if (versionCell (i).contains (e.getPosition()))
        {
            proc.switchToSlot (i);
            refresh();
            return;
        }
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
    if (match > 0)
    {
        if (targetBox.getSelectedId() != match)
            targetBox.setSelectedId (match, juce::dontSendNotification);
    }
    else
    {
        const auto custom = "Custom: " + juce::String (tgt, 1) + " LUFS / " + juce::String (ceil, 1) + " dBTP";
        if (targetBox.getText() != custom)
            targetBox.setText (custom, juce::dontSendNotification);
    }
    repaint();
}

void LoudnessPanel::paint (juce::Graphics& g)
{
    const auto& m = proc.meters;
    const float integrated = m.integrated.load();
    const float target = proc.getParameterValue ("tgtLufs");
    const float ceiling = proc.getParameterValue ("limCeiling");
    const float tp = m.truePeak.load();
    const bool valid = integrated > -99.0f;
    const auto numberColour = juce::Colour (0xfff4f6f8);

    // ---- integrated loudness readout
    {
        skin::readout (g, headArea.toFloat(), 8.0f);
        auto r = headArea.reduced (16, 10);
        drawCaps (g, "Integrated loudness", r.removeFromTop (16), juce::Justification::centredLeft, 12.0f, secondary, Weight::bold);

        auto big = r.removeFromTop (48);
        const auto value = valid ? juce::String (integrated, 1) : dash;
        const auto bigFont = font (42.0f, Weight::bold);
        g.setColour (numberColour);
        g.setFont (bigFont);
        g.drawText (value, big, juce::Justification::centredLeft);
        const int vw = (int) std::ceil (juce::GlyphArrangement::getStringWidth (bigFont, value));
        g.setColour (secondary);
        g.setFont (font (16.0f, Weight::semibold));
        g.drawText ("LUFS", big.withTrimmedLeft (vw + 8).withTrimmedTop (14), juce::Justification::centredLeft);

        auto right = headArea.reduced (14, 12).removeFromRight (150);
        if (valid)
        {
            const float diff = integrated - target;
            const auto colour = std::abs (diff) <= 1.0f ? good : (std::abs (diff) <= 2.0f ? warn : bad);
            auto pill = right.removeFromTop (44).withSizeKeepingCentre (110, 28).withRightX (right.getRight()).toFloat();
            g.setColour (colour.withAlpha (0.16f));
            g.fillRoundedRectangle (pill, 14.0f);
            g.setColour (colour.withAlpha (0.6f));
            g.drawRoundedRectangle (pill, 14.0f, 1.0f);
            g.setColour (colour);
            g.setFont (font (14.0f, Weight::bold));
            g.drawText (signedDb (diff) + " LU", pill, juce::Justification::centred);
        }
        else
            right.removeFromTop (44);

        g.setColour (secondary);
        g.setFont (font (12.5f));
        g.drawText ("Target " + juce::String (target, 1) + " LUFS", right.removeFromTop (16), juce::Justification::centredRight);
        g.drawText ("Ceiling " + juce::String (ceiling, 1) + " dBTP", right.removeFromTop (16), juce::Justification::centredRight);
    }

    // ---- momentary / short-term
    {
        auto r = barArea;
        auto drawBar = [&] (const juce::String& name, float lufs)
        {
            auto row = r.removeFromTop (27);
            r.removeFromTop (1);
            skin::readout (g, row.toFloat(), 6.0f);
            auto in = row.reduced (12, 0);
            drawCaps (g, name, in.removeFromLeft (92), juce::Justification::centredLeft, 11.0f, secondary, Weight::semibold);
            auto valueArea = in.removeFromRight (84);
            g.setColour (numberColour);
            g.setFont (font (14.0f, Weight::semibold));
            g.drawText (fmtOrDash (lufs, 1) + " LUFS", valueArea, juce::Justification::centredRight);
            const float minL = -36.0f, maxL = 0.0f;
            skin::track (g, in.reduced (6, 0).toFloat().withSizeKeepingCentre ((float) in.getWidth() - 12.0f, 7.0f),
                         (lufs - minL) / (maxL - minL), (target - minL) / (maxL - minL));
        };
        drawBar ("Momentary", m.momentary.load());
        drawBar ("Short term", m.shortTerm.load());
    }

    // ---- metric keys
    {
        const float lra = m.lra.load();
        grDisplay = m.limiterGr.load() < grDisplay ? m.limiterGr.load() : grDisplay * 0.85f + m.limiterGr.load() * 0.15f;
        const float corr = m.correlation.load();
        struct Metric { const char* label; juce::String value, unit; juce::Colour colour; };
        const Metric metrics[] = {
            { "True peak",   valid ? juce::String (tp, 1) : dash, "dBTP", valid && tp > ceiling + 0.1f ? bad : numberColour },
            { "PLR",         valid ? juce::String (m.plr.load(), 1) : dash, "dB", numberColour },
            { "LRA",         lra > 0.0f ? juce::String (lra, 1) : dash, "LU", numberColour },
            { "Width",       juce::String (juce::roundToInt (m.width.load())), "%", numberColour },
            { "Correlation", juce::String (corr, 2), "", corr < 0.0f ? bad : numberColour },
            { "Limiter",     grDisplay > -0.05f ? juce::String ("0.0") : juce::String (grDisplay, 1), "dB", grDisplay < -6.0f ? warn : amber },
        };
        for (int i = 0; i < 6; ++i)
        {
            juce::Rectangle<int> t (statArea.getX() + (i % 3) * 128, statArea.getY() + (i / 3) * 61, 120, 53);
            skin::key (g, t.toFloat(), 8.0f, false);
            auto in = t.reduced (12, 8);
            drawCaps (g, metrics[i].label, in.removeFromTop (14), juce::Justification::centredLeft, 10.5f, secondary, Weight::semibold);
            const auto valueFont = font (18.0f, Weight::semibold);
            g.setColour (metrics[i].colour);
            g.setFont (valueFont);
            g.drawText (metrics[i].value, in, juce::Justification::centredLeft);
            if (metrics[i].unit.isNotEmpty())
            {
                const int vw = (int) std::ceil (juce::GlyphArrangement::getStringWidth (valueFont, metrics[i].value));
                g.setColour (secondary);
                g.setFont (font (12.0f, Weight::semibold));
                g.drawText (metrics[i].unit, in.withTrimmedLeft (vw + 4).withTrimmedTop (3), juce::Justification::centredLeft);
            }
        }
    }

    // ---- learn status
    {
        auto r = learnInfoArea;
        if (proc.getLearnState() == OpenMasterProcessor::LearnState::listening)
            skin::track (g, r.removeFromTop (4).toFloat(), juce::jmax (0.03f, proc.getLearnProgress()));
        g.setColour (proc.getLearnState() != OpenMasterProcessor::LearnState::done ? secondary : (proc.isLearnWarning() ? warn : good));
        g.setFont (font (12.5f));
        g.drawFittedText (proc.getLearnMessage(), r, juce::Justification::centredLeft, 1);
    }

    // ---- streaming playback estimates
    {
        auto r = platformArea;
        drawCaps (g, "Streaming playback (approx.)", r.removeFromTop (18), juce::Justification::centredLeft, 12.0f, text, Weight::bold);
        r.removeFromTop (2);
        for (const auto& p : om::platforms())
        {
            auto row = r.removeFromTop (18);
            r.removeFromTop (1);
            g.setColour (secondary);
            g.setFont (font (13.0f));
            g.drawText (p.name, row.removeFromLeft (104), juce::Justification::centredLeft);

            juce::String label = dash;
            float gainDb = 0.0f;
            if (valid)
            {
                gainDb = p.reference - integrated;
                if (gainDb > 0.0f)
                    gainDb = p.boostsQuiet ? juce::jmax (0.0f, juce::jmin (gainDb, -1.0f - tp)) : 0.0f;
                label = signedDb (gainDb) + " dB";
            }
            auto valueArea = row.removeFromRight (70);
            g.setColour (numberColour);
            g.setFont (font (13.0f, Weight::semibold));
            g.drawText (label, valueArea, juce::Justification::centredRight);

            const auto bar = row.reduced (6, 6).toFloat();
            g.setColour (juce::Colour (0xff020406));
            g.fillRoundedRectangle (bar, 3.0f);
            const float centre = bar.getX() + bar.getWidth() * 0.6f;
            const float px = juce::jlimit (bar.getX(), bar.getRight(), centre + gainDb / 12.0f * bar.getWidth() * 0.6f);
            g.setColour (gainDb < -0.05f ? amber : good);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (centre, px), bar.getY(), juce::jmax (centre, px), bar.getBottom()));
            g.setColour (secondary.withAlpha (0.5f));
            g.fillRect (centre - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
        }
    }

    // ---- versions
    {
        drawCaps (g, "Versions", versionArea.withHeight (18), juce::Justification::centredLeft, 12.0f, text, Weight::bold);
        for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
        {
            const auto cell = versionCell (i);
            const bool isActive = i == proc.getActiveSlot();
            const bool used = proc.isSlotUsed (i);
            const auto& st = proc.slotStats[(size_t) i];
            skin::key (g, cell.toFloat(), 8.0f, isActive);
            auto in = cell.reduced (12, 0);
            g.setColour (isActive ? cyan : (used ? numberColour : secondary.withAlpha (0.5f)));
            g.setFont (font (16.0f, Weight::bold));
            g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + i)), in.removeFromLeft (18), juce::Justification::centredLeft);
            g.setColour (used ? secondary : secondary.withAlpha (0.45f));
            g.setFont (font (12.5f, Weight::semibold));
            g.drawFittedText (! used ? juce::String ("empty") : (st.valid ? juce::String (st.lufsI, 1) + " / " + juce::String (st.truePeak, 1) : dash),
                              in, juce::Justification::centredRight, 1);
        }
    }

    // ---- compliance checks
    {
        auto r = checkArea;
        drawCaps (g, "Checks", r.removeFromTop (18), juce::Justification::centredLeft, 12.0f, text, Weight::bold);
        r.removeFromTop (2);

        auto item = [&] (int state, const juce::String& s)
        {
            auto row = r.removeFromTop (17);
            drawStatusIcon (g, row.removeFromLeft (16).withSizeKeepingCentre (15, 15).toFloat(), state);
            row.removeFromLeft (8);
            g.setColour (state == 0 ? secondary : numberColour);
            g.setFont (font (13.0f));
            g.drawFittedText (s, row, juce::Justification::centredLeft, 1);
        };

        if (! valid)
        {
            g.setColour (secondary);
            g.setFont (font (13.0f));
            g.drawFittedText ("Play the song to analyse it. Measurements follow ITU-R BS.1770 / EBU R128.", r.removeFromTop (40),
                              juce::Justification::topLeft, 2);
            return;
        }

        item (tp <= ceiling + 0.1f ? 0 : 2, "True peak " + juce::String (tp, 1) + " dBTP (ceiling " + juce::String (ceiling, 1) + ")");
        const float diff = std::abs (integrated - target);
        item (diff <= 1.0f ? 0 : 1, "Loudness " + juce::String (integrated, 1) + " LUFS (target " + juce::String (target, 1) + ")");
        if (integrated > -14.0f)
            item (tp <= -2.0f ? 0 : 1, "Louder than -14 LUFS: Spotify advises TP below -2 dBTP");
        {
            // what a mono speaker, a club system or a phone would lose
            const char* regions[] = { "lows", "mids", "highs" };
            const float limits[] = { -1.5f, -4.0f, -4.5f };
            int worst = 0;
            for (int b = 1; b < 3; ++b)
                if (m.monoLoss[(size_t) b].load() - limits[b] < m.monoLoss[(size_t) worst].load() - limits[worst])
                    worst = b;
            const float loss = m.monoLoss[(size_t) worst].load(), over = limits[worst] - loss;
            item (over <= 0.0f ? 0 : (over < 3.0f ? 1 : 2),
                  over <= 0.0f ? juce::String ("Mono compatible: no region drops out")
                               : "In mono the " + juce::String (regions[worst]) + " lose " + juce::String (-loss, 1) + " dB");
        }
        const float plr = m.plr.load();
        item (plr >= 8.0f ? 0 : (plr >= 6.0f ? 1 : 2), plr >= 8.0f ? "Healthy dynamics (PLR " + juce::String (plr, 1) + " dB)"
                                                                   : "Heavily limited (PLR " + juce::String (plr, 1) + " dB)");

        // the mix itself: what mastering cannot repair
        const float mixPlr = m.mixPeak.load() - m.mixIntegrated.load();
        if (m.mixClips.load() >= 5)
            item (2, "The mix arrives clipped: export it again, quieter");
        else if (m.mixIntegrated.load() > -60.0f && mixPlr < 8.0f)
            item (1, "The mix is already limited (PLR " + juce::String (mixPlr, 1) + "): remove its limiter");
        else
            item (0, "Clean mix: PLR " + juce::String (mixPlr, 1) + " dB, peak " + juce::String (m.mixPeak.load(), 1) + " dBFS");
    }
}

//==============================================================================
void OpenMasterEditor::Content::renderBackground (float scale)
{
    // Rendered at the exact physical resolution, so painting it is a plain 1:1 copy.
    backgroundScale = scale;
    background = juce::Image (juce::Image::RGB, juce::roundToInt ((float) getWidth() * scale), juce::roundToInt ((float) getHeight() * scale), true);
    juce::Graphics g (background);
    g.addTransform (juce::AffineTransform::scale (scale));
    auto& o = owner;

    g.fillAll (omui::background);

    // sections from the design spec
    skin::lacquer (g, o.topBar.toFloat(), 0.0f, false);
    skin::glassBase (g, o.analyserArea.toFloat(), 18.0f);
    skin::lacquer (g, o.chainSection.toFloat(), 14.0f);
    skin::lacquer (g, o.moduleArea.toFloat(), 14.0f);
    skin::lacquer (g, o.macroArea.toFloat(), 14.0f);
    skin::lacquer (g, o.gainArea.toFloat(), 14.0f);
    skin::lacquer (g, o.rightArea.toFloat(), 14.0f);
    skin::lacquer (g, o.statusArea.toFloat(), 0.0f, false);

    // wordmark
    const auto logo = juce::Rectangle<int> (88, 11, 260, 44);
    const auto bold = kernedFont (28.0f, Weight::bold, 0.04f);
    g.setFont (bold);
    g.setColour (omui::text);
    g.drawText ("OPEN", logo, juce::Justification::centredLeft);
    const int w = (int) std::ceil (juce::GlyphArrangement::getStringWidth (bold, "OPEN"));
    g.setColour (cyan.withAlpha (0.35f));
    g.drawText ("MASTER", logo.withTrimmedLeft (w + 1).translated (0, 1), juce::Justification::centredLeft);
    g.setColour (cyan);
    g.drawText ("MASTER", logo.withTrimmedLeft (w + 1), juce::Justification::centredLeft);

    // section captions
    drawCaps (g, "Signal chain", o.chainSection.withTrimmedLeft (14).withHeight (24), juce::Justification::centredLeft, 12.0f, secondary, Weight::bold);
    drawCaps (g, "Macros", o.macroArea.withTrimmedLeft (22).withTrimmedTop (12).withHeight (20), juce::Justification::centredLeft, 13.0f, cyan, Weight::bold);
    drawCaps (g, "Gain", o.gainArea.withTrimmedLeft (18).withTrimmedTop (12).withHeight (20), juce::Justification::centredLeft, 13.0f, cyan, Weight::bold);
}

void OpenMasterEditor::Content::paint (juce::Graphics& g)
{
    const float physicalScale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (background.isNull() || std::abs (physicalScale - backgroundScale) > 0.001f)
        renderBackground (physicalScale);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::scale (1.0f / physicalScale));
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.setOpacity (1.0f);
        g.drawImageAt (background, 0, 0);
    }

    auto& o = owner;
    auto status = o.statusArea.reduced (20, 0);
    const double rate = o.proc.getSampleRate();
    const juce::String info = "Latency " + juce::String (rate > 0 ? 1000.0 * o.proc.getLatencySamples() / rate : 0.0, 1) + " ms"
                            + dot + juce::String (rate > 0 ? rate / 1000.0 : 48.0, 1) + " kHz" + dot + "OpenMaster " + juce::String (OM_VERSION_STRING);
    g.setColour (secondary.withAlpha (0.75f));
    g.setFont (font (13.0f, Weight::semibold));
    g.drawText (info, status.removeFromRight (360), juce::Justification::centredRight);
    g.setColour (secondary);
    g.setFont (font (14.0f));
    g.drawFittedText (o.statusText, status, juce::Justification::centredLeft, 1);
}

void OpenMasterEditor::Content::resized()
{
    background = {};
    owner.layoutContent();
}

//==============================================================================
OpenMasterEditor::OpenMasterEditor (OpenMasterProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      analyser (p), chain (p), modulePanel (p), loudness (p)
{
    setLookAndFeel (&lnf);
    content.setOpaque (true);
    addAndMakeVisible (content);

    // toolbar icon keys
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
    auto* undoIcon = new IconButton (IconButton::Icon::undo);
    auto* redoIcon = new IconButton (IconButton::Icon::redo);
    undoIcon->setComponentID ("undo");
    redoIcon->setComponentID ("redo");
    undoIcon->getProperties().set ("help", "Undo the last change: a knob, a preset, the module order or a whole Learn run.");
    redoIcon->getProperties().set ("help", "Redo.");
    undoIcon->onClick = [this] { proc.undo(); refresh(); };
    redoIcon->onClick = [this] { proc.redo(); refresh(); };
    for (auto* b : { menuIcon, prevIcon, nextIcon, undoIcon, redoIcon })
        content.addAndMakeVisible (b);
    ownedIcons.add (undoIcon);
    ownedIcons.add (redoIcon);
    ownedIcons.add (menuIcon);
    ownedIcons.add (prevIcon);
    ownedIcons.add (nextIcon);

    presetName.getProperties().set ("dropdown", true);
    presetName.getProperties().set ("fontSize", 16.0);
    presetName.getProperties().set ("help", "Preset browser: genre and delivery presets tuned to mastering norms. Use Learn afterwards to fit your mix.");
    presetName.onClick = [this] { showPresetMenu(); };
    content.addAndMakeVisible (presetName);

    for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
    {
        auto& b = versionButtons[(size_t) i];
        b.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + i)));
        b.getProperties().set ("fontSize", 17.0);
        b.onClick = [this, i] { proc.switchToSlot (i); refresh(); };
        b.getProperties().set ("version", i);
        content.addAndMakeVisible (b);
    }

    levelMatchAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "lvlMatch", levelMatch);
    levelMatch.getProperties().set ("help", om::parameterHelp ("lvlMatch"));
    levelMatch.getProperties().set ("keyStyle", true);
    content.addAndMakeVisible (levelMatch);

    content.addAndMakeVisible (analyser);
    content.addAndMakeVisible (chain);
    content.addAndMakeVisible (modulePanel);
    content.addAndMakeVisible (loudness);
    chain.onSelect = [this] (int m) { selectModule (m); };

    // display tabs
    for (auto* tab : { &spectrumTab, &dynamicsTab })
    {
        tab->getProperties().set ("fontSize", 12.0);
        content.addAndMakeVisible (*tab);
        tab->onClick = [this, tab]
        {
            analyser.showDynamics (tab == &dynamicsTab);
            spectrumTab.setToggleState (! analyser.isShowingDynamics(), juce::dontSendNotification);
            dynamicsTab.setToggleState (analyser.isShowingDynamics(), juce::dontSendNotification);
        };
    }
    spectrumTab.setToggleState (true, juce::dontSendNotification);
    spectrumTab.getProperties().set ("help", "Spectrum of the input and output with the EQ curve.");
    dynamicsTab.getProperties().set ("help", "Level, limiter gain reduction and loudness over the last 10 seconds.");

    // listening keys: they change what you hear, never what is exported
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "bypass", bypassKey);
    bypassKey.getProperties().set ("help", om::parameterHelp ("bypass"));
    deltaKey.getProperties().set ("help", "Hear only what the chain adds or removes, at matched loudness. Ignored during export.");
    monoKey.getProperties().set ("help", "Check mono compatibility. Ignored during export.");
    deltaKey.setToggleState (proc.monitorDelta.load(), juce::dontSendNotification);
    monoKey.setToggleState (proc.monitorMono.load(), juce::dontSendNotification);
    deltaKey.onClick = [this] { proc.monitorDelta = deltaKey.getToggleState(); };
    sideKey.setToggleState (proc.monitorSide.load(), juce::dontSendNotification);
    sideKey.getProperties().set ("help", "Hear only the sides: what disappears in mono. Useful for finding mud or harshness at the edges. Ignored during export.");
    monoKey.onClick = [this]
    {
        proc.monitorMono = monoKey.getToggleState();
        proc.monitorSide = false;
        sideKey.setToggleState (false, juce::dontSendNotification);
    };
    sideKey.onClick = [this]
    {
        proc.monitorSide = sideKey.getToggleState();
        proc.monitorMono = false;
        monoKey.setToggleState (false, juce::dontSendNotification);
    };
    referenceKey.onClick = [this]
    {
        if (proc.getReference() != nullptr)
            proc.monitorReference = referenceKey.getToggleState();
        else
        {
            referenceKey.setToggleState (false, juce::dontSendNotification);
            if (! proc.isReferenceLoading())
                chooseReference();
        }
    };
    for (auto* k : { &bypassKey, &deltaKey, &monoKey, &sideKey, &referenceKey })
    {
        k->getProperties().set ("keyStyle", true);
        content.addAndMakeVisible (*k);
    }

    ditherKey.getProperties().set ("fontSize", 11.5);
    ditherKey.getProperties().set ("help", om::parameterHelp ("dither"));
    ditherKey.onClick = [this] { showDitherMenu(); };
    content.addAndMakeVisible (ditherKey);

    for (auto* id : { "mTone", "mPunch", "mGlue", "mWidth", "inGain", "outGain" })
    {
        macroKnobs.push_back (std::make_unique<Knob> (proc, id, Knob::Size::large));
        content.addAndMakeVisible (*macroKnobs.back());
    }

    content.addMouseListener (this, true);

    selectModule (om::ModEQ);
    statusText = "Hover over any control for help. Pick a preset, press Learn, then fine-tune by ear.";

    constrainer.setFixedAspectRatio ((double) baseWidth / (double) baseHeight);
    constrainer.setSizeLimits (baseWidth * 6 / 10, baseHeight * 6 / 10, baseWidth * 5 / 4, baseHeight * 5 / 4);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (baseWidth * 8 / 10, baseHeight * 8 / 10);

    refresh();
    startTimerHz (20);
}

OpenMasterEditor::~OpenMasterEditor()
{
    stopTimer();
    content.removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void OpenMasterEditor::paint (juce::Graphics& g)
{
    g.fillAll (omui::background);
}

void OpenMasterEditor::resized()
{
    const float scale = (float) getWidth() / (float) baseWidth;
    content.setBounds (0, 0, baseWidth, baseHeight);
    content.setTransform (juce::AffineTransform::scale (scale));
}

void OpenMasterEditor::layoutContent()
{
    // Coordinates follow the OPENMASTER 3D design spec (canvas 1586 x 992).
    topBar       = { 0, 0, 1586, 69 };
    analyserArea = { 12, 81, 1132, 316 };
    chainSection = { 12, 400, 1132, 118 };
    chainArea    = { 24, 423, 1119, 84 };
    moduleArea   = { 12, 522, 1134, 211 };
    macroArea    = { 12, 745, 805, 179 };
    gainArea     = { 823, 745, 323, 179 };
    rightArea    = { 1158, 81, 415, 842 };
    statusArea   = { 0, 937, 1586, 48 };

    analyser.setBounds (analyserArea);
    chain.setBounds (chainArea);
    modulePanel.setBounds (moduleArea);
    loudness.setBounds (rightArea);

    if (auto* c = content.findChildWithID ("menu")) c->setBounds (15, 11, 52, 45);
    if (auto* c = content.findChildWithID ("prev")) c->setBounds (386, 11, 45, 45);
    if (auto* c = content.findChildWithID ("next")) c->setBounds (888, 11, 45, 45);
    presetName.setBounds (438, 11, 443, 45);
    if (auto* c = content.findChildWithID ("undo")) c->setBounds (962, 11, 45, 45);
    if (auto* c = content.findChildWithID ("redo")) c->setBounds (1012, 11, 45, 45);

    // inside the glass of the analyser
    analyser.toBack();
    spectrumTab.setBounds (36, 89, 104, 29);
    dynamicsTab.setBounds (144, 89, 104, 29);
    bypassKey.setBounds (260, 89, 100, 29);
    deltaKey.setBounds (364, 89, 92, 29);
    monoKey.setBounds (460, 89, 88, 29);
    sideKey.setBounds (552, 89, 84, 29);
    referenceKey.setBounds (640, 89, 78, 29);
    ditherKey.setBounds (1012, 750, 122, 25);

    for (int i = 0; i < OpenMasterProcessor::numSlots; ++i)
        versionButtons[(size_t) i].setBounds (1116 + 53 * i, 11, 45, 45);
    levelMatch.setBounds (1437, 15, 131, 37);

    const int macroX[] = { 137, 308, 481, 652, 838, 985 };
    for (size_t i = 0; i < macroKnobs.size(); ++i)
        macroKnobs[i]->setBounds (macroX[i], 776, 134, 144);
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
    const auto track = proc.getReference();
    menu.addItem (6, track != nullptr ? "Change reference track..." : "Load reference track...");
    menu.addItem (7, track != nullptr ? "Use its loudness as target (" + juce::String (track->lufs, 1) + " LUFS)" : juce::String ("Use its loudness as target"), track != nullptr);
    menu.addItem (8, "Remove reference track", track != nullptr || proc.getReferenceError().isNotEmpty());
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
            case 6: chooseReference(); break;
            case 7:
                if (const auto ref = proc.getReference())
                    proc.setParameterValue ("tgtLufs", 0.1f * std::round (ref->lufs * 10.0f));
                break;
            case 8: proc.clearReference(); break;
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

void OpenMasterEditor::showDitherMenu()
{
    const int current = juce::roundToInt (proc.getParameterValue ("dither"));
    juce::PopupMenu menu;
    menu.addSectionHeader ("Dither for the export");
    menu.addItem (1, "Off (32-bit float, or the DAW dithers)", true, current == 0);
    menu.addItem (2, "16 bit (CD, 16-bit WAV)", true, current == 1);
    menu.addItem (3, "24 bit (streaming delivery)", true, current == 2);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&ditherKey), [this] (int result)
    {
        if (result > 0)
            proc.setParameterValue ("dither", (float) (result - 1));
        refresh();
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

void OpenMasterEditor::chooseReference()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a finished song to compare with",
        juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult().existsAsFile())
            proc.loadReference (fc.getResult());
    });
}

bool OpenMasterEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

void OpenMasterEditor::filesDropped (const juce::StringArray& files, int, int)
{
    proc.loadReference (juce::File (files[0]));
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
        const bool used = proc.isSlotUsed (i);
        if ((bool) b.getProperties().getWithDefault ("used", true) != used)
        {
            b.getProperties().set ("used", used);
            b.repaint();
        }
    }

    const auto title = presetTitle();
    if (presetName.getButtonText() != title)
        presetName.setButtonText (title);

    const auto ditherText = "DITHER " + proc.apvts.getParameter ("dither")->getCurrentValueAsText().toUpperCase();
    if (ditherKey.getButtonText() != ditherText)
    {
        ditherKey.setButtonText (ditherText);
        ditherKey.setToggleState (proc.getParameterValue ("dither") > 0.5f, juce::dontSendNotification);
    }

    referenceKey.setToggleState (proc.monitorReference.load(), juce::dontSendNotification);
    {
        const auto track = proc.getReference();
        referenceKey.getProperties().set ("help", track != nullptr
            ? "Listen to " + track->name + " at the loudness of your master. Ignored during export. Change it in the main menu."
            : juce::String ("Load a finished song to compare with (or drop the file on the window): balance on the graph, listening at equal loudness."));
    }

    proc.storeHistoryStep();
    if (auto* c = content.findChildWithID ("undo")) c->setEnabled (proc.canUndo());
    if (auto* c = content.findChildWithID ("redo")) c->setEnabled (proc.canRedo());

    // The spectrum moves at 20 fps; numbers and meters update at 10 fps to keep the host's UI thread free.
    analyser.update();
    if ((++refreshCounter & 1) == 0)
    {
        chain.repaint();
        modulePanel.repaintMeters();
        loudness.refresh();
    }

    if (hoveredComponent != nullptr)
        updateStatus (hoveredComponent.getComponent());
    content.repaint (statusArea);
}
