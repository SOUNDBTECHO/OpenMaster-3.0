#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"

namespace omui
{
    // palette from the OPENMASTER 3D design spec
    const juce::Colour background { 0xff06090b };
    const juce::Colour graphite   { 0xff252a2e };
    const juce::Colour text       { 0xfff4f6f8 };
    const juce::Colour secondary  { 0xffbdc6ca };
    const juce::Colour cyan       { 0xff00e7fa };
    const juce::Colour amber      { 0xffff9f34 };
    const juce::Colour good       { 0xff35e48c };
    const juce::Colour warn       { 0xffffc04d };
    const juce::Colour bad        { 0xffff6967 };
    const juce::Colour bar        { 0xff101417 };
    const juce::Colour panel      { 0xff16191c };
    const juce::Colour panelHi    { 0xff22272b };
    const juce::Colour well       { 0xff080e10 };
    const juce::Colour line       { 0xff2a3237 };
    const juce::Colour dim        { 0xff8e989d };
    const juce::Colour faint      { 0xff4f585d };
    const juce::Colour accent     = cyan;
    const juce::Colour accentDeep { 0xff009eb9 };
    const juce::Colour orange     = amber;

    enum class Weight { regular, semibold, bold };
    struct TypefaceCache;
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
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;

private:
    // Keeps the embedded typefaces and the font cache alive for as long as the editor exists.
    juce::SharedResourcePointer<omui::TypefaceCache> typefaces;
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
    ~AnalyserView() override;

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

    /** Spectrum with the EQ curve, or the scrolling level / gain-reduction history. */
    void showDynamics (bool shouldShowDynamics);
    bool isShowingDynamics() const noexcept { return dynamics; }

private:
    void paintDynamics (juce::Graphics&);
    bool dynamics = false;

    static constexpr int numPoints = om::BandSpectrum::numPoints;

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
    void analyse (om::AnalyserFeed& feed, std::vector<float>& smoothed, bool addToAverage);
    void compareWithReference();
    void paintReference (juce::Graphics&);
    juce::Path spectrumPath (const std::vector<float>& bins, bool closed) const;

    OpenMasterProcessor& proc;
    om::BandSpectrum bands;
    std::vector<float> samples, power, specIn, specOut;

    // long-term average of the master against the reference
    std::vector<double> average;
    int averageCount = 0;
    std::shared_ptr<const om::ReferenceTrack> reference;
    std::vector<float> averageDb, referenceDb;
    std::array<float, 5> toneDifference {};
    int dragNode = -1, hoverNode = -1;
    bool soloing = false;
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
    void repaintMeters();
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
    void mouseDown (const juce::MouseEvent&) override;
    void parentHierarchyChanged() override { targetSlider.sendLookAndFeelChange(); }

private:
    OpenMasterProcessor& proc;
    juce::ComboBox targetBox;
    juce::Slider targetSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> targetAttachment;
    juce::TextButton learnButton { "LEARN" };
    juce::Rectangle<int> versionCell (int index) const;
    juce::Rectangle<int> headArea, barArea, statArea, deliveryArea, learnInfoArea, platformArea, checkArea, versionArea;
    float grDisplay = 0.0f;
};

//==============================================================================
class OpenMasterEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit OpenMasterEditor (OpenMasterProcessor&);
    ~OpenMasterEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    void selectModule (int module);

    // dropping an audio file anywhere loads it as the reference
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    /** Pulls fresh values from the processor (also called by the timer). */
    void refresh();

    static constexpr int baseWidth = 1586, baseHeight = 992;

private:
    class Content : public juce::Component
    {
    public:
        explicit Content (OpenMasterEditor& e) : owner (e) {}
        void paint (juce::Graphics&) override;
        void resized() override;
        void renderBackground (float scale);
        OpenMasterEditor& owner;
        juce::Image background;
        float backgroundScale = 0.0f;
    };

    void timerCallback() override { refresh(); }
    void layoutContent();
    void showPresetMenu();
    void showMainMenu();
    void showDitherMenu();
    void stepPreset (int delta);
    void saveChain();
    void loadChain();
    void chooseReference();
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

    // display tabs and listening keys above the graph, dither key in the gain section
    juce::TextButton spectrumTab { "SPECTRUM" }, dynamicsTab { "DYNAMICS" }, ditherKey;
    juce::ToggleButton bypassKey { "BYPASS" }, deltaKey { "DELTA" }, monoKey { "MONO" }, sideKey { "SIDE" }, referenceKey { "REF" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment; // after its button: must be destroyed first

    AnalyserView analyser;
    ChainStrip chain;
    ModulePanel modulePanel;
    LoudnessPanel loudness;
    std::vector<std::unique_ptr<Knob>> macroKnobs;

    juce::Rectangle<int> topBar, analyserArea, chainSection, chainArea, moduleArea, macroArea, gainArea, rightArea, statusArea;
    juce::String statusText;
    unsigned int refreshCounter = 0;
    juce::Component::SafePointer<juce::Component> hoveredComponent;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComponentBoundsConstrainer constrainer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OpenMasterEditor)
};
