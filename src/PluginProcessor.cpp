#include "BokehEngine.h"
#include "Editor.h"
#include <charconv>
#include <string_view>

namespace tele
{
class BokehProcessor final : public juce::AudioProcessor
{
public:
    BokehProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    {
    }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    double getTailLengthSeconds() const override
    {
        // Afterimage holds for up to 2 s, then decays by 60 dB in 6 s.
        return 9.0;
    }

    void prepareToPlay(double sampleRate, int) override
    {
        int latency;
        {
            const std::lock_guard lock(configuration);
            rate = sampleRate;
            latency = prepareEngine(resolution.load());
        }
        // Host listeners can call back into the processor synchronously.
        setLatencySamples(latency);
    }

    void releaseResources() override {}
    void reset() override { if (auto* engine = audioEngine()) engine->reset(); }

    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        processAudio(buffer, false);
    }

    using AudioProcessor::processBlockBypassed;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        processAudio(buffer, true);
    }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override
    {
        return new Editor(*this, parameters, lights, lassos, advancedMode, resolution, resolutionScale,
                          [this](int index)
                          {
                              setResolution(index);
                              updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
                          });
    }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override
    {
        auto tree = parameters.copyState();
        if (const int index = resolution.load()) tree.setProperty("resolution",resolutions[index].name,nullptr);
        if (auto mask = lassos.snapshot())
            tree.setProperty("lasso",juce::Base64::toBase64(mask->bits.data(),mask->bits.size()),nullptr);
        if (const auto xml = tree.createXml())
            copyXmlToBinary(*xml, destination);
    }

    void setStateInformation(const void* data, int size) override
    {
        // JUCE accepts short reads. Check the advertised XML payload first,
        // allowing wrapper padding after it. Our flat state needs ~28 KiB
        // even with a mask, and never contains declarations of entities.
        if (!data || size <= 8) return;
        const auto* bytes = static_cast<const char*>(data);
        const auto length = juce::ByteOrder::littleEndianInt(bytes+4);
        if (!length || length > 65536 || length > unsigned(size-8)) return;
        const std::string_view payload(bytes+8,length);
        if (!juce::CharPointer_UTF8::isValidString(payload.data(),int(length))
            || payload.find("<!") != payload.npos || payload.find('\0') != payload.npos
            || std::count(payload.begin(),payload.end(),'<') > 2*count+3) return;
        const auto xml = getXmlFromBinary(data, size);
        if (!xml || !xml->hasTagName("BOKEHState")) return;
        auto tree = juce::ValueTree::fromXml(*xml);
        int index = 0; // Older sessions always used Precision.
        if (tree.hasProperty("resolution"))
        {
            const auto name = tree["resolution"].toString();
            const auto it = std::find_if(std::begin(resolutions),std::end(resolutions),
                                         [&](Resolution r) { return name == r.name; });
            if (it == std::end(resolutions)) return;
            index = int(it-std::begin(resolutions));
            tree.removeProperty("resolution",nullptr);
        }
        LassoStore::Snapshot mask;
        if (tree.hasProperty("lasso"))
        {
            const auto encoded = tree["lasso"].toString();
            Lasso::Bits bits {};
            juce::MemoryOutputStream decoded(bits.data(),bits.size());
            if (encoded.length() != 4*((bits.size()+2)/3)
                || !juce::Base64::convertFromBase64(decoded,encoded)
                || decoded.getDataSize() != bits.size()
                || juce::Base64::toBase64(bits.data(),bits.size()) != encoded) return;
            mask = std::make_shared<Lasso>(bits);
            tree.removeProperty("lasso",nullptr);
        }
        // Sessions predating Headiness have exactly the original parameter set.
        if (tree.getNumChildren() == count-1 && !tree.getChildWithProperty("id","headiness").isValid())
            tree.appendChild(juce::ValueTree("PARAM", {{"id","headiness"},{"value",0.f}}),nullptr);
        if (tree.getNumChildren() != count) return;
        for (int i = 0; i < count; ++i)
        {
            auto child = tree.getChildWithProperty("id", controls[i].id);
            if (!child.hasType("PARAM") || child.getNumChildren() != 0) return;
            const auto str = child["value"].toString();
            const auto* begin = str.toRawUTF8();
            const auto* end = begin + str.getNumBytesAsUTF8();
            float value = 0;
            const auto parsed = std::from_chars(begin, end, value);
            const auto& range = parameters.getParameter(controls[i].id)->getNormalisableRange();
            if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(value)
                || value < range.start || value > range.end || (!isContinuous(i) && value != std::round(value))) return;
        }
        lassos.publish(std::move(mask));
        parameters.replaceState(tree);
        setResolution(index);
    }

protected:
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override
    {
        const auto output = layouts.getMainOutputChannelSet();
        return (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())
               && layouts.getMainInputChannelSet() == output;
    }

private:
    void setResolution(int index)
    {
        int latency = 0;
        {
            const std::lock_guard lock(configuration);
            if (index == resolution.load()) return;
            if (rate > 0) latency = prepareEngine(index);
            resolution.store(index);
        }
        setLatencySamples(latency);
    }

    // Prepare on the control thread. As in LassoStore, the audio thread
    // owns one slot and exchanges only indices at a block boundary.
    int prepareEngine(int index)
    {
        auto next = std::make_unique<BokehEngine>();
        next->prepare(rate,resolutions[index]);
        const int latency = next->latency();
        engines[writer] = std::move(next);
        writer = pending.exchange(writer | dirty) & ~dirty;
        engines[writer].reset();
        resolutionScale.store(Resolution::scale(rate));
        return latency;
    }

    BokehEngine* audioEngine() noexcept
    {
        if (pending.load() & dirty) reader = pending.exchange(reader) & ~dirty;
        return engines[reader].get();
    }

    void processAudio(juce::AudioBuffer<float>& buffer, bool bypassed)
    {
        const juce::ScopedNoDenormals noDenormals;
        auto settings = values.read();
        if (settings.v[shape] != 0) settings.lasso = lassos.readAudio();
        if (auto* engine = audioEngine()) engine->process(buffer, settings, lights, bypassed);
        else buffer.clear();
    }

    bool advancedMode = false; // Editor preference only, retained while this instance lives.
    State parameters { *this, nullptr, "BOKEHState", createParameters() };
    Parameters values { parameters };
    LassoStore lassos;
    Lights lights;
    std::mutex configuration;
    double rate = 0;
    std::atomic<int> resolution {0}, resolutionScale {1};
    static constexpr int dirty = 4;
    std::unique_ptr<BokehEngine> engines[3];
    int reader = 0, writer = 1;
    std::atomic<int> pending {2};
};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new tele::BokehProcessor();
}
