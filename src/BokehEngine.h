#pragma once
#include "TimeCharacters.h"
#include "SpectralCharacters.h"
#include "HarmonicCharacters.h"
#if defined(__SSE2__) || defined(_M_X64)
 #include <emmintrin.h>
#endif

namespace tele
{
// Pack L + iR into one transform. Applying conjugate-symmetric operations
// to the two halves processes both real channels identically without crosstalk.
class BokehEngine
{
    using C = std::complex<float>;
    static constexpr int maxHistory = 9;
    int lookahead = 4, history = maxHistory, dryOffset = 0;
    struct Bin
    {
        float x, hz, diffuse;
        int column;
    };
public:
    void prepare(double rate, Resolution resolution = resolutions[0])
    {
        // Reject invalid host setup before converting delay lengths to integers.
        if (!(rate >= 8000 && rate <= 768000))
        {
            n = 0;
            return;
        }
        const int scale = Resolution::scale(rate);
        n = resolution.size*scale;
        hop = n/4;
        lookahead = resolution.ahead*scale/hop;
        // Precise centres nine frames. Other presets use five,
        // centred except in Live, which uses only current and past audio.
        history = lookahead == 4 ? maxHistory : 5;
        dryOffset = n-lookahead*hop;
        bins.resize(n/2+1);
        reverse.resize(n);
        roots.resize(n);
        window.resize(n);
        delay.resize(2*n);
        overlap.resize(n);
        work.resize(n);
        for (int i = 0; i < history; ++i) spectra[i].resize(n);
        send.resize(n);
        sendRing.resize(n);
        eligibleRing.resize(n);
        weights.resize(bins.size());
        scores.resize(bins.size());
        noteWeights.resize(bins.size());
        for (int i = 0; i < history; ++i) power[i].resize(bins.size());
        mask.resize(bins.size());
        tonality.resize(bins.size());
        prefix.resize(bins.size()+1);
        envelope.resize(bins.size());
        opticalTone.resize(bins.size());
        kPower.resize(n);
        KWeighting weighting;
        weighting.prepare(rate);
        const float pi = juce::MathConstants<float>::pi;
        reverse[0] = 0;
        for (int i = 0; i < n; ++i)
        {
            window[i] = std::sin(pi*i/n);
            reverse[i] = reverse[i/2]/2 + (i%2)*(n/2);
        }
        // Store each stage contiguously so neighbouring butterflies can
        // load their twiddles together. Smaller stages subsample the last.
        for (int i = 0; i < n/2; ++i) roots[n/2+i] = std::polar(1.f, -2*pi*i/n);
        for (int i = n/2-1; i > 0; --i) roots[i] = roots[2*i];
        hopSeconds = float(hop/rate);
        for (int k = 0; k <= n/2; ++k)
        {
            const float hz = float(k*rate/n);
            kPower[k] = kPower[(n-k)&(n-1)] = weighting.binPower(juce::MathConstants<double>::twoPi*k/n);
            const float x = frequencyX(hz);
            const float u = std::clamp((hz-55.f)/145.f,0.f,1.f);
            bins[k] = { x, hz, u*u*(3-2*u), int(x*(Lights::columns-1)+.5f) };
        }
        diffusion.prepare(rate);
        spectral.prepare(int(bins.size()),hopSeconds,resolution.size/2048.f);
        temporal.prepare(rate);
        grating.prepare(int(bins.size()));
        layer.reset(rate,.025);
        wet.reset(rate, .02);
        master.reset(rate, .02);
        reset();
    }

    int latency() const { return n ? n+lookahead*hop+TimeCharacters::latency : 0; }

    void reset() noexcept
    {
        pos = frame = 0;
        first = true;
        running = false;
        firstMask = true;
        auto clear = [](auto& v) { std::fill(v.begin(), v.end(), typename std::decay_t<decltype(v)>::value_type{}); };
        clear(delay);
        clear(overlap);
        for (auto& f : spectra) clear(f);
        for (auto& f : power) clear(f);
        clear(sendRing);
        clear(eligibleRing);
        temporal.reset();
        grating.reset();
        water.reset();
        waterRunning = false;
        spectral.reset();
        clear(envelope);
        diffusion.reset();
    }

    void process(juce::AudioBuffer<float>& audio, const Settings& s, Lights& lights, bool bypass) noexcept
    {
        if (n == 0) { audio.clear(); return; }
        if (!audio.getNumSamples() || !audio.getNumChannels()) return;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
        const auto gain = [](float db) { return juce::Decibels::decibelsToGain(db, -60.f); };
        wet.setTargetValue(s.v[mix]*.01f);
        master.setTargetValue(gain(s.v[output]));
        layer.setTargetValue(gain(s.v[bokehGain])*s.v[amount]*.01f);
        if (first)
        {
            wet.setCurrentAndTargetValue(wet.getTargetValue());
            master.setCurrentAndTargetValue(master.getTargetValue());
            layer.setCurrentAndTargetValue(layer.getTargetValue());
            first = false;
        }
        const bool active = s.v[amount] > 0 || layer.isSmoothing();
        temporal.update(s,active,right != nullptr);
        if (active && (s.v[character] <= dream || s.v[character] == caustics))
        {
            diffusion.update(s);
            running = true;
        }
        else if (running)
        {
            diffusion.update(s);
            if (!active || diffusion.silent())
            {
                running = false;
                diffusion.reset();
            }
        }
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto idx = pos & (n-1);
            const auto dry = delay[(pos+dryOffset) & (2*n-1)];
            // A single bad sample otherwise reaches both packed channels,
            // power-derived indices and feedback. Allow 36 dB of headroom.
            const auto clean = [](float x) { return std::abs(x) <= 64.f ? x : 0.f; };
            delay[pos] = { clean(left[i]), right ? clean(right[i]) : 0.f };
            const auto level = layer.getNextValue();
            const auto tail = running ? diffusion.tick(sendRing[idx])*level : C{};
            const auto aligned = temporal.tick({dry,overlap[idx]+tail,eligibleRing[idx]});
            const auto delta = aligned.direct+level*temporal.effect;
            const auto processed = (aligned.dry+wet.getNextValue()*delta)*master.getNextValue();
            sendRing[idx] = eligibleRing[idx] = {};
            const auto out = bypass ? aligned.dry : processed;
            left[i] = std::isfinite(out.real()) ? out.real() : 0.f;
            if (right) right[i] = std::isfinite(out.imag()) ? out.imag() : 0.f;
            overlap[idx] = {};
            pos = (pos+1) & (2*n-1);
            if ((pos & (hop-1)) == 0)
                render(s, lights, right != nullptr);
        }
    }

private:
    // In-place radix 2, with prepared permutation and twiddles. No shared FFT locks.
    void transform(std::vector<C>& a, bool inverse) const noexcept
    {
        for (int i = 0; i < n; ++i)
            if (i < reverse[i]) std::swap(a[i], a[reverse[i]]);
        // First stage has only the unit twiddle.
        for (int i = 0; i < n; i += 2)
        {
            const C b = a[i+1];
            a[i+1] = a[i]-b;
            a[i] += b;
        }
#if defined(__SSE2__) || defined(_M_X64)
        // Two complex butterflies in parallel. Flip the sine term on the
        // real lanes for forward, imaginary lanes for inverse.
        const auto signs = inverse ? _mm_setr_ps(0.f,-0.f,0.f,-0.f)
                                   : _mm_setr_ps(-0.f,0.f,-0.f,0.f);
#endif
        for (int half = 2; half < n; half *= 2)
        {
            for (int base = 0; base < n; base += 2*half)
            {
#if defined(__SSE2__) || defined(_M_X64)
                for (int j = 0; j < half; j += 2)
                {
                    auto* lo = reinterpret_cast<float*>(a.data()+base+j);
                    auto* hi = reinterpret_cast<float*>(a.data()+base+j+half);
                    const auto w = _mm_loadu_ps(reinterpret_cast<const float*>(roots.data()+half+j));
                    const auto re = _mm_shuffle_ps(w,w,_MM_SHUFFLE(2,2,0,0));
                    const auto im = _mm_xor_ps(_mm_shuffle_ps(w,w,_MM_SHUFFLE(3,3,1,1)),signs);
                    const auto x = _mm_loadu_ps(lo), y = _mm_loadu_ps(hi);
                    const auto swapped = _mm_shuffle_ps(y,y,_MM_SHUFFLE(2,3,0,1));
                    const auto b = _mm_add_ps(_mm_mul_ps(y,re),_mm_mul_ps(swapped,im));
                    _mm_storeu_ps(hi,_mm_sub_ps(x,b));
                    _mm_storeu_ps(lo,_mm_add_ps(x,b));
                }
#else
                for (int j = 0; j < half; ++j)
                {
                    const auto w = roots[half+j];
                    const C b = a[base+j+half]*(inverse ? std::conj(w) : w);
                    a[base+j+half] = a[base+j]-b;
                    a[base+j] += b;
                }
#endif
            }
        }
    }

    void render(const Settings& s, Lights& lights, bool stereo) noexcept
    {
        auto& current = spectra[frame];
        for (int i = 0; i < n; ++i)
            current[i] = delay[(pos+n+i) & (2*n-1)]*window[i];
        transform(current, false);
        for (int k = 0; k <= n/2; ++k)
            power[frame][k] = .5f*(std::norm(current[k])+std::norm(current[(n-k)&(n-1)]));

        const int centre = (frame+history-lookahead)%history;
        const int style = int(s.v[character]);
        const bool active = s.v[amount] > 0;
        const bool legacy = style <= dream;
        // A full-height uniform rectangle only uses frequency. The original
        // three characters also need tonality, and the meter needs scores.
        const bool usesScore = s.v[shape] != 0 || s.v[height] != 100 || s.v[profile] != uniform;
        const bool display = lights.enabled.load(std::memory_order_relaxed);
        if (usesScore || legacy || display) analyse(centre,s,lights,display);
        select(s,usesScore);
        const bool audio = TimeCharacters::accepts(style);
        const bool compensate = active && s.v[gainCompensation] != 0
                             && (style == fisheye || style == night || style == floaters || style == negative
                                 || style == ultraviolet || style == diffraction);
        const auto& input = spectra[centre];
        double selectedPower = 0;
        if (legacy)
            defocus(input,centre,s);
        else
            selectedPower = split(input,s,audio && active,compensate);
        const float level = juce::Decibels::decibelsToGain(s.v[bokehGain],-60.f)*s.v[amount]*.01f;
        const PeakFrame peaks {input,spectra[(centre+history-1)%history],power[centre],weights,n,bins[1].hz};
        if (active && style == diffraction) grating.render(s,peaks,level,work);
        else grating.reset();
        if (active && style == caustics)
        {
            water.render(s,peaks,hopSeconds,stereo,level,work,send);
            if (s.v[waterGlow] > 0) synthesise(send,sendRing);
        }
        else if (waterRunning) water.reset();
        waterRunning = active && style == caustics;
        if (active && !legacy && !audio && style != fisheye && style != blindSpot
            && style != diffraction && style != caustics)
            spectral.render(s,input,peaks.old,power[centre],weights,work,level,stereo);
        else
            spectral.reset();
        if (compensate) compensateSpectrum(selectedPower,style == ultraviolet);
        if ((active && !audio) || s.v[focusGain] != 0 || s.v[bokehGain] != 0)
            synthesise(work,overlap);
        if (active && (legacy || audio)) synthesise(send,legacy ? sendRing : eligibleRing);
        frame = (frame+1)%history;
    }

    void synthesise(std::vector<C>& spectrum, std::vector<C>& ring) noexcept
    {
        transform(spectrum,true);
        // Four overlapping squared sine windows sum to two.
        for (int i = 0; i < n; ++i)
            ring[(pos+i)&(n-1)] += spectrum[i]*(window[i]*(.5f/n));
    }

    // Estimate a peak's frequency from its phase advance over one hop.
    // Combining the two packed halves cancels L/R cross terms. Each peak
    // owns its main lobe, so leakage into adjacent bins doesn't change key.
    void weighNotes(int centre, const Settings& s) noexcept
    {
        const auto& p = power[centre];
        const auto& now = spectra[centre];
        const auto& old = spectra[(centre+history-1)%history];
        const PeakFrame peaks {now,old,p,weights,n,bins[1].hz};
        std::fill(noteWeights.begin(),noteWeights.end(),0.f);
        int last = -3;
        for (int k = 1; k < n/2; ++k)
        {
            if (!peaks.peak(k)) continue;
            const float hz = peaks.frequency(k);
            if (!(hz >= 20 && hz <= 20000)) continue;
            const float midi = 69+12*std::log2(hz/440.f);
            const int lower = int(midi);
            const float f = midi-lower;
            const float blend = f*f*(3-2*f);
            const float a = s.v[noteC+lower%12], b = s.v[noteC+(lower+1)%12];
            const float weight = a+(b-a)*blend;
            // Where lobes overlap, give the shared bin to the louder peak.
            const int start = last == k-2 && p[last] > p[k] ? k : k-1;
            for (int j = start; j <= k+1; ++j) noteWeights[j] = weight;
            last = k;
        }
    }

    void analyse(int centre, const Settings& s, Lights& lights, bool display) noexcept
    {
        const auto& p = power[centre];
        const int axis = int(s.v[analysis]);
        const bool pitched = axis == pitchAxis
            && std::any_of(s.v+noteC,s.v+noteC+12,[](float v) { return v == 0; });
        if (pitched) weighNotes(centre,s);
        const float scale = 8.f/(n*n);
        // Level is relative to the strongest bin in this frame, over 60 dB.
        const float reference = axis == 4 ? std::max(1.e-12f,*std::max_element(p.begin(),p.end())) : 1.f;
        for (int k = 0; k <= n/2; ++k)
        {
            // Compare against the shoulders, excluding the peak's main lobe.
            float shoulders = 0;
            for (int d : { 3, 5, 7 })
                shoulders += p[std::max(0,k-d)] + p[std::min(n/2,k+d)];
            const float peak = p[k]/(p[k]+shoulders+1.e-16f);
            float sum = 0, maximum = 0;
            for (int i = 0; i < history; ++i)
            {
                sum += power[i][k];
                maximum = std::max(maximum, power[i][k]);
            }
            // An isolated impulse occupies up to four overlapping sine
            // windows. Keep the two-frame floor and rescale the plateau.
            const float stable = std::clamp((sum/(maximum+1.e-16f)-2.f)/(history-2), 0.f, 1.f);
            const float tonal = peak*stable;
            tonality[k] = tonal;
            const float score = pitched ? tonal*noteWeights[k]
                              : axis == 0 || axis == pitchAxis ? tonal : axis == 1 ? stable : axis == 2 ? peak
                              : axis == 4 ? 1.f+std::log10(std::max(1.e-6f,p[k]/reference))/6.f
                              : .4f*tonal+.3f*(peak+stable);
            scores[k] = score;
            if (display && p[k]*scale > 1.e-10f)
            {
                const int row = int((1-score)*(Lights::rows-1)+.5f);
                auto& cell = lights.power[row*Lights::columns+bins[k].column];
                const auto level = p[k]*scale;
                if (level > cell.load(std::memory_order_relaxed))
                    cell.store(level, std::memory_order_relaxed);
            }
        }
    }

    void select(const Settings& s, bool usesScore) noexcept
    {
        const Selection selection(s);
        for (int k = 0; k <= n/2; ++k)
        {
            const float x = bins[k].x, y = usesScore ? 1-scores[k] : .5f;
            const float focus = s.focused(x,y,selection.box);
            const float w = selection.weight(x,y,1-focus);
            mask[k] = firstMask ? focus : mask[k]+.55f*(focus-mask[k]);
            weights[k] = firstMask ? w : weights[k]+.55f*(w-weights[k]);
        }
        firstMask = false;
    }

    // These spectral characters don't use the time send. Reuse it to isolate
    // the processed part of the spectrum from the two manual layer gains.
    // The overlap-add windows smooth the trim, including toggles.
    void compensateSpectrum(double selectedPower, bool weighted) noexcept
    {
        double processedPower = 0;
        for (int k = 0; k < n; ++k)
            processedPower += std::norm(work[k]+send[k])*(weighted ? kPower[k] : 1.f);
        const float delta = compensationGain(selectedPower,processedPower)-1;
        if (delta != 0)
            for (int k = 0; k < n; ++k)
                work[k] += delta*(work[k]+send[k]);
    }

    double split(const std::vector<C>& input, const Settings& s, bool reconstruct, bool compensate) noexcept
    {
        const float fg = juce::Decibels::decibelsToGain(s.v[focusGain],-60.f)-1;
        const float bg = juce::Decibels::decibelsToGain(s.v[bokehGain],-60.f)-1;
        const int style = int(s.v[character]);
        const float level = (bg+1)*s.v[amount]*.01f;
        const float peak = style == fisheye ? juce::Decibels::decibelsToGain(s.v[magnify])-1 : 0;
        const float skirt = .01f*s.v[periphery];
        const float centre = s.box().getCentreX();
        double selectedPower = 0;
        for (int k = 0; k <= n/2; ++k)
        {
            const int m = (n-k)&(n-1);
            float change = fg*mask[k]+bg*(1-mask[k]);
            if (compensate)
            {
                const float weight = level*weights[k];
                const float energy = std::norm(input[k])+(m == k ? 0.f : std::norm(input[m]));
                selectedPower += energy*weight*weight*(style == ultraviolet ? kPower[k] : 1.f);
                send[k] = input[k]*(weight-change);
                send[m] = input[m]*(weight-change);
            }
            if (style == blindSpot)
                change -= level*weights[k]*s.spotRemoval(bins[k].x);
            if (style == fisheye)
            {
                const float d = (bins[k].x-centre)*119.58941f/s.v[lensRadius];
                change += level*weights[k]*((peak+skirt)/(1+d*d)-skirt);
            }
            work[k] = input[k]*change;
            work[m] = input[m]*change;
            if (reconstruct)
            {
                send[k] = input[k]*weights[k];
                send[m] = input[m]*weights[k];
            }
        }
        return selectedPower;
    }

    // Compensate part of the high-frequency loss only when the selected
    // material is bright. Use the same gain for both channels and leave
    // protected bins and the bass out of both the estimate and the boost.
    float opticalBalance(const std::vector<float>& p, float rolloff) noexcept
    {
        const float shelf = 1.f/(1000*rolloff);
        float before = 0, after = 0;
        for (int k = 0; k <= n/2; ++k)
        {
            const float high = bins[k].hz*shelf;
            const float presence = bins[k].hz/2600.f;
            const float tone = (1-.34f*presence*presence/(1+presence*presence))
                             * (1-.60f*high*high/(1+high*high));
            opticalTone[k] = tone;
            const float w = weights[k]*bins[k].diffuse;
            const float energy = w*w*p[k];
            before += energy;
            after += energy*tone*tone;
        }
        return std::min(2.f, .2f+.8f*std::sqrt((before+1.e-12f)/(after+1.e-12f)));
    }

    void defocus(const std::vector<C>& input, int centre, const Settings& s) noexcept
    {
        const float fg = juce::Decibels::decibelsToGain(s.v[focusGain],-60.f);
        const float bg = juce::Decibels::decibelsToGain(s.v[bokehGain],-60.f);
        const float strength = s.v[amount]*.01f;
        const int style = int(s.v[character]);
        const float st = style == optical ? s.v[opticalWidth] : style == motion ? s.v[motionWidth] : 6.f;
        const float ratio = std::exp2(st/24.f);
        const float lower = 1-1/ratio, upper = ratio-1;
        const float rise = 1-std::exp(-1000*hopSeconds/s.v[attack]);
        const float contrast = .32f+.56f*(st-.5f)/1.5f;
        // Bring the onset softening forward in the dial travel. The physical
        // spread in Diffusion keeps growing linearly through the upper range.
        const float curve = 1.8f-.8f*strength;
        const auto& p = power[centre];
        const float balance = style == optical && strength > 0 ? opticalBalance(p,s.v[rolloff]) : 1.f;
        double feedPower = 0, removedPower = 0, coherentFeed = 0;

        // Fractional-width local power average. A prefix sum keeps the work
        // linear in FFT size even at the top of a wide smoothing band.
        prefix[0] = 0;
        for (int k = 0; k <= n/2; ++k) prefix[k+1] = prefix[k]+p[k];
        for (int k = 0; k <= n/2; ++k)
        {
            auto& e = envelope[k];
            e += (p[k] > e ? rise : .35f)*(p[k]-e);
            const float b = weights[k];
            float direct = (fg-1)*mask[k]+(bg-1)*(1-mask[k]);
            float feed = 0;
            if (strength > 0 && b > 0)
            {
                const float left = k*lower, right = std::min(k*upper,float(n/2-k));
                const int lo = k-int(left), hi = k+int(right);
                double sum = prefix[hi+1]-prefix[lo];
                if (lo > 0) sum += (left-int(left))*p[lo-1];
                if (hi < n/2) sum += (right-int(right))*p[hi+1];
                const float mean = float(sum/(1+left+right));
                const float protect = tonality[k];
                const float depth = bins[k].diffuse;
                if (style == optical)
                {
                    // Pull local power towards its spectral and temporal means.
                    // Bound the lift in quiet bins and retain the original phases.
                    const float inv = 1.f/(p[k]+1.e-16f);
                    const float spatial = std::min(5.f,mean*inv);
                    const float temporalMean = std::min(4.f,e*inv);
                    const float detail = contrast*(1-.65f*protect)*(spatial-1);
                    const float smooth = std::sqrt(1+.65f*detail+.30f*(temporalMean-1));
                    const float shape = smooth*opticalTone[k]*balance;

                    // Stable partials stay centred. At full intensity almost
                    // the entire attack passes through the short diffuser.
                    const float stable = std::clamp((protect-.2f)/.65f,0.f,1.f);
                    const float base = .19f*std::min(1.f,temporalMean);
                    const float core = base+(1-base)*stable*stable;
                    const float scatter = std::sqrt(std::max(0.f,1-core*core));
                    const float fade = strength*curve*depth;
                    const float dryPart = 1-fade+fade*core;
                    const float diffusePart = fade*scatter;
                    const float norm = 1.f/std::sqrt(dryPart*dryPart+diffusePart*diffusePart);
                    const float gain = (1+fade*(shape-1))*norm;
                    direct += bg*b*(gain*dryPart-1);
                    // The sample-rate layer ramp supplies the remaining
                    // strength and Bokeh gain on the return path.
                    feed = b*gain*curve*depth*scatter;
                }
                else
                {
                    const float prominence = std::max(0.f,p[k]-mean)/(p[k]+1.e-16f);
                    const float weight = depth*(style == motion ? .94f-.19f*protect : .998f-.115f*protect);
                    const float rounding = style == motion ? .18f*prominence*(1-.5f*protect)
                                                           : .22f*prominence*(1-.6f*protect);
                    const float shapeGain = 1-depth*rounding;
                    const float coherent = shapeGain*std::sqrt(1-weight*weight);
                    direct += bg*strength*b*(coherent-1);
                    feed = b*shapeGain*weight;
                    feedPower += p[k]*feed*feed;
                    removedPower += p[k]*b*b*(1-coherent*coherent);
                    coherentFeed += p[k]*b*coherent*feed;
                }
            }
            // Only synthesise the difference from delayed dry. Neutral gains
            // and zero amount give exactly zero, regardless of mask movement.
            const int mirror = (n-k)&(n-1);
            work[k] = input[k]*direct;
            work[mirror] = input[mirror]*direct;
            send[k] = input[k]*feed;
            send[mirror] = input[mirror]*feed;
        }
        if (style != optical && feedPower > 1.e-10)
            diffusion.setBalance(removedPower/feedPower,coherentFeed/feedPower);
    }

    int n = 0, hop = 0, pos = 0, frame = 0;
    float hopSeconds = 0;
    bool first = true, firstMask = true, running = false;
    juce::SmoothedValue<float> wet, master, layer;
    Diffusion diffusion;
    TimeCharacters temporal;
    SpectralCharacters spectral;
    Diffraction grating;
    Caustics water;
    bool waterRunning = false;
    std::vector<Bin> bins;
    std::vector<int> reverse;
    std::vector<float> window, mask, scores, noteWeights, weights, tonality, envelope, opticalTone;
    std::vector<double> prefix;
    std::vector<float> kPower;
    std::vector<C> roots, delay, overlap, work, send, sendRing, eligibleRing;
    std::array<std::vector<C>, maxHistory> spectra;
    std::array<std::vector<float>, maxHistory> power;
};
}
