#include "PluginProcessor.h"
#include "PluginEditor.h"

using Coefs = juce::dsp::IIR::ArrayCoefficients<float>;
static float db2g (float db) { return juce::Decibels::decibelsToGain (db); }
static float g2db (float g)  { return juce::Decibels::gainToDecibels (g, -100.0f); }
static float timeCoef (double seconds, double sr) { return (float) (1.0 - std::exp (-1.0 / (seconds * sr))); }

//============================================================ Loudness
void Loudness::prepare (double sr)
{
    // coeficientes da norma BS.1770 para qualquer taxa de amostragem
    auto K = [sr] (double f) { return std::tan (juce::MathConstants<double>::pi * f / sr); };
    double k = K (1681.974450955533), q = 0.7071752369554196;
    const double vh = std::pow (10.0, 3.999843853973347 / 20.0), vb = std::pow (vh, 0.4996667741545416);
    double a0 = 1.0 + k / q + k * k;
    const std::array<float, 6> s { (float) ((vh + vb * k / q + k * k) / a0), (float) (2.0 * (k * k - vh) / a0),
                                   (float) ((vh - vb * k / q + k * k) / a0), 1.0f,
                                   (float) (2.0 * (k * k - 1.0) / a0), (float) ((1.0 - k / q + k * k) / a0) };
    k = K (38.13547087602444); q = 0.5003270373238773; a0 = 1.0 + k / q + k * k;
    const std::array<float, 6> h { 1.0f, -2.0f, 1.0f, 1.0f,
                                   (float) (2.0 * (k * k - 1.0) / a0), (float) ((1.0 - k / q + k * k) / a0) };
    for (int c = 0; c < 2; ++c) { *shelf[c].coefficients = s; *hp[c].coefficients = h; }
    hop = juce::roundToInt (sr * 0.1);
    reset();
}

void Loudness::reset()
{
    for (int c = 0; c < 2; ++c) { shelf[c].reset(); hp[c].reset(); }
    count = filled = pos = 0; acc = 0.0;
    blocks.fill (0.0); histN.fill (0); histE.fill (0.0);
    shortTerm = integrated = -100.0f;
}

void Loudness::push (float l, float r)
{
    const float a = hp[0].processSample (shelf[0].processSample (l));
    const float b = hp[1].processSample (shelf[1].processSample (r));
    acc += (double) a * a + (double) b * b;
    if (++count < hop) return;

    blocks[(size_t) pos] = acc / count;
    pos = (pos + 1) % 30; filled = juce::jmin (filled + 1, 30);
    acc = 0.0; count = 0;

    auto lufs = [] (double e) { return e > 1.0e-10 ? (float) (-0.691 + 10.0 * std::log10 (e)) : -100.0f; };
    auto meanLast = [this] (int n)
    {
        double s = 0.0;
        for (int i = 1; i <= n; ++i) s += blocks[(size_t) ((pos - i + 30) % 30)];
        return s / n;
    };
    shortTerm = lufs (meanLast (filled));

    if (filled < 4) return;
    const double e = meanLast (4);              // bloco de 400 ms
    const float  m = lufs (e);
    if (m <= -70.0f) return;
    const int bin = juce::jlimit (0, 799, (int) ((m + 70.0f) * 10.0f));
    ++histN[(size_t) bin]; histE[(size_t) bin] += e;

    double sum = 0; juce::int64 num = 0;
    for (int i = 0; i < 800; ++i) { sum += histE[(size_t) i]; num += histN[(size_t) i]; }
    const int gate = juce::jlimit (0, 799, (int) ((lufs (sum / (double) num) - 10.0f + 70.0f) * 10.0f));
    sum = 0; num = 0;
    for (int i = gate; i < 800; ++i) { sum += histE[(size_t) i]; num += histN[(size_t) i]; }
    if (num > 0) integrated = lufs (sum / (double) num);
}

//============================================================ Limiter
void Limiter::prepare (int look, int det)
{
    delay = look + det; win = look + 1;
    dl.assign ((size_t) delay + 1, 0); dr.assign ((size_t) delay + 1, 0);
    qv.assign ((size_t) win + 1, 1); qi.assign ((size_t) win + 1, 0);
    avg.assign ((size_t) win, 1);
    reset();
}

void Limiter::reset()
{
    std::fill (dl.begin(), dl.end(), 0.0f); std::fill (dr.begin(), dr.end(), 0.0f);
    std::fill (avg.begin(), avg.end(), 1.0f);
    sum = win; held = 1.0f; w = head = tail = avgPos = 0; n = 0;
}

float Limiter::process (float& l, float& r, float peak, float ceiling, float rel)
{
    const float need = peak > ceiling ? ceiling / peak : 1.0f;
    const int cap = win + 1;

    // minimo deslizante
    while (head != tail && qv[(size_t) ((tail + cap - 1) % cap)] >= need) tail = (tail + cap - 1) % cap;
    qv[(size_t) tail] = need; qi[(size_t) tail] = n; tail = (tail + 1) % cap;
    while (qi[(size_t) head] <= n - win) head = (head + 1) % cap;
    ++n;

    const float m = qv[(size_t) head];
    held = juce::jmin (m, held + (1.0f - held) * rel);

    sum += held - avg[(size_t) avgPos];
    avg[(size_t) avgPos] = held; avgPos = (avgPos + 1) % win;
    const float g = (float) (sum / win);

    dl[(size_t) w] = l; dr[(size_t) w] = r;
    w = (w + 1) % (int) dl.size();        // a posicao seguinte guarda a amostra mais antiga
    l = dl[(size_t) w] * g; r = dr[(size_t) w] * g;
    return g;
}

//============================================================ True peak
TruePeak::TruePeak()
{
    const double pi = juce::MathConstants<double>::pi;
    for (int p = 0; p < 4; ++p)
    {
        double sum = 0;
        for (int i = 0; i < taps; ++i)
        {
            const double t = (double) (i - (delay - 1)) - p * 0.25;
            const double sinc = std::abs (t) < 1.0e-9 ? 1.0 : std::sin (pi * t) / (pi * t);
            const double win = 0.5 + 0.5 * std::cos (pi * juce::jlimit (-1.0, 1.0, t / 8.5));
            c[p][i] = (float) (sinc * win); sum += sinc * win;
        }
        for (int i = 0; i < taps; ++i) c[p][i] /= (float) sum;
    }
}

float TruePeak::push (float l, float r)
{
    hist[0][(size_t) w] = l; hist[1][(size_t) w] = r;
    w = (w + 1) % taps;                       // w aponta para a amostra mais antiga
    float peak = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int p = 0; p < 4; ++p)
        {
            float y = 0;
            for (int i = 0; i < taps; ++i) y += c[p][i] * hist[ch][(size_t) ((w + i) % taps)];
            peak = juce::jmax (peak, std::abs (y));
        }
    return peak;
}

//============================================================ Parametros
juce::AudioProcessorValueTreeState::ParameterLayout AbissalProcessor::layout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout p;

    auto f = [&p] (const char* id, const char* name, float lo, float hi, float def, const String& unit, float step = 0.1f)
    {
        p.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, String::fromUTF8 (name),
               NormalisableRange<float> (lo, hi, step), def,
               AudioParameterFloatAttributes().withLabel (unit)));
    };
    auto b = [&p] (const char* id, const String& name, bool def)
    { p.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };

    b ("bypass", "Bypass", false);
    b ("match",  "Volume igualado", false);
    f ("input",  "Entrada", -24, 24, 0, "dB");

    b ("cleanOn", "Limpeza", true);
    f ("hpf",    "Corte grave", 15, 60, 25, "Hz", 1);
    f ("mud",    "Lama 300", -6, 3, -1.5f, "dB");
    f ("lowdyn", "Domar grave", 0, 8, 2, "dB");
    f ("harsh",  "Domar aspereza", 0, 8, 2, "dB");

    b ("eqOn", "EQ de tom", true);
    f ("low",  "Peso 80", -4, 4, 0.5f, "dB");
    f ("mid",  "Médios 700", -4, 4, -0.5f, "dB");
    f ("pres", "Presença 3k", -4, 4, 0.5f, "dB");
    f ("air",  "Ar 12k", -4, 4, 1.0f, "dB");

    b ("compOn", "Cola", true);
    f ("thresh",  "Threshold", -30, 0, -14, "dB");
    f ("ratio",   "Ratio", 1.2f, 4, 2, ":1");
    f ("attack",  "Ataque", 3, 100, 30, "ms", 1);
    f ("release", "Release", 40, 600, 150, "ms", 1);
    f ("compmix", "Mix", 0, 100, 100, "%", 1);

    b ("colorOn", "Cor e imagem", true);
    f ("sat",    "Saturação", 0, 100, 20, "%", 1);
    f ("width",  "Largura", 50, 150, 105, "%", 1);
    f ("monobass", "Grave mono", 20, 200, 100, "Hz", 1);

    b ("loudOn",  "Clip e limiter", true);
    f ("push",    "Volume", 0, 14, 4, "dB");
    f ("shave",   "Raspar no limiter", 0, 3, 0.5f, "dB");
    f ("soft",    "Joelho do clip", 0, 100, 25, "%", 1);
    f ("ceiling", "Teto", -3, 0, -1.0f, "dB");
    return p;
}

juce::StringArray AbissalProcessor::presetNames()
{
    return { "Ponto de partida", "Death metal moderno", "Old school death", "Black metal",
             juce::String::fromUTF8 ("Sinfônico / progressivo") };
}

void AbissalProcessor::applyPreset (int index)
{
    static const char* ids[] = { "hpf","mud","lowdyn","harsh","low","mid","pres","air","thresh","ratio",
                                 "attack","release","compmix","sat","width","monobass","push","shave","soft","ceiling" };
    static const float v[5][20] = {
        { 28,-2.5f,3,3,   1.0f,-1.0f,1.0f,1.5f, -14,2.0f,30,150,100, 30,110,100, 5.0f,0.5f,25,-1.0f },
        { 30,-3.0f,4,3.5f,2.0f,-2.0f,1.5f,2.0f, -16,2.5f,30,120,100, 35,118,120, 7.0f,0.8f,20,-0.2f },
        { 28,-1.5f,3,2.5f,2.0f, 1.0f,0.5f,-0.5f,-14,2.0f,40,200, 90, 55,100, 90, 4.0f,0.8f,50,-1.0f },
        { 35,-2.5f,2,4.0f,0.0f,-1.0f,0.5f,1.5f, -14,2.0f,50,250, 80, 45,125, 90, 4.0f,0.8f,45,-1.0f },
        { 25,-2.0f,3,3.0f,1.0f,-1.0f,1.0f,2.0f, -15,1.7f,40,200, 90, 20,122, 90, 4.0f,1.0f,30,-1.0f } };

    index = juce::jlimit (0, 4, index);
    for (int i = 0; i < 20; ++i)
    {
        auto* p = apvts.getParameter (ids[i]);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (v[index][i]));
        p->endChangeGesture();
    }
}

bool AbissalProcessor::calibrateInput()
{
    const float in = mIn.load();
    if (in < -50.0f) return false;          // sem audio tocando
    auto* p = apvts.getParameter ("input");
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (-24.0f, 24.0f, targetLufs - in)));
    p->endChangeGesture();
    resetMeters = true;
    return true;
}

//============================================================ Processador
AbissalProcessor::AbissalProcessor()
    : AudioProcessor (BusesProperties().withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", layout()) {}

bool AbissalProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet()  == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void AbissalProcessor::prepareToPlay (double rate, int block)
{
    sr = rate; maxBlock = juce::jmax (16, block);
    os.initProcessing ((size_t) maxBlock);

    const int look = juce::roundToInt (sr * 0.0015);
    limiter.prepare (look * 4);
    safety.prepare (look, TruePeak::delay);
    latency = juce::roundToInt (os.getLatencyInSamples()) + look + safety.delay;
    setLatencySamples (latency);

    dry.setSize (2, maxBlock);
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) maxBlock, 2 };
    dryDelay.prepare (spec); dryDelay.setDelay ((float) latency);
    lowBand.prepare (spec); harshBand.prepare (spec);
    lowBand.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
    harshBand.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
    lowBand.setCutoffFrequency (110.0f);  lowBand.setResonance (1.0f);
    harshBand.setCutoffFrequency (4200.0f); harshBand.setResonance (1.4f);

    inLoud.prepare (sr); outLoud.prepare (sr);
    updateFilters();
    for (auto* s : { &gIn, &gPush, &gMatch, &bypassMix }) s->reset (sr, 0.03);
    gIn.setCurrentAndTargetValue (db2g (get ("input")));
    gPush.setCurrentAndTargetValue (db2g (get ("push")));
    gMatch.setCurrentAndTargetValue (1.0f);
    bypassMix.setCurrentAndTargetValue (get ("bypass") > 0.5f ? 1.0f : 0.0f);
    reset();
}

void AbissalProcessor::reset()
{
    for (auto* f : { hpf, mud, lowSh, mid, pres, air, scHp }) { f[0].reset(); f[1].reset(); }
    sideHp.reset(); lowBand.reset(); harshBand.reset();
    os.reset(); limiter.reset(); safety.reset(); detector.reset(); meterPeak.reset(); dryDelay.reset();
    inLoud.reset(); outLoud.reset();
    lowEnv = harshEnv = compEnv = 0; msIn = msOut = 0; peakHold = 0;
}

void AbissalProcessor::updateFilters()
{
    const float airF = (float) juce::jmin (12000.0, sr * 0.4);
    for (int c = 0; c < 2; ++c)
    {
        *hpf[c].coefficients   = Coefs::makeHighPass   (sr, get ("hpf"), 0.707f);
        *mud[c].coefficients   = Coefs::makePeakFilter (sr, 300.0f, 1.0f, db2g (get ("mud")));
        *lowSh[c].coefficients = Coefs::makeLowShelf   (sr, 80.0f, 0.707f, db2g (get ("low")));
        *mid[c].coefficients   = Coefs::makePeakFilter (sr, 700.0f, 0.7f, db2g (get ("mid")));
        *pres[c].coefficients  = Coefs::makePeakFilter (sr, 3000.0f, 0.8f, db2g (get ("pres")));
        *air[c].coefficients   = Coefs::makeHighShelf  (sr, airF, 0.707f, db2g (get ("air")));
        *scHp[c].coefficients  = Coefs::makeHighPass   (sr, 100.0f, 0.707f);
    }
    *sideHp.coefficients = Coefs::makeHighPass (sr, get ("monobass"), 0.707f);
}

void AbissalProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumChannels() < 2) return;
    // alguns hosts mandam blocos maiores que o combinado
    for (int start = 0; start < buffer.getNumSamples(); start += maxBlock)
    {
        juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, start,
                                       juce::jmin (maxBlock, buffer.getNumSamples() - start));
        processChunk (part);
    }
}

void AbissalProcessor::processChunk (juce::AudioBuffer<float>& buf)
{
    const int n = buf.getNumSamples();
    float* L = buf.getWritePointer (0);
    float* R = buf.getWritePointer (1);

    if (resetMeters.exchange (false)) { inLoud.reset(); outLoud.reset(); peakHold = 0; }
    updateFilters();

    const bool cleanOn = get ("cleanOn") > 0.5f, eqOn = get ("eqOn") > 0.5f, compOn = get ("compOn") > 0.5f,
               colorOn = get ("colorOn") > 0.5f, loudOn = get ("loudOn") > 0.5f;

    gIn.setTargetValue (db2g (get ("input")));
    gPush.setTargetValue (loudOn ? db2g (get ("push")) : 1.0f);
    bypassMix.setTargetValue (get ("bypass") > 0.5f ? 1.0f : 0.0f);

    for (int i = 0; i < n; ++i)
    {
        dryDelay.pushSample (0, L[i]); dryDelay.pushSample (1, R[i]);
        dry.setSample (0, i, dryDelay.popSample (0));
        dry.setSample (1, i, dryDelay.popSample (1));
        inLoud.push (L[i], R[i]);
        const float g = gIn.getNextValue();
        L[i] *= g; R[i] *= g;
    }

    const float lowMax = get ("lowdyn"), harshMax = get ("harsh");
    const float thr = get ("thresh"), slope = 1.0f - 1.0f / get ("ratio"), cmix = get ("compmix") * 0.01f;
    const float att = timeCoef (get ("attack") * 0.001, sr), rel = timeCoef (get ("release") * 0.001, sr);
    const float dynAtt = timeCoef (0.008, sr), dynRel = timeCoef (0.12, sr);
    float maxLow = 0, maxHarsh = 0, maxComp = 0;

    // EQ dinamico: so atenua quando a faixa passa do limite
    auto dynBand = [&] (juce::dsp::StateVariableTPTFilter<float>& f, float q, float& env,
                        float limitDb, float maxCut, float& meter, float& l, float& r)
    {
        const float bl = f.processSample (0, l) / q, br = f.processSample (1, r) / q;
        const float pk = juce::jmax (std::abs (bl), std::abs (br));
        env += (pk - env) * (pk > env ? dynAtt : dynRel);
        const float cut = juce::jlimit (0.0f, maxCut, (g2db (env) - limitDb) * 0.5f);
        const float k = 1.0f - db2g (-cut);
        l -= k * bl; r -= k * br;
        meter = juce::jmax (meter, cut);
    };

    for (int i = 0; i < n; ++i)
    {
        float l = L[i], r = R[i];
        if (cleanOn)
        {
            l = mud[0].processSample (hpf[0].processSample (l));
            r = mud[1].processSample (hpf[1].processSample (r));
            dynBand (lowBand,   1.0f, lowEnv,   -14.0f, lowMax,   maxLow,   l, r);
            dynBand (harshBand, 1.4f, harshEnv, -22.0f, harshMax, maxHarsh, l, r);
        }
        if (eqOn)
        {
            l = air[0].processSample (pres[0].processSample (mid[0].processSample (lowSh[0].processSample (l))));
            r = air[1].processSample (pres[1].processSample (mid[1].processSample (lowSh[1].processSample (r))));
        }
        if (compOn)
        {
            // detector sem subgrave para o bumbo nao bombear a master
            const float det = juce::jmax (std::abs (scHp[0].processSample (l)), std::abs (scHp[1].processSample (r)));
            const float over = g2db (det) - thr, knee = 6.0f;
            float target = 0.0f;
            if (over >= knee * 0.5f)       target = over * slope;
            else if (over > -knee * 0.5f)  target = slope * juce::square (over + knee * 0.5f) / (2.0f * knee);
            compEnv += (target - compEnv) * (target > compEnv ? att : rel);
            const float g = 1.0f - cmix + cmix * db2g (-compEnv);
            l *= g; r *= g;
            maxComp = juce::jmax (maxComp, compEnv);
        }
        if (colorOn)
        {
            const float m = 0.5f * (l + r);
            const float s = sideHp.processSample (0.5f * (l - r)) * get ("width") * 0.01f;
            l = m + s; r = m - s;
        }
        const float push = gPush.getNextValue();
        L[i] = l * push; R[i] = r * push;
    }

    // saturacao, clip e limiter em 4x para reduzir aliasing e picos entre amostras
    juce::dsp::AudioBlock<float> block (buf);
    auto up = os.processSamplesUp (block);
    float* ul = up.getChannelPointer (0);
    float* ur = up.getChannelPointer (1);

    const float sat = colorOn ? get ("sat") * 0.01f : 0.0f;
    const float drive = 1.0f + sat * 1.5f;
    const float ceiling = db2g (get ("ceiling"));
    const float clipAt = ceiling * db2g (get ("shave"));
    const float kneeStart = clipAt * (1.0f - 0.5f * get ("soft") * 0.01f);
    const float kneeRange = juce::jmax (1.0e-6f, clipAt - kneeStart);
    const float limRel = timeCoef (0.06, sr * 4.0);
    float maxClip = 0, minLim = 1.0f;

    for (size_t i = 0; i < up.getNumSamples(); ++i)
    {
        float s[2] = { ul[i], ur[i] };
        for (auto& x : s)
        {
            if (sat > 0.0f) x += sat * (std::tanh (drive * x) / drive - x);
            if (loudOn)
            {
                const float a = std::abs (x);
                if (a > kneeStart)
                {
                    const float y = kneeStart + kneeRange * std::tanh ((a - kneeStart) / kneeRange);
                    maxClip = juce::jmax (maxClip, g2db (a) - g2db (y));
                    x = std::copysign (y, x);
                }
            }
        }
        // o limiter sempre roda (mantem a latencia fixa); desligado, o teto fica fora de alcance
        minLim = juce::jmin (minLim, limiter.process (s[0], s[1], juce::jmax (std::abs (s[0]), std::abs (s[1])),
                                                  loudOn ? ceiling : 1.0e6f, limRel));
        ul[i] = s[0]; ur[i] = s[1];
    }
    os.processSamplesDown (block);

    // segunda etapa: garante o teto tambem entre as amostras (0,1 dB de folga)
    const float tpCeil = loudOn ? ceiling * db2g (-0.1f) : 1.0e6f;
    const float tpRel = timeCoef (0.05, sr);
    for (int i = 0; i < n; ++i)
        minLim = juce::jmin (minLim, safety.process (L[i], R[i], detector.push (L[i], R[i]), tpCeil, tpRel));

    const double slow = timeCoef (3.0, sr);
    for (int i = 0; i < n; ++i)
    {
        if (loudOn) { L[i] = juce::jlimit (-ceiling, ceiling, L[i]); R[i] = juce::jlimit (-ceiling, ceiling, R[i]); }

        const float dl = dry.getSample (0, i), dr = dry.getSample (1, i);
        const double ei = 0.5 * (dl * dl + dr * dr), eo = 0.5 * (L[i] * L[i] + R[i] * R[i]);
        if (ei > 1.0e-7) { msIn += (ei - msIn) * slow; msOut += (eo - msOut) * slow; }
    }

    gMatch.setTargetValue (get ("match") > 0.5f && msOut > 1.0e-9
                               ? juce::jlimit (0.1f, 1.0f, (float) std::sqrt (msIn / msOut)) : 1.0f);

    for (int i = 0; i < n; ++i)
    {
        const float g = gMatch.getNextValue(), x = bypassMix.getNextValue();
        L[i] = L[i] * g * (1.0f - x) + dry.getSample (0, i) * x;
        R[i] = R[i] * g * (1.0f - x) + dry.getSample (1, i) * x;
        outLoud.push (L[i], R[i]);
    }

    for (int k = 0; k < n; ++k) peakHold = juce::jmax (peakHold, meterPeak.push (L[k], R[k]));

    mIn = inLoud.shortTerm; mOut = outLoud.shortTerm; mInt = outLoud.integrated; mPeak = g2db (peakHold);
    // os medidores sobem na hora e descem devagar, para dar tempo de ler
    const float fall = (float) std::exp (-n / (sr * 0.4));
    auto hold = [fall] (std::atomic<float>& m, float v) { m = juce::jmax (v, m.load() * fall); };
    hold (mLow, maxLow); hold (mHarsh, maxHarsh); hold (mComp, maxComp);
    hold (mClip, maxClip); hold (mLim, -g2db (minLim));
}

void AbissalProcessor::getStateInformation (juce::MemoryBlock& d)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, d);
}

void AbissalProcessor::setStateInformation (const void* d, int size)
{
    if (auto xml = getXmlFromBinary (d, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* AbissalProcessor::createEditor() { return new AbissalEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AbissalProcessor(); }
