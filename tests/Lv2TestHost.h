// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Minimal in-process LV2 host shared by the sfizz tests and benchmarks.

#pragma once

#include "Lv2Ids.h"

#include <ardour/lv2_extensions.h>
#include <lv2/atom/forge.h>
#include <lv2/atom/util.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/log/log.h>
#include <lv2/midi/midi.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/patch/patch.h>
#include <lv2/state/state.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>
#include <lv2/worker/worker.h>
#include <mod-hmi.h>

#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <iostream>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            std::cerr << "FAIL at " << __FILE__ << ":" << __LINE__ << ": " << #cond << "\n"; \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace lv2test {

// Ports of the stereo plugin. They must never change, since hosts save them.
enum PortIndex {
    PORT_IN,
    PORT_OUT,
    PORT_OUT_LEFT,
    PORT_OUT_RIGHT,
    PORT_VOLUME,
    PORT_POLYPHONY,
    PORT_SUSTAIN_CANCELS_RELEASE,
    PORT_PRELOAD_SIZE,
    PORT_SAMPLE_QUALITY,
    PORT_OSCILLATOR_QUALITY,
    PORT_TUNING_FREQUENCY,
    PORT_SCALA_ROOT_KEY,
    PORT_STRETCHED_TUNING,
    PORT_FREEWHEELING,
    PORT_LEGACY_LEVELS,
    PORT_ENABLED,
    PORT_ACTIVE_VOICES,
    PORT_VELOCITY_CURVE,
};

// --- URID map (thread-safe, shared by all threads of one host) ---

class UridMap {
public:
    UridMap()
    {
        map_feature_ = { this, [](LV2_URID_Map_Handle h, const char* uri) {
                            return static_cast<UridMap*>(h)->map(uri);
                        } };
        unmap_feature_ = { this, [](LV2_URID_Unmap_Handle h, LV2_URID urid) {
                              return static_cast<UridMap*>(h)->unmap(urid);
                          } };
    }

    LV2_URID map(const char* uri)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = ids_.find(uri);
        if (it != ids_.end())
            return it->second;
        uris_.emplace_back(uri);
        const auto id = static_cast<LV2_URID>(uris_.size());
        ids_.emplace(uri, id);
        return id;
    }

    const char* unmap(LV2_URID urid)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return (urid == 0 || urid > uris_.size()) ? nullptr : uris_[urid - 1].c_str();
    }

    LV2_URID_Map* map_feature() { return &map_feature_; }
    LV2_URID_Unmap* unmap_feature() { return &unmap_feature_; }

private:
    std::mutex mutex_;
    std::deque<std::string> uris_; // deque: c_str() pointers stay valid on growth
    std::map<std::string, LV2_URID> ids_;
    LV2_URID_Map map_feature_ {};
    LV2_URID_Unmap unmap_feature_ {};
};

// --- Worker ---
//
// Synchronous mode runs pending work from Instance::run() right after the plugin's run().
// Threaded mode runs work on its own thread, like a real host.
// Inline mode runs the work from schedule_work() itself, and delivers its responses right
// away, like Ardour and REAPER do when they export.
// `ring_size` emulates a host ring buffer that carries a 4-byte size header per packet
// (jalv uses 4096 bytes); 0 means unlimited.

class Worker {
public:
    explicit Worker(bool threaded = false, size_t ring_size = 0, bool inline_work = false)
        : threaded_(threaded)
        , inline_(inline_work)
        , ring_size_(ring_size)
    {
        schedule_feature_ = { this, &Worker::schedule };
    }

    ~Worker() { stop(); }

    void start(const LV2_Worker_Interface* iface, LV2_Handle plugin)
    {
        iface_ = iface;
        plugin_ = plugin;
        if (threaded_)
            thread_ = std::thread([this] { thread_loop(); });
    }

    void stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        cv_.notify_all();
        if (thread_.joinable())
            thread_.join();
    }

    // Synchronous mode only: run every queued request, unless they are held.
    bool held = false;
    void run_pending()
    {
        if (held)
            return;
        std::deque<std::vector<uint8_t>> jobs;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            jobs.swap(requests_);
        }
        for (const auto& job : jobs)
            execute(job);
    }

    // Must be called from the audio thread, after run().
    void deliver_responses()
    {
        std::deque<std::vector<uint8_t>> responses;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            responses.swap(responses_);
        }
        for (const auto& r : responses)
            iface_->work_response(plugin_, static_cast<uint32_t>(r.size()), r.data());
        if (iface_->end_run)
            iface_->end_run(plugin_);
    }

    // Threaded mode: block until all queued requests were executed.
    bool wait_idle(std::chrono::milliseconds timeout = std::chrono::seconds(10))
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, timeout, [this] { return requests_.empty() && !busy_; });
    }

    // Threaded mode: block until the worker thread is executing a request.
    bool wait_busy(std::chrono::milliseconds timeout = std::chrono::seconds(10))
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, timeout, [this] { return busy_; });
    }

    bool busy()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return busy_;
    }

    LV2_Worker_Schedule* feature() { return &schedule_feature_; }
    int jobs_executed() const { return jobs_executed_.load(); }
    int jobs_rejected() const { return jobs_rejected_.load(); }

private:
    bool fits(uint32_t size) const
    {
        // A ring of N bytes holds N - 1 bytes, minus the packet size header.
        return ring_size_ == 0 || sizeof(uint32_t) + size <= ring_size_ - 1;
    }

    static LV2_Worker_Status schedule(LV2_Worker_Schedule_Handle h, uint32_t size, const void* data)
    {
        auto* self = static_cast<Worker*>(h);
        if (!self->fits(size)) {
            self->jobs_rejected_.fetch_add(1);
            return LV2_WORKER_ERR_NO_SPACE;
        }
        const auto* bytes = static_cast<const uint8_t*>(data);
        if (self->inline_) {
            self->execute(std::vector<uint8_t>(bytes, bytes + size));
            std::deque<std::vector<uint8_t>> responses;
            {
                std::lock_guard<std::mutex> lock(self->mutex_);
                responses.swap(self->responses_);
            }
            for (const auto& r : responses)
                self->iface_->work_response(self->plugin_, static_cast<uint32_t>(r.size()), r.data());
            return LV2_WORKER_SUCCESS;
        }
        {
            std::lock_guard<std::mutex> lock(self->mutex_);
            self->requests_.emplace_back(bytes, bytes + size);
        }
        self->cv_.notify_all();
        return LV2_WORKER_SUCCESS;
    }

    static LV2_Worker_Status respond(LV2_Worker_Respond_Handle h, uint32_t size, const void* data)
    {
        auto* self = static_cast<Worker*>(h);
        if (!self->fits(size))
            return LV2_WORKER_ERR_NO_SPACE;
        const auto* bytes = static_cast<const uint8_t*>(data);
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->responses_.emplace_back(bytes, bytes + size);
        return LV2_WORKER_SUCCESS;
    }

    void execute(const std::vector<uint8_t>& job)
    {
        iface_->work(plugin_, &Worker::respond, this, static_cast<uint32_t>(job.size()), job.data());
        jobs_executed_.fetch_add(1);
    }

    void thread_loop()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (true) {
            cv_.wait(lock, [this] { return stopping_ || !requests_.empty(); });
            if (requests_.empty())
                return; // stopping, queue drained
            auto job = std::move(requests_.front());
            requests_.pop_front();
            busy_ = true;
            cv_.notify_all();
            lock.unlock();
            execute(job);
            lock.lock();
            busy_ = false;
            cv_.notify_all();
        }
    }

    const bool threaded_;
    const bool inline_;
    const size_t ring_size_;
    const LV2_Worker_Interface* iface_ = nullptr;
    LV2_Handle plugin_ = nullptr;
    LV2_Worker_Schedule schedule_feature_ {};

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::vector<uint8_t>> requests_;
    std::deque<std::vector<uint8_t>> responses_;
    bool stopping_ = false;
    bool busy_ = false;
    std::thread thread_;
    std::atomic<int> jobs_executed_ { 0 };
    std::atomic<int> jobs_rejected_ { 0 };
};

// --- State store with path mapping ---

class StateStore {
public:
    struct Item {
        std::vector<uint8_t> data;
        uint32_t type = 0;
        uint32_t flags = 0;
    };

    StateStore()
    {
        map_path_ = { this, &abstract_path, &absolute_path };
        free_path_ = { this, &free_path };
        f_map_path_ = { LV2_STATE__mapPath, &map_path_ };
        f_free_path_ = { LV2_STATE__freePath, &free_path_ };
        features_[0] = &f_map_path_;
        features_[1] = &f_free_path_;
        features_[2] = nullptr;
    }

    LV2_State_Status save(const LV2_State_Interface* iface, LV2_Handle h)
    {
        return iface->save(h, &store, this, 0, features_);
    }

    LV2_State_Status restore(const LV2_State_Interface* iface, LV2_Handle h)
    {
        return iface->restore(h, &retrieve, this, 0, features_);
    }

    // Store a path the way a host would read it back from a saved session.
    void set_path(LV2_URID key, LV2_URID path_type, const std::string& path)
    {
        const std::string abstract = kPrefix + path;
        std::lock_guard<std::mutex> lock(mutex_);
        items_[key] = Item { std::vector<uint8_t>(abstract.begin(), abstract.end()), path_type, 0 };
        items_[key].data.push_back('\0');
    }

    void set(LV2_URID key, LV2_URID type, const void* value, size_t size)
    {
        const auto* bytes = static_cast<const uint8_t*>(value);
        std::lock_guard<std::mutex> lock(mutex_);
        items_[key] = Item { std::vector<uint8_t>(bytes, bytes + size), type, 0 };
    }

    // Returns the value stored under `key`, or nullptr.
    const Item* get(LV2_URID key)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = items_.find(key);
        return it == items_.end() ? nullptr : &it->second;
    }

    // Returns the absolute path stored under `key`, or nullptr-equivalent empty optional.
    bool get_path(LV2_URID key, std::string* out)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = items_.find(key);
        if (it == items_.end())
            return false;
        std::string s(reinterpret_cast<const char*>(it->second.data.data()));
        *out = (s.rfind(kPrefix, 0) == 0) ? s.substr(std::strlen(kPrefix)) : s;
        return true;
    }

    size_t size()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return items_.size();
    }

    LV2_URID failing_key = 0; // which can't be saved
    std::atomic<int> abstract_calls { 0 };
    std::atomic<int> absolute_calls { 0 };
    std::atomic<int> free_calls { 0 };

private:
    static constexpr const char* kPrefix = "ABSTRACT:";

    static LV2_State_Status store(LV2_State_Handle h, uint32_t key, const void* value, size_t size,
        uint32_t type, uint32_t flags)
    {
        auto* self = static_cast<StateStore*>(h);
        const auto* bytes = static_cast<const uint8_t*>(value);
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (key == self->failing_key)
            return LV2_STATE_ERR_NO_SPACE;
        self->items_[key] = Item { std::vector<uint8_t>(bytes, bytes + size), type, flags };
        return LV2_STATE_SUCCESS;
    }

    static const void* retrieve(LV2_State_Handle h, uint32_t key, size_t* size, uint32_t* type, uint32_t* flags)
    {
        auto* self = static_cast<StateStore*>(h);
        std::lock_guard<std::mutex> lock(self->mutex_);
        auto it = self->items_.find(key);
        if (it == self->items_.end())
            return nullptr;
        *size = it->second.data.size();
        *type = it->second.type;
        *flags = it->second.flags;
        return it->second.data.data();
    }

    static char* dup(const std::string& s)
    {
        char* out = static_cast<char*>(std::malloc(s.size() + 1));
        std::memcpy(out, s.c_str(), s.size() + 1);
        return out;
    }

    static char* abstract_path(LV2_State_Map_Path_Handle h, const char* path)
    {
        static_cast<StateStore*>(h)->abstract_calls++;
        return dup(kPrefix + std::string(path));
    }

    static char* absolute_path(LV2_State_Map_Path_Handle h, const char* path)
    {
        static_cast<StateStore*>(h)->absolute_calls++;
        std::string s(path);
        return dup(s.rfind(kPrefix, 0) == 0 ? s.substr(std::strlen(kPrefix)) : s);
    }

    static void free_path(LV2_State_Free_Path_Handle h, char* path)
    {
        static_cast<StateStore*>(h)->free_calls++;
        std::free(path);
    }

    std::mutex mutex_;
    std::map<uint32_t, Item> items_;
    LV2_State_Map_Path map_path_ {};
    LV2_State_Free_Path free_path_ {};
    LV2_Feature f_map_path_ {};
    LV2_Feature f_free_path_ {};
    const LV2_Feature* features_[3] {};
};

// --- Plugin library ---

class Library {
public:
    explicit Library(const std::string& binary_path)
    {
        handle_ = dlopen(binary_path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle_) {
            std::cerr << "dlopen failed: " << dlerror() << "\n";
            return;
        }
        auto fn = reinterpret_cast<LV2_Descriptor_Function>(dlsym(handle_, "lv2_descriptor"));
        descriptor_fn_ = fn;
        descriptor_ = fn ? fn(0) : nullptr;
        bundle_path_ = std::filesystem::path(binary_path).parent_path().string() + "/";
    }

    ~Library()
    {
        if (handle_)
            dlclose(handle_);
    }

    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    const LV2_Descriptor* descriptor() const { return descriptor_; }
    LV2_Descriptor_Function descriptor_fn() const { return descriptor_fn_; }
    const LV2_Descriptor* find(const char* uri) const
    {
        for (uint32_t i = 0; descriptor_fn_ && descriptor_fn_(i); ++i) {
            if (!std::strcmp(descriptor_fn_(i)->URI, uri))
                return descriptor_fn_(i);
        }
        return nullptr;
    }
    const std::string& bundle_path() const { return bundle_path_; }

private:
    void* handle_ = nullptr;
    LV2_Descriptor_Function descriptor_fn_ = nullptr;
    const LV2_Descriptor* descriptor_ = nullptr;
    std::string bundle_path_;
};

// --- MOD HMI widget control: records what the plugin sends ---

class HmiRecorder {
public:
    struct Call {
        std::string function; // "value", "indicator", "led", "label", "unit" or "popup"
        MOD_HMI_Addressing addressing;
        std::string text;
        float number;
    };

    HmiRecorder()
    {
        feature_.handle = this;
        feature_.size = sizeof(MOD_HMI_WidgetControl);
        feature_.set_led_with_blink = [](MOD_HMI_WidgetControl_Handle h, MOD_HMI_Addressing a, MOD_HMI_LED_Colour c,
                                          int, int) { record(h, "led", a, {}, static_cast<float>(c)); };
        feature_.set_led_with_brightness = [](MOD_HMI_WidgetControl_Handle h, MOD_HMI_Addressing a,
                                               MOD_HMI_LED_Colour c, int) { record(h, "led", a, {}, static_cast<float>(c)); };
        feature_.set_label = [](MOD_HMI_WidgetControl_Handle h, MOD_HMI_Addressing a, const char* t) {
            record(h, "label", a, t, 0.0f);
        };
        feature_.set_value = [](MOD_HMI_WidgetControl_Handle h, MOD_HMI_Addressing a, const char* t) {
            record(h, "value", a, t, 0.0f);
        };
        feature_.set_unit = [](MOD_HMI_WidgetControl_Handle h, MOD_HMI_Addressing a, const char* t) {
            record(h, "unit", a, t, 0.0f);
        };
        feature_.set_indicator = [](MOD_HMI_WidgetControl_Handle h, MOD_HMI_Addressing a, float pos) {
            record(h, "indicator", a, {}, pos);
        };
        feature_.popup_message = [](MOD_HMI_WidgetControl_Handle h, MOD_HMI_Addressing a, MOD_HMI_Popup_Style,
                                     const char* title, const char* message) {
            record(h, "popup", a, std::string(title) + ": " + message, 0.0f);
        };
    }

    std::vector<Call> take()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<Call> result;
        result.swap(calls_);
        return result;
    }

    MOD_HMI_WidgetControl* feature() { return &feature_; }

private:
    static void record(MOD_HMI_WidgetControl_Handle h, const char* function, MOD_HMI_Addressing a,
        const std::string& text, float number)
    {
        auto* self = static_cast<HmiRecorder*>(h);
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->calls_.push_back({ function, a, text, number });
    }

    std::mutex mutex_;
    std::vector<Call> calls_;
    MOD_HMI_WidgetControl feature_ {};
};

// --- Plugin instance ---

// Keeps the messages the plugin logs, and prints them if verbose.
class LogRecorder {
public:
    explicit LogRecorder(bool verbose = false)
        : verbose_(verbose)
    {
        feature_ = { this, &LogRecorder::printf, &LogRecorder::vprintf };
    }

    LV2_Log_Log* feature() { return &feature_; }

    // Whether a logged message contains all of the given strings.
    bool contains(std::initializer_list<const char*> parts)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::any_of(lines_.begin(), lines_.end(), [&](const std::string& line) {
            return std::all_of(parts.begin(), parts.end(),
                [&](const char* part) { return line.find(part) != std::string::npos; });
        });
    }

    void clear()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        lines_.clear();
    }

private:
    static int vprintf(LV2_Log_Handle h, LV2_URID, const char* fmt, va_list ap)
    {
        auto* self = static_cast<LogRecorder*>(h);
        char buffer[2048];
        const int r = std::vsnprintf(buffer, sizeof(buffer), fmt, ap);
        if (self->verbose_)
            std::fputs(buffer, stderr);
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->lines_.emplace_back(buffer);
        return r;
    }

    static int printf(LV2_Log_Handle h, LV2_URID t, const char* fmt, ...)
    {
        va_list ap;
        va_start(ap, fmt);
        const int r = vprintf(h, t, fmt, ap);
        va_end(ap);
        return r;
    }

    const bool verbose_;
    LV2_Log_Log feature_ {};
    std::mutex mutex_;
    std::vector<std::string> lines_;
};

struct InstanceConfig {
    const char* uri = SFIZZ2_URI;
    uint32_t channels = 2;
    // Values of the ports after the audio outputs, for the other plugins than the
    // stereo one of sfizz 2. They are in `Instance::ports`.
    std::vector<float> ports;
    double sample_rate = 48000.0;
    int32_t max_block = 128; // 0: do not pass bufsize:maxBlockLength
    int32_t nominal_block = 128; // 0: do not pass bufsize:nominalBlockLength
    bool threaded_worker = false;
    bool inline_worker = false; // run the work from schedule_work(), see Worker
    size_t worker_ring_size = 0; // 0: unlimited
    bool minimal_features = false; // only urid:map and worker:schedule
    bool log = true;
    bool verbose_log = false;
    bool midnam = true;
    bool inline_display = false; // provide the Inline Display queue_draw feature
    bool hmi = false; // provide the MOD HMI widget control feature
    bool connect_controls = true;
    uint32_t audio_capacity = 2048;
    uint32_t atom_capacity = 65536;
};

constexpr int kNumControls = PORT_LEGACY_LEVELS - PORT_VOLUME + 1;

class Instance {
public:
    explicit Instance(const InstanceConfig& config = {})
        : config(config)
        , worker(config.threaded_worker, config.worker_ring_size, config.inline_worker)
        , log(config.verbose_log)
    {
    }

    ~Instance()
    {
        worker.stop();
        if (handle_) {
            desc_->deactivate(handle_);
            desc_->cleanup(handle_);
        }
    }

    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    bool init(const Library& lib)
    {
        desc_ = lib.find(config.uri);
        if (!desc_)
            return false;

        sample_rate_f_ = static_cast<float>(config.sample_rate);
        std::vector<LV2_Options_Option> opts;
        if (config.max_block > 0)
            opts.push_back({ LV2_OPTIONS_INSTANCE, 0, urid(LV2_BUF_SIZE__maxBlockLength), sizeof(int32_t),
                urid(LV2_ATOM__Int), &config.max_block });
        if (config.nominal_block > 0)
            opts.push_back({ LV2_OPTIONS_INSTANCE, 0, urid(LV2_BUF_SIZE__nominalBlockLength), sizeof(int32_t),
                urid(LV2_ATOM__Int), &config.nominal_block });
        opts.push_back({ LV2_OPTIONS_INSTANCE, 0, urid(LV2_PARAMETERS__sampleRate), sizeof(float),
            urid(LV2_ATOM__Float), &sample_rate_f_ });
        opts.push_back({ LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr });
        options_ = opts;

        midnam_feature_ = { this, [](LV2_Midnam_Handle h) { static_cast<Instance*>(h)->midnam_updates++; } };
        queue_draw_feature_ = { this, [](LV2_Inline_Display_Handle h) { static_cast<Instance*>(h)->draw_requests++; } };

        f_map_ = { LV2_URID__map, urids.map_feature() };
        f_unmap_ = { LV2_URID__unmap, urids.unmap_feature() };
        f_work_ = { LV2_WORKER__schedule, worker.feature() };
        f_log_ = { LV2_LOG__log, log.feature() };
        f_opts_ = { LV2_OPTIONS__options, options_.data() };
        f_bounded_ = { LV2_BUF_SIZE__boundedBlockLength, nullptr };
        f_midnam_ = { LV2_MIDNAM__update, &midnam_feature_ };
        f_queue_draw_ = { LV2_INLINEDISPLAY__queue_draw, &queue_draw_feature_ };
        f_hmi_ = { MOD_HMI__WidgetControl, hmi.feature() };

        features_ = { &f_map_, &f_work_ };
        if (!config.minimal_features) {
            features_.insert(features_.end(), { &f_unmap_, &f_opts_, &f_bounded_ });
            if (config.log)
                features_.push_back(&f_log_);
            if (config.midnam)
                features_.push_back(&f_midnam_);
            if (config.inline_display)
                features_.push_back(&f_queue_draw_);
            if (config.hmi)
                features_.push_back(&f_hmi_);
        }
        features_.push_back(nullptr);

        handle_ = desc_->instantiate(desc_, config.sample_rate, lib.bundle_path().c_str(), features_.data());
        if (!handle_)
            return false;

        worker_iface = static_cast<const LV2_Worker_Interface*>(desc_->extension_data(LV2_WORKER__interface));
        state_iface = static_cast<const LV2_State_Interface*>(desc_->extension_data(LV2_STATE__interface));
        options_iface = static_cast<const LV2_Options_Interface*>(desc_->extension_data(LV2_OPTIONS__interface));
        midnam_iface = static_cast<const LV2_Midnam_Interface*>(desc_->extension_data(LV2_MIDNAM__interface));
        inline_display_iface = static_cast<const LV2_Inline_Display_Interface*>(
            desc_->extension_data(LV2_INLINEDISPLAY__interface));
        hmi_iface = static_cast<const MOD_HMI_PluginNotification*>(desc_->extension_data(MOD_HMI__PluginNotification));
        if (!worker_iface)
            return false;
        worker.start(worker_iface, handle_);

        in_buf_.assign(config.atom_capacity / 8, 0);
        out_buf_.assign(config.atom_capacity / 8, 0);
        left.assign(config.audio_capacity, 0.0f);
        right.assign(config.audio_capacity, 0.0f);

        controls[PORT_VOLUME - PORT_VOLUME] = 0.0f;
        controls[PORT_POLYPHONY - PORT_VOLUME] = 3.0f; // 64 voices
        controls[PORT_SUSTAIN_CANCELS_RELEASE - PORT_VOLUME] = 0.0f;
        controls[PORT_PRELOAD_SIZE - PORT_VOLUME] = 3.0f; // 8192 floats
        controls[PORT_SAMPLE_QUALITY - PORT_VOLUME] = 2.0f;
        controls[PORT_OSCILLATOR_QUALITY - PORT_VOLUME] = 1.0f;
        controls[PORT_TUNING_FREQUENCY - PORT_VOLUME] = 440.0f;
        controls[PORT_SCALA_ROOT_KEY - PORT_VOLUME] = 60.0f;
        controls[PORT_STRETCHED_TUNING - PORT_VOLUME] = 0.0f;
        controls[PORT_FREEWHEELING - PORT_VOLUME] = 0.0f;
        controls[PORT_LEGACY_LEVELS - PORT_VOLUME] = 0.0f;

        desc_->connect_port(handle_, PORT_IN, in_buf_.data());
        desc_->connect_port(handle_, PORT_OUT, out_buf_.data());
        desc_->connect_port(handle_, PORT_OUT_LEFT, left.data());
        desc_->connect_port(handle_, PORT_OUT_RIGHT, right.data());
        others.assign(config.channels - 2, std::vector<float>(config.audio_capacity));
        for (uint32_t c = 2; c < config.channels; ++c)
            desc_->connect_port(handle_, PORT_OUT_LEFT + c, others[c - 2].data());
        ports = config.ports;
        for (uint32_t i = 0; i < ports.size(); ++i)
            desc_->connect_port(handle_, PORT_OUT_LEFT + config.channels + i, &ports[i]);
        if (ports.empty()) {
            for (int i = 0; i < kNumControls; ++i)
                desc_->connect_port(handle_, PORT_VOLUME + i, config.connect_controls ? &controls[i] : nullptr);
            desc_->connect_port(handle_, PORT_ENABLED, config.connect_controls ? &enabled : nullptr);
            desc_->connect_port(handle_, PORT_ACTIVE_VOICES, config.connect_controls ? &active_voices : nullptr);
            desc_->connect_port(handle_, PORT_VELOCITY_CURVE, config.connect_controls ? &velocity_curve : nullptr);
        }

        lv2_atom_forge_init(&forge_, urids.map_feature());
        begin_input();
        desc_->activate(handle_);
        return true;
    }

    LV2_URID urid(const char* uri) { return urids.map(uri); }
    float& control(PortIndex port) { return controls[port - PORT_VOLUME]; }
    LV2_Handle handle() const { return handle_; }
    const LV2_Descriptor* descriptor() const { return desc_; }

    // --- Input events (accumulated until the next run()) ---

    void midi(int64_t frame, uint8_t b0, uint8_t b1, uint8_t b2 = 0)
    {
        const uint8_t msg[3] = { b0, b1, b2 };
        const uint32_t size = (lv2_midi_message_type(msg) == LV2_MIDI_MSG_CHANNEL_PRESSURE || lv2_midi_message_type(msg) == LV2_MIDI_MSG_PGM_CHANGE) ? 2 : 3;
        lv2_atom_forge_frame_time(&forge_, frame);
        lv2_atom_forge_atom(&forge_, size, urid(LV2_MIDI__MidiEvent));
        lv2_atom_forge_write(&forge_, msg, size);
    }

    void note_on(int64_t frame, uint8_t key, uint8_t velocity = 100) { midi(frame, 0x90, key, velocity); }
    void note_off(int64_t frame, uint8_t key) { midi(frame, 0x80, key, 0); }

    void patch_get(LV2_URID property = 0)
    {
        LV2_Atom_Forge_Frame obj;
        lv2_atom_forge_frame_time(&forge_, 0);
        lv2_atom_forge_object(&forge_, &obj, 0, urid(LV2_PATCH__Get));
        if (property) {
            lv2_atom_forge_key(&forge_, urid(LV2_PATCH__property));
            lv2_atom_forge_urid(&forge_, property);
        }
        lv2_atom_forge_pop(&forge_, &obj);
    }

    void patch_set_path(LV2_URID property, const std::string& path)
    {
        LV2_Atom_Forge_Frame obj;
        lv2_atom_forge_frame_time(&forge_, 0);
        lv2_atom_forge_object(&forge_, &obj, 0, urid(LV2_PATCH__Set));
        lv2_atom_forge_key(&forge_, urid(LV2_PATCH__property));
        lv2_atom_forge_urid(&forge_, property);
        lv2_atom_forge_key(&forge_, urid(LV2_PATCH__value));
        lv2_atom_forge_path(&forge_, path.c_str(), static_cast<uint32_t>(path.size()));
        lv2_atom_forge_pop(&forge_, &obj);
    }

    void patch_set_number(LV2_URID property, float value, int64_t frame = 0)
    {
        LV2_Atom_Forge_Frame obj;
        lv2_atom_forge_frame_time(&forge_, frame);
        lv2_atom_forge_object(&forge_, &obj, 0, urid(LV2_PATCH__Set));
        lv2_atom_forge_key(&forge_, urid(LV2_PATCH__property));
        lv2_atom_forge_urid(&forge_, property);
        lv2_atom_forge_key(&forge_, urid(LV2_PATCH__value));
        lv2_atom_forge_float(&forge_, value);
        lv2_atom_forge_pop(&forge_, &obj);
    }

    void atom(int64_t frame, const char* type_uri, const void* data, uint32_t size)
    {
        lv2_atom_forge_frame_time(&forge_, frame);
        lv2_atom_forge_atom(&forge_, size, urid(type_uri));
        lv2_atom_forge_write(&forge_, data, size);
    }

    void set_sfz(const std::string& path) { patch_set_path(urid(SFIZZ2__sfzFile), path); }
    void set_scala(const std::string& path) { patch_set_path(urid(SFIZZ2__scalaFile), path); }
    void set_kbm(const std::string& path) { patch_set_path(urid(SFIZZ2__kbmFile), path); }

    void time_position(float bpm, int64_t bar, float bar_beat, float speed)
    {
        LV2_Atom_Forge_Frame obj;
        lv2_atom_forge_frame_time(&forge_, 0);
        lv2_atom_forge_object(&forge_, &obj, 0, urid(LV2_TIME__Position));
        lv2_atom_forge_key(&forge_, urid(LV2_TIME__beatsPerMinute));
        lv2_atom_forge_float(&forge_, bpm);
        lv2_atom_forge_key(&forge_, urid(LV2_TIME__bar));
        lv2_atom_forge_long(&forge_, bar);
        lv2_atom_forge_key(&forge_, urid(LV2_TIME__barBeat));
        lv2_atom_forge_float(&forge_, bar_beat);
        lv2_atom_forge_key(&forge_, urid(LV2_TIME__speed));
        lv2_atom_forge_float(&forge_, speed);
        lv2_atom_forge_pop(&forge_, &obj);
    }

    // --- Processing ---

    void reactivate()
    {
        desc_->deactivate(handle_);
        desc_->activate(handle_);
    }

    // Runs one block with the accumulated input events. In synchronous worker mode, the
    // scheduled work and its responses are processed right after, like a host would
    // between two cycles.
    void run(uint32_t frames, uint32_t out_capacity = 0)
    {
        lv2_atom_forge_pop(&forge_, &in_frame_);

        auto* out = reinterpret_cast<LV2_Atom_Sequence*>(out_buf_.data());
        out->atom.type = urid(LV2_ATOM__Sequence);
        out->atom.size = out_capacity ? out_capacity : static_cast<uint32_t>(out_buf_.size() * 8);

        desc_->run(handle_, frames);
        if (!config.threaded_worker)
            worker.run_pending();
        worker.deliver_responses();
        begin_input();
    }

    // Runs one block and waits for the threaded worker to finish what it scheduled,
    // then runs an empty block so that the plugin picks up the responses.
    void run_and_settle(uint32_t frames)
    {
        run(frames);
        if (config.threaded_worker) {
            worker.wait_idle();
            worker.deliver_responses();
        }
    }

    // --- Output inspection ---

    const LV2_Atom_Sequence* output() const
    {
        return reinterpret_cast<const LV2_Atom_Sequence*>(out_buf_.data());
    }

    // Paths reported through patch:Set in the last block, in order, as (property, path).
    std::vector<std::pair<LV2_URID, std::string>> reported_paths()
    {
        std::vector<std::pair<LV2_URID, std::string>> result;
        LV2_ATOM_SEQUENCE_FOREACH(output(), ev)
        {
            if (ev->body.type != urid(LV2_ATOM__Object))
                continue;
            const auto* obj = reinterpret_cast<const LV2_Atom_Object*>(&ev->body);
            if (obj->body.otype != urid(LV2_PATCH__Set))
                continue;
            const LV2_Atom* prop = nullptr;
            const LV2_Atom* value = nullptr;
            lv2_atom_object_get(obj, urid(LV2_PATCH__property), &prop, urid(LV2_PATCH__value), &value, 0);
            if (prop && value && prop->type == urid(LV2_ATOM__URID) && value->type == urid(LV2_ATOM__Path))
                result.emplace_back(reinterpret_cast<const LV2_Atom_URID*>(prop)->body,
                    static_cast<const char*>(LV2_ATOM_BODY_CONST(value)));
        }
        return result;
    }

    bool reported(const char* property_uri, const std::string& path)
    {
        for (const auto& p : reported_paths())
            if (p.first == urid(property_uri) && p.second == path)
                return true;
        return false;
    }

    // Value of a property reported in the last block, if it has the given type.
    const void* reported_value(const char* property_uri, const char* type_uri)
    {
        LV2_ATOM_SEQUENCE_FOREACH(output(), ev)
        {
            const auto* obj = reinterpret_cast<const LV2_Atom_Object*>(&ev->body);
            if (ev->body.type != urid(LV2_ATOM__Object) || obj->body.otype != urid(LV2_PATCH__Set))
                continue;
            const LV2_Atom* prop = nullptr;
            const LV2_Atom* value = nullptr;
            lv2_atom_object_get(obj, urid(LV2_PATCH__property), &prop, urid(LV2_PATCH__value), &value, 0);
            if (prop && value && reinterpret_cast<const LV2_Atom_URID*>(prop)->body == urid(property_uri)
                && value->type == urid(type_uri))
                return LV2_ATOM_BODY_CONST(value);
        }
        return nullptr;
    }

    // First event of a type in the last block.
    const LV2_Atom* output_atom(const char* type_uri)
    {
        LV2_ATOM_SEQUENCE_FOREACH(output(), ev)
        {
            if (ev->body.type == urid(type_uri))
                return &ev->body;
        }
        return nullptr;
    }

    int count_output_objects(const char* otype_uri)
    {
        int count = 0;
        LV2_ATOM_SEQUENCE_FOREACH(output(), ev)
        {
            if (ev->body.type == urid(LV2_ATOM__Object) && reinterpret_cast<const LV2_Atom_Object*>(&ev->body)->body.otype == urid(otype_uri))
                ++count;
        }
        return count;
    }

    // RMS over both channels of frames [begin, end), or -1 if any sample is not finite.
    double rms(uint32_t begin, uint32_t end) const
    {
        if (end <= begin)
            return 0.0;
        double sum = 0.0;
        for (uint32_t i = begin; i < end; ++i) {
            if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
                return -1.0;
            sum += static_cast<double>(left[i]) * left[i] + static_cast<double>(right[i]) * right[i];
        }
        return std::sqrt(sum / (2.0 * (end - begin)));
    }

    double rms(uint32_t frames) const { return rms(0, frames); }

    // Peak absolute value over both channels, or +inf if any sample is not finite.
    double peak(uint32_t frames) const
    {
        double p = 0.0;
        for (uint32_t i = 0; i < frames; ++i) {
            if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
                return INFINITY;
            p = std::max<double>(p, std::max(std::fabs(left[i]), std::fabs(right[i])));
        }
        return p;
    }

    // Frequency of a held note, from the zero crossings of the left channel, in Hz. Runs
    // blocks of `block` frames, and silences the plugin again before returning.
    double measure_frequency(uint8_t key, uint32_t block)
    {
        note_on(0, key, 127);
        for (int b = 0; b * block < 4800; ++b) // skip the attack
            run(block);

        // Positions of the rising zero crossings, interpolated between samples.
        double first = -1.0;
        double last = -1.0;
        int crossings = 0;
        float previous = 0.0f;
        uint64_t frame = 0;
        while (frame < static_cast<uint64_t>(config.sample_rate / 2)) {
            run(block);
            for (uint32_t i = 0; i < block; ++i, ++frame) {
                const float x = left[i];
                if (frame > 0 && previous < 0.0f && x >= 0.0f) {
                    const double t = static_cast<double>(frame) - x / static_cast<double>(x - previous);
                    if (first < 0.0)
                        first = t;
                    last = t;
                    ++crossings;
                }
                previous = x;
            }
        }

        note_off(0, key);
        midi(0, 0xB0, 120, 0); // All Sound Off
        run(block);
        if (crossings < 2)
            return 0.0;
        return (crossings - 1) * config.sample_rate / (last - first);
    }

    InstanceConfig config;
    UridMap urids;
    Worker worker;
    LogRecorder log;
    const LV2_Worker_Interface* worker_iface = nullptr;
    const LV2_State_Interface* state_iface = nullptr;
    const LV2_Options_Interface* options_iface = nullptr;
    const LV2_Midnam_Interface* midnam_iface = nullptr;
    const LV2_Inline_Display_Interface* inline_display_iface = nullptr;
    const MOD_HMI_PluginNotification* hmi_iface = nullptr;
    std::atomic<int> midnam_updates { 0 };
    std::atomic<int> draw_requests { 0 };
    HmiRecorder hmi;
    float controls[kNumControls] {};
    float enabled = 1.0f;
    float active_voices = -1.0f;
    float velocity_curve = 0.0f;
    std::vector<float> left;
    std::vector<float> right;
    std::vector<std::vector<float>> others; // outputs after the first two
    std::vector<float> ports;

private:
    void begin_input()
    {
        lv2_atom_forge_set_buffer(&forge_, reinterpret_cast<uint8_t*>(in_buf_.data()), in_buf_.size() * 8);
        lv2_atom_forge_sequence_head(&forge_, &in_frame_, 0);
    }

    const LV2_Descriptor* desc_ = nullptr;
    LV2_Handle handle_ = nullptr;

    float sample_rate_f_ = 48000.0f;
    std::vector<LV2_Options_Option> options_;
    LV2_Midnam midnam_feature_ {};
    LV2_Inline_Display queue_draw_feature_ {};
    LV2_Feature f_map_ {}, f_unmap_ {}, f_work_ {}, f_log_ {}, f_opts_ {}, f_bounded_ {}, f_midnam_ {};
    LV2_Feature f_queue_draw_ {}, f_hmi_ {};
    std::vector<const LV2_Feature*> features_;

    std::vector<uint64_t> in_buf_; // uint64_t: 8-byte aligned atom buffers
    std::vector<uint64_t> out_buf_;
    LV2_Atom_Forge forge_ {};
    LV2_Atom_Forge_Frame in_frame_ {};
};

// --- Fixtures ---

// A temporary directory removed on destruction.
class TempDir {
public:
    explicit TempDir(const std::string& name)
    {
        path_ = std::filesystem::temp_directory_path() / (name + "-" + std::to_string(std::random_device {}()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    std::string write(const std::string& filename, const std::string& contents) const
    {
        const auto p = path_ / filename;
        FILE* f = std::fopen(p.string().c_str(), "wb");
        if (f) {
            std::fwrite(contents.data(), 1, contents.size(), f);
            std::fclose(f);
        }
        return p.string();
    }
    std::string file(const std::string& filename) const { return (path_ / filename).string(); }

private:
    std::filesystem::path path_;
};

} // namespace lv2test
