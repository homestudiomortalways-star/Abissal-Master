#include "../Source/PluginProcessor.h"
#include <iostream>

static int fails = 0;
static void check (bool ok, const juce::String& what) { std::cout << (ok ? "OK    " : "FALHA ") << what << "\n"; if (! ok) ++fails; }

static void set (AbissalProcessor& p, const char* id, float v)
{ auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }

// sinal parecido com metal: bumbo, baixo, "guitarras" com ruido
static juce::AudioBuffer<float> music (double sr, int len)
{
    juce::AudioBuffer<float> b (2, len); juce::Random rnd (7);
    for (int i = 0; i < len; ++i)
    {
        const double t = i / sr, k = std::fmod (t, 0.125);
        const float kick = (float) (std::sin (2 * juce::MathConstants<double>::pi * 60 * k) * std::exp (-k * 35));
        const float bass = (float) std::sin (2 * juce::MathConstants<double>::pi * 82 * t);
        for (int c = 0; c < 2; ++c)
            b.setSample (c, i, 0.45f * kick + 0.18f * bass + 0.3f * (rnd.nextFloat() * 2 - 1));
    }
    return b;
}

static juce::AudioBuffer<float> run (AbissalProcessor& p, const juce::AudioBuffer<float>& in, int block)
{
    auto out = in; juce::MidiBuffer midi;
    for (int s = 0; s < out.getNumSamples(); s += block)
    {
        juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), 2, s, juce::jmin (block, out.getNumSamples() - s));
        p.processBlock (part, midi);
    }
    return out;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        const auto in = music (sr, (int) sr * 8);
        for (int preset = 0; preset < 5; ++preset)
        {
            AbissalProcessor p; p.applyPreset (preset);
            p.prepareToPlay (sr, 512);
            auto out = run (p, in, preset == 1 ? 1500 : 512);
            bool finite = true;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < out.getNumSamples(); ++i) finite = finite && std::isfinite (out.getSample (c, i));
            const float peak = juce::Decibels::gainToDecibels (out.getMagnitude (0, out.getNumSamples()));
            const float ceil = p.apvts.getRawParameterValue ("ceiling")->load();
            check (finite && peak <= ceil + 0.001f && p.mPeak.load() <= ceil + 0.15f, juce::String ((int) sr) + " preset " + juce::String (preset)
                   + "  pico " + juce::String (peak, 2) + " (teto " + juce::String (ceil, 1) + ")  TP " + juce::String (p.mPeak.load(), 2)
                   + "  LUFS in " + juce::String (p.mIn.load(), 1) + " out " + juce::String (p.mInt.load(), 1)
                   + "  clip " + juce::String (p.mClip.load(), 1) + " lim " + juce::String (p.mLim.load(), 1));
        }
    }
    {   // bypass precisa ser identico a entrada atrasada pela latencia informada
        AbissalProcessor p; set (p, "bypass", 1); p.prepareToPlay (48000, 512);
        auto in = music (48000, 48000); auto out = run (p, in, 512);
        const int lat = p.getLatencySamples(); float err = 0;
        for (int i = lat; i < 48000; ++i) err = juce::jmax (err, std::abs (out.getSample (0, i) - in.getSample (0, i - lat)));
        check (err < 1.0e-6f, "bypass transparente, latencia " + juce::String (lat));
    }
    {   // com tudo desligado, a latencia informada tem que bater com a real
        AbissalProcessor p;
        for (auto id : { "cleanOn", "eqOn", "compOn", "colorOn", "loudOn" }) set (p, id, 0);
        p.prepareToPlay (48000, 512);
        juce::AudioBuffer<float> in (2, 4096); in.clear(); in.setSample (0, 100, 0.5f); in.setSample (1, 100, 0.5f);
        auto out = run (p, in, 512); int at = 0;
        for (int i = 0; i < 4096; ++i) if (std::abs (out.getSample (0, i)) > std::abs (out.getSample (0, at))) at = i;
        check (at - 100 == p.getLatencySamples(), "latencia medida " + juce::String (at - 100));
    }
    {   // referencia do medidor: seno estereo 1 kHz a -23 dBFS = -23 LUFS
        Loudness m; m.prepare (48000); const float a = juce::Decibels::decibelsToGain (-23.0f);
        for (int i = 0; i < 48000 * 5; ++i)
        { const float x = a * (float) std::sin (2 * juce::MathConstants<double>::pi * 1000 * i / 48000.0); m.push (x, x); }
        check (std::abs (m.integrated + 23.0f) < 0.2f, "medidor LUFS " + juce::String (m.integrated, 2));
    }
    for (float peakDb : { -1.0f, -6.0f, -12.0f, -18.0f })
    {
        auto in = music (48000, 48000 * 8);
        in.applyGain (juce::Decibels::decibelsToGain (peakDb) / in.getMagnitude (0, in.getNumSamples()));
        AbissalProcessor p; p.applyPreset (1); p.prepareToPlay (48000, 512); run (p, in, 512);
        const bool did = p.calibrateInput(); run (p, in, 512);
        check (did && p.mComp > 0.5f && p.mClip > 0.3f && p.mHarsh > 0.3f,
               "calibrado, pico " + juce::String (peakDb, 0) + "  entrada " + juce::String (p.apvts.getRawParameterValue ("input")->load(), 1)
               + "  saida " + juce::String (p.mOut.load(), 1) + " LUFS  grave " + juce::String (p.mLow.load(), 1)
               + " aspereza " + juce::String (p.mHarsh.load(), 1) + " comp " + juce::String (p.mComp.load(), 1)
               + " clip " + juce::String (p.mClip.load(), 1) + " lim " + juce::String (p.mLim.load(), 1));
    }
    if (argc > 1)
    {
        AbissalProcessor p; p.applyPreset (1); p.prepareToPlay (48000, 512); run (p, music (48000, 48000 * 5), 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::File f (argv[1]); f.deleteFile(); juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
    return fails;
}
