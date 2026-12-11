#include "SafeAsioType.h"
#include "AudioDeviceSetup.h"
#include <cstdlib>
#include <functional>

namespace cdaw
{
    /** Passes the inner type's device-list change notifications on to our listeners. */
    struct SafeAsioType::Forwarder : public juce::AudioIODeviceType::Listener
    {
        explicit Forwarder (SafeAsioType& o) : owner (o) {}
        void audioDeviceListChanged() override  { owner.callDeviceChangeListeners(); }
        SafeAsioType& owner;
    };

    SafeAsioType::SafeAsioType (std::unique_ptr<juce::AudioIODeviceType> i)
        : juce::AudioIODeviceType (i->getTypeName()), inner (std::move (i))
    {
        forwarder = std::make_unique<Forwarder> (*this);
        inner->addListener (forwarder.get());
    }

    bool SafeAsioType::isHiddenDriver (const juce::String& name)
    {
        return name.containsIgnoreCase ("Generic Low Latency")
            || name.containsIgnoreCase ("Steinberg built-in");
    }

    void SafeAsioType::scanForDevices()
    {
        inner->scanForDevices();
    }

    juce::StringArray SafeAsioType::getDeviceNames (bool wantInputNames) const
    {
        juce::StringArray names;

        for (auto& n : inner->getDeviceNames (wantInputNames))
            if (! isHiddenDriver (n))
                names.add (n);

        return names;
    }

    int SafeAsioType::getDefaultDeviceIndex (bool forInput) const
    {
        auto names = getDeviceNames (forInput);

        // Prefer the user's interface driver.
        for (int i = 0; i < names.size(); ++i)
            if (names[i].containsIgnoreCase ("Yamaha Steinberg USB"))
                return i;

        auto innerNames = inner->getDeviceNames (forInput);
        auto innerDefault = innerNames[inner->getDefaultDeviceIndex (forInput)];
        return juce::jmax (0, names.indexOf (innerDefault));
    }

    int SafeAsioType::getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const
    {
        return device != nullptr ? getDeviceNames (asInput).indexOf (device->getName()) : -1;
    }

    bool SafeAsioType::hasSeparateInputsAndOutputs() const
    {
        return inner->hasSeparateInputsAndOutputs();
    }

    juce::AudioIODevice* SafeAsioType::createDevice (const juce::String& outputDeviceName, const juce::String& inputDeviceName)
    {
        if (isHiddenDriver (outputDeviceName) || isHiddenDriver (inputDeviceName))
            return nullptr;

        // An empty name means "default"; resolve it ourselves so the inner type can't pick a hidden driver.
        auto names = getDeviceNames (false);
        auto out = outputDeviceName.isNotEmpty() ? outputDeviceName : names[getDefaultDeviceIndex (false)];
        auto in = inputDeviceName.isNotEmpty() ? inputDeviceName : out;

        if (out.isEmpty() || ! names.contains (out))
            return nullptr;

        return inner->createDevice (out, in);
    }

   #if JUCE_LINUX
    namespace
    {
        /** JUCE's JACK device runs at whatever size the JACK server runs at and lists only that size, so the buffer
            size drop-downs have nothing to choose from, and a pick would do nothing. PipeWire's JACK layer takes the
            size from the client that opens (PIPEWIRE_QUANTUM, read when the client opens), so a pick makes a new
            client that asks for it. */
        class ResizableJackDevice final : public juce::AudioIODevice
        {
        public:
            ResizableJackDevice (const juce::String& output, const juce::String& input,
                                 std::function<juce::AudioIODevice*()> factory, std::unique_ptr<juce::AudioIODevice> first)
                : juce::AudioIODevice (output, "JACK"), outputName (output), inputName (input),
                  make (std::move (factory)), device (std::move (first))
            {
            }

            juce::StringArray getOutputChannelNames() override      { return device->getOutputChannelNames(); }
            juce::StringArray getInputChannelNames() override       { return device->getInputChannelNames(); }
            juce::Array<double> getAvailableSampleRates() override  { return device->getAvailableSampleRates(); }
            int getDefaultBufferSize() override                     { return device->getDefaultBufferSize(); }

            juce::Array<int> getAvailableBufferSizes() override
            {
                juce::Array<int> sizes;

                for (auto& c : AudioDeviceSetup::bufferSizeChoices (device->getAvailableBufferSizes(), device->getCurrentBufferSizeSamples(), true))
                    sizes.add (c.samples);

                return sizes;
            }

            juce::String open (const juce::BigInteger& inputs, const juce::BigInteger& outputs, double rate, int bufferSize) override
            {
                if (bufferSize > 0 && bufferSize != device->getCurrentBufferSizeSamples())
                {
                    device->close();
                    AudioDeviceSetup::requestJackBufferSize (bufferSize, rate, true);

                    // The new client reads the request as it opens; the old one goes once it exists.
                    if (std::unique_ptr<juce::AudioIODevice> fresh (make()); fresh != nullptr)
                        device = std::move (fresh);
                }

                return device->open (inputs, outputs, rate, bufferSize);
            }

            void close() override                                   { device->close(); }
            bool isOpen() override                                  { return device->isOpen(); }
            void start (juce::AudioIODeviceCallback* c) override    { device->start (c); }
            void stop() override                                    { device->stop(); }
            bool isPlaying() override                               { return device->isPlaying(); }
            juce::String getLastError() override                    { return device->getLastError(); }
            int getCurrentBufferSizeSamples() override              { return device->getCurrentBufferSizeSamples(); }
            double getCurrentSampleRate() override                  { return device->getCurrentSampleRate(); }
            int getCurrentBitDepth() override                       { return device->getCurrentBitDepth(); }
            juce::BigInteger getActiveOutputChannels() const override   { return device->getActiveOutputChannels(); }
            juce::BigInteger getActiveInputChannels() const override    { return device->getActiveInputChannels(); }
            int getOutputLatencyInSamples() override                { return device->getOutputLatencyInSamples(); }
            int getInputLatencyInSamples() override                 { return device->getInputLatencyInSamples(); }
            int getXRunCount() const noexcept override              { return device->getXRunCount(); }

            const juce::String outputName, inputName;

        private:
            std::function<juce::AudioIODevice*()> make;
            std::unique_ptr<juce::AudioIODevice> device;
        };

        class ResizableJackType final : public SafeAsioType
        {
        public:
            using SafeAsioType::SafeAsioType;

            juce::AudioIODevice* createDevice (const juce::String& outputDeviceName, const juce::String& inputDeviceName) override
            {
                auto names = getDeviceNames (false);
                auto out = outputDeviceName.isNotEmpty() ? outputDeviceName : names[getDefaultDeviceIndex (false)];
                auto in = inputDeviceName.isNotEmpty() ? inputDeviceName : out;

                std::unique_ptr<juce::AudioIODevice> first (SafeAsioType::createDevice (out, in));

                if (first == nullptr)
                    return nullptr;

                return new ResizableJackDevice (out, in, [this, out, in] { return SafeAsioType::createDevice (out, in); }, std::move (first));
            }

            int getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const override
            {
                if (auto* jack = dynamic_cast<ResizableJackDevice*> (device))
                    return getDeviceNames (asInput).indexOf (asInput ? jack->inputName : jack->outputName);

                return SafeAsioType::getIndexOfDevice (device, asInput);
            }
        };
    }
   #endif

    void registerAudioDeviceTypes (juce::AudioDeviceManager& adm)
    {
        // JUCE only creates its own list of device types when none is registered, so every platform's types
        // are named here.
       #if JUCE_ASIO
        if (auto* asio = juce::AudioIODeviceType::createAudioIODeviceType_ASIO())
            adm.addAudioDeviceType (std::make_unique<SafeAsioType> (std::unique_ptr<juce::AudioIODeviceType> (asio)));
       #endif

       #if JUCE_WASAPI
        if (auto* wasapi = juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared))
            adm.addAudioDeviceType (std::unique_ptr<juce::AudioIODeviceType> (wasapi));

        if (auto* exclusive = juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::exclusive))
            adm.addAudioDeviceType (std::unique_ptr<juce::AudioIODeviceType> (exclusive));
       #endif

       #if JUCE_LINUX
        // PipeWire (the default on current distributions) serves ALSA applications through its "pipewire" and
        // "default" PCM devices, and JACK applications through its own JACK layer. Ask it for CDAW's usual
        // 48 kHz / 128 sample cycle (the same as the Windows default) unless the user has chosen otherwise.
        if (juce::SystemStats::getEnvironmentVariable ("PIPEWIRE_QUANTUM", {}).isEmpty())
            ::setenv ("PIPEWIRE_QUANTUM", "128/48000", 0);

        if (auto* alsa = juce::AudioIODeviceType::createAudioIODeviceType_ALSA())
            adm.addAudioDeviceType (std::unique_ptr<juce::AudioIODeviceType> (alsa));

        if (auto* jack = juce::AudioIODeviceType::createAudioIODeviceType_JACK())
            adm.addAudioDeviceType (std::make_unique<ResizableJackType> (std::unique_ptr<juce::AudioIODeviceType> (jack)));
       #endif

       #if JUCE_MAC
        if (auto* coreAudio = juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio())
            adm.addAudioDeviceType (std::unique_ptr<juce::AudioIODeviceType> (coreAudio));
       #endif
    }
}
