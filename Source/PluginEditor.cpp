#include "PluginEditor.h"

namespace
{
const juce::Colour kBg      (0xff12141a);
const juce::Colour kPanel   (0xff1b1e26);
const juce::Colour kLine    (0xff2d313c);
const juce::Colour kText    (0xffd8dce6);
const juce::Colour kDim     (0xff7f8696);
const juce::Colour kTeal    (0xff35d6c4);
const juce::Colour kOrange  (0xffffa04d);
const juce::Colour kViolet  (0xffa78bfa);
const juce::Colour kRose    (0xffff6f91);
const juce::Colour kYellow  (0xffe8d44d);
const juce::Colour sceneColours[4] = { kTeal, kOrange, kViolet, kRose };
}

//==============================================================================
ReInjectEditor::ReInjectEditor (ReInjectAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    laf.setColour (juce::ComboBox::backgroundColourId, kPanel);
    laf.setColour (juce::ComboBox::outlineColourId, kLine);
    laf.setColour (juce::ComboBox::textColourId, kText);
    laf.setColour (juce::TextButton::buttonColourId, kPanel);
    laf.setColour (juce::TextButton::textColourOffId, kText);
    laf.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    laf.setColour (juce::Slider::textBoxTextColourId, kText);
    laf.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    laf.setColour (juce::Slider::rotarySliderOutlineColourId, kLine);
    laf.setColour (juce::Slider::trackColourId, kLine);
    laf.setColour (juce::Label::textColourId, kDim);

    root.setLookAndFeel (&laf);
    root.setBounds (0, 0, kW, kH);
    addAndMakeVisible (root);

    // ------------------------------------------------ GLOBAL
    const int gy = 56;
    const int kw = 64;
    addKnob ("mix",     "Mix",          kTeal,   20 + kw * 0, gy, kw);
    addKnob ("out",     "Volume wet",   kTeal,   20 + kw * 1, gy, kw);
    addKnob ("inject",  "Injection",    kTeal,   20 + kw * 2, gy, kw);
    addKnob ("time",    "Temps libre",  kTeal,   20 + kw * 3, gy, kw);
    addKnob ("width",   "Largeur",      kTeal,   20 + kw * 4, gy, kw);
    addKnob ("drift",   "Derive",       kViolet, 20 + kw * 5, gy, kw);
    addKnob ("respire", "Respiration",  kViolet, 20 + kw * 6, gy, kw);
    addKnob ("gate",    "Gate spectre", kYellow, 20 + kw * 7, gy, kw);
    addKnob ("tilt",    "Tilt spectre", kYellow, 20 + kw * 8, gy, kw);
    addKnob ("holdlo",  "Gel bas",      kYellow, 20 + kw * 9, gy, kw);
    addKnob ("holdhi",  "Gel haut",     kYellow, 20 + kw * 10, gy, kw);

    addCombo ("div",     "Division (sync)", 740, gy,      110);
    addCombo ("pattern", "Polyrythme",      860, gy,      110);
    addCombo ("ftype",   "Filtre boucle",   740, gy + 44, 110);
    addCombo ("chord",   "Accord resonateur", 860, gy + 44, 110);

    const int ty = 148;
    addToggle ("sync",    "Sync tempo", kTeal,   20,  ty, 96, 28);
    addToggle ("freeze",  "FREEZE",     kViolet, 124, ty, 96, 28);
    addToggle ("runaway", "Runaway",    kOrange, 228, ty, 96, 28);
    addToggle ("quant",   "Notes justes", kYellow, 324, ty, 106, 28);

    panicButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff7a1f2e));
    panicButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    panicButton.setBounds (436, ty, 80, 28);
    panicButton.setTooltip ("Vide completement la boucle de feedback");
    panicButton.onClick = [this]
    {
        if (auto* prm = proc.apvts.getParameter ("panic"))
            prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f);   // tout changement = vidage
    };
    root.addAndMakeVisible (panicButton);

    // interrupteurs des 3 modulations
    addToggle ("seqon", "SEQUENCEUR", kRose,   532, ty, 108, 28);
    addToggle ("lfoon", "LFO",        kTeal,   646, ty, 64,  28);
    addToggle ("rndon", "RANDOM",     kOrange, 716, ty, 84,  28);

    // ------------------------------------------------ SCENES
    for (int s = 0; s < ids::kNumScenes; ++s)
    {
        const int y = 218 + 84 * s;
        for (int k = 0; k < ids::kNumSceneParams; ++k)
            addKnob (ids::scene (k, s), ids::sceneNames[k], sceneColours[s], 44 + 68 * k, y);
    }
    addKnob ("morph", "MORPH  A > D", kTeal, 850, 290);

    randomButton.setColour (juce::TextButton::buttonColourId, kYellow.withAlpha (0.25f));
    randomButton.setColour (juce::TextButton::textColourOffId, kYellow);
    randomButton.setBounds (836, 392, 140, 32);
    randomButton.setTooltip ("Tire au hasard tous les reglages de la scene selectionnee");
    randomButton.onClick = [this] { randomiseScene(); };
    root.addAndMakeVisible (randomButton);

    undoButton.setBounds (836, 430, 140, 26);
    undoButton.setEnabled (false);
    undoButton.onClick = [this] { undoRandomise(); };
    root.addAndMakeVisible (undoButton);

    for (int s = 0; s < ids::kNumScenes; ++s)
    {
        auto& b = sceneButtons[(size_t) s];
        b.setButtonText (juce::String ("ABCD").substring (s, s + 1));
        b.setColour (juce::TextButton::buttonColourId, sceneColours[s].withAlpha (0.25f));
        b.setColour (juce::TextButton::textColourOffId, sceneColours[s]);
        b.setBounds (12, 218 + 84 * s + 28, 28, 28);
        b.onClick = [this, s]
        {
            if (auto* prm = proc.apvts.getParameter ("morph"))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) s));   // saute directement a cette scene
                prm->endChangeGesture();
            }
        };
        root.addAndMakeVisible (b);
    }

    // ------------------------------------------------ MODULATION
    const int my = 586;
    addCombo ("lfoshape", "Forme", 16, my, 82);
    addToggle ("lfosync", "Sync", kTeal, 102, my + 14, 46, 22);
    addCombo ("lfodiv", "Division", 152, my, 72);
    const int lw = 60;
    addKnob ("lforate",   "Vitesse",   kTeal, 232 + lw * 0, my, lw);
    addKnob ("lfooffset", "Decalage",  kTeal, 232 + lw * 1, my, lw);
    addKnob ("lfocut",    "> Cutoff",  kTeal, 232 + lw * 2, my, lw);
    addKnob ("lfoshift",  "> Shift",   kTeal, 232 + lw * 3, my, lw);
    addKnob ("lfotime",   "> Temps",   kTeal, 232 + lw * 4, my, lw);
    addKnob ("lfomorph",  "> Morph",   kTeal, 232 + lw * 5, my, lw);

    addKnob ("rndrate",  "Vitesse",   kOrange, 626 + 70 * 0, my);
    addKnob ("rndcut",   "> Cutoff",  kOrange, 626 + 70 * 1, my);
    addKnob ("rndshift", "> Shift",   kOrange, 626 + 70 * 2, my);
    addKnob ("rndtime",  "> Temps",   kOrange, 626 + 70 * 3, my);
    addKnob ("rndmorph", "> Morph",   kOrange, 626 + 70 * 4, my);

    // ------------------------------------------------ SEQUENCEUR
    const int sy = 694;
    addCombo ("seqdiv", "Division pas", 20, sy + 6, 90);
    addKnob ("seqlen",   "Longueur",     kRose, 120, sy);
    addKnob ("seqglide", "Glide",        kRose, 190, sy);
    addKnob ("seqgate",  "> Injection",  kRose, 260, sy);
    addKnob ("seqout",   "> Sortie",     kRose, 330, sy);
    addKnob ("seqcut",   "> Cutoff/note", kRose, 120, sy + 74);
    addKnob ("seqshift", "> Shift",      kRose, 190, sy + 74);
    addKnob ("seqoffset", "Decalage",    kRose, 260, sy + 74);

    // banque de 5 motifs : le 1 est le motif d'origine
    {
        auto* lab = &patternLabel;
        lab->setText ("Banque de motifs", juce::dontSendNotification);
        lab->setFont (juce::FontOptions (11.0f));
        lab->setBounds (18, sy + 48, 100, 14);
        root.addAndMakeVisible (lab);

        static const char* tips[5] = { "1 - Pouls (motif d'origine)", "2 - Tresillo (3+3+3+3+2+2)", "3 - Polymetre 12 pas (derive contre la mesure)",
                                       "4 - Vague (gonfle et retombe, avec glide)", "5 - Contretemps (accents sur les off-beats)" };
        for (int i = 0; i < 5; ++i)
        {
            auto& b = patternButtons[(size_t) i];
            b.setButtonText (juce::String (i + 1));
            b.setColour (juce::TextButton::buttonColourId, kRose.withAlpha (0.22f));
            b.setColour (juce::TextButton::textColourOffId, kRose);
            b.setTooltip (tips[i]);
            b.setBounds (20 + 34 * (i % 3), sy + 66 + 32 * (i / 3), 30, 26);
            b.onClick = [this, i] { loadPattern (i); };
            root.addAndMakeVisible (b);
        }
    }

    for (int i = 0; i < ids::kNumSteps; ++i)
        addStep (i, 410 + 36 * i + 3, 700, 30, 122);

    // ------------------------------------------------ dessin du fond
    root.onPaint = [this] (juce::Graphics& g)
    {
        g.fillAll (kBg);

        g.setColour (kTeal);
        g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
        g.drawText ("REINJECT", 20, 6, 200, 30, juce::Justification::centredLeft);
        g.setColour (kDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("reseau de feedback (FDN)  x  boucle spectrale (FFT)  -  rythmique", 160, 10, 600, 24,
                    juce::Justification::centredLeft);

        drawSection (g, { 10, 40, 980, 144 }, "GLOBAL  -  rythme, derive, respiration, spectre");
        drawSection (g, { 10, 192, 980, 362 }, "SCENES  A PULSE  /  B SHIMMER  /  C RESONATEUR  /  D SPIRALE  -  le MORPH interpole entre elles");
        drawSection (g, { 10, 568, 590, 100 }, "LFO");
        drawSection (g, { 610, 568, 380, 100 }, "RANDOM WALK");
        drawSection (g, { 10, 676, 980, 176 }, "SEQUENCEUR DE PARAMETRES  (synchronise au tempo)");

        // scene(s) actuellement entendue(s) : plus la ligne est lumineuse, plus elle pese dans le son
        const float morph = proc.morphPos.load();
        for (int s = 0; s < ids::kNumScenes; ++s)
        {
            const float w = juce::jmax (0.0f, 1.0f - std::fabs (morph - (float) s));
            if (w > 0.01f)
            {
                g.setColour (sceneColours[s].withAlpha (0.20f * w));
                g.fillRoundedRectangle (12.0f, (float) (218 + 84 * s - 2), 790.0f, 82.0f, 6.0f);
                g.setColour (sceneColours[s].withAlpha (0.8f * w));
                g.fillRect (10, 218 + 84 * s - 2, 3, 82);
            }
        }

        // racine du resonateur
        {
            static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int midi = proc.rootMidi.load();
            g.setColour (kYellow);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (juce::String ("Racine : ") + names[((midi % 12) + 12) % 12] + juce::String (midi / 12 - 1)
                            + (proc.apvts.getRawParameterValue ("quant")->load() > 0.5f ? " (juste)" : " (libre)"),
                        806, 148, 186, 28, juce::Justification::centredLeft);
        }

        // pas du sequenceur
        const int cur = proc.currentStep.load();
        g.setFont (juce::FontOptions (10.0f));
        for (int i = 0; i < ids::kNumSteps; ++i)
        {
            auto r = stepRects[(size_t) i].expanded (3, 3);
            g.setColour (i == cur ? kRose.withAlpha (0.35f) : kLine.withAlpha (0.5f));
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour (i == cur ? kRose : kDim);
            g.drawText (juce::String (i + 1), r.getX(), r.getBottom() + 1, r.getWidth(), 12, juce::Justification::centred);
        }
    };

    setResizable (true, true);
    setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
    getConstrainer()->setFixedAspectRatio ((double) kW / (double) kH);
    setSize (kW, kH);

    startTimerHz (25);
}

ReInjectEditor::~ReInjectEditor()
{
    stopTimer();
    root.setLookAndFeel (nullptr);
}

void ReInjectEditor::resized()
{
    root.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kW));
}

void ReInjectEditor::timerCallback()
{
    refreshActiveStates();

    const int cur = proc.currentStep.load();
    if (cur != lastStep)
    {
        lastStep = cur;
        root.repaint (400, 688, 600, 170);
    }

    const float morph = proc.morphPos.load();
    if (std::fabs (morph - lastMorph) > 0.01f)
    {
        lastMorph = morph;
        randomButton.setButtonText (juce::String ("ALEATOIRE  ") + juce::String ("ABCD").substring (selectedScene(), selectedScene() + 1));
        root.repaint (0, 192, 810, 364);
    }

    const int rootNote = proc.rootMidi.load();
    if (rootNote != lastRoot)
    {
        lastRoot = rootNote;
        root.repaint (800, 144, 190, 36);
    }
}

//==============================================================================
void ReInjectEditor::drawSection (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    g.setColour (kPanel);
    g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (kLine);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (kDim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (title, r.getX() + 10, r.getY() + 2, r.getWidth() - 20, 14, juce::Justification::centredLeft);
}

void ReInjectEditor::addKnob (const juce::String& id, const juce::String& text, juce::Colour colour, int x, int y, int w)
{
    auto k = std::make_unique<Knob>();

    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, w - 4, 14);
    k->slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    k->slider.setColour (juce::Slider::thumbColourId, colour);
    k->slider.setBounds (x, y + 14, w, 66);
    k->slider.setDoubleClickReturnValue (true, proc.apvts.getParameter (id)->convertFrom0to1 (
                                                   proc.apvts.getParameter (id)->getDefaultValue()));

    k->label.setText (text, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (juce::FontOptions (11.0f));
    k->label.setBounds (x - 4, y, w + 8, 14);

    root.addAndMakeVisible (k->slider);
    root.addAndMakeVisible (k->label);
    k->att = std::make_unique<SliderAtt> (proc.apvts, id, k->slider);
    knobById[id] = k.get();
    knobs.push_back (std::move (k));
}

void ReInjectEditor::addCombo (const juce::String& id, const juce::String& text, int x, int y, int w)
{
    auto c = std::make_unique<Combo>();

    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
        c->box.addItemList (choice->choices, 1);

    c->box.setBounds (x, y + 15, w, 22);
    c->label.setText (text, juce::dontSendNotification);
    c->label.setFont (juce::FontOptions (11.0f));
    c->label.setBounds (x - 2, y, w + 20, 14);

    root.addAndMakeVisible (c->box);
    root.addAndMakeVisible (c->label);
    c->att = std::make_unique<ComboAtt> (proc.apvts, id, c->box);
    comboById[id] = c.get();
    combos.push_back (std::move (c));
}

void ReInjectEditor::addToggle (const juce::String& id, const juce::String& text, juce::Colour colour,
                                int x, int y, int w, int h)
{
    auto t = std::make_unique<Toggle>();
    t->button.setButtonText (text);
    t->button.setClickingTogglesState (true);
    t->button.setColour (juce::TextButton::buttonOnColourId, colour);
    t->button.setBounds (x, y, w, h);

    root.addAndMakeVisible (t->button);
    t->att = std::make_unique<ButtonAtt> (proc.apvts, id, t->button);
    toggles.push_back (std::move (t));
}

void ReInjectEditor::addStep (int index, int x, int y, int w, int h)
{
    auto k = std::make_unique<Knob>();
    k->slider.setSliderStyle (juce::Slider::LinearBarVertical);
    k->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    k->slider.setColour (juce::Slider::trackColourId, kRose);
    k->slider.setColour (juce::Slider::backgroundColourId, kBg);
    k->slider.setPopupDisplayEnabled (true, true, this);
    k->slider.setBounds (x, y, w, h);
    stepRects[(size_t) index] = { x, y, w, h };

    root.addAndMakeVisible (k->slider);
    k->att = std::make_unique<SliderAtt> (proc.apvts, ids::step (index), k->slider);
    stepSliders[(size_t) index] = std::move (k);
}

void ReInjectEditor::refreshActiveStates()
{
    auto flag = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load() > 0.5f; };
    auto dimKnob = [this] (const char* id, bool active, const char* inactiveText = nullptr, const char* activeText = nullptr)
    {
        if (auto it = knobById.find (id); it != knobById.end())
        {
            it->second->slider.setAlpha (active ? 1.0f : 0.3f);
            it->second->label.setAlpha (active ? 1.0f : 0.5f);
            if (inactiveText != nullptr)
                it->second->label.setText (active ? activeText : inactiveText, juce::dontSendNotification);
        }
    };
    auto dimCombo = [this] (const char* id, bool active, const char* inactiveText = nullptr, const char* activeText = nullptr)
    {
        if (auto it = comboById.find (id); it != comboById.end())
        {
            it->second->box.setAlpha (active ? 1.0f : 0.3f);
            it->second->label.setAlpha (active ? 1.0f : 0.5f);
            if (inactiveText != nullptr)
                it->second->label.setText (active ? activeText : inactiveText, juce::dontSendNotification);
        }
    };

    const bool sync = flag ("sync");
    dimKnob ("time", ! sync, "inactif (sync)", "Temps libre");
    dimCombo ("div", sync, "inactive (libre)", "Division (sync)");

    const bool lfoOn = flag ("lfoon"), lfoSync = flag ("lfosync");
    for (auto* id : { "lfocut", "lfoshift", "lfotime", "lfomorph" }) dimKnob (id, lfoOn);
    dimKnob ("lforate", lfoOn && ! lfoSync);
    dimKnob ("lfooffset", lfoOn && lfoSync);
    dimCombo ("lfodiv", lfoOn && lfoSync);
    dimCombo ("lfoshape", lfoOn);

    const bool rndOn = flag ("rndon");
    for (auto* id : { "rndrate", "rndcut", "rndshift", "rndtime", "rndmorph" }) dimKnob (id, rndOn);

    const bool seqOn = flag ("seqon");
    for (auto* id : { "seqlen", "seqglide", "seqgate", "seqout", "seqcut", "seqshift", "seqoffset" }) dimKnob (id, seqOn);
    dimCombo ("seqdiv", seqOn);
    for (auto& s : stepSliders) if (s != nullptr) s->slider.setAlpha (seqOn ? 1.0f : 0.3f);
}

int ReInjectEditor::selectedScene() const
{
    return juce::jlimit (0, ids::kNumScenes - 1, (int) std::lround (proc.morphPos.load()));
}

void ReInjectEditor::randomiseScene()
{
    const int s = selectedScene();
    auto& rng = juce::Random::getSystemRandom();

    // memorise pour pouvoir annuler
    for (int k = 0; k < ids::kNumSceneParams; ++k)
        undoValues[(size_t) k] = proc.apvts.getParameter (ids::scene (k, s))->getValue();
    undoScene = s;
    undoButton.setEnabled (true);

    auto setReal = [this, s] (int k, float real)
    {
        if (auto* p = proc.apvts.getParameter (ids::scene (k, s)))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (real));
            p->endChangeGesture();
        }
    };
    auto uni = [&rng] (float lo, float hi) { return lo + (hi - lo) * rng.nextFloat(); };

    static const float pitches[] = { -12.0f, -7.0f, -5.0f, 0.0f, 0.0f, 0.0f, 3.0f, 5.0f, 7.0f, 7.0f, 12.0f };

    setReal (0, uni (0.25f, 0.95f));                                         // feedback
    setReal (1, uni (0.0f, 1.0f));                                           // densite
    setReal (2, uni (0.0f, 1.0f));                                           // spread
    setReal (3, 100.0f * std::pow (80.0f, rng.nextFloat()));                 // cutoff : 100 Hz .. 8 kHz (echelle log)
    setReal (4, uni (0.0f, 0.9f));                                           // reso
    setReal (5, uni (0.0f, 0.6f));                                           // drive
    setReal (6, pitches[rng.nextInt ((int) (sizeof (pitches) / sizeof (pitches[0])))]);   // pitch : intervalles musicaux
    setReal (7, rng.nextFloat() < 0.5f ? 0.0f : uni (-120.0f, 120.0f));      // shift : une fois sur deux, aucun
    setReal (8, uni (0.0f, 0.7f));                                           // smear
    setReal (9, uni (0.0f, 0.6f));                                           // gel
    setReal (10, rng.nextFloat() < 0.4f ? 0.0f : uni (0.2f, 1.0f));          // resonateur
}

void ReInjectEditor::undoRandomise()
{
    if (undoScene < 0)
        return;
    for (int k = 0; k < ids::kNumSceneParams; ++k)
        if (auto* p = proc.apvts.getParameter (ids::scene (k, undoScene)))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (undoValues[(size_t) k]);
            p->endChangeGesture();
        }
    undoButton.setEnabled (false);
    undoScene = -1;
}

//==============================================================================
// Banque de motifs du sequenceur : valeurs des 16 pas, longueur, glide
namespace
{
struct PatternDef { const char* name; int length; float glide; float steps[16]; };

const PatternDef kPatterns[5] =
{
    // 1  POULS : le motif d'origine. Un accent tous les 4 pas, notes fantomes entre, deux silences : respiration reguliere.
    { "Pouls", 16, 0.10f, { 1.0f, 0.2f, 0.7f, 0.0f,   1.0f, 0.3f, 0.8f, 0.1f,   1.0f, 0.25f, 0.6f, 0.0f,   0.9f, 0.4f, 0.7f, 0.15f } },

    // 2  TRESILLO : 3+3+3+3+2+2. Les accents tombent en decalage de la pulsation : balancement qui tourne sur lui-meme.
    { "Tresillo", 16, 0.10f, { 1.0f, 0.15f, 0.25f,   0.85f, 0.15f, 0.25f,   0.8f, 0.10f, 0.20f,   0.9f, 0.15f, 0.25f,   0.85f, 0.20f,   0.7f, 0.20f } },

    // 3  POLYMETRE 12 : 12 pas contre une mesure de 16. Le motif se decale a chaque tour et ne retombe sur le temps fort
    //    qu'apres 4 mesures : c'est le coeur de l'effet hypnotique.
    { "Polymetre 12", 12, 0.15f, { 1.0f, 0.3f, 0.6f, 0.15f,   0.9f, 0.25f, 0.55f, 0.1f,   0.8f, 0.35f, 0.5f, 0.1f,   0.0f, 0.0f, 0.0f, 0.0f } },

    // 4  VAGUE : l'energie gonfle et retombe sur deux mesures (deux sommets de hauteurs differentes) ; le glide la rend fluide.
    { "Vague", 16, 0.70f, { 0.20f, 0.35f, 0.55f, 0.80f,   1.00f, 0.80f, 0.60f, 0.40f,   0.25f, 0.40f, 0.60f, 0.85f,   0.95f, 0.70f, 0.45f, 0.30f } },

    // 5  CONTRETEMPS : accents sur les off-beats (pas 3, 7, 11, 15), temps forts tres doux : pulsation en creux, style dub.
    { "Contretemps", 16, 0.05f, { 0.30f, 0.05f, 1.00f, 0.10f,   0.25f, 0.05f, 0.90f, 0.15f,   0.30f, 0.05f, 1.00f, 0.10f,   0.25f, 0.05f, 0.80f, 0.20f } },
};
}

void ReInjectEditor::loadPattern (int index)
{
    const auto& pat = kPatterns[juce::jlimit (0, 4, index)];

    auto setReal = [this] (const juce::String& id, float real)
    {
        if (auto* p = proc.apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (real));
            p->endChangeGesture();
        }
    };

    for (int i = 0; i < ids::kNumSteps; ++i)
        setReal (ids::step (i), pat.steps[i]);
    setReal ("seqlen", (float) pat.length);
    setReal ("seqglide", pat.glide);

    patternLabel.setText (juce::String ("Motif : ") + pat.name, juce::dontSendNotification);
}
