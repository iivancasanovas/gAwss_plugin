#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <cmath>

// ============================================================================
//  Piezas pequenas que usa la cadena de voz.
// ============================================================================

// ---------------------------------------------------------------------------
//  Biquad: un filtro de EQ (pasa-altos, campana, estante de agudos...).
//  Solo recalcula el filtro cuando cambias un ajuste.
// ---------------------------------------------------------------------------
class Biquad
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        filter.coefficients = new juce::dsp::IIR::Coefficients<float> (1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
        filter.reset();
        lastType = -1;
    }

    void setHighPass  (float f, float q)               { update (1, f, q, 0.0f); }
    void setLowPass   (float f, float q)               { update (2, f, q, 0.0f); }
    void setBandPass  (float f, float q)               { update (3, f, q, 0.0f); }
    void setPeak      (float f, float q, float gainDb) { update (4, f, q, gainDb); }
    void setHighShelf (float f, float q, float gainDb) { update (5, f, q, gainDb); }

    float process (float x) { return filter.processSample (x); }

private:
    void update (int type, float f, float q, float gainDb)
    {
        if (type == lastType && f == lastF && q == lastQ && gainDb == lastG)
            return;

        lastType = type; lastF = f; lastQ = q; lastG = gainDb;

        const float fc = juce::jlimit (20.0f, (float) (0.49 * sr), f);
        const float gain = juce::Decibels::decibelsToGain (gainDb);

        switch (type)
        {
            case 1:  filter.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass  (sr, fc, q); break;
            case 2:  filter.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass   (sr, fc, q); break;
            case 3:  filter.coefficients = juce::dsp::IIR::Coefficients<float>::makeBandPass  (sr, fc, q); break;
            case 4:  filter.coefficients = juce::dsp::IIR::Coefficients<float>::makePeakFilter (sr, fc, q, gain); break;
            default: filter.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighShelf (sr, fc, q, gain); break;
        }
    }

    juce::dsp::IIR::Filter<float> filter;
    double sr = 44100.0;
    int lastType = -1;
    float lastF = 0.0f, lastQ = 0.0f, lastG = 0.0f;
};

// ---------------------------------------------------------------------------
//  DeEsser: baja el volumen SOLO de la zona aguda de las "s" cuando se pasan.
// ---------------------------------------------------------------------------
class DeEsser
{
public:
    void prepare (double sampleRate)
    {
        band.prepare (sampleRate);
        attackCoef  = std::exp (-1.0f / (0.001f * (float) sampleRate));
        releaseCoef = std::exp (-1.0f / (0.040f * (float) sampleRate));
        env = 0.0f;
    }

    void setParams (float freqHz, float thresholdDb, float amount01)
    {
        band.setBandPass (freqHz, 1.2f);
        threshold = thresholdDb;
        amount = amount01;
    }

    float process (float x)
    {
        const float b = band.process (x);          // solo la zona de las "s"
        const float a = std::abs (b);
        const float coef = a > env ? attackCoef : releaseCoef;
        env = coef * env + (1.0f - coef) * a;

        const float levelDb = juce::Decibels::gainToDecibels (env, -100.0f);
        const float over = levelDb - threshold;
        const float reductionDb = over > 0.0f ? juce::jmin (12.0f, over * amount) : 0.0f;
        const float g = juce::Decibels::decibelsToGain (-reductionDb);

        return x - b * (1.0f - g);                 // baja solo esa zona
    }

private:
    Biquad band;
    float env = 0.0f, attackCoef = 0.9f, releaseCoef = 0.99f, threshold = -30.0f, amount = 0.5f;
};

// ---------------------------------------------------------------------------
//  Saturator: da cuerpo y caracter redondeando los picos (como un amplificador).
// ---------------------------------------------------------------------------
class Saturator
{
public:
    void setDrive (float drive01)
    {
        gain = 1.0f + 7.0f * drive01;
        mix = juce::jlimit (0.0f, 1.0f, drive01 * 1.5f);
    }

    float process (float x) const
    {
        const float wet = std::tanh (gain * x) / gain;
        return x + (wet - x) * mix;
    }

private:
    float gain = 1.0f, mix = 0.0f;
};

// ---------------------------------------------------------------------------
//  PingPongDelay: eco que rebota entre izquierda y derecha.
// ---------------------------------------------------------------------------
class PingPongDelay
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        size = juce::nextPowerOfTwo ((int) (2.2 * sr));
        mask = size - 1;
        bufL.assign ((size_t) size, 0.0f);
        bufR.assign ((size_t) size, 0.0f);
        w = 0;
        lpL = lpR = 0.0f;
        lpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 4000.0f / (float) sr);
        time.reset (sr, 0.08);
        time.setCurrentAndTargetValue (0.25f * (float) sr);
    }

    void setParams (float timeMs, float feedback01)
    {
        time.setTargetValue (timeMs * 0.001f * (float) sr);
        feedback = feedback01;
    }

    void process (float in, float& outL, float& outR)
    {
        const float d = juce::jlimit (2.0f, (float) size - 4.0f, time.getNextValue());
        const float dl = read (bufL, d);
        const float dr = read (bufR, d);

        lpL += lpCoef * (dl - lpL);     // los ecos pierden agudos al repetirse
        lpR += lpCoef * (dr - lpR);

        bufL[(size_t) w] = in + feedback * lpR;
        bufR[(size_t) w] = feedback * lpL;
        w = (w + 1) & mask;

        outL = dl;
        outR = dr;
    }

private:
    float read (const std::vector<float>& buf, float delay) const
    {
        const int di = (int) delay;
        const float frac = delay - (float) di;
        const int i0 = (w - di) & mask;
        const int i1 = (i0 - 1) & mask;
        return buf[(size_t) i0] * (1.0f - frac) + buf[(size_t) i1] * frac;
    }

    std::vector<float> bufL, bufR;
    int size = 0, mask = 0, w = 0;
    double sr = 44100.0;
    float feedback = 0.3f, lpL = 0.0f, lpR = 0.0f, lpCoef = 0.5f;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> time;
};

// ---------------------------------------------------------------------------
//  Doubler: crea dos "copias" de la voz, un poco retrasadas y con una
//  variacion minima de tiempo, repartidas a izquierda y derecha.
// ---------------------------------------------------------------------------
class Doubler
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        size = juce::nextPowerOfTwo ((int) (0.1 * sr));
        mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        w = 0;
        ph1 = 0.0f;
        ph2 = 0.37f;
    }

    void process (float in, float& outL, float& outR)
    {
        buf[(size_t) w] = in;

        const float twoPi = juce::MathConstants<float>::twoPi;
        const float d1 = (0.018f + 0.0015f * std::sin (twoPi * ph1)) * (float) sr;
        const float d2 = (0.027f + 0.0020f * std::sin (twoPi * ph2)) * (float) sr;

        ph1 += 0.31f / (float) sr; if (ph1 >= 1.0f) ph1 -= 1.0f;
        ph2 += 0.23f / (float) sr; if (ph2 >= 1.0f) ph2 -= 1.0f;

        const float v1 = read (d1);
        const float v2 = read (d2);

        outL = v1 + 0.3f * v2;
        outR = v2 + 0.3f * v1;

        w = (w + 1) & mask;
    }

private:
    float read (float delay) const
    {
        const int di = (int) delay;
        const float frac = delay - (float) di;
        const int i0 = (w - di) & mask;
        const int i1 = (i0 - 1) & mask;
        return buf[(size_t) i0] * (1.0f - frac) + buf[(size_t) i1] * frac;
    }

    std::vector<float> buf;
    int size = 0, mask = 0, w = 0;
    double sr = 44100.0;
    float ph1 = 0.0f, ph2 = 0.37f;
};
