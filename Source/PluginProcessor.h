#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "Dsp/AutoTune.h"
#include "Dsp/VocalFx.h"

class TrapVocalProcessor : public juce::AudioProcessor
{
public:
    TrapVocalProcessor();
    ~TrapVocalProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void updateParameters();

    // --- las 10 etapas de la cadena ---
    AutoTune autoTune;                                   // 1
    Biquad hpfA, hpfB, mudCut;                           // 2
    juce::dsp::Compressor<float> compressor;             // 3
    float makeupGain = 1.0f;
    DeEsser deEsser;                                     // 4
    Saturator saturator;                                 // 5
    Biquad presence, air;                                // 6
    Biquad reverbHp, reverbLp;                           // 7
    juce::Reverb reverb;
    PingPongDelay delay;                                 // 8
    Doubler doubler;                                     // 9
    // 10: el Stereo Imager se calcula directamente en processBlock

    using Smoothed = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;
    Smoothed reverbSend, delaySend, doublerAmount, stereoWidth, outputGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrapVocalProcessor)
};
