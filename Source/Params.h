#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ids
{
constexpr int kNumScenes      = 4;
constexpr int kNumSceneParams = 11;
constexpr int kNumSteps       = 16;

inline const char* const sceneKeys[kNumSceneParams]  = { "fb", "dens", "spread", "cut", "res", "drive", "pitch", "shift", "smear", "hold", "comb" };
inline const char* const sceneNames[kNumSceneParams] = { "Feedback", "Densite", "Spread", "Cutoff", "Reso", "Drive", "Pitch", "Shift", "Smear", "Gel", "Resonateur" };

inline juce::String scene (int param, int sceneIdx)
{
    return juce::String (sceneKeys[param]) + "_" + juce::String ("ABCD").substring (sceneIdx, sceneIdx + 1);
}

inline juce::String step (int i) { return "step" + juce::String (i + 1); }

// Valeurs d'usine des 4 scenes (ordre = sceneKeys). Chaque scene a un caractere different.
inline constexpr float sceneDefaults[kNumScenes][kNumSceneParams] =
{
    // fb    dens  spread cut     res   drive pitch shift smear hold  comb
    { 0.72f, 0.20f, 0.80f, 4500.f, 0.25f, 0.05f,  0.0f,   0.0f, 0.00f, 0.00f, 0.00f }, // A  PULSE      : echos polyrythmiques nets
    { 0.86f, 0.80f, 0.50f, 9000.f, 0.15f, 0.10f,  7.0f,   0.0f, 0.30f, 0.30f, 0.00f }, // B  SHIMMER    : spirale ascendante en quintes
    { 0.92f, 0.50f, 0.30f,  220.f, 0.55f, 0.15f,  0.0f,   0.0f, 0.15f, 0.20f, 1.00f }, // C  RESONATEUR : drone accorde (accord)
    { 0.93f, 0.90f, 0.60f, 1500.f, 0.40f, 0.35f, -5.0f,  40.0f, 0.50f, 0.80f, 0.30f }, // D  SPIRALE    : barber-pole sombre et fige
};

inline constexpr float stepDefaults[kNumSteps] =
    { 1.0f, 0.2f, 0.7f, 0.0f, 1.0f, 0.3f, 0.8f, 0.1f, 1.0f, 0.25f, 0.6f, 0.0f, 0.9f, 0.4f, 0.7f, 0.15f };

// Valeurs en "noires" (quarter notes) pour les divisions synchronisees
inline const juce::StringArray divNames { "1/16", "1/8T", "1/8", "1/4T", "1/8.", "1/4", "1/4.", "1/2", "1/2.", "1 mesure" };
inline constexpr double divQN[10] = { 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0 };

inline const juce::StringArray lfoDivNames { "1/16", "1/8", "1/4", "1/2", "1 mesure", "2 mesures", "4 mesures", "8 mesures" };
inline constexpr double lfoDivQN[8] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 };

inline const juce::StringArray seqDivNames { "1/32", "1/16", "1/8", "1/4" };
inline constexpr double seqDivQN[4] = { 0.125, 0.25, 0.5, 1.0 };

inline const juce::StringArray filterNames { "Passe-bas", "Passe-haut", "Passe-bande" };

// Polyrythmes : rapports des 4 lignes de retard par rapport a la division
inline const juce::StringArray patternNames { "Pointe 1:.75:1.5:.5", "Triolet", "Quinte 4:5:6:3", "Unisson (phasing)", "Long 1:2:3:4" };
inline constexpr float patternRatios[5][4] = {
    { 1.0f, 0.75f, 1.5f, 0.5f }, { 1.0f, 0.6667f, 1.3333f, 0.3333f }, { 1.0f, 1.25f, 1.5f, 0.75f },
    { 1.0f, 1.0f, 1.0f, 1.0f },  { 1.0f, 2.0f, 3.0f, 4.0f } };

// Accords des resonateurs (demi-tons par ligne)
inline const juce::StringArray chordNames { "Quinte", "Octaves", "Mineur", "Majeur", "Sus4", "Quartes", "Unisson" };
inline constexpr float chordSemis[7][4] = {
    { 0, 7, 12, 19 }, { 0, 12, 24, -12 }, { 0, 3, 7, 12 }, { 0, 4, 7, 12 },
    { 0, 5, 7, 12 },  { 0, 5, 10, 15 },   { 0, 0, 0, 0 } };
inline const juce::StringArray lfoShapeNames { "Sinus", "Triangle", "Dent de scie", "Carre", "Aleatoire lisse" };
} // namespace ids

//==============================================================================
inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    using FP = AudioParameterFloat;
    using Attr = AudioParameterFloatAttributes;

    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto pct  = [] (float v, int) { return String ((int) std::round (v * 100.0f)) + " %"; };
    auto spct = [] (float v, int) { return String ((int) std::round (v * 100.0f)) + " %"; };
    auto hz   = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String ((int) std::round (v)) + " Hz"; };
    auto hz2  = [] (float v, int) { return String (v, 2) + " Hz"; };
    auto db   = [] (float v, int) { return String (v, 1) + " dB"; };
    auto ms   = [] (float v, int) { return String ((int) std::round (v)) + " ms"; };
    auto semis = [] (float v, int) { return String (v, 1) + " st"; };
    auto shz  = [] (float v, int) { return String ((int) std::round (v)) + " Hz"; };
    auto num2 = [] (float v, int) { return String (v, 2); };
    auto offs = [] (float v, int) { return String (v >= 0.0f ? "+" : "") + String (v * 100.0f, 1) + " %"; };   // % d'un temps (noire)
    auto morphTxt = [] (float v, int)
    {
        const int a = juce::jlimit (0, 2, (int) std::floor (v));
        const float f = v - (float) a;
        const String names[] = { "A", "B", "C", "D" };
        if (f < 0.02f) return names[a];
        if (f > 0.98f) return names[a + 1];
        return names[a] + ">" + names[a + 1] + " " + String ((int) std::round (f * 100.0f)) + "%";
    };

    auto addF = [&] (const String& id, const String& name, float lo, float hi, float def, float skewCentre,
                     std::function<String (float, int)> fmt)
    {
        NormalisableRange<float> r (lo, hi);
        if (skewCentre > 0.0f)
            r.setSkewForCentre (skewCentre);
        p.push_back (std::make_unique<FP> (ParameterID { id, 1 }, name, r, def,
                                           Attr().withStringFromValueFunction (fmt)));
    };
    auto addB = [&] (const String& id, const String& name, bool def)
    {
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };
    auto addC = [&] (const String& id, const String& name, const StringArray& choices, int def)
    {
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, choices, def));
    };

    // ---- Global
    addF ("mix",    "Mix",        0.0f, 1.0f, 0.5f, 0.0f, pct);
    addF ("out",    "Sortie wet",   -24.0f, 12.0f, 0.0f, 0.0f, db);
    addF ("inject", "Injection",  0.0f, 1.5f, 0.8f, 0.0f, pct);
    addB ("sync",   "Sync tempo", true);
    addC ("div",    "Division",   ids::divNames, 2);
    addF ("time",   "Temps libre", 120.0f, 2000.0f, 375.0f, 500.0f, ms);
    addC ("ftype",  "Filtre boucle", ids::filterNames, 0);
    addC ("pattern", "Polyrythme", ids::patternNames, 0);
    addC ("chord",  "Accord resonateur", ids::chordNames, 0);
    addB ("quant",  "Notes justes", true);
    addF ("drift",  "Derive", 0.0f, 1.0f, 0.4f, 0.0f, pct);
    addF ("respire", "Respiration", -1.0f, 1.0f, 0.3f, 0.0f, spct);
    addF ("gate",   "Gate spectral", 0.0f, 1.0f, 0.0f, 0.0f, pct);
    addF ("tilt",   "Tilt spectral", -1.0f, 1.0f, 0.0f, 0.0f, spct);
    addF ("holdlo", "Gel bas",    40.0f, 18000.0f,   80.0f, 1000.0f, hz);
    addF ("holdhi", "Gel haut",   40.0f, 18000.0f, 12000.0f, 1000.0f, hz);
    addB ("seqon", "Sequenceur actif", true);
    addB ("lfoon", "LFO actif", true);
    addB ("rndon", "Random actif", true);
    addF ("width", "Largeur stereo", 0.0f, 1.0f, 0.5f, 0.0f, pct);
    addB ("fine", "Spectre fin (2048)", false);
    addB ("freeze",  "Freeze",  false);
    addB ("runaway", "Mode Runaway", false);
    addB ("panic",   "Panic",   false);
    addF ("morph",  "Morph",      0.0f, 3.0f, 0.0f, 0.0f, morphTxt);

    // ---- Scenes A-D
    for (int s = 0; s < ids::kNumScenes; ++s)
    {
        const String suffix = String (" ") + String ("ABCD").substring (s, s + 1);
        const auto* d = ids::sceneDefaults[s];
        addF (ids::scene (0, s), String (ids::sceneNames[0]) + suffix, 0.0f, 1.0f, d[0], 0.0f, pct);
        addF (ids::scene (1, s), String (ids::sceneNames[1]) + suffix, 0.0f, 1.0f, d[1], 0.0f, pct);
        addF (ids::scene (2, s), String (ids::sceneNames[2]) + suffix, 0.0f, 1.0f, d[2], 0.0f, pct);
        addF (ids::scene (3, s), String (ids::sceneNames[3]) + suffix, 40.0f, 18000.0f, d[3], 1000.0f, hz);
        addF (ids::scene (4, s), String (ids::sceneNames[4]) + suffix, 0.0f, 1.0f, d[4], 0.0f, pct);
        addF (ids::scene (5, s), String (ids::sceneNames[5]) + suffix, 0.0f, 1.0f, d[5], 0.0f, pct);
        addF (ids::scene (6, s), String (ids::sceneNames[6]) + suffix, -12.0f, 12.0f, d[6], 0.0f, semis);
        addF (ids::scene (7, s), String (ids::sceneNames[7]) + suffix, -400.0f, 400.0f, d[7], 0.0f, shz);
        addF (ids::scene (8, s), String (ids::sceneNames[8]) + suffix, 0.0f, 1.0f, d[8], 0.0f, pct);
        addF (ids::scene (9, s), String (ids::sceneNames[9]) + suffix, 0.0f, 1.0f, d[9], 0.0f, pct);
        addF (ids::scene (10, s), String (ids::sceneNames[10]) + suffix, 0.0f, 1.0f, d[10], 0.0f, pct);
    }

    // ---- Sequenceur
    addC ("seqdiv",   "Seq division", ids::seqDivNames, 1);
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "seqlen", 1 }, "Seq longueur", 1, 16, 16));
    addF ("seqglide", "Seq glide",    0.0f, 1.0f, 0.1f, 0.0f, pct);
    addF ("seqoffset", "Seq decalage", -0.25f, 0.25f, 0.0f, 0.0f, offs);
    addF ("seqgate",  "Seq > Injection", 0.0f, 1.0f, 0.7f, 0.0f, pct);
    addF ("seqout",   "Seq > Sortie",    0.0f, 1.0f, 0.0f, 0.0f, pct);
    addF ("seqcut",   "Seq > Cutoff",   -1.0f, 1.0f, 0.6f, 0.0f, spct);
    addF ("seqshift", "Seq > Shift",    -1.0f, 1.0f, 0.5f, 0.0f, spct);
    for (int i = 0; i < ids::kNumSteps; ++i)
        addF (ids::step (i), "Pas " + String (i + 1), 0.0f, 1.0f, ids::stepDefaults[i], 0.0f, pct);

    // ---- LFO
    addC ("lfoshape", "LFO forme",   ids::lfoShapeNames, 0);
    addB ("lfosync",  "LFO sync",    true);
    addC ("lfodiv",   "LFO division", ids::lfoDivNames, 4);
    addF ("lforate",  "LFO vitesse", 0.01f, 20.0f, 0.4f, 1.0f, hz2);
    addF ("lfooffset", "LFO decalage", -0.25f, 0.25f, 0.0f, 0.0f, offs);
    addF ("lfocut",   "LFO > Cutoff", -1.0f, 1.0f, 0.35f, 0.0f, spct);
    addF ("lfoshift", "LFO > Shift",  -1.0f, 1.0f, 0.0f, 0.0f, spct);
    addF ("lfotime",  "LFO > Temps",  -1.0f, 1.0f, 0.25f, 0.0f, spct);
    addF ("lfomorph", "LFO > Morph",  -1.0f, 1.0f, 0.0f, 0.0f, spct);

    // ---- Random walk
    addF ("rndrate",  "Random vitesse", 0.01f, 5.0f, 0.3f, 0.5f, num2);
    addF ("rndcut",   "Random > Cutoff", -1.0f, 1.0f, 0.0f, 0.0f, spct);
    addF ("rndshift", "Random > Shift",  -1.0f, 1.0f, 0.25f, 0.0f, spct);
    addF ("rndtime",  "Random > Temps",  -1.0f, 1.0f, 0.0f, 0.0f, spct);
    addF ("rndmorph", "Random > Morph",  -1.0f, 1.0f, 0.0f, 0.0f, spct);

    return { p.begin(), p.end() };
}
