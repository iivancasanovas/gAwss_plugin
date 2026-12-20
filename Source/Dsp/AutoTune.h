#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>
#include <cmath>
#include <algorithm>

// ============================================================================
//  AutoTune: corrige la afinacion de una voz (mono) en tiempo real.
//
//  Funciona en dos partes:
//   1) DETECTAR: mide la nota que estas cantando (algoritmo YIN).
//   2) CORREGIR: cambia el tono hacia la nota mas cercana de la escala elegida
//      (cambiador de tono de dos "lectores" con cruce suave).
//
//  Es una primera version sencilla: sirve para el efecto "trap" (correccion
//  rapida y marcada), pero no es tan refinada como Auto-Tune o Melodyne.
// ============================================================================
class AutoTune
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;

        // --- cambiador de tono ---
        grainLen = juce::roundToInt (0.040 * sr);        // ventana de 40 ms
        grainLen += grainLen % 2;
        ringSize = juce::nextPowerOfTwo (grainLen * 2 + 16);
        ringMask = ringSize - 1;
        ring.assign ((size_t) ringSize, 0.0f);
        writePos = 0;
        phase = 0.5f;
        currentShift = 0.0f;
        targetShift = 0.0f;
        heldTarget = 0.0f;
        delta = 0.0f;
        deltaTarget = 0.0f;

        // --- detector de tono (trabaja a ~22 kHz para gastar poca CPU) ---
        decim = std::max (1, juce::roundToInt (sr / 22050.0));
        detRate = sr / (double) decim;
        minLag = std::max (2, (int) (detRate / 900.0));   // nota mas aguda: ~900 Hz
        maxLag = (int) (detRate / 70.0);                  // nota mas grave: ~70 Hz
        histLen = detWindow + maxLag + 2;
        hist.assign ((size_t) histLen, 0.0f);
        frame.assign ((size_t) histLen, 0.0f);
        cmnd.assign ((size_t) maxLag + 2, 1.0f);
        histPos = 0;
        decimAcc = 0.0f;
        decimCount = 0;
        hopCount = 0;
        lastMidi = -1.0f;
        jumpCount = 0;
        unvoicedHops = 0;

        updateSmoothing();
    }

    void setParams (bool isEnabled, int keyIndex, int scaleIndex, float retuneMilliseconds, float amount01)
    {
        enabled = isEnabled;
        key = keyIndex;
        scale = scaleIndex;
        amount = amount01;

        if (retuneMilliseconds != retuneMs)
        {
            retuneMs = retuneMilliseconds;
            updateSmoothing();
        }
    }

    // Retraso (en muestras) que introduce el cambiador de tono
    int getLatencySamples() const { return grainLen / 2; }

    float process (float in)
    {
        // 1) guardar la muestra nueva
        ring[(size_t) writePos] = in;

        // 2) alimentar el detector (promediando grupos de muestras = reducir frecuencia)
        decimAcc += in;
        if (++decimCount >= decim)
        {
            hist[(size_t) histPos] = decimAcc / (float) decim;
            histPos = (histPos + 1) % histLen;
            decimAcc = 0.0f;
            decimCount = 0;

            if (++hopCount >= hopSize)
            {
                hopCount = 0;
                analyse();
            }
        }

        // 3) acercar poco a poco el cambio de tono actual al deseado
        const float tgt = enabled ? targetShift : 0.0f;
        currentShift += (tgt - currentShift) * smoothCoef;

        float ratio = std::exp2 (currentShift / 12.0f);

        // Si no hay correccion, llevamos suavemente los "lectores" a una posicion
        // estable (evita un sonido hueco/filtrado). El cambio es de <6 centesimas.
        if (std::abs (currentShift) < 0.02f)
        {
            const float diff = 0.5f - phase;
            if (std::abs (diff) > 0.002f)
                ratio = diff > 0.0f ? 1.0f - 0.004f : 1.0f + 0.004f;
            else
                ratio = 1.0f;
        }

        // 4) mover los lectores
        phase += (1.0f - ratio) / (float) grainLen;
        phase -= std::floor (phase);

        float p2 = phase + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;

        const float c = std::cos (juce::MathConstants<float>::twoPi * phase);
        const float g1 = 0.5f - 0.5f * c;
        const float g2 = 0.5f + 0.5f * c;

        // El segundo lector se mueve un poco para que quede exactamente a un
        // numero entero de periodos del primero: asi ambos suenan "en fase"
        // y no se cancelan entre si.
        delta += (deltaTarget - delta) * 0.0015f;
        float d2 = p2 * (float) grainLen + (phase < 0.5f ? delta : -delta);
        d2 = std::max (0.0f, d2);

        const float out = g1 * readRing (phase * (float) grainLen)
                        + g2 * readRing (d2);

        writePos = (writePos + 1) & ringMask;
        return out;
    }

private:
    // Lee el audio guardado hace "delay" muestras (con interpolacion)
    inline float readRing (float delay) const
    {
        const int di = (int) delay;
        const float frac = delay - (float) di;
        const int i0 = (writePos - di) & ringMask;
        const int i1 = (i0 - 1) & ringMask;
        return ring[(size_t) i0] * (1.0f - frac) + ring[(size_t) i1] * frac;
    }

    void updateSmoothing()
    {
        smoothCoef = retuneMs <= 0.5f ? 1.0f
                                      : 1.0f - std::exp (-1.0f / (retuneMs * 0.001f * (float) sr));
    }

    bool isAllowed (int note) const
    {
        const int pc = ((note - key) % 12 + 12) % 12;
        constexpr int majorMask = (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11);
        constexpr int minorMask = (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10);
        const int mask = scale == 1 ? majorMask : scale == 2 ? minorMask : 0xFFF;
        return (mask >> pc) & 1;
    }

    int nearestAllowedNote (float midi) const
    {
        const int base = (int) std::floor (midi);
        int best = base;
        float bestDist = 1.0e9f;

        for (int n = base - 2; n <= base + 3; ++n)
        {
            if (! isAllowed (n))
                continue;

            const float dist = std::abs ((float) n - midi);
            if (dist < bestDist) { bestDist = dist; best = n; }
        }
        return best;
    }

    // Mide la nota actual (YIN) y decide cuanto hay que corregir
    void analyse()
    {
        for (int i = 0; i < histLen; ++i)
            frame[(size_t) i] = hist[(size_t) ((histPos + i) % histLen)];

        // volumen de la parte mas reciente: si es casi silencio, no hay nota
        double e = 0.0;
        for (int i = histLen - detWindow; i < histLen; ++i)
            e += (double) frame[(size_t) i] * (double) frame[(size_t) i];
        const float rms = (float) std::sqrt (e / (double) detWindow);

        bool voiced = false;
        float midi = 0.0f, f0Hz = 0.0f;

        if (rms > 0.004f)
        {
            float runningSum = 0.0f;
            cmnd[0] = 1.0f;

            for (int tau = 1; tau <= maxLag; ++tau)
            {
                float d = 0.0f;
                for (int j = 0; j < detWindow; ++j)
                {
                    const float diff = frame[(size_t) j] - frame[(size_t) (j + tau)];
                    d += diff * diff;
                }
                runningSum += d;
                cmnd[(size_t) tau] = runningSum > 0.0f ? d * (float) tau / runningSum : 1.0f;
            }

            int best = -1;
            for (int tau = minLag; tau < maxLag; ++tau)
            {
                if (cmnd[(size_t) tau] < 0.15f)
                {
                    while (tau + 1 < maxLag && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                        ++tau;
                    best = tau;
                    break;
                }
            }

            if (best > 1 && best < maxLag)
            {
                const float s0 = cmnd[(size_t) best - 1], s1 = cmnd[(size_t) best], s2 = cmnd[(size_t) best + 1];
                const float denom = 2.0f * (s0 - 2.0f * s1 + s2);
                const float tauF = std::abs (denom) > 1.0e-9f ? (float) best + (s0 - s2) / denom : (float) best;
                const float f0 = (float) detRate / tauF;

                if (f0 >= 70.0f && f0 <= 900.0f)
                {
                    voiced = true;
                    f0Hz = f0;
                    midi = 69.0f + 12.0f * std::log2 (f0 / 440.0f);
                }
            }
        }

        if (voiced)
        {
            // salto raro (posible error de octava): lo ignoramos unas pocas veces
            if (lastMidi > 0.0f && std::abs (midi - lastMidi) > 6.0f && jumpCount < 3)
            {
                ++jumpCount;
                return;
            }

            jumpCount = 0;
            lastMidi = midi;
            unvoicedHops = 0;

            const float periodSamples = (float) (sr / (double) f0Hz);
            const float halfGrain = (float) grainLen * 0.5f;
            const float k = std::max (1.0f, std::round (halfGrain / periodSamples));
            deltaTarget = k * periodSamples - halfGrain;

            const int note = nearestAllowedNote (midi);
            heldTarget = juce::jlimit (-3.0f, 3.0f, ((float) note - midi) * amount);
            targetShift = heldTarget;
        }
        else if (++unvoicedHops > 4)   // sin nota (consonantes, silencio): no tocar
        {
            targetShift = 0.0f;
            heldTarget = 0.0f;
            lastMidi = -1.0f;
        }
    }

    double sr = 44100.0;

    // cambiador de tono
    std::vector<float> ring;
    int ringSize = 0, ringMask = 0, writePos = 0, grainLen = 1920;
    float phase = 0.5f, currentShift = 0.0f, targetShift = 0.0f, heldTarget = 0.0f, smoothCoef = 1.0f;
    float delta = 0.0f, deltaTarget = 0.0f;   // ajuste para alinear las dos lecturas con el periodo de la voz

    // detector
    static constexpr int detWindow = 512;
    static constexpr int hopSize = 128;
    std::vector<float> hist, frame, cmnd;
    int decim = 2, minLag = 24, maxLag = 315, histLen = 829, histPos = 0, decimCount = 0, hopCount = 0;
    int jumpCount = 0, unvoicedHops = 0;
    float decimAcc = 0.0f, lastMidi = -1.0f;
    double detRate = 22050.0;

    // ajustes
    bool enabled = true;
    int key = 0, scale = 0;
    float amount = 1.0f, retuneMs = 10.0f;
};
