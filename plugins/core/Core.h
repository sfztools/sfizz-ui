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
#include <memory>
#include <mutex>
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
 * An instrument is loaded while the audio thread plays the previous one, whose
 * notes then end by themselves. Other changes of the synth, such as the tuning
 * or a session, need `synthMutex_`. The audio thread never waits for it, except
 * offline: while another thread has it, the output is silent, and the events
 * which must not be lost are deferred to the next cycle which gets it.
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
    void deactivate();

    // --- Audio thread

    /// Cut the sound. Not during a cycle.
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
     * If `wait` is set, wait for the files which are loading, and for the synth
     * instead of rendering silence. This is for offline rendering.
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
     * @param settings What the session has besides, if any. Set at the same time
     *        because some controls would load the instrument again.
     */
    void setState(const State& state, const Settings* settings = nullptr);

    std::array<FileStatus, kNumFiles> files() const;
    FileStatus file(FileKind kind) const;

    std::shared_ptr<const InstrumentDescription> description() const;

private:
    static bool take(std::atomic<bool>& flag)
    {
        return flag.load(std::memory_order_relaxed) && flag.exchange(false, std::memory_order_acq_rel);
    }

    /// What the audio thread sends to `work`
    struct WorkHeader {
        enum Type : uint32_t {
            LoadFile, // followed by the path
            ApplyControl,
            CheckFiles,
            NumTypes,
        } type;
        uint32_t target; // the file or the control
    };
    /// Only the used part of the path is sent: some hosts have small ring
    /// buffers, such as 4096 bytes in jalv.
    struct FileRequest {
        WorkHeader header;
        char path[kMaxPathSize];

        uint32_t size() const { return static_cast<uint32_t>(sizeof(header) + std::strlen(path) + 1); }
    };

    struct DeferredEvent {
        enum { Midi,
            Controller,
            PolyAftertouch,
            ChannelAftertouch,
            PitchBend } type;
        uint8_t data[3];
        uint8_t size;
        int number; // the controller or the key
        float value;
    };

    // Audio thread. Those which end with "Locked" need the synth.
    void midiLocked(int delay, const uint8_t* data, uint32_t size);
    void transportLocked(int delay, uint32_t parts);
    void setKeyDown(int key, bool down);
    void applyControlsLocked();
    void bypassLocked(float* const* outputs, uint32_t frames);
    void measureLevels(float* const* outputs, uint32_t frames);
    void clearPeaks();
    void defer(const DeferredEvent& event);
    void sendDeferredLocked();
    void restoreKeyswitchLocked(int key); // from any thread which has the synth
    void schedulePendingWork(uint32_t frames);

    // Non real-time threads
    void log(LogLevel level, const char* format, ...);
    void pumpSynthLog();
    void setSynthControl(Control control, float value);
    void applyWorkerControl(Control control);
    void setControlLocked(Control control, float value);
    void applyMappingControls();
    bool loadInstrument(const char* path);
    bool loadContents(FileKind kind, const char* path, bool sameFile);
    void loadFile(FileKind kind, const std::string& path);
    void instrumentLoaded(bool ok, bool sameFile);
    void reloadModifiedFiles();
    std::string path(FileKind kind) const;

    static void receive(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    Host& host_;
    const Options options_;
    const int channels_;
    std::atomic<float> sampleRate_;
    std::atomic<uint32_t> maxBlockSize_;

    sfizz_synth_t* synth_ = nullptr;
    sfizz_client_t* client_ = nullptr;
    SpinMutex synthMutex_;

    LoadLog loadLog_; // of the instrument. Protected by `synthMutex_`.

    // Serializes the threads which load files, and the checks for modified
    // files. Taken before `synthMutex_`.
    std::mutex loadMutex_;

    struct File {
        char path[kMaxPathSize] {}; // protected by `pathsMutex_`
        bool failed = false; // protected by `pathsMutex_`
        std::atomic<bool> changed { false };
    };
    File files_[kNumFiles];
    mutable SpinMutex pathsMutex_; // held briefly

    // Tuning controls, which don't apply while a KBM file sets the mapping.
    // Protected by `synthMutex_`.
    float tuningFrequency_;
    float scalaRootKey_;
    bool kbmLoaded_ = false;

    // Read by the host without waiting for the synth
    mutable std::mutex descriptionMutex_;
    std::shared_ptr<const InstrumentDescription> description_;
    std::string descriptionBlob_;
    uint32_t descriptionSerial_ = 0;
    // Those of a session whose instrument could not be loaded, to save them again
    std::vector<std::pair<int, float>> missingControllers_;

    ControllerValues controllers_;
    std::atomic<int> lastKeyswitch_ { -1 };
    std::atomic<int> keyswitchToRestore_ { -1 }; // by the audio thread, once a file is loaded again
    std::atomic<uint64_t> keysDown_[2] {};
    Counts counts_;
    std::atomic<uint32_t> loadSerial_ { 0 };
    std::atomic<uint32_t> failedFiles_ { 0 };
    std::atomic<bool> stateChanged_ { false };
    std::atomic<bool> descriptionChanged_ { false };
    std::atomic<bool> filesCheckPending_ { false };

    // --- Audio thread

    bool synthAvailable_ = false; // the cycle holds `synthMutex_`
    std::atomic<float> wanted_[kNumControls]; // also set by sessions
    std::atomic<float> applied_[kNumControls]; // to the synth, or sent to the worker
    std::unique_ptr<FileRequest[]> pendingLoads_;
    bool pendingLoad_[kNumFiles] {};
    std::vector<DeferredEvent> deferredEvents_;
    Transport transport_;
    uint32_t deferredTransport_ = 0;
    uint32_t framesSinceFilesCheck_ = 0;
    int activeVoices_ = 0;
    bool uiActive_ = false;
    bool resetPending_ = false;
    RMSFollower rms_;
    std::atomic<float> peaks_[kMaxChannels] {};

    // When bypassed, the synth still handles everything but note ons, so that
    // it stays in sync. Its output fades out, then its sound is cut.
    float bypassGain_ = 1.0f;
    bool bypassSoundOff_ = false;
};

} // namespace sfizz2
