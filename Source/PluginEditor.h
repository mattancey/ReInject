#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "PluginProcessor.h"

class ReInjectEditor : public juce::AudioProcessorEditor,
                       private juce::Timer
{
public:
    explicit ReInjectEditor (ReInjectAudioProcessor&);
    ~ReInjectEditor() override;

    void resized() override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Panel : public juce::Component
    {
        std::function<void (juce::Graphics&)> onPaint;
        void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); }
    };

    struct Knob   { juce::Slider slider; juce::Label label; std::unique_ptr<SliderAtt> att; };
    struct Combo  { juce::ComboBox box;  juce::Label label; std::unique_ptr<ComboAtt> att; };
    struct Toggle { juce::TextButton button; std::unique_ptr<ButtonAtt> att; };

    void addKnob   (const juce::String& id, const juce::String& text, juce::Colour colour, int x, int y, int w = 70);
    void addCombo  (const juce::String& id, const juce::String& text, int x, int y, int w);
    void addToggle (const juce::String& id, const juce::String& text, juce::Colour colour, int x, int y, int w, int h);
    void addStep   (int index, int x, int y, int w, int h);
    void drawSection (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title);
    void timerCallback() override;
    void refreshActiveStates();
    void randomiseScene();
    void loadPattern (int index);
    void undoRandomise();
    int selectedScene() const;

    static constexpr int kW = 1000;
    static constexpr int kH = 862;

    ReInjectAudioProcessor& proc;

    juce::LookAndFeel_V4 laf;
    Panel root;
    std::vector<std::unique_ptr<Knob>>   knobs;
    std::vector<std::unique_ptr<Combo>>  combos;
    std::vector<std::unique_ptr<Toggle>> toggles;
    std::array<std::unique_ptr<Knob>, ids::kNumSteps> stepSliders;
    std::array<juce::Rectangle<int>, ids::kNumSteps> stepRects;
    juce::TextButton panicButton { "PANIC" };
    juce::TooltipWindow tooltipWindow { this, 500 };
    std::array<juce::TextButton, 5> patternButtons;
    juce::Label patternLabel;
    juce::TextButton randomButton { "ALEATOIRE" };
    juce::TextButton undoButton { "Annuler" };
    std::array<float, ids::kNumSceneParams> undoValues {};
    int undoScene = -1;
    std::array<juce::TextButton, ids::kNumScenes> sceneButtons;

    std::map<juce::String, Knob*>  knobById;
    std::map<juce::String, Combo*> comboById;

    int lastStep = -1, lastRoot = -1;
    float lastMorph = -1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReInjectEditor)
};
