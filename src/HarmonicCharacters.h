#pragma once
#include "Parameters.h"
#include <complex>

namespace tele
{
// Both characters work on the engine's packed L+iR spectrum. Estimate a
// peak's sub-bin position from its phase advance over a quarter-window hop.
// Combining the two halves cancels the L/R cross terms.
struct PeakFrame
{
    using C = std::complex<float>;
    const std::vector<C>& now;
    const std::vector<C>& old;
    const std::vector<float>& power;
    const std::vector<float>& weight;
    int n;
    float binHz;

    bool peak(int k) const noexcept
    {
        return power[k] > 1.e-16f && power[k] > power[k-1] && power[k] >= power[k+1];
    }

    float frequency(int k) const noexcept
    {
        constexpr C rotations[] {{1,0},{0,-1},{-1,0},{0,1}};
        const auto phase = (now[k]*std::conj(old[k])+std::conj(now[n-k])*old[n-k])*rotations[k%4];
        return (k+std::clamp(std::arg(phase)*2.f/juce::MathConstants<float>::pi,-.5f,.5f))*binHz;
    }
};

class Diffraction
{
    using C = PeakFrame::C;
    struct Track { float phase = 0, hz = 0; };
    std::vector<Track> previous, next;
    bool running = false;

public:
    void prepare(int bins)
    {
        previous.resize(bins);
        next.resize(bins);
        reset();
    }

    void reset() noexcept { running = false; }

    void render(const Settings& s, const PeakFrame& f, float level, std::vector<C>& work) noexcept
    {
        if (!s.v[pull] || !s.v[capture]) return reset();
        std::fill(next.begin(),next.end(),Track{});
        constexpr float pi = juce::MathConstants<float>::pi;
        int last = -3;
        for (int k = 1; k < f.n/2; ++k)
        {
            if (!f.peak(k)) continue;
            const float hz = f.frequency(k);
            if (!(hz >= 20 && hz <= 20000)) continue;
            const float note = 69+12*std::log2(hz/s.v[tuning]);
            float distance = 12;
            for (int i = 0; i < 12; ++i)
                if (s.v[gridC+i])
                {
                    const float d = i+12*std::round((note-i)/12)-note;
                    if (std::abs(d) < std::abs(distance)) distance = d;
                }
            const float captureWeight = std::clamp(1+10*(s.v[capture]-std::abs(distance)),0.f,1.f);
            const float shift = hz*(std::exp2(distance*s.v[pull]/1200)-1)/f.binHz;
            // Each lobe owns its two shoulders except where a louder peak
            // shares one. Keep phase continuous across a bin boundary.
            const int start = last == k-2 && f.power[last] >= f.power[k] ? k : k-1;
            const int end = k+2 < f.n/2 && f.peak(k+2) && f.power[k+2] > f.power[k] ? k : k+1;
            last = k;
            if (!captureWeight || k+shift < 1 || k+shift >= f.n/2-1) continue;
            float phase = 0, closest = 1.1f*f.binHz;
            if (running)
                for (int j = k-1; j <= k+1; ++j)
                {
                    const float delta = std::abs(previous[j].hz-hz);
                    if (previous[j].hz && delta < closest)
                    {
                        closest = delta;
                        phase = previous[j].phase;
                    }
                }
            phase = std::remainder(phase+shift*pi*.5f,2*pi);
            next[k] = {phase,hz};
            // Translate around the window centre. Adjacent bins there have
            // opposite signs. Interpolate both channels with one rotation.
            const int step = int(std::floor(shift));
            const float t = shift-step;
            const C turn = std::polar(1.f/(1-.36f*t*(1-t)),phase)*(step%2 ? -1.f : 1.f);
            for (int j = std::max(1,start); j <= std::min(end,f.n/2-1); ++j)
            {
                const float gain = level*captureWeight*f.weight[j];
                const C a = f.now[j]*gain, b = f.now[f.n-j]*gain;
                work[j] -= a;
                work[f.n-j] -= b;
                const int dest = j+step;
                const C l = a*turn, r = b*std::conj(turn);
                if (dest > 0)
                {
                    work[dest] += (1-t)*l;
                    work[f.n-dest] += (1-t)*r;
                }
                if (dest+1 < f.n/2)
                {
                    work[dest+1] -= t*l;
                    work[f.n-dest-1] -= t*r;
                }
            }
        }
        previous.swap(next);
        running = true;
    }
};

class Caustics
{
    using C = PeakFrame::C;
    static constexpr float pi = juce::MathConstants<float>::pi;
    struct Peak { float hz = 0, strength = 0; };
    // Compete locally first so a loud bass note can't fill the shortlist.
    using Peaks = std::array<Peak,48>;
    struct Voice
    {
        float source = 0, ratio = 1, hz = 0, phase = 0;
        float age = 0, lifetime = 0, amplitude = 0, colour = 0;
        float glint = 0, seed = 0;
    };
    std::array<Voice,6> voices {};
    float levels[3] {};
    bool firstFrame = true;

    // Keep each pair's fundamentals in its register even on a single note.
    // Octave shifts preserve pitch class and the source used for tracking.
    static float inRegister(float hz, int pair) noexcept
    {
        if (pair > 0)
            while (hz < registerEdges[pair-1]) hz *= 2;
        if (pair < 2)
            while (hz >= registerEdges[pair]) hz *= .5f;
        return hz;
    }
    float current = 0, ripple = 0, energy = 0;
    uint32_t randomState = 1741;

    float random() noexcept
    {
        randomState = randomState*1664525u+1013904223u;
        return float(randomState >> 8)/16777216.f;
    }

    // Fold to one octave, then compare to simple intervals. Keep the
    // register of the candidate and only pull within a small neighbourhood.
    static float related(float hz, float anchor) noexcept
    {
        float base = anchor*std::exp2(std::floor(std::log2(hz/anchor)));
        float best = base;
        for (float r : {1.2f,1.25f,4.f/3,1.5f,5.f/3,2.f})
            if (std::abs(base*r-hz) < std::abs(best-hz)) best = base*r;
        return best;
    }

    void emerge(Voice& voice, int index, const Peaks& peaks, float strongest,
                float invent, float consonance, float speed, float hold) noexcept
    {
        // Overlapping registers, different phrase lengths. Newly emerging
        // voices listen to the loudest surviving voice for a moving anchor.
        constexpr float registers[] {150,330,620,970,1650,2900};
        const auto& leader = *std::max_element(voices.begin(),voices.end(),
            [](const Voice& a, const Voice& b) { return a.amplitude < b.amplitude; });
        float best = 0;
        for (const auto& p : peaks)
        {
            if (p.strength < .015f*strongest) continue;
            const float distance = std::log2(p.hz/registers[index]);
            const float strength = p.strength/strongest;
            float score = (strength+invent*.35f*std::sqrt(strength))/(1+distance*distance);
            score *= 1+invent*random()*3;
            float target = p.hz;
            if (leader.hz > 0)
            {
                const float ideal = related(target,leader.hz);
                const float error = (ideal-target)/target;
                const float attraction = consonance/(1+900*error*error);
                score *= .25f+attraction+1-consonance;
                target += invent*attraction*(ideal-target);
            }
            // Let even a single partial excite a small family of voices.
            if (index && random() < .72f*invent)
            {
                constexpr float ratios[] {.5f,2.f/3,1.25f,1.5f,2.f,3.f};
                target *= ratios[int(random()*6)];
            }
            if (target < 38 || target > 15000) continue;
            target = inRegister(target,index/2);
            for (const auto& other : voices)
                if (other.hz && std::abs(other.hz-target) < .055f*target) score = 0;
            if (score <= best) continue;
            best = score;
            voice.source = p.hz;
            voice.ratio = target/p.hz;
        }
        if (!best) return;
        voice.hz = voice.source*voice.ratio;
        voice.phase = random()*2*pi;
        voice.seed = random()*2*pi;
        voice.lifetime = (.34f+1.6f*hold)*(.65f+random())/(.55f+speed);
        voice.colour = (.2f+.8f*random());
        voice.glint = .5f;
    }

    // Seek a nearby simple interval with a stronger neighbour. Base the
    // comparison on tracked sources so two voices never chase each other's
    // modulation. Close approaches brighten the voice as it comes into tune.
    float attract(const Voice& voice, float& hz, float amount) const noexcept
    {
        float pull = 0, alignment = 0;
        for (const auto& other : voices)
        {
            if (&other == &voice || other.amplitude <= voice.amplitude*.5f) continue;
            const float ideal = related(hz,other.source*other.ratio);
            const float error = (ideal-hz)/hz;
            const float affinity = other.amplitude/(1+1600*error*error);
            if (affinity > alignment)
            {
                alignment = affinity;
                pull = ideal-hz;
            }
        }
        hz += amount*alignment*pull;
        return amount*alignment;
    }

    // DFT of a sinusoid multiplied by the engine's sine window, truncated
    // to the nearest sidelobes. Phase refers to the window centre. The
    // integral is 2 cos(pi*d)/(pi*(1-4*d*d)), with limit 1/2 at +/-1/2.
    static void partial(std::vector<C>& out, float bin, float phase, C stereo) noexcept
    {
        const int n = int(out.size());
        if (bin >= n/2-5) return;
        const C rotation = std::polar(1.f,phase);
        const C positive = stereo*rotation, negative = stereo*std::conj(rotation);
        const int centre = int(bin+.5f);
        const float numerator = (2/pi)*std::cos(pi*(bin-centre))*(centre%2 ? -1.f : 1.f);
        for (int k = std::max(1,centre-5); k <= centre+5; ++k)
        {
            const float d = k-bin;
            const float denominator = 1-4*d*d;
            const float w = std::abs(denominator) < .001f ? (k%2 ? -.5f : .5f) : numerator/denominator;
            out[k] += w*positive;
            out[n-k] += w*negative;
        }
    }

public:
    void reset() noexcept { *this = {}; }

    void render(const Settings& s, const PeakFrame& f, float dt, bool stereo,
                float level, std::vector<C>& work, std::vector<C>& send) noexcept
    {
        const float invent = .01f*s.v[discovery], consonance = .01f*s.v[harmony];
        const float hold = .01f*s.v[sustain], speed = .01f*s.v[flow];
        const float depth = .01f*s.v[movement], flutter = .01f*s.v[tremble];
        const float focus = .01f*s.v[concentration], replace = .35f+.65f*focus;
        Peaks peaks {};
        float power = 0, strongest = 0;
        for (int k = 1; k < f.n/2; ++k)
        {
            const float w = f.weight[k];
            if (k*f.binHz < 32 || k*f.binHz > 15000) continue;
            power += w*w*f.power[k];
            work[k] -= level*replace*w*f.now[k];
            work[f.n-k] -= level*replace*w*f.now[f.n-k];
            if (!w || !f.peak(k)) continue;
            const float hz = f.frequency(k);
            if (!(hz >= 38 && hz <= 15000)) continue;
            const float prominence = f.power[k]/(f.power[k]+f.power[k-1]+f.power[k+1]);
            const float oldPower = .5f*(std::norm(f.old[k])+std::norm(f.old[f.n-k]));
            const float stable = std::min(oldPower,f.power[k])/std::max(oldPower,f.power[k]);
            const float strength = w*std::sqrt(f.power[k])*(.4f+prominence)*(.55f+.45f*stable);
            auto& slot = peaks[int(5*std::log2(hz/38))];
            if (strength > slot.strength) slot = {hz,strength};
            strongest = std::max(strongest,strength);
        }

        // Bound the ensemble's combined power to a decaying envelope of
        // the profiled selection. No new voices are born in silence.
        const float release = std::exp(-dt/(.045f+.38f*hold));
        energy = std::max(power,energy*release*release);
        current = std::fmod(current+dt*(.24f+3.1f*speed),2*pi*10);
        ripple = std::fmod(ripple+dt*2*pi*5,2*pi*10);
        float chance[3];
        const float slew = firstFrame ? 1.f : 1-std::exp(-dt/.03f);
        firstFrame = false;
        for (int pair = 0; pair < 3; ++pair)
        {
            const float rarity = .01f*s.v[depthsRarity+2*pair];
            // Exponential waiting time between phrases, independent of FFT hop.
            chance[pair] = rarity == 0 ? 1.f : 1-std::exp(-dt*(1-rarity)/rarity);
            levels[pair] += slew*(.01f*s.v[depthsLevel+2*pair]-levels[pair]);
        }
        float sum = 0;
        for (int i = 0; i < int(voices.size()); ++i)
        {
            auto& v = voices[i];
            if (!v.hz && strongest > 1.e-6f
                && (chance[i/2] == 1 || random() < chance[i/2]))
                emerge(v,i,peaks,strongest,invent,consonance,speed,hold);
            if (!v.hz) continue;
            v.age += dt;
            float excitation = 0;
            if (v.age < v.lifetime && strongest > 1.e-6f)
            {
                Peak match;
                float closest = .07f+.13f*invent;
                for (auto p : peaks)
                {
                    if (p.strength < strongest*.01f) continue;
                    const float distance = std::abs(p.hz/v.source-1);
                    if (distance < closest)
                    {
                        closest = distance;
                        match = p;
                    }
                }
                if (match.hz)
                {
                    v.source += (match.hz-v.source)*(1-std::exp(-dt*(5+14*speed)));
                    excitation = std::sqrt(match.strength/strongest);
                }
            }
            const float attack = 1-std::exp(-dt/(.012f+.056f*v.colour));
            // Stagger retirement. Short voices can follow a new event
            // while longer ones still carry the previous chord.
            const float fade = std::exp(-dt/((.025f+.23f*hold)*(.35f+v.colour)));
            v.amplitude += (excitation-v.amplitude)*(excitation > v.amplitude ? attack : 1-fade);
            if (v.amplitude < .003f)
            {
                v = {};
                continue;
            }
            sum += v.amplitude*v.amplitude;
        }

        std::fill(send.begin(),send.end(),C{});
        const float budget = replace*.84f*std::sqrt(2*energy/std::max(1.f,sum));
        for (int i = 0; i < int(voices.size()); ++i)
        {
            auto& v = voices[i];
            if (!v.hz) continue;
            const float position = std::log2(v.source/220);
            const float field = std::sin(current+position)+.42f*std::sin(2.7f*current+.6f*position);
            const float wave = std::sin(4.3f*current+v.seed+.7f*field);
            const float tremor = std::sin(ripple+v.seed+wave)+.5f*std::sin(2.3f*ripple+field+v.seed);
            v.glint *= std::exp(-12*dt);
            if (random() < dt*(.35f+speed)) v.glint = 1;
            float target = v.source*v.ratio*(1+depth*(.015f*field+.01f*wave)+.003f*flutter*tremor);
            const float convergence = attract(v,target,invent*consonance*(.65f+.35f*wave));
            const float hz = v.hz+std::clamp(target-v.hz,-.24f*f.binHz,.24f*f.binHz);
            v.phase = std::remainder(v.phase+pi*dt*(v.hz+hz),2*pi);
            v.hz = hz;
            const float pan = depth*(.45f*field+.32f*wave);
            const float swell = .82f+depth*(.16f*field+.23f*wave)+.12f*flutter*tremor+focus*(.36f*v.glint+.18f*convergence);
            const C balance = stereo ? C(std::sqrt(.5f-.5f*pan),std::sqrt(.5f+.5f*pan)) : C(1,0);
            const C amplitude = balance*(budget*v.amplitude*swell*levels[i/2]);
            const float bin = hz/f.binHz;
            partial(send,bin,v.phase,amplitude);
            const float bright = invent*focus*(.65f+.35f*v.glint+.18f*convergence+.12f*flutter*tremor);
            partial(send,2*bin,2*v.phase+v.seed,amplitude*(.55f*bright*v.colour));
            partial(send,3*bin,3*v.phase,amplitude*(.44f*bright*(1-v.colour)));
        }
        for (int k = 0; k < f.n; ++k) work[k] += level*send[k];
    }
};
}
