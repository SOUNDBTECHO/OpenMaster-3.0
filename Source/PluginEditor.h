#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"

namespace omui
{
    const juce::Colour background { 0xff0c0e11 };
    const juce::Colour bar        { 0xff13161b };
    const juce::Colour panel      { 0xff171a20 };
    const juce::Colour panelHi    { 0xff1f232a };
    const juce::Colour well       { 0xff0f1115 };
    const juce::Colour line       { 0xff2a2f38 };
    const juce::Colour text       { 0xffe9ecf1 };
    const juce::Colour dim        { 0xff8a929e };
    const juce::Colour faint      { 0xff4a515c };
    const juce::Colour accent     { 0xff36c9f6 };
    const juce::Colour accentDeep { 0xff1b7fb0 };
    const juce::Colour orange     { 0xffff8f3f };
    const juce::Colour good       { 0xff4fd68f };
    const juce::Colour warn       { 0xffffbe4d };
    const juce::Colour bad        { 0xffff5c5c };

    enum class Weight { regular, semibold, bold };
    juce::Font font (float height, Weight weight = Weight::regular);
    void drawCaps (juce::Graphics&, const juce::String&, juce::Rectangle<int>, juce::Justification, float height = 11.0f,
                   juce::Colour colour = dim, Weight weight = Weight::semibold);
}

//==============================================================================
class OMLookAndFeel : public juce::LookAndFeel_V4
{
public:
    OMLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                       int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
};

//==============================================================================
class Knob : public juce::Component
{
public:
    enum class Size { small, medium, large };

    Knob (OpenMasterProcessor&, const juce::String& paramId, Size size = Size::medium, const juce::String& labelOverride = {});
    void resized() override;
    void paint (juce::Graphics&) override;
    void parentHierarchyChanged() override { slider.sendLookAndFeelChange(); }

    juce::String getStatusText() const;
    const juce::String& getParamId() const noexcept { return paramId; }

private:
    OpenMasterProcessor& proc;
    juce::String paramId, labelText;
    Size size;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
class AnalyserView : public juce::Component
{
public:
    explicit AnalyserView (OpenMasterProcessor&);

    void update();
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::String getStatusText() const;

private:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;

    struct Node { const char* name; const char* freqId; const char* gainId; };
    static const Node nodes[4];

    juce::Rectangle<float> plotArea() const;
    float freqToX (float f) const;
    float xToFreq (float x) const;
    float specDbToY (float db) const;
    float eqDbToY (float db) const;
    float yToEqDb (float y) const;
    juce::Point<float> nodePosition (int node) const;
    int nodeAt (juce::Point<float>) const;
    float eqResponseDb (float freq) const;
    void analyse (om::AnalyserFeed& feed, std::vector<float>& smoothed);
    juce::Path spectrumPath (const std::vector<float>& bins, bool closed) const;

    OpenMasterProcessor& proc;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::vector<float> fftData, specIn, specOut;
    int dragNode = -1, hoverNode = -1;
};

//==============================================================================
class ChainStrip : public juce::Component
{
public:
    explicit ChainStrip (OpenMasterProcessor&);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    std::function<void (int)> onSelect;
    int selected = 1;
    juce::String getStatusText() const;

private:
    juce::Rectangle<float> tileBounds (int position) const;
    juce::Rectangle<float> powerBounds (int position) const;
    int positionAt (juce::Point<float>) const;
    float tileWidth() const;

    OpenMasterProcessor& proc;
    int pressedModule = -1, dragInsert = -1, hoverModule = -1;
    bool dragging = false;
    float dragX = 0.0f;
};

//==============================================================================
class ModulePanel : public juce::Component
{
public:
    explicit ModulePanel (OpenMasterProcessor&);

    void showModule (int module);
    int getModule() const noexcept { return module; }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    OpenMasterProcessor& proc;
    int module = -1;
    juce::ToggleButton power;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::Rectangle<int> meterArea;
};

//==============================================================================
class LoudnessPanel : public juce::Component
{
public:
    explicit LoudnessPanel (OpenMasterProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void parentHierarchyChanged() override { targetSlider.sendLookAndFeelChange(); }

private:
    OpenMasterProcessor& proc;
    juce::ComboBox targetBox;
    juce::Slider targetSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> targetAttachment;
    juce::TextButton learnButton { "LEARN" };
    juce::Rectangle<int> headArea, barArea, statArea, deliveryArea, learnInfoArea, platformArea, checkArea, versionArea;
    float grDisplay = 0.0f;
};

//==============================================================================
class OpenMasterEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit OpenMasterEditor (OpenMasterProcessor&);
    ~OpenMasterEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    /** Pulls fresh values from the processor (also called by the timer). */
    void refresh();

    static constexpr int baseWidth = 1280, baseHeight = 800;

private:
    class Content : public juce::Component
    {
    public:
        explicit Content (OpenMasterEditor& e) : owner (e) {}
        void paint (juce::Graphics&) override;
        void resized() override;
        OpenMasterEditor& owner;
    };

    void timerCallback() override { refresh(); }
    void layoutContent();
    void selectModule (int module);
    void showPresetMenu();
    void showMainMenu();
    void stepPreset (int delta);
    void saveChain();
    void loadChain();
    void updateStatus (juce::Component* hovered);
    juce::String presetTitle() const;

    OpenMasterProcessor& proc;
    OMLookAndFeel lnf;
    Content content { *this };

    // top bar
    juce::TextButton presetName;
    juce::OwnedArray<juce::Button> ownedIcons;
    std::array<juce::TextButton, OpenMasterProcessor::numSlots> versionButtons;
    juce::ToggleButton levelMatch { "LEVEL MATCH" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> levelMatchAttachment;

    AnalyserView analyser;
    ChainStrip chain;
    ModulePanel modulePanel;
    LoudnessPanel loudness;
    std::vector<std::unique_ptr<Knob>> macroKnobs;

    juce::Rectangle<int> topBar, analyserArea, chainArea, moduleArea, macroArea, rightArea, statusArea;
    juce::String statusText;
    juce::Component::SafePointer<juce::Component> hoveredComponent;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComponentBoundsConstrainer constrainer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OpenMasterEditor)
};
