#pragma once

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cmath>
#include <vector>
#include <algorithm>

namespace rj
{
constexpr int kNumLines = 4;
constexpr int kFFTOrder = 11;
constexpr int kFFTSize  = 1 << kFFTOrder;   // 2048
constexpr int kHop      = kFFTSize / 4;     // recouvrement x4
constexpr int kBins     = kFFTSize / 2 + 1;

//==============================================================================
// Limiteur doux : lineaire sous 0.6*L, sature en douceur vers L. Pente <= 1 partout,
// donc il ne peut JAMAIS faire croitre la boucle.
inline float satLimit (float x, float L) noexcept
{
    const float ax = std::fabs (x);
    const float t  = 0.6f * L;
    if (ax <= t)
        return x;
    const float y = t + (L - t) * std::tanh ((ax - t) / (L - t));
    return x < 0.0f ? -y : y;
}

//==============================================================================
// Ligne a retard mono avec lecture fractionnaire (interpolation lineaire)
struct DelayLine
{
    void prepare (int maxSamples)
    {
        size = juce::nextPowerOfTwo (maxSamples + 8);
        mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        pos = 0;
    }

    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }

    inline void push (float x) noexcept
    {
        buf[(size_t) pos] = x;
        pos = (pos + 1) & mask;
    }

    // delay >= 1 : 1 = dernier echantillon ecrit
    inline float read (float delay) const noexcept
    {
        const int   di = (int) delay;
        const float fr = delay - (float) di;
        const float a  = buf[(size_t) ((pos - di) & mask)];
        const float b  = buf[(size_t) ((pos - di - 1) & mask)];
        return a + (b - a) * fr;
    }

    std::vector<float> buf;
    int size = 0, mask = 0, pos = 0;
};

//==============================================================================
// Filtre en peigne normalise (gain max = 1) : y[n] = (1-c) x[n] + c y[n-D]
struct Comb
{
    void prepare (int maxSamples) { line.prepare (maxSamples); }
    void clear() { line.clear(); }

    inline float process (float x, float delaySamples, float c) noexcept
    {
        const float yd = line.read (delaySamples);
        const float y  = (1.0f - c) * x + c * yd;
        line.push (y);
        return y;
    }

    DelayLine line;
};



//==============================================================================
// Filtre passe-tout de Schroeder (gain exactement 1 a toutes les frequences : ne perd aucune energie).
// Sert a "diffuser" : plus le coefficient est grand, plus les attaques nettes se fondent en nuage.
struct AllPass
{
    void prepare (int delaySamples)
    {
        D = juce::jmax (1, delaySamples);
        buf.assign ((size_t) D, 0.0f);
        pos = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }

    inline float process (float x, float g) noexcept
    {
        const float vd = buf[(size_t) pos];
        const float v  = x + g * vd;
        buf[(size_t) pos] = v;
        if (++pos >= D) pos = 0;
        return vd - g * v;
    }

    std::vector<float> buf;
    int D = 1, pos = 0;
};

//==============================================================================
// Pitch shifter temporel a deux tetes (effet "shimmer" dans la boucle).
// En position neutre (mix = 0) il est completement transparent.
struct PitchShifter
{
    void prepare (int windowSamples)
    {
        W = (float) windowSamples;
        line.prepare (windowSamples * 2 + 16);
        clear();
    }

    void clear() { line.clear(); p = 0.0f; mix = 0.0f; }

    inline float process (float x, float ratio, float mixTarget) noexcept
    {
        line.push (x);
        mix += 0.002f * (mixTarget - mix);
        if (mix < 1.0e-4f && mixTarget <= 0.0f)
        {
            mix = 0.0f;
            return x;
        }

        p += (1.0f - ratio) / W;
        p -= std::floor (p);
        float p2 = p + 0.5f;
        p2 -= std::floor (p2);

        const float ga = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * p);
        const float gb = 1.0f - ga;
        const float y = ga * line.read (1.0f + p * W) + gb * line.read (1.0f + p2 * W);
        return x + mix * (y - x);
    }

    DelayLine line;
    float W = 1.0f, p = 0.0f, mix = 0.0f;
};

//==============================================================================
// Filtre a variables d'etat (TPT / Zavalishin)
struct SVF
{
    void reset() { ic1 = ic2 = 0.0f; }

    void setCoefs (float fc, float Q, double sr)
    {
        g  = (float) std::tan (juce::MathConstants<double>::pi * (double) fc / sr);
        k  = 1.0f / Q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    // type : 0 = LP, 1 = HP, 2 = BP.
    // Resonance = un pic passe-bande (gain 1 au centre) AJOUTE au filtre : la bande passante garde son niveau,
    // donc la resonance ne "vide" plus la boucle de son energie.
    inline float process (float v0, int type, float resAmt = 0.0f) noexcept
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;

        const float bp = k * v1;
        if (type == 0) return v2 + resAmt * bp;                  // LP + pic
        if (type == 1) return (v0 - k * v1 - v2) + resAmt * bp;  // HP + pic
        return bp;                                               // BP
    }

    float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float ic1 = 0.0f, ic2 = 0.0f;
};

//==============================================================================
struct SpectralParams
{
    float shiftBins = 0.0f;  // decalage de frequence en "bins" (1 bin ~ sr/1024 Hz)
    float smear     = 0.0f;  // flou spectral 0..1
    float gate      = 0.0f;  // seuil spectral relatif au pic 0..1
    float tilt      = 0.0f;  // -1..1 : <0 attenue les aigus, >0 attenue les graves
    float persist   = 0.0f;  // 0 = pas de gel, sinon persistance par trame (<1)
    float holdMix   = 1.0f;  // intensite du gel (0 = aucun effet, 1 = gel complet)
    int   holdLo    = 0;     // bande concernee par la persistance (bins)
    int   holdHi    = 1 << 20;
};

//==============================================================================
// Etage spectral (STFT 1024 points, recouvrement x4) place DANS la boucle.
// Latence fixe = kFFTSize echantillons (compensee dans les temps de retard).
template <int Order>
class SpectralStageT
{
public:
    using Params = SpectralParams;

    static constexpr int N = 1 << Order;
    static constexpr int H = N / 4;
    static constexpr int B = N / 2 + 1;

    SpectralStageT() : fft (Order) {}

    void prepare (double sampleRate = 48000.0)
    {
        agcCoef = 1.0f - std::exp (-1.0f / (0.1f * (float) sampleRate));
        for (int n = 0; n < N; ++n)
            window[(size_t) n] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) N);

        float s = 0.0f;
        for (int m = 0; m < 4; ++m)
        {
            const float w = window[(size_t) (m * H)];
            s += w * w;
        }
        ola = 1.0f / s;

        for (int k = 0; k < B; ++k)
            logPos[(size_t) k] = juce::jlimit (0.0f, 1.0f,
                                               std::log2 (1.0f + (float) k) / std::log2 (1.0f + (float) (B - 1)));

        // Calibration de l'echelle de la FFT inverse (pour ne pas dependre du moteur FFT)
        std::vector<float> a ((size_t) N * 2, 0.0f), b;
        a[3] = 1.0f; a[17] = 0.5f; a[100] = -0.3f; a[400] = 0.8f;
        b = a;
        fft.performRealOnlyForwardTransform (b.data(), true);
        fft.performRealOnlyInverseTransform (b.data());
        double num = 0.0, den = 0.0;
        for (int n = 0; n < N; ++n)
        {
            num += (double) a[(size_t) n] * a[(size_t) n];
            den += (double) a[(size_t) n] * b[(size_t) n];
        }
        ifftScale = den > 1.0e-9 ? (float) (num / den) : 1.0f;

        reset();
    }

    void reset()
    {
        inBuf.fill (0.0f);
        outBuf.fill (0.0f);
        holdRe.fill (0.0f);
        holdIm.fill (0.0f);
        pos = 0;
        hopCount = 0;
        phaseAcc = 0.0;
        eIn = eOut = 0.0f;
        agcGain = 1.0f;
    }

    void setParams (const Params& p) noexcept { params = p; }

    inline float process (float x) noexcept
    {
        const float xOld = inBuf[(size_t) pos];     // echantillon d'il y a exactement N echantillons
        inBuf[(size_t) pos] = x;
        float y = outBuf[(size_t) pos];
        outBuf[(size_t) pos] = 0.0f;
        pos = (pos + 1) & (N - 1);

        if (++hopCount >= H)
        {
            hopCount = 0;
            processFrame();
        }

        // Compensation de niveau : le flou spectral recombine mal les trames (perte d'energie).
        // On mesure la perte (sortie vs entree retardee) et on la rattrape doucement.
        eIn  += agcCoef * (xOld * xOld - eIn);
        eOut += agcCoef * (y * y - eOut);
        float target = 1.0f;
        if (params.smear > 0.001f)
            target = juce::jlimit (1.0f, 8.0f, std::sqrt ((eIn + 1.0e-12f) / (eOut + 1.0e-12f)));
        agcGain += 0.0005f * (target - agcGain);
        return y * agcGain;
    }

private:
    void processFrame() noexcept
    {
        float* d = fftData.data();

        for (int n = 0; n < N; ++n)
            d[n] = inBuf[(size_t) ((pos + n) & (N - 1))] * window[(size_t) n];
        for (int n = N; n < 2 * N; ++n)
            d[n] = 0.0f;

        fft.performRealOnlyForwardTransform (d, true);

        for (int k = 0; k < B; ++k)
        {
            re[(size_t) k] = d[2 * k];
            im[(size_t) k] = d[2 * k + 1];
        }

        const Params p = params;

        // ---- 1. Decalage de frequence (avec phase coherente d'une trame a l'autre)
        phaseAcc += (double) p.shiftBins * (double) juce::MathConstants<float>::halfPi;
        phaseAcc = std::fmod (phaseAcc, (double) juce::MathConstants<float>::twoPi);
        const float cr = (float) std::cos (phaseAcc);
        const float ci = (float) std::sin (phaseAcc);

        if (std::fabs (p.shiftBins) > 1.0e-4f)
        {
            for (int k = 0; k < B; ++k)
            {
                const float src = (float) k - p.shiftBins;
                float xr = 0.0f, xi = 0.0f;
                if (src >= 0.0f && src < (float) (B - 1))
                {
                    const int   i0 = (int) src;
                    const float fr = src - (float) i0;
                    xr = re[(size_t) i0] * (1.0f - fr) + re[(size_t) i0 + 1] * fr;
                    xi = im[(size_t) i0] * (1.0f - fr) + im[(size_t) i0 + 1] * fr;
                }
                tr[(size_t) k] = xr;
                ti[(size_t) k] = xi;
            }
            re = tr;
            im = ti;
        }

        // rotation de phase accumulee (identite quand phaseAcc = 0)
        if (std::fabs (phaseAcc) > 1.0e-6)
        {
            for (int k = 0; k < B; ++k)
            {
                const float a = re[(size_t) k], b = im[(size_t) k];
                re[(size_t) k] = a * cr - b * ci;
                im[(size_t) k] = a * ci + b * cr;
            }
        }

        // ---- 2. Flou spectral : l'ENERGIE des bins voisins est etalee (la phase d'origine est conservee),
        //         puis le niveau total est renormalise -> le flou ne fait jamais baisser le volume.
        if (p.smear > 0.001f)
        {
            const int R = juce::jmax (1, (int) std::lround (p.smear * 20.0f));
            float e0 = 0.0f;
            pre[0] = 0.0f;
            for (int k = 0; k < B; ++k)
            {
                const float pw = re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
                pw0[(size_t) k] = pw;
                e0 += pw;
                pre[(size_t) k + 1] = pre[(size_t) k] + pw;
            }

            if (e0 > 1.0e-12f)
            {
                float e1 = 0.0f;
                for (int k = 0; k < B; ++k)
                {
                    const int lo = std::max (0, k - R), hi2 = std::min (B - 1, k + R);
                    tr[(size_t) k] = (pre[(size_t) hi2 + 1] - pre[(size_t) lo]) / (float) (hi2 - lo + 1);
                    e1 += tr[(size_t) k];
                }
                const float norm = std::sqrt (e0 / std::max (e1, 1.0e-20f));

                for (int k = 0; k < B; ++k)
                {
                    const float m0 = std::sqrt (pw0[(size_t) k]);
                    const float m1 = std::sqrt (tr[(size_t) k]) * norm;
                    if (m0 > 1.0e-7f)
                    {
                        const float g = m1 / m0;
                        re[(size_t) k] *= g;
                        im[(size_t) k] *= g;
                    }
                    else
                    {
                        rngState = rngState * 1664525u + 1013904223u;
                        const float ang = (float) (rngState >> 8) * (juce::MathConstants<float>::twoPi / 16777216.0f);
                        re[(size_t) k] = m1 * std::cos (ang);
                        im[(size_t) k] = m1 * std::sin (ang);
                    }
                }
            }
        }

        // ---- 3. Gate spectral (relatif au pic de la trame)
        //      Seuil exprime en dB sous le pic : de -50 dB (bouton a 0, presque rien) a -6 dB (bouton a 100 %, il ne reste que les
        //      partiels dominants). La courbe monte vite au debut puis ralentit : de la finesse sur toute la course du bouton.
        //      Sous le seuil, les bins ne sont pas coupes net : ils sont attenues d'autant plus qu'ils sont faibles (pente douce).
        if (p.gate > 0.001f)
        {
            float peak2 = 0.0f;
            for (int k = 0; k < B; ++k)
                peak2 = std::max (peak2, re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k]);

            const float thrDb = -50.0f + 44.0f * std::pow (p.gate, 0.7f);
            const float thr2  = std::max (peak2 * std::pow (10.0f, thrDb * 0.1f), 1.0e-12f);
            for (int k = 0; k < B; ++k)
            {
                const float m2 = re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
                if (m2 < thr2)
                {
                    const float g = m2 / thr2;          // 0..1 : expandeur doux
                    re[(size_t) k] *= g;
                    im[(size_t) k] *= g;
                }
            }
        }

        // ---- 4. Tilt (gain different par zone, toujours <= 1)
        if (std::fabs (p.tilt) > 0.001f)
        {
            const float t = p.tilt;
            for (int k = 0; k < B; ++k)
            {
                const float lp = logPos[(size_t) k];
                const float g  = 1.0f - std::fabs (t) * (t > 0.0f ? (1.0f - lp) : lp);
                re[(size_t) k] *= g;
                im[(size_t) k] *= g;
            }
        }

        // ---- 5. Gel / persistance par bande : le spectre "vit" apres la disparition du son
        if (p.persist > 0.0f)
        {
            const float ps = p.persist;
            const int lo = juce::jlimit (0, B - 1, p.holdLo);
            const int hi = juce::jlimit (lo, B - 1, p.holdHi);
            for (int k = lo; k <= hi; ++k)
            {
                // phase du gel avance comme une sinusoide centree sur le bin : multiplication par i^k
                float hr = holdRe[(size_t) k], hi_ = holdIm[(size_t) k];
                switch (k & 3)
                {
                    case 1: { const float t = hr; hr = -hi_; hi_ = t; break; }
                    case 2: { hr = -hr; hi_ = -hi_; break; }
                    case 3: { const float t = hr; hr = hi_; hi_ = -t; break; }
                    default: break;
                }
                hr *= ps;
                hi_ *= ps;

                const float xr = re[(size_t) k], xi = im[(size_t) k];
                if (xr * xr + xi * xi >= hr * hr + hi_ * hi_)
                {
                    holdRe[(size_t) k] = xr;
                    holdIm[(size_t) k] = xi;
                }
                else
                {
                    holdRe[(size_t) k] = hr;
                    holdIm[(size_t) k] = hi_;
                    re[(size_t) k] = xr + p.holdMix * (hr - xr);
                    im[(size_t) k] = xi + p.holdMix * (hi_ - xi);
                }
            }
        }
        else
        {
            holdRe.fill (0.0f);
            holdIm.fill (0.0f);
        }

        // ---- Resynthese
        im[0] = 0.0f;
        im[(size_t) (B - 1)] = 0.0f;
        for (int k = 0; k < B; ++k)
        {
            d[2 * k]     = re[(size_t) k];
            d[2 * k + 1] = im[(size_t) k];
        }

        fft.performRealOnlyInverseTransform (d);

        const float scale = ifftScale * ola;
        for (int n = 0; n < N; ++n)
            outBuf[(size_t) ((pos + n) & (N - 1))] += d[n] * window[(size_t) n] * scale;
    }

    juce::dsp::FFT fft;
    Params params;

    std::array<float, N> inBuf {}, outBuf {}, window {};
    std::array<float, 2 * N> fftData {};
    std::array<float, B> re {}, im {}, tr {}, ti {}, holdRe {}, holdIm {}, logPos {}, pw0 {};
    std::array<float, B + 1> pre {};
    uint32_t rngState = 12345u;

    int pos = 0, hopCount = 0;
    double phaseAcc = 0.0;
    float eIn = 0.0f, eOut = 0.0f, agcGain = 1.0f, agcCoef = 0.0001f;
    float ola = 0.6667f, ifftScale = 1.0f;
};


using SpectralStage = SpectralStageT<kFFTOrder>;

} // namespace rj
