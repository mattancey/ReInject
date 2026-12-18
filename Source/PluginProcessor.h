#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <array>

#include "DSP.h"
#include "Params.h"

class ReInjectAudioProcessor : public juce::AudioProcessor
{
public:
    ReInjectAudioProcessor();
    ~ReInjectAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "ReInject"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // pour l'affichage (lu par l'editeur)
    std::atomic<int> currentStep { 0 };
    std::atomic<float> morphPos { 0.0f };   // position de morph reellement utilisee (0..3)
    std::atomic<int> rootMidi { 57 };       // racine du resonateur (note MIDI)

private:
    static constexpr int kCtrlBlock = 32;     // les modulations sont recalculees toutes les 32 echantillons
    static constexpr float kMaxDelaySec = 7.5f;

    void clearAll();
    void controlTick (int n, double qn);

    std::atomic<float>* P (const juce::String& id) const { return apvts.getRawParameterValue (id); }

    // pointeurs vers les parametres
    std::atomic<float>* pMix = nullptr; std::atomic<float>* pOut = nullptr; std::atomic<float>* pInject = nullptr;
    std::atomic<float>* pSync = nullptr; std::atomic<float>* pDiv = nullptr; std::atomic<float>* pTime = nullptr;
    std::atomic<float>* pFType = nullptr; std::atomic<float>* pTilt = nullptr;
    std::atomic<float>* pHoldLo = nullptr; std::atomic<float>* pHoldHi = nullptr;
    std::atomic<float>* pFreeze = nullptr; std::atomic<float>* pRunaway = nullptr; std::atomic<float>* pPanic = nullptr;
    std::atomic<float>* pMorph = nullptr;
    std::atomic<float>* pPattern = nullptr; std::atomic<float>* pChord = nullptr; std::atomic<float>* pQuant = nullptr;
    std::atomic<float>* pSeqOn = nullptr; std::atomic<float>* pLfoOn = nullptr; std::atomic<float>* pRndOn = nullptr; std::atomic<float>* pWidth = nullptr;
    std::atomic<float>* pFine = nullptr;
    std::atomic<float>* pDrift = nullptr; std::atomic<float>* pRespire = nullptr; std::atomic<float>* pGate = nullptr;
    std::atomic<float>* pScene[ids::kNumScenes][ids::kNumSceneParams] {};
    std::atomic<float>* pSeqDiv = nullptr; std::atomic<float>* pSeqLen = nullptr; std::atomic<float>* pSeqGlide = nullptr;
    std::atomic<float>* pSeqGate = nullptr; std::atomic<float>* pSeqOut = nullptr;
    std::atomic<float>* pSeqOffset = nullptr; std::atomic<float>* pLfoOffset = nullptr;
    std::atomic<float>* pSeqCut = nullptr; std::atomic<float>* pSeqShift = nullptr;
    std::atomic<float>* pStep[ids::kNumSteps] {};
    std::atomic<float>* pLfoShape = nullptr; std::atomic<float>* pLfoSync = nullptr; std::atomic<float>* pLfoDiv = nullptr;
    std::atomic<float>* pLfoRate = nullptr; std::atomic<float>* pLfoCut = nullptr; std::atomic<float>* pLfoShift = nullptr;
    std::atomic<float>* pLfoTime = nullptr; std::atomic<float>* pLfoMorph = nullptr;
    std::atomic<float>* pRndRate = nullptr; std::atomic<float>* pRndCut = nullptr; std::atomic<float>* pRndShift = nullptr;
    std::atomic<float>* pRndTime = nullptr; std::atomic<float>* pRndMorph = nullptr;

    // etat DSP
    double sr = 44100.0;
    float maxDelaySamples = 1000.0f;
    std::array<rj::DelayLine, rj::kNumLines> delays;
    std::array<rj::Comb, rj::kNumLines> combs;
    std::array<rj::PitchShifter, rj::kNumLines> pitchers;
    std::array<rj::AllPass, rj::kNumLines> ap1, ap2;
    std::array<rj::SVF, rj::kNumLines> svf;
    std::array<rj::SpectralStageT<10>, rj::kNumLines> specN;   // resolution "nette"  (1024 : precise dans le temps)
    std::array<rj::SpectralStageT<11>, rj::kNumLines> specF;   // resolution "fine"   (2048 : precise en frequence)
    bool fineMode = false, lastFine = false;
    std::array<float, rj::kNumLines> dcX {}, dcY {};
    float dcR = 0.999f;

    // valeurs de controle (mises a jour toutes les 32 echantillons)
    std::array<float, rj::kNumLines> dtTarget {}, dtSmooth {}, modCur {}, modStep {}, combDelay {}, combDelaySm {},
                                     pitchRatio {}, pitchMix {};
    std::array<double, rj::kNumLines> driftPh {};
    float dtCoef = 0.001f;
    float rotC = 1.0f, rotS = 0.0f, limitL = 1.0f, apG = 0.0f, holdMixV = 1.0f, injG = 0.0f, injStep = 0.0f, outG = 1.0f, outStep = 0.0f;
    float wetNorm = 3.0f, combC = 0.9f, combMix = 0.0f, resAmt = 0.0f, filterNorm = 1.0f, tapGain = 1.0f;
    float respire = 0.0f, envFollow = 0.0f, envAtk = 0.01f, envRel = 0.0001f, respSm = 0.0f;
    int pitchWindow = 2000;
    std::array<float, rj::kNumLines> fbGi {}, fbStepi {}, panL {}, panR {};
    int filterType = 0;

    // valeurs lissees des parametres de scene
    float sFb = 0.7f, sDens = 0.3f, sSpread = 0.5f, sCut = 3000.0f, sRes = 0.2f, sDrive = 0.1f,
          sPitch = 0.0f, sShift = 0.0f, sSmear = 0.0f, sHold = 0.0f, sComb = 0.0f;
    bool firstTick = true;

    // modulateurs
    double lfoFree = 0.0;
    float rndVal = 0.0f;
    float seqSm = 0.0f;
    juce::Random rng;

    // horloge
    double internalQN = 0.0;
    double bpm = 120.0;
    float lastPanic = 0.0f;
    int panicHold = 0;
};
