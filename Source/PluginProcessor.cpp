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
    pFreeze = P ("freeze"); pRunaway = P ("runaway"); pPanic = P ("panic"); pMorph = P ("morph");

    for (int s = 0; s < ids::kNumScenes; ++s)
        for (int k = 0; k < ids::kNumSceneParams; ++k)
            pScene[s][k] = P (ids::scene (k, s));

    pSeqDiv = P ("seqdiv"); pSeqLen = P ("seqlen"); pSeqGlide = P ("seqglide");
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
    maxDelaySamples = (float) (kMaxDelaySec * sr) - 4.0f;

    for (int i = 0; i < rj::kNumLines; ++i)
    {
        delays[(size_t) i].prepare ((int) (kMaxDelaySec * sr) + 8);
        combs[(size_t) i].prepare ((int) (sr / 20.0) + 16);
        spec[(size_t) i].prepare();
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
        svf[(size_t) i].reset();
        spec[(size_t) i].reset();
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
    const long long si = (long long) std::floor (qn / stepQN);
    const int step = (int) (((si % len) + len) % len);
    currentStep.store (step);

    const float stepTarget = pStep[step]->load();
    const float glide = pSeqGlide->load();
    const float tau = 0.001f + glide * glide * 0.25f;
    const float seqCoef = 1.0f - std::exp (-(float) dt / tau);
    if (firstTick) seqSm = stepTarget; else seqSm += seqCoef * (stepTarget - seqSm);
    const float seqBi = 2.0f * seqSm - 1.0f;

    // ------------------------------------------------ LFO
    double lfoPhase;
    if (pLfoSync->load() > 0.5f)
        lfoPhase = qn / ids::lfoDivQN[juce::jlimit (0, 7, (int) pLfoDiv->load())];
    else
    {
        lfoFree = std::fmod (lfoFree + (double) pLfoRate->load() * dt, 65536.0);
        lfoPhase = lfoFree;
    }
    const int shape = (int) pLfoShape->load();
    std::array<float, rj::kNumLines> lfo {};
    for (int i = 0; i < rj::kNumLines; ++i)
        lfo[(size_t) i] = lfoShapeValue (shape, lfoPhase + 0.25 * i, i);

    // ------------------------------------------------ random walk
    {
        const float rate = pRndRate->load();
        rndVal += (rng.nextFloat() * 2.0f - 1.0f) * (float) std::sqrt (dt) * rate * 3.0f;
        if (rndVal > 1.0f)  rndVal = 2.0f - rndVal;
        if (rndVal < -1.0f) rndVal = -2.0f - rndVal;
        rndVal = juce::jlimit (-1.0f, 1.0f, rndVal);
    }

    // ------------------------------------------------ morph entre scenes
    float morph = pMorph->load() + 1.5f * (pLfoMorph->load() * lfo[0] + pRndMorph->load() * rndVal);
    morph = juce::jlimit (0.0f, 3.0f, morph);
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
    sShift  += sm * (v[6] - sShift);
    sSmear  += sm * (v[7] - sSmear);
    sGate   += sm * (v[8] - sGate);
    sHold   += sm * (v[9] - sHold);

    const bool runaway = pRunaway->load() > 0.5f;
    const bool freeze  = pFreeze->load() > 0.5f;

    // ------------------------------------------------ temps de retard (rythmiques)
    const bool sync = pSync->load() > 0.5f;
    const double T = sync ? ids::divQN[juce::jlimit (0, 9, (int) pDiv->load())] * 60.0 / bpm
                          : (double) pTime->load() / 1000.0;

    static const float ratios[4] = { 1.0f, 0.75f, 1.5f, 0.5f };
    const float timeMod = 0.025f * (float) sr;     // +/- 25 ms max
    for (int i = 0; i < rj::kNumLines; ++i)
    {
        const float ratio = 1.0f + sSpread * (ratios[i] - 1.0f);
        const float target = (float) (T * (double) ratio * sr) - (float) rj::kFFTSize;   // on retire la latence FFT
        dtTarget[(size_t) i] = juce::jlimit (32.0f, maxDelaySamples - 2000.0f, target);

        const float mt = (pLfoTime->load() * lfo[(size_t) i] + pRndTime->load() * rndVal) * timeMod;
        if (firstTick)
        {
            dtSmooth[(size_t) i] = dtTarget[(size_t) i];
            modCur[(size_t) i] = mt;
            modStep[(size_t) i] = 0.0f;
        }
        else
            modStep[(size_t) i] = (mt - modCur[(size_t) i]) / nf;
    }

    // ------------------------------------------------ filtres dans la boucle
    filterType = juce::jlimit (0, 3, (int) pFType->load());
    const float modOct = 3.0f * (pLfoCut->load() * lfo[0] + pRndCut->load() * rndVal + pSeqCut->load() * seqBi);
    const float Q = 0.6f + 6.0f * sRes * sRes;
    filterNorm = (runaway || filterType == 2) ? 1.0f : 1.0f / std::max (1.0f, Q);
    combC = 0.5f + 0.45f * sRes;

    static const float cutOff[4] = { 0.0f, 0.5f, -0.5f, 1.0f };
    for (int i = 0; i < rj::kNumLines; ++i)
    {
        const float fc = juce::jlimit (20.0f, 0.45f * (float) sr,
                                       sCut * std::exp2 (modOct + sSpread * cutOff[i]));
        svf[(size_t) i].setCoefs (fc, Q, sr);
        combDelay[(size_t) i] = juce::jlimit (2.0f, (float) (sr / 20.0), (float) sr / fc);
    }

    // ------------------------------------------------ etage spectral
    const float shiftTot = juce::jlimit (-40.0f, 40.0f,
        sShift + 16.0f * (pLfoShift->load() * lfo[0] + pRndShift->load() * rndVal + pSeqShift->load() * seqBi));

    static const float shiftOff[4] = { 0.0f, -2.0f, -0.5f, -1.5f };
    const float persist = sHold < 0.001f ? 0.0f : juce::jmin (0.9995f, 1.0f - 0.5f * std::pow (1.0f - sHold, 3.0f));
    const float binsPerHz = (float) rj::kFFTSize / (float) sr;
    const int holdLo = (int) (pHoldLo->load() * binsPerHz);
    const int holdHi = (int) (pHoldHi->load() * binsPerHz);

    for (int i = 0; i < rj::kNumLines; ++i)
    {
        rj::SpectralStage::Params sp;
        sp.shiftBins = shiftTot * (1.0f + sSpread * shiftOff[i]);
        sp.smear = sSmear;
        sp.gate = sGate;
        sp.tilt = pTilt->load();
        sp.persist = persist;
        sp.holdLo = holdLo;
        sp.holdHi = holdHi;
        spec[(size_t) i].setParams (sp);
    }

    // ------------------------------------------------ gains de boucle (la securite est ici)
    halfDens = 0.5f * sDens;
    limitL = 1.0f / (1.0f + 30.0f * sDrive);
    // compensation pour que resonance et drive s'entendent (la boucle, elle, reste normalisee et sure)
    tapGain = juce::jmin (4.0f, 1.0f / filterNorm) * juce::jmin (3.0f, std::sqrt (1.0f / limitL));

    const float fbTarget = freeze ? (runaway ? 1.0f : 0.9995f)
                                  : sFb * (runaway ? 1.25f : 0.985f);      // mode stable : plafonne sous 1.0
    const float injTarget = freeze ? 0.0f : pInject->load() * (1.0f - pSeqGate->load() * (1.0f - seqSm));
    const float outTarget = 1.0f - pSeqOut->load() * (1.0f - seqSm);

    if (firstTick)
    {
        fbG = fbTarget; injG = injTarget; outG = outTarget;
        fbStep = injStep = outStep = 0.0f;
    }
    else
    {
        fbStep  = (fbTarget  - fbG)  / nf;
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
                L[done + s] *= dryG * outGain;
                R[done + s] *= dryG * outGain;
            }
            done += n;
            continue;
        }

        for (int s = 0; s < n; ++s)
        {
            const int idx = done + s;
            const float inL = L[idx], inR = R[idx];

            fbG += fbStep;
            injG += injStep;
            outG += outStep;

            float v[rj::kNumLines], m[rj::kNumLines];
            for (int i = 0; i < rj::kNumLines; ++i)
            {
                dtSmooth[(size_t) i] += (dtTarget[(size_t) i] - dtSmooth[(size_t) i]) * dtCoef;
                modCur[(size_t) i] += modStep[(size_t) i];
                const float d = juce::jlimit (2.0f, maxDelaySamples, dtSmooth[(size_t) i] + modCur[(size_t) i]);
                v[i] = delays[(size_t) i].read (d);
            }

            // matrice de melange : identite -> Householder (orthogonale, sans perte) selon la densite
            const float sum = v[0] + v[1] + v[2] + v[3];
            for (int i = 0; i < rj::kNumLines; ++i)
                m[i] = v[i] - halfDens * sum;

            float wetL = 0.0f, wetR = 0.0f;

            for (int i = 0; i < rj::kNumLines; ++i)
            {
                float f;
                if (filterType == 3)
                    f = combs[(size_t) i].process (m[i], combDelay[(size_t) i], combC);
                else
                    f = svf[(size_t) i].process (m[i], filterType) * filterNorm;

                const float sp = spec[(size_t) i].process (f);                 // boucle spectrale
                const float s2 = rj::satLimit (sp, limitL);                    // saturation / limiteur

                // sortie : on entend filtre + spectre + drive des la premiere repetition
                const float tap = s2 * tapGain;
                if (i & 1) wetR += tap; else wetL += tap;

                const float sa = s2 * fbG;                                     // gain de boucle (plafonne)
                const float y  = sa - dcX[(size_t) i] + dcR * dcY[(size_t) i]; // DC blocker
                dcX[(size_t) i] = sa;
                dcY[(size_t) i] = y;

                const float in = (i & 1) ? inR : inL;
                delays[(size_t) i].push (rj::satLimit (in * injG + y, 1.0f));  // reinjection protegee
            }

            wetL = rj::satLimit (0.7f * wetL, 1.5f);
            wetR = rj::satLimit (0.7f * wetR, 1.5f);

            const float oL = (inL * dryG + wetL * outG * wetG) * outGain;
            const float oR = (inR * dryG + wetR * outG * wetG) * outGain;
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
