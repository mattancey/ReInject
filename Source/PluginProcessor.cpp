#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
static float hashNoise (int n) noexcept
{
    uint32_t x = (uint32_t) n * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    x = (x >> 22u) ^ x;
    return (float) x / 2147483648.0f - 1.0f;   // -1 .. 1
}

static float lfoShapeValue (int shape, double phase, int lineSeed) noexcept
{
    const double cyc = std::floor (phase);
    const float f = (float) (phase - cyc);

    switch (shape)
    {
        case 0:  return std::sin (juce::MathConstants<float>::twoPi * f);
        case 1:  return f < 0.5f ? 4.0f * f - 1.0f : 3.0f - 4.0f * f;
        case 2:  return 2.0f * f - 1.0f;
        case 3:  return f < 0.5f ? 1.0f : -1.0f;
        default:
        {
            const int c = (int) cyc;
            const float a = hashNoise (c * 7 + lineSeed * 131);
            const float b = hashNoise ((c + 1) * 7 + lineSeed * 131);
            const float t = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * f);
            return a + (b - a) * t;
        }
    }
}

//==============================================================================
ReInjectAudioProcessor::ReInjectAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createParameterLayout())
{
    pMix = P ("mix"); pOut = P ("out"); pInject = P ("inject");
    pSync = P ("sync"); pDiv = P ("div"); pTime = P ("time");
    pFType = P ("ftype"); pTilt = P ("tilt"); pHoldLo = P ("holdlo"); pHoldHi = P ("holdhi");
    pPattern = P ("pattern"); pChord = P ("chord"); pQuant = P ("quant");
    pSeqOn = P ("seqon"); pLfoOn = P ("lfoon"); pRndOn = P ("rndon"); pWidth = P ("width");
    pFine = P ("fine");
    pDrift = P ("drift"); pRespire = P ("respire"); pGate = P ("gate");
    pFreeze = P ("freeze"); pRunaway = P ("runaway"); pPanic = P ("panic"); pMorph = P ("morph");

    for (int s = 0; s < ids::kNumScenes; ++s)
        for (int k = 0; k < ids::kNumSceneParams; ++k)
            pScene[s][k] = P (ids::scene (k, s));

    pSeqDiv = P ("seqdiv"); pSeqLen = P ("seqlen"); pSeqGlide = P ("seqglide");
    pSeqOffset = P ("seqoffset"); pLfoOffset = P ("lfooffset");
    pSeqGate = P ("seqgate"); pSeqOut = P ("seqout"); pSeqCut = P ("seqcut"); pSeqShift = P ("seqshift");
    for (int i = 0; i < ids::kNumSteps; ++i)
        pStep[i] = P (ids::step (i));

    pLfoShape = P ("lfoshape"); pLfoSync = P ("lfosync"); pLfoDiv = P ("lfodiv"); pLfoRate = P ("lforate");
    pLfoCut = P ("lfocut"); pLfoShift = P ("lfoshift"); pLfoTime = P ("lfotime"); pLfoMorph = P ("lfomorph");
    pRndRate = P ("rndrate"); pRndCut = P ("rndcut"); pRndShift = P ("rndshift");
    pRndTime = P ("rndtime"); pRndMorph = P ("rndmorph");
}

bool ReInjectAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == layouts.getMainOutputChannelSet();
}

void ReInjectAudioProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    pitchWindow = (int) (0.05 * sr);
    envAtk = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
    envRel = 1.0f - std::exp (-1.0f / (0.30f * (float) sr));
    maxDelaySamples = (float) (kMaxDelaySec * sr) - 4.0f;

    for (int i = 0; i < rj::kNumLines; ++i)
    {
        delays[(size_t) i].prepare ((int) (kMaxDelaySec * sr) + 8);
        combs[(size_t) i].prepare ((int) (sr / 20.0) + 16);
        specN[(size_t) i].prepare (sr);
        specF[(size_t) i].prepare (sr);
        pitchers[(size_t) i].prepare (pitchWindow);
        static const double apMs1[4] = { 5.3, 5.9, 6.7, 7.3 };
        static const double apMs2[4] = { 8.9, 10.1, 11.3, 12.7 };
        ap1[(size_t) i].prepare ((int) (apMs1[i] * 0.001 * sr));
        ap2[(size_t) i].prepare ((int) (apMs2[i] * 0.001 * sr));
    }

    dtCoef = 1.0f - std::exp (-1.0f / (0.08f * (float) sr));
    dcR = 1.0f - juce::MathConstants<float>::twoPi * 5.0f / (float) sr;

    clearAll();
    firstTick = true;
    lastPanic = pPanic->load();
    panicHold = 0;
}

void ReInjectAudioProcessor::clearAll()
{
    for (int i = 0; i < rj::kNumLines; ++i)
    {
        delays[(size_t) i].clear();
        combs[(size_t) i].clear();
        pitchers[(size_t) i].clear();
        ap1[(size_t) i].clear();
        ap2[(size_t) i].clear();
        svf[(size_t) i].reset();
        specN[(size_t) i].reset();
        specF[(size_t) i].reset();
        dcX[(size_t) i] = 0.0f;
        dcY[(size_t) i] = 0.0f;
    }
}

//==============================================================================
void ReInjectAudioProcessor::controlTick (int n, double qn)
{
    const double dt = (double) n / sr;
    const float nf = (float) n;

    // ------------------------------------------------ sequenceur
    const int len = juce::jlimit (1, ids::kNumSteps, (int) std::lround (pSeqLen->load()));
    const double stepQN = ids::seqDivQN[juce::jlimit (0, 3, (int) pSeqDiv->load())];
    // decalage fin (+/- 1/4 de temps) : positif = le motif arrive plus tard. Sert a caler le sequenceur sur le groove.
    const double qnSeq = qn - (double) pSeqOffset->load();
    const long long si = (long long) std::floor (qnSeq / stepQN);
    const int step = (int) (((si % len) + len) % len);
    currentStep.store (step);

    const float stepTarget = pStep[step]->load();
    const float glide = pSeqGlide->load();
    const float tau = 0.001f + glide * glide * 0.25f;
    const float seqCoef = 1.0f - std::exp (-(float) dt / tau);
    if (firstTick) seqSm = stepTarget; else seqSm += seqCoef * (stepTarget - seqSm);
    const bool seqOn = pSeqOn->load() > 0.5f;
    const bool lfoOn = pLfoOn->load() > 0.5f;
    const bool rndOn = pRndOn->load() > 0.5f;
    const float seqBi  = seqOn ? 2.0f * seqSm - 1.0f : 0.0f;
    const float seqLow = seqOn ? 1.0f - seqSm : 0.0f;       // 0 = pas de gate quand le sequenceur est coupe

    // ------------------------------------------------ LFO
    double lfoPhase;
    if (pLfoSync->load() > 0.5f)
        lfoPhase = (qn - (double) pLfoOffset->load()) / ids::lfoDivQN[juce::jlimit (0, 7, (int) pLfoDiv->load())];
    else
    {
        lfoFree = std::fmod (lfoFree + (double) pLfoRate->load() * dt, 65536.0);
        lfoPhase = lfoFree;
    }
    const int shape = (int) pLfoShape->load();
    std::array<float, rj::kNumLines> lfo {};
    for (int i = 0; i < rj::kNumLines; ++i)
        lfo[(size_t) i] = lfoOn ? lfoShapeValue (shape, lfoPhase + 0.25 * i, i) : 0.0f;

    // ------------------------------------------------ random walk
    {
        const float rate = pRndRate->load();
        rndVal += (rng.nextFloat() * 2.0f - 1.0f) * (float) std::sqrt (dt) * rate * 3.0f;
        if (rndVal > 1.0f)  rndVal = 2.0f - rndVal;
        if (rndVal < -1.0f) rndVal = -2.0f - rndVal;
        rndVal = juce::jlimit (-1.0f, 1.0f, rndVal);
    }
    const float rndEff = rndOn ? rndVal : 0.0f;

    // ------------------------------------------------ morph entre scenes
    float morph = pMorph->load() + 1.5f * (pLfoMorph->load() * lfo[0] + pRndMorph->load() * rndEff);
    morph = juce::jlimit (0.0f, 3.0f, morph);
    morphPos.store (morph);
    const int sa = juce::jmin (2, (int) morph);
    const float sf = morph - (float) sa;

    float v[ids::kNumSceneParams];
    for (int k = 0; k < ids::kNumSceneParams; ++k)
    {
        const float va = pScene[sa][k]->load();
        const float vb = pScene[sa + 1][k]->load();
        if (k == 3)   // cutoff : interpolation logarithmique
            v[k] = std::exp2 (std::log2 (va) + (std::log2 (vb) - std::log2 (va)) * sf);
        else
            v[k] = va + (vb - va) * sf;
    }

    const float sm = firstTick ? 1.0f : 0.25f;
    sFb     += sm * (v[0] - sFb);
    sDens   += sm * (v[1] - sDens);
    sSpread += sm * (v[2] - sSpread);
    sCut    += sm * (v[3] - sCut);
    sRes    += sm * (v[4] - sRes);
    sDrive  += sm * (v[5] - sDrive);
    sPitch  += sm * (v[6] - sPitch);
    sShift  += sm * (v[7] - sShift);
    sSmear  += sm * (v[8] - sSmear);
    sHold   += sm * (v[9] - sHold);
    sComb   += sm * (v[10] - sComb);
    respSm  += sm * (pRespire->load() - respSm);

    const bool runaway = pRunaway->load() > 0.5f;
    const bool freeze  = pFreeze->load() > 0.5f;

    // ------------------------------------------------ derive lente (chaque ligne a sa propre vitesse -> phasing hypnotique)
    static const double driftRate[4] = { 0.13, 0.19, 0.23, 0.31 };
    const float drift = pDrift->load();
    std::array<float, rj::kNumLines> driftVal {};
    for (int i = 0; i < rj::kNumLines; ++i)
    {
        driftPh[(size_t) i] = std::fmod (driftPh[(size_t) i] + driftRate[i] * dt, 1.0);
        driftVal[(size_t) i] = std::sin (juce::MathConstants<float>::twoPi * (float) driftPh[(size_t) i]);
    }

    // ------------------------------------------------ hauteur (shimmer) par ligne : unisson / quinte / racine / quinte+octave
    static const float pitchMult[4] = { 1.0f, 1.0f, 0.0f, 2.0f };
    float pitchLat[4];
    for (int i = 0; i < rj::kNumLines; ++i)
    {
        const float st = juce::jlimit (-36.0f, 36.0f, sPitch * pitchMult[i]);
        pitchRatio[(size_t) i] = std::exp2 (st / 12.0f);
        const bool active = std::fabs (st) > 0.02f;
        pitchMix[(size_t) i] = active ? 1.0f : 0.0f;
        pitchLat[i] = active ? 0.5f * (float) pitchWindow : 0.0f;
    }

    // ------------------------------------------------ resolution spectrale
    fineMode = pFine->load() > 0.5f;
    if (fineMode != lastFine)
    {
        lastFine = fineMode;
        for (int i = 0; i < rj::kNumLines; ++i) { specN[(size_t) i].reset(); specF[(size_t) i].reset(); }
    }
    const int fftN = fineMode ? 2048 : 1024;
    const int fftHop = fftN / 4;

    // ------------------------------------------------ temps de retard (polyrythmes sur la grille du tempo)
    const bool sync = pSync->load() > 0.5f;
    const double T = sync ? ids::divQN[juce::jlimit (0, 9, (int) pDiv->load())] * 60.0 / bpm
                          : (double) pTime->load() / 1000.0;

    const float* ratios = ids::patternRatios[juce::jlimit (0, 4, (int) pPattern->load())];
    const float timeMod = 0.025f * (float) sr;      // +/- 25 ms (LFO / random)
    const float driftMod = 0.030f * (float) sr;     // +/- 30 ms (derive) : ondulation de hauteur et phasing audibles
    for (int i = 0; i < rj::kNumLines; ++i)
    {
        const float ratio = 1.0f + sSpread * (ratios[i] - 1.0f);
        const float target = (float) (T * (double) ratio * sr) - (float) fftN - pitchLat[i]
                              - (float) (ap1[(size_t) i].D + ap2[(size_t) i].D);   // on retire les latences (FFT, shimmer, diffusion)
        dtTarget[(size_t) i] = juce::jlimit (32.0f, maxDelaySamples - 2000.0f, target);

        const float mt = (pLfoTime->load() * lfo[(size_t) i] + pRndTime->load() * rndEff) * timeMod
                         + drift * driftVal[(size_t) i] * driftMod;
        if (firstTick)
        {
            dtSmooth[(size_t) i] = dtTarget[(size_t) i];
            modCur[(size_t) i] = mt;
            modStep[(size_t) i] = 0.0f;
        }
        else
            modStep[(size_t) i] = (mt - modCur[(size_t) i]) / nf;
    }

    // ------------------------------------------------ filtres + resonateurs accordes
    filterType = juce::jlimit (0, 2, (int) pFType->load());
    const float modOct = 3.0f * (pLfoCut->load() * lfo[0] + pRndCut->load() * rndEff + pSeqCut->load() * seqBi);
    // LP / HP : filtre doux (Q = 0.707) + pic de resonance ajoute. BP : la resonance resserre la bande.
    const float Q = filterType == 2 ? 0.7f + 8.0f * sRes * sRes : 0.7071f;
    resAmt = sRes;
    filterNorm = (runaway || filterType == 2) ? 1.0f : 1.0f / std::max (1.0f, std::sqrt (0.5f + sRes * sRes));
    combC = 0.65f + 0.32f * sRes;          // resonance du peigne (normalise : gain max = 1)
    combMix = juce::jlimit (0.0f, 1.0f, sComb);

    static const float cutOff[4] = { 0.0f, 0.5f, -0.5f, 1.0f };
    float rootHz = sCut * std::exp2 (modOct);
    {
        float midi = 69.0f + 12.0f * std::log2 (juce::jmax (20.0f, rootHz) / 440.0f);
        if (pQuant->load() > 0.5f)         // notes justes : la racine du resonateur saute de note en note
        {
            midi = std::round (midi);
            rootHz = 440.0f * std::exp2 ((midi - 69.0f) / 12.0f);
        }
        rootMidi.store ((int) std::lround (midi));
    }
    const float* chord = ids::chordSemis[juce::jlimit (0, 6, (int) pChord->load())];

    for (int i = 0; i < rj::kNumLines; ++i)
    {
        const float fc = juce::jlimit (20.0f, 0.45f * (float) sr,
                                       sCut * std::exp2 (modOct + sSpread * cutOff[i] + drift * 1.0f * driftVal[(size_t) i]));
        svf[(size_t) i].setCoefs (fc, Q, sr);

        const float fcComb = juce::jlimit (20.0f, 0.4f * (float) sr,
                                           rootHz * std::exp2 ((chord[i] + drift * 0.5f * driftVal[(size_t) i]) / 12.0f));   // desaccord lent = battements
        combDelay[(size_t) i] = juce::jlimit (2.0f, (float) (sr / 20.0), (float) sr / fcComb);
        if (firstTick)
            combDelaySm[(size_t) i] = combDelay[(size_t) i];
    }

    // ------------------------------------------------ etage spectral
    const float shiftHz = juce::jlimit (-600.0f, 600.0f,
        sShift + 200.0f * (pLfoShift->load() * lfo[0] + pRndShift->load() * rndEff + pSeqShift->load() * seqBi));
    const float binsPerHz = (float) fftN / (float) sr;

    static const float shiftOff[4] = { 0.0f, -2.0f, -0.5f, -1.5f };
    // gel : plus la valeur monte, plus la queue spectrale dure (de 30 ms a 30 s)
    float persist = 0.0f;
    if (sHold >= 0.001f)
    {
        const float tau = 0.03f * std::pow (270.0f, sHold);
        persist = juce::jmin (0.9999f, std::exp (-(float) fftHop / ((float) sr * tau)));
    }
    holdMixV = sHold < 0.001f ? 0.0f : juce::jmin (1.0f, 0.15f + 0.85f * sHold);
    const int holdLo = (int) (pHoldLo->load() * binsPerHz);
    const int holdHi = (int) (pHoldHi->load() * binsPerHz);

    for (int i = 0; i < rj::kNumLines; ++i)
    {
        rj::SpectralParams sp;
        sp.shiftBins = shiftHz * binsPerHz * (1.0f + sSpread * shiftOff[i]);
        sp.smear = sSmear;
        sp.gate = pGate->load();
        sp.tilt = pTilt->load();
        sp.persist = persist;
        sp.holdMix = holdMixV;
        sp.holdLo = holdLo;
        sp.holdHi = holdHi;
        specN[(size_t) i].setParams (sp);
        specF[(size_t) i].setParams (sp);
    }

    // ------------------------------------------------ gains de boucle (la securite est ici)
    {   // densite = rotations de Givens (orthogonales : sans perte, sans point mort)
        const float theta = sDens * 0.78539816f;
        rotC = std::cos (theta);
        rotS = std::sin (theta);
        apG = 0.75f * std::pow (sDens, 1.6f);   // diffusion progressive : discrete en bas, nuage en haut
    }
    limitL = 1.0f / (1.0f + 10.0f * sDrive);
    // Un peigne normalise rend peu d'energie large bande (-9 a -18 dB) : on rattrape ce niveau A LA SORTIE seulement
    // (la boucle, elle, reste strictement sous 1.0), pour que le resonateur garde du corps.
    const float combGain = juce::jmin (4.0f, std::sqrt ((1.0f + combC) / (1.0f - combC)));
    tapGain = (1.0f / filterNorm) * juce::jmin (3.0f, std::sqrt (1.0f / limitL)) * (1.0f + combMix * (combGain - 1.0f));
    respire = freeze ? 0.0f : respSm;
    {   // chaque ligne a sa place dans le champ stereo (largeur = 0 : tout au centre, le rythme s'entend purement en temps)
        static const float panPos[4] = { -1.0f, 1.0f, -0.4f, 0.4f };
        const float wdt = pWidth->load();
        for (int i = 0; i < rj::kNumLines; ++i)
        {
            const float a = (juce::jlimit (-1.0f, 1.0f, panPos[i] * wdt) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            panL[(size_t) i] = std::cos (a);
            panR[(size_t) i] = std::sin (a);
        }
    }

    // Feedback : le bouton regle la DUREE de decroissance (de 0,25 s a ~60 s, echelle exponentielle),
    // quel que soit le tempo. Chaque ligne perd le meme nombre de dB PAR SECONDE.
    std::array<float, rj::kNumLines> fbTarget {};
    float gSum = 0.0f;
    for (int i = 0; i < rj::kNumLines; ++i)
    {
        const float lineSec = juce::jmax (0.03f, (float) T * (1.0f + sSpread * (ratios[i] - 1.0f)));
        const float rt60 = 0.25f * std::pow (240.0f, sFb);
        float g = std::pow (10.0f, -3.0f * lineSec / rt60);
        g *= juce::jlimit (0.0f, 1.0f, sFb / 0.04f);                       // 0 % = vraiment aucun feedback
        g = juce::jmin (g, 0.985f);                                         // mode stable : plafonne sous 1.0
        gSum += g;
        if (runaway) g *= 1.0f + 0.28f * sFb * sFb * sFb;                  // mode runaway : jusqu'a ~1.25
        fbTarget[(size_t) i] = freeze ? (runaway ? 1.0f : 0.9995f) : g;
    }
    // Niveau de sortie constant : plus le feedback est haut, plus la boucle accumule d'energie (jusqu'a +15 dB).
    // On rattrape ca a la sortie seulement, avec une base plus haute : le wet etait 5 a 15 dB sous l'entree.
    {
        const float gAvg = juce::jmin (0.99f, gSum / (float) rj::kNumLines);
        wetNorm = 5.6f * std::pow (juce::jmax (0.02f, 1.0f - gAvg * gAvg), 0.5f);
    }
    const float injTarget = freeze ? 0.0f : pInject->load() * (1.0f - pSeqGate->load() * seqLow);
    const float outTarget = 1.0f - pSeqOut->load() * seqLow;

    if (firstTick)
    {
        for (int i = 0; i < rj::kNumLines; ++i) { fbGi[(size_t) i] = fbTarget[(size_t) i]; fbStepi[(size_t) i] = 0.0f; }
        injG = injTarget; outG = outTarget;
        injStep = outStep = 0.0f;
    }
    else
    {
        for (int i = 0; i < rj::kNumLines; ++i) fbStepi[(size_t) i] = (fbTarget[(size_t) i] - fbGi[(size_t) i]) / nf;
        injStep = (injTarget - injG) / nf;
        outStep = (outTarget - outG) / nf;
    }

    firstTick = false;
}

//==============================================================================
void ReInjectAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);

    // ---- infos du transport
    bool playing = false, havePpq = false;
    double ppq = 0.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            playing = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition()) { ppq = *q; havePpq = true; }
        }
    bpm = juce::jlimit (20.0, 400.0, bpm);
    const double qnPerSample = bpm / 60.0 / sr;
    const double qnBase = (playing && havePpq) ? ppq : internalQN;
    internalQN = qnBase + (double) numSamples * qnPerSample;

    // ---- panic : vide toute la boucle
    const float panic = pPanic->load();
    if (panic != lastPanic)
    {
        lastPanic = panic;
        clearAll();
        panicHold = (int) (0.15 * sr);
    }

    const float mix = pMix->load();
    const float dryG = std::cos (mix * juce::MathConstants<float>::halfPi);
    const float wetG = std::sin (mix * juce::MathConstants<float>::halfPi);
    const float outGain = juce::Decibels::decibelsToGain (pOut->load());

    bool bad = false;
    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (kCtrlBlock, numSamples - done);
        controlTick (n, qnBase + (double) done * qnPerSample);

        if (panicHold > 0)
        {
            panicHold -= n;
            for (int s = 0; s < n; ++s)
            {
                L[done + s] *= dryG;
                R[done + s] *= dryG;
            }
            done += n;
            continue;
        }

        for (int s = 0; s < n; ++s)
        {
            const int idx = done + s;
            const float inL = L[idx], inR = R[idx];

            for (int i = 0; i < rj::kNumLines; ++i) fbGi[(size_t) i] += fbStepi[(size_t) i];
            injG += injStep;
            outG += outStep;

            // respiration : le feedback se ferme (ou s'ouvre) selon le niveau d'entree
            const float inLevel = juce::jmax (std::fabs (inL), std::fabs (inR));
            envFollow += (inLevel > envFollow ? envAtk : envRel) * (inLevel - envFollow);
            const float e = juce::jmin (1.0f, envFollow * 6.0f);
            const float breath = respire >= 0.0f ? 1.0f - respire * e : 1.0f + respire * (1.0f - e);

            float v[rj::kNumLines], m[rj::kNumLines];
            for (int i = 0; i < rj::kNumLines; ++i)
            {
                dtSmooth[(size_t) i] += (dtTarget[(size_t) i] - dtSmooth[(size_t) i]) * dtCoef;
                modCur[(size_t) i] += modStep[(size_t) i];
                const float d = juce::jlimit (2.0f, maxDelaySamples, dtSmooth[(size_t) i] + modCur[(size_t) i]);
                v[i] = delays[(size_t) i].read (d);
            }

            
            {
                const float a0 = rotC * v[0] - rotS * v[1], a1 = rotS * v[0] + rotC * v[1];
                const float a2 = rotC * v[2] - rotS * v[3], a3 = rotS * v[2] + rotC * v[3];
                m[0] = rotC * a0 - rotS * a2;  m[2] = rotS * a0 + rotC * a2;
                m[1] = rotC * a1 - rotS * a3;  m[3] = rotS * a1 + rotC * a3;
            }
            for (int i = 0; i < rj::kNumLines; ++i)       // diffusion (passe-tout) : la densite s'entend des le premier echo
                m[i] = ap2[(size_t) i].process (ap1[(size_t) i].process (m[i], apG), apG);

            float wetL = 0.0f, wetR = 0.0f;

            for (int i = 0; i < rj::kNumLines; ++i)
            {
                // 1) shimmer : pitch shifter temporel dans la boucle
                const float ps = pitchers[(size_t) i].process (m[i], pitchRatio[(size_t) i], pitchMix[(size_t) i]);

                // 2) filtre (passe-bas / haut / bande) en parallele avec le resonateur accorde (peigne)
                combDelaySm[(size_t) i] += 0.004f * (combDelay[(size_t) i] - combDelaySm[(size_t) i]);
                const float fcomb = combs[(size_t) i].process (ps, combDelaySm[(size_t) i], combC);
                const float fsvf  = svf[(size_t) i].process (ps, filterType, resAmt) * filterNorm;
                const float f = fsvf + combMix * (fcomb - fsvf);

                const float sp = fineMode ? specF[(size_t) i].process (f) : specN[(size_t) i].process (f);                 // boucle spectrale
                const float s2 = rj::satLimit (sp, limitL);                    // saturation / limiteur

                // sortie : on entend filtre + spectre + drive des la premiere repetition
                const float tap = s2 * tapGain * wetNorm;
                wetL += tap * panL[(size_t) i];
                wetR += tap * panR[(size_t) i];

                const float sa = s2 * fbGi[(size_t) i] * breath;                                   // gain de boucle (plafonne)
                const float y  = sa - dcX[(size_t) i] + dcR * dcY[(size_t) i]; // DC blocker
                dcX[(size_t) i] = sa;
                dcY[(size_t) i] = y;

                const float in = (i & 1) ? inR : inL;
                delays[(size_t) i].push (rj::satLimit (in * injG + y, 1.0f));  // reinjection protegee
            }

            const float wetBreath = 1.0f + 0.6f * (breath - 1.0f);   // la respiration agit aussi sur la sortie (a 60 %)
            wetL = rj::satLimit (0.55f * wetL * wetBreath, 2.0f);
            wetR = rj::satLimit (0.55f * wetR * wetBreath, 2.0f);

            const float oL = inL * dryG + wetL * outG * wetG * outGain;
            const float oR = inR * dryG + wetR * outG * wetG * outGain;
            if (! (std::isfinite (oL) && std::isfinite (oR)))
                bad = true;

            L[idx] = oL;
            R[idx] = oR;
        }
        done += n;
    }

    // ---- garde-fou : si quoi que ce soit devient invalide, on vide tout
    if (bad)
    {
        clearAll();
        buffer.clear();
        firstTick = true;
    }
}

//==============================================================================
juce::AudioProcessorEditor* ReInjectAudioProcessor::createEditor()
{
    return new ReInjectEditor (*this);
}

void ReInjectAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ReInjectAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ReInjectAudioProcessor();
}
