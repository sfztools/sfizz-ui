// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Audio.h"
#include "miniaudio_config.h"
#include <cstdio>

namespace sfizz2 {

struct AudioOutput::Impl {
    ~Impl()
    {
        if (hasContext)
            ma_context_uninit(&context);
    }

    ma_context context;
    ma_device device;
    bool hasContext = false;
    bool hasDevice = false;
};

namespace {

    // Not all the systems tell when a device is gone, such as PulseAudio when it
    // quits. Some wireless devices need seconds to start.
    constexpr std::chrono::seconds kTimeout { 5 };

    std::chrono::steady_clock::duration currentTime() { return std::chrono::steady_clock::now().time_since_epoch(); }

    /// Those which make a sound, from the preferred one
    std::vector<ma_backend> enabledBackends()
    {
        std::vector<ma_backend> backends;
        for (int i = 0; i < MA_BACKEND_COUNT; ++i) {
            const auto backend = static_cast<ma_backend>(i);
            if (backend != ma_backend_null && backend != ma_backend_custom && ma_is_backend_enabled(backend))
                backends.push_back(backend);
        }
        return backends;
    }

} // namespace

AudioOutput::AudioOutput(Client& client)
    : client_(client)
{
}

AudioOutput::~AudioOutput()
{
    close();
}

bool AudioOutput::running() const
{
    return running_ && currentTime() - lastRender_.load() < kTimeout;
}

std::vector<std::string> AudioOutput::systems()
{
    std::vector<std::string> names;
    for (ma_backend backend : enabledBackends())
        names.push_back(ma_get_backend_name(backend));
    return names;
}

std::vector<std::string> AudioOutput::devices() const
{
    std::vector<std::string> names;
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    if (impl_ && ma_context_get_devices(&impl_->context, &infos, &count, nullptr, nullptr) == MA_SUCCESS) {
        for (ma_uint32 i = 0; i < count; ++i)
            names.push_back(infos[i].name);
    }
    return names;
}

bool AudioOutput::open(const Settings& settings)
{
    close();
    impl_.reset();

    std::vector<ma_backend> backends;
    if (settings.system.empty()) {
        backends = enabledBackends();
    } else {
        for (int i = 0; i < MA_BACKEND_COUNT; ++i) {
            if (settings.system == ma_get_backend_name(static_cast<ma_backend>(i)))
                backends.push_back(static_cast<ma_backend>(i));
        }
    }

    details_ = settings.system.empty() ? "No audio system is available" : settings.system + " is not available";
    // Without a device, keep the first system, to list its devices
    std::unique_ptr<Impl> first;
    std::string firstDetails;
    for (ma_backend backend : backends) {
        impl_ = std::make_unique<Impl>();
        ma_context_config config = ma_context_config_init();
        config.threadPriority = ma_thread_priority_realtime;
        config.pulse.pApplicationName = "sfizz";
        config.jack.pClientName = "sfizz";
        impl_->hasContext = ma_context_init(&backend, 1, &config, &impl_->context) == MA_SUCCESS;
        if (!impl_->hasContext)
            continue;
        if (openDevice(settings))
            return true;
        if (!first) {
            first = std::move(impl_);
            firstDetails = details_;
        }
    }
    impl_ = std::move(first);
    if (impl_)
        details_ = firstDetails;
    return false;
}

bool AudioOutput::openDevice(const Settings& settings)
{
    const char* const system = ma_get_backend_name(impl_->context.backend);

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = 0; // the one of the device
    config.periodSizeInFrames = settings.bufferSize;
    if (settings.bufferSize == 0 && impl_->context.backend == ma_backend_pulseaudio)
        config.periodSizeInMilliseconds = 10; // miniaudio has 25, which is slow to respond to the keys
    config.performanceProfile = ma_performance_profile_low_latency;
    config.wasapi.usage = ma_wasapi_usage_pro_audio;
    config.pulse.pStreamNamePlayback = "sfizz";
    config.pUserData = this;
    config.dataCallback = [](ma_device* device, void* output, const void*, ma_uint32 frames) {
        AudioOutput& self = *static_cast<AudioOutput*>(device->pUserData);
        self.lastRender_ = currentTime();
        self.client_.renderAudio(static_cast<float*>(output), frames);
    };
    config.notificationCallback = [](const ma_device_notification* notification) {
        if (notification->type == ma_device_notification_type_stopped)
            static_cast<AudioOutput*>(notification->pDevice->pUserData)->running_ = false;
    };

    bool found = settings.device.empty();
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    ma_device_id id;
    if (!found && ma_context_get_devices(&impl_->context, &infos, &count, nullptr, nullptr) == MA_SUCCESS) {
        for (ma_uint32 i = 0; i < count && !found; ++i) {
            if (settings.device == infos[i].name) {
                id = infos[i].id;
                config.playback.pDeviceID = &id;
                found = true;
            }
        }
    }

    ma_result result = ma_device_init(&impl_->context, &config, &impl_->device);
    if (result == MA_SUCCESS) {
        impl_->hasDevice = true;
        client_.prepareAudio(impl_->device.sampleRate);
        lastRender_ = currentTime();
        running_ = true;
        result = ma_device_start(&impl_->device);
        if (result != MA_SUCCESS)
            close();
    }
    if (result != MA_SUCCESS) {
        details_ = std::string(system) + ": " + ma_result_description(result);
        return false;
    }

    const auto& playback = impl_->device.playback;
    const double latency = 1000.0 * playback.internalPeriodSizeInFrames * playback.internalPeriods / playback.internalSampleRate;
    char text[128];
    std::snprintf(text, sizeof(text), "%s, %g kHz", system, impl_->device.sampleRate / 1000.0);
    details_ = text;
    std::snprintf(text, sizeof(text), found ? "Working, %.0f ms delay" : "Not connected, using the default (%.0f ms delay)", latency);
    status_ = text;
    return true;
}

void AudioOutput::close()
{
    if (impl_ && impl_->hasDevice) {
        // miniaudio does not wake the thread up otherwise, and waits for it
        // forever if the server is gone
        if (impl_->context.backend == ma_backend_pulseaudio)
            ma_device_stop(&impl_->device);
        ma_device_uninit(&impl_->device);
        impl_->hasDevice = false;
        client_.finishAudio();
    }
    running_ = false;
}

} // namespace sfizz2
