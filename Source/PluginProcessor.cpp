#include "PluginProcessor.h"

namespace
{
    using Param  = juce::AudioParameterFloat;
    using Range  = juce::NormalisableRange<float>;
    using Group  = juce::AudioProcessorParameterGroup;

    std::unique_ptr<Param> makeFloat (const char* id, const char* name, float lo, float hi,
                                      float def, const char* unit, float skew = 1.0f, float step = 0.1f)
    {
        return std::make_unique<Param> (juce::ParameterID { id, 1 }, name,
                                        Range (lo, hi, step, skew), def,
                                        juce::AudioParameterFloatAttributes().withLabel (unit));
    }
}

TrapVocalProcessor::TrapVocalProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETROS", createParameterLayout())
{
}

// ----------------------------------------------------------------------------
//  Todos los controles del plugin. Los valores por defecto son un ajuste "trap".
// ----------------------------------------------------------------------------
juce::AudioProcessorValueTreeState::ParameterLayout TrapVocalProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    {   // 1 - Auto-Tune
        auto g = std::make_unique<Group> ("tune", "1 Auto-Tune", " | ");
        g->addChild (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "tuneOn", 1 }, "Auto-Tune activado", true));
        g->addChild (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "tuneKey", 1 }, "Tono (nota base)",
                        juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));
        g->addChild (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "tuneScale", 1 }, "Escala",
                        juce::StringArray { "Cromatica", "Mayor", "Menor" }, 0));
        g->addChild (makeFloat ("tuneSpeed", "Velocidad de correccion", 0.0f, 200.0f, 10.0f, "ms", 0.5f));
        g->addChild (makeFloat ("tuneAmount", "Cantidad de correccion", 0.0f, 100.0f, 100.0f, "%"));
        layout.add (std::move (g));
    }
    {   // 2 - EQ de limpieza
        auto g = std::make_unique<Group> ("eq1", "2 EQ limpieza", " | ");
        g->addChild (makeFloat ("hpf", "Filtro graves (corte)", 40.0f, 300.0f, 90.0f, "Hz", 0.5f));
        g->addChild (makeFloat ("mudFreq", "Zona turbia (frecuencia)", 150.0f, 800.0f, 300.0f, "Hz", 0.5f));
        g->addChild (makeFloat ("mudGain", "Zona turbia (reduccion)", -12.0f, 0.0f, -3.0f, "dB"));
        layout.add (std::move (g));
    }
    {   // 3 - Compresor
        auto g = std::make_unique<Group> ("comp", "3 Compresor", " | ");
        g->addChild (makeFloat ("compThresh", "Umbral", -40.0f, 0.0f, -20.0f, "dB"));
        g->addChild (makeFloat ("compRatio", "Ratio", 1.0f, 10.0f, 4.0f, ":1"));
        g->addChild (makeFloat ("compAttack", "Ataque", 1.0f, 50.0f, 8.0f, "ms", 0.5f));
        g->addChild (makeFloat ("compRelease", "Liberacion", 20.0f, 400.0f, 90.0f, "ms", 0.5f));
        g->addChild (makeFloat ("compMakeup", "Ganancia de compensacion", 0.0f, 12.0f, 4.0f, "dB"));
        layout.add (std::move (g));
    }
    {   // 4 - De-esser
        auto g = std::make_unique<Group> ("deess", "4 De-Esser", " | ");
        g->addChild (makeFloat ("deessFreq", "Frecuencia de las S", 4000.0f, 10000.0f, 6500.0f, "Hz", 0.7f));
        g->addChild (makeFloat ("deessThresh", "Umbral", -50.0f, -10.0f, -30.0f, "dB"));
        g->addChild (makeFloat ("deessAmount", "Cantidad", 0.0f, 100.0f, 50.0f, "%"));
        layout.add (std::move (g));
    }
    {   // 5 - Saturacion
        auto g = std::make_unique<Group> ("sat", "5 Saturacion", " | ");
        g->addChild (makeFloat ("satDrive", "Saturacion", 0.0f, 100.0f, 25.0f, "%"));
        layout.add (std::move (g));
    }
    {   // 6 - EQ final
        auto g = std::make_unique<Group> ("eq2", "6 EQ final", " | ");
        g->addChild (makeFloat ("presence", "Presencia (3.5 kHz)", -6.0f, 9.0f, 2.0f, "dB"));
        g->addChild (makeFloat ("air", "Brillo (11 kHz)", -6.0f, 9.0f, 3.0f, "dB"));
        layout.add (std::move (g));
    }
    {   // 7 - Reverb
        auto g = std::make_unique<Group> ("rev", "7 Reverb (send)", " | ");
        g->addChild (makeFloat ("revSend", "Cantidad (send)", 0.0f, 100.0f, 15.0f, "%"));
        g->addChild (makeFloat ("revSize", "Tamano", 0.0f, 100.0f, 55.0f, "%"));
        layout.add (std::move (g));
    }
    {   // 8 - Delay
        auto g = std::make_unique<Group> ("del", "8 Delay (send)", " | ");
        g->addChild (makeFloat ("delSend", "Cantidad (send)", 0.0f, 100.0f, 15.0f, "%"));
        g->addChild (makeFloat ("delTime", "Tiempo", 50.0f, 1000.0f, 250.0f, "ms", 0.6f));
        g->addChild (makeFloat ("delFeedback", "Repeticiones", 0.0f, 80.0f, 30.0f, "%"));
        layout.add (std::move (g));
    }
    {   // 9 - Doubler
        auto g = std::make_unique<Group> ("dbl", "9 Doubler", " | ");
        g->addChild (makeFloat ("dblAmount", "Cantidad", 0.0f, 100.0f, 20.0f, "%"));
        layout.add (std::move (g));
    }
    {   // 10 - Stereo Imager
        auto g = std::make_unique<Group> ("img", "10 Stereo Imager", " | ");
        g->addChild (makeFloat ("width", "Anchura estereo", 0.0f, 200.0f, 120.0f, "%"));
        layout.add (std::move (g));
    }
    {   // Salida
        auto g = std::make_unique<Group> ("out", "Salida", " | ");
        g->addChild (makeFloat ("outGain", "Volumen de salida", -24.0f, 12.0f, 0.0f, "dB"));
        layout.add (std::move (g));
    }

    return layout;
}

// ----------------------------------------------------------------------------
//  Lee los controles y se los pasa a cada etapa (una vez por bloque de audio)
// ----------------------------------------------------------------------------
void TrapVocalProcessor::updateParameters()
{
    autoTune.setParams (param ("tuneOn") > 0.5f, (int) param ("tuneKey"), (int) param ("tuneScale"),
                        param ("tuneSpeed"), param ("tuneAmount") * 0.01f);

    hpfA.setHighPass (param ("hpf"), 0.54f);       // dos filtros seguidos = 24 dB/octava
    hpfB.setHighPass (param ("hpf"), 1.31f);
    mudCut.setPeak (param ("mudFreq"), 1.2f, param ("mudGain"));

    compressor.setThreshold (param ("compThresh"));
    compressor.setRatio (param ("compRatio"));
    compressor.setAttack (param ("compAttack"));
    compressor.setRelease (param ("compRelease"));
    makeupGain = juce::Decibels::decibelsToGain (param ("compMakeup"));

    deEsser.setParams (param ("deessFreq"), param ("deessThresh"), param ("deessAmount") * 0.01f);
    saturator.setDrive (param ("satDrive") * 0.01f);

    presence.setPeak (3500.0f, 0.9f, param ("presence"));
    air.setHighShelf (11000.0f, 0.7f, param ("air"));

    reverbHp.setHighPass (300.0f, 0.707f);         // el reverb no recibe graves ni agudos extremos
    reverbLp.setLowPass (6000.0f, 0.707f);

    juce::Reverb::Parameters rp;
    rp.roomSize = 0.3f + 0.65f * param ("revSize") * 0.01f;
    rp.damping = 0.55f;
    rp.wetLevel = 1.0f;
    rp.dryLevel = 0.0f;
    rp.width = 1.0f;
    rp.freezeMode = 0.0f;
    reverb.setParameters (rp);

    delay.setParams (param ("delTime"), param ("delFeedback") * 0.01f);

    reverbSend.setTargetValue (param ("revSend") * 0.01f);
    delaySend.setTargetValue (param ("delSend") * 0.01f);
    doublerAmount.setTargetValue (param ("dblAmount") * 0.01f * 0.6f);
    stereoWidth.setTargetValue (param ("width") * 0.01f);
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (param ("outGain")));
}

void TrapVocalProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    autoTune.prepare (sampleRate);
    for (auto* f : { &hpfA, &hpfB, &mudCut, &presence, &air, &reverbHp, &reverbLp })
        f->prepare (sampleRate);

    compressor.prepare ({ sampleRate, (juce::uint32) samplesPerBlock, 1 });
    compressor.reset();

    deEsser.prepare (sampleRate);
    reverb.setSampleRate (sampleRate);
    reverb.reset();
    delay.prepare (sampleRate);
    doubler.prepare (sampleRate);

    for (auto* s : { &reverbSend, &delaySend, &doublerAmount, &stereoWidth, &outputGain })
        s->reset (sampleRate, 0.03);

    updateParameters();
    for (auto* s : { &reverbSend, &delaySend, &doublerAmount, &stereoWidth, &outputGain })
        s->setCurrentAndTargetValue (s->getTargetValue());

    // Avisa a FL Studio del pequeno retraso del Auto-Tune para que lo compense
    setLatencySamples (autoTune.getLatencySamples());
}

bool TrapVocalProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

// ----------------------------------------------------------------------------
//  Aqui pasa el audio por las 10 etapas, muestra a muestra
// ----------------------------------------------------------------------------
void TrapVocalProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (buffer.getNumChannels() < 2)
        return;

    updateParameters();

    const int numSamples = buffer.getNumSamples();
    float* left  = buffer.getWritePointer (0);
    float* right = buffer.getWritePointer (1);

    for (int s = 0; s < numSamples; ++s)
    {
        // La voz se trata como una sola señal (mono)
        float x = 0.5f * (left[s] + right[s]);

        x = autoTune.process (x);                                  // 1 Auto-Tune

        x = mudCut.process (hpfB.process (hpfA.process (x)));      // 2 EQ de limpieza

        x = compressor.processSample (0, x) * makeupGain;          // 3 Compresor

        x = deEsser.process (x);                                   // 4 De-Esser

        x = saturator.process (x);                                 // 5 Saturacion

        x = air.process (presence.process (x));                    // 6 EQ final

        // 7 Reverb (send): una copia filtrada de la voz entra en el reverb
        float rvL = reverbLp.process (reverbHp.process (x));
        float rvR = rvL;
        reverb.processStereo (&rvL, &rvR, 1);
        const float rs = reverbSend.getNextValue();

        // 8 Delay (send)
        float dlL = 0.0f, dlR = 0.0f;
        delay.process (x, dlL, dlR);
        const float ds = delaySend.getNextValue();

        // 9 Doubler
        float dbL = 0.0f, dbR = 0.0f;
        doubler.process (x, dbL, dbR);
        const float da = doublerAmount.getNextValue();

        // Mezcla: voz + reverb + delay + doble
        const float rvGain = 0.5f * rs;   // el reverb de JUCE es 2x mas fuerte que la entrada
        float outL = x + rvL * rvGain + dlL * ds + dbL * da;
        float outR = x + rvR * rvGain + dlR * ds + dbR * da;

        // 10 Stereo Imager (mas anchura = mas "lados", el centro no cambia)
        const float mid  = 0.5f * (outL + outR);
        const float side = 0.5f * (outL - outR) * stereoWidth.getNextValue();
        const float og = outputGain.getNextValue();

        left[s]  = (mid + side) * og;
        right[s] = (mid - side) * og;
    }
}

juce::AudioProcessorEditor* TrapVocalProcessor::createEditor()
{
    // Interfaz automatica: un control por parametro, agrupados por etapa
    return new juce::GenericAudioProcessorEditor (*this);
}

void TrapVocalProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void TrapVocalProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));

    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TrapVocalProcessor();
}
