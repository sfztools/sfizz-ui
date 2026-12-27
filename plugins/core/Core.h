// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "ControllerValues.h"
#include "Host.h"
#include "InstrumentDescription.h"
#include "LoadLog.h"
#include "RMSFollower.h"
#include "SpinMutex.h"
#include "Types.h"
#include <sfizz.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sfizz2 {

/**
 * @brief The sampler behind all the plugin formats
 *
 * Functions are grouped by the threads which may call them. Those of the audio
 * thread are in Core.cpp, and those which load files in CoreLoading.cpp.
 *
 * The audio thread plays while another one loads a file, or changes the polyphony
 * or the preload size: the synth takes the result at its next call. Everything
 * else, such as the events which restore a session, is only sent to the synth by
 * the audio thread.
 *
 * What needs memory, files or time is not done by the audio thread. At the end
 * of a cycle, it sends this work to the host, which gives it back to `work` in
 * another thread.
 */
class Core {
public:
    struct Options {
        double sampleRate = 48000.0;
        uint32_t maxBlockSize = 0; // 0 if the host does not tell
        int channels = 2;
        bool legacyLevels = false; // default value of the control
        bool log = false;
    };

    Core(Host& host, const Options& options);
    ~Core();
    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    // --- Host thread, not during a cycle

    void activate();

    // --- Audio thread

    /// Cut the sound at the start of the next cycle. Not during a cycle.
    void reset();

    /**
     * @brief Set a control. A value which is out of range is clamped.
     *
     * It is applied when the next cycle begins or ends.
     */
    void setControl(Control control, float value);
    /// The value last set, once clamped
    float control(Control control) const { return wanted_[enumIndex(control)].load(std::memory_order_relaxed); }

    /**
     * @brief Begin processing a buffer of the host.
     *
     * Then alternate between sending the events of a block, with their delay in
     * this block, and rendering it. Blocks are limited to `maxBlockSize()`.
     *
     * If `wait` is set, wait for the files which are loading, and load those of a
     * session which `finishState` has not loaded yet. This is for offline rendering.
     */
    void beginCycle(bool wait = false);
    void noteOn(int delay, int key, float velocity); // normalized velocities
    void noteOff(int delay, int key, float velocity);
    void midi(int delay, const uint8_t* data, uint32_t size);
    void controller(int delay, int cc, float value);
    void polyAftertouch(int delay, int key, float value); // from 0 to 1
    void channelAftertouch(int delay, float value); // from 0 to 1
    void pitchBend(int delay, float value); // from -1 to 1
    void transport(int delay, const Transport& transport);
    /// What the host last told
    const Transport& transport() const { return transport_; }
    void message(int delay, const void* data, uint32_t size);
    void render(float* const* outputs, uint32_t frames);
    void endCycle(uint32_t frames);

    /// Load a file later, or the default if empty. The last request wins.
    void requestFile(FileKind kind, const char* path, size_t length);

    float sampleRate() const { return sampleRate_.load(std::memory_order_relaxed); }
    uint32_t maxBlockSize() const { return maxBlockSize_; }
    int activeVoices() const { return activeVoices_; }

    /// Whether to measure the levels, and send the messages of the synth
    void setUiActive(bool active);
    bool uiActive() const { return uiActive_; }
    /// RMS level of all the channels
    void levels(float* levels) { rms_.getRMS(levels, channels_); }
    /// Highest absolute sample of all the channels since the last call, from any thread
    void takePeaks(float* peaks);

    /// Changes to notify to the host. Reading them also resets them.
    bool takeFileChanged(FileKind kind) { return take(files_[enumIndex(kind)].changed); }
    bool takeStateChanged() { return take(stateChanged_); }
    bool takeDescriptionChanged() { return take(descriptionChanged_); }
    /// Next controller whose value changed otherwise than by an event, or -1.
    int takeControllerChanged() { return controllers_.takeChanged(); }

    /**
     * @brief Copy a part of the description of the instrument, in OSC format
     *        for `parseDescriptionBlob`, if this can be done without waiting.
     * @param serial set to a number which increases with each description
     * @param total set to its size
     * @return the size of the part
     */
    uint32_t readDescriptionBlob(uint32_t offset, void* data, uint32_t size, uint32_t& serial, uint32_t& total) const;

    void notifyFile(FileKind kind) { files_[enumIndex(kind)].changed = true; }
    void notifyController(int cc) { controllers_.notify(cc); }
    /// Notify all those which the instrument uses
    void notifyControllers() { controllers_.notifyUsed(); }

    /**
     * @brief Call a function with the path of a file, if this can be done
     *        without waiting.
     */
    template <class F>
    bool tryWithPath(FileKind kind, F&& function) const
    {
        std::unique_lock<SpinMutex> lock(pathsMutex_, std::try_to_lock);
        if (lock)
            function(static_cast<const char*>(files_[enumIndex(kind)].path));
        return lock.owns_lock();
    }

    // --- Any thread

    float controllerValue(int cc) const { return controllers_.get(cc); }

    struct Counts {
        std::atomic<int> curves { 0 }, masters { 0 }, groups { 0 }, regions { 0 }, samples { 0 };
    };
    const Counts& counts() const { return counts_; }

    /// The last key switch played, or the default one of the instrument, or -1
    int keyswitch() const { return lastKeyswitch_.load(std::memory_order_relaxed); }

    /// Keys held by MIDI or the UI, one bit each
    std::array<uint64_t, 2> keysDown() const { return { keysDown_[0].load(std::memory_order_relaxed), keysDown_[1].load(std::memory_order_relaxed) }; }

    /// Memory used by the samples of all the plugins of the process, in bytes
    static size_t memory();

    /// Whether a session is opened, but not all loaded yet
    bool loadingSession() const { return sessionLoading_.load(std::memory_order_relaxed); }

    /// Increases whenever a file is loaded, or fails to
    uint32_t loadSerial() const { return loadSerial_.load(std::memory_order_acquire); }

    /// A bit for each `FileKind` whose file could not be loaded
    uint32_t failedFiles() const { return failedFiles_.load(std::memory_order_acquire); }

    /// Whether there is a change of the state or of the description to take
    bool hasChanged() const { return stateChanged_.load(std::memory_order_acquire) || descriptionChanged_.load(std::memory_order_acquire); }

    // --- Non real-time threads

    /// The data starts with a number. Hosts can use those from this one for
    /// their own work.
    static constexpr uint32_t kFirstHostWork = 0x100;
    void work(const void* data, uint32_t size);

    // Not while the audio thread runs. They don't wait for the files which are
    // loading.
    void setSampleRate(double sampleRate);
    void setMaxBlockSize(uint32_t maxBlockSize);

    /// Load a file, or the default if empty
    void setFile(FileKind kind, const std::string& path);

    /**
     * @brief What a session has to save
     * @param unusedControllers Whether to add the controllers which are set but
     *        which the instrument does not use
     */
    State state(bool unusedControllers = false) const;
    /**
     * @brief Restore what a session saved
     * @param settings What the session has besides, if any
     */
    void setState(const State& state, const Settings* settings = nullptr);
    /**
     * @brief The same in two parts: `beginState` returns at once, and
     *        `finishState` loads the files, from another thread.
     *
     * In between, `state` and the values of the controllers are already those
     * of the session, and the notes are not played. A cycle which waits for the
     * files does the second part itself.
     */
    void beginState(const State& state, const Settings* settings = nullptr);
    void finishState();

    std::array<FileStatus, kNumFiles> files() const;
    FileStatus file(FileKind kind) const;

    std::shared_ptr<const InstrumentDescription> description() const;

private:
    static bool take(std::atomic<bool>& flag)
    {
        return flag.load(std::memory_order_relaxed) && flag.exchange(false, std::memory_order_acq_rel);
    }

    static bool isWorkerControl(Control control);

    /// What the audio thread sends to `work`
    struct WorkHeader {
        enum Type : uint32_t {
            LoadFile, // followed by the path
            ApplyControl,
            CheckFiles,
            NumTypes,
        } type;
        uint32_t target; // the file or the control
        uint32_t session; // for a file: the request is dropped if a session is opened after it
    };
    /// Only the used part of the path is sent: some hosts have small ring
    /// buffers, such as 4096 bytes in jalv.
    struct FileRequest {
        WorkHeader header;
        char path[kMaxPathSize];

        uint32_t size() const { return static_cast<uint32_t>(sizeof(header) + std::strlen(path) + 1); }
    };

    // Audio thread
    bool playsNotes() const { return !loadingSession_ && control(Control::Enabled) != 0.0f; }
    void sendTransport(int delay, uint32_t parts);
    void sendSession();
    void restoreKeyswitch(int key);
    void setKeyDown(int key, bool down);
    void applyControls();
    void bypass(float* const* outputs, uint32_t frames);
    void measureLevels(float* const* outputs, uint32_t frames);
    void clearPeaks();
    void schedulePendingWork(uint32_t frames);

    // Non real-time threads
    void log(LogLevel level, const char* format, ...);
    void pumpSynthLog();
    void setSynthControl(Control control, float value);
    void applyWorkerControl(Control control);
    bool loadInstrument(const char* path);
    bool loadContents(FileKind kind, const char* path, bool sameFile, bool keepControllers);
    void loadFile(FileKind kind, const std::string& path, bool ofSession = false);
    void instrumentLoaded(bool ok, bool sameFile);
    void reloadModifiedFiles();
    bool stateWhileLoading(State& state) const;
    std::string path(FileKind kind) const;

    static void receive(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    Host& host_;
    const Options options_;
    const int channels_;
    std::atomic<float> sampleRate_;
    std::atomic<uint32_t> maxBlockSize_ { 0 };

    sfizz_synth_t* synth_ = nullptr;
    sfizz_client_t* client_ = nullptr;

    // Held by the threads which load files or change the synth, one at a time.
    // The audio thread only waits for it offline.
    std::mutex loadMutex_;
    LoadLog loadLog_; // of the instrument. Protected by `loadMutex_`.

    struct File {
        char path[kMaxPathSize] {}; // protected by `pathsMutex_`
        bool failed = false; // protected by `pathsMutex_`
        std::atomic<bool> changed { false };
    };
    File files_[kNumFiles];
    mutable SpinMutex pathsMutex_; // held briefly

    std::atomic<bool> kbmLoaded_ { false }; // it replaces the tuning controls

    // Read by the host without waiting for the files. All of them are protected by
    // `descriptionMutex_`.
    mutable std::mutex descriptionMutex_;
    std::shared_ptr<const InstrumentDescription> description_;
    std::string descriptionBlob_;
    uint32_t descriptionSerial_ = 0;
    // Those of a session whose instrument could not be loaded, to save them again
    std::vector<std::pair<int, float>> missingControllers_;
    std::optional<State> loadingState_; // from `beginState` to the end of `finishState`

    ControllerValues controllers_;
    std::atomic<int> lastKeyswitch_ { -1 };

    // For the audio thread, at the start of its next cycle
    std::atomic<bool> soundOff_ { false };
    std::atomic<bool> sessionLoading_ { false };
    std::atomic<bool> sessionLoaded_ { false };
    // Or NaN if the session has none. Those received while it loads replace them.
    std::atomic<float> sessionAftertouch_ { std::numeric_limits<float>::quiet_NaN() };
    std::atomic<float> sessionPitchBend_ { std::numeric_limits<float>::quiet_NaN() };
    std::atomic<int> keyswitchToRestore_ { -1 }; // or -1

    std::atomic<uint32_t> sessionSerial_ { 0 }; // increases when a session is opened
    std::atomic<uint64_t> keysDown_[2] {};
    Counts counts_;
    std::atomic<uint32_t> loadSerial_ { 0 };
    std::atomic<uint32_t> failedFiles_ { 0 };
    std::atomic<bool> stateChanged_ { false };
    std::atomic<bool> descriptionChanged_ { false };
    std::atomic<bool> filesCheckPending_ { false };

    // --- Audio thread

    bool loadingSession_ = false; // during this cycle
    // The audio thread applies those which differ at each cycle. The sessions
    // also set both, from another thread.
    std::atomic<float> wanted_[kNumControls];
    std::atomic<float> applied_[kNumControls]; // to the synth, or sent to the worker
    std::unique_ptr<FileRequest[]> pendingLoads_;
    bool pendingLoad_[kNumFiles] {};
    Transport transport_;
    uint32_t framesSinceFilesCheck_ = 0;
    int activeVoices_ = 0;
    bool uiActive_ = false;
    RMSFollower rms_;
    std::atomic<float> peaks_[kMaxChannels] {};

    // When bypassed, the synth still handles everything but note ons, so that
    // it stays in sync. Its output fades out, then its sound is cut.
    float bypassGain_ = 1.0f;
    bool bypassSoundOff_ = false;
};

} // namespace sfizz2
