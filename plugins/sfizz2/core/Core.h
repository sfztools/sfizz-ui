// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "SpinMutex.h"
#include "plugin/InstrumentDescription.h"
#include "plugin/RMSFollower.h"
#include <sfizz.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace sfizz2 {

constexpr int kNumCCs = sfz::config::numCCs;
constexpr int kMaxChannels = 16;
constexpr size_t kMaxPathSize = 4096;

/// To use an enumeration as the index of an array
template <class Enum>
constexpr uint32_t enumIndex(Enum value) { return static_cast<uint32_t>(value); }

enum class FileKind : uint32_t { Sfz,
    Scala,
    Kbm };
constexpr uint32_t kNumFiles = 3;
constexpr FileKind kAllFiles[kNumFiles] = { FileKind::Sfz, FileKind::Scala, FileKind::Kbm };
/// Such as "SFZ file"
const char* fileKindName(FileKind kind);

enum class Control : uint32_t {
    Volume, // dB
    Polyphony, // voices
    SustainCancelsRelease,
    PreloadSize, // floats
    SampleQuality,
    OscillatorQuality,
    FreewheelingSampleQuality,
    FreewheelingOscillatorQuality,
    TuningFrequency, // Hz
    ScalaRootKey,
    StretchedTuning,
    Freewheeling,
    LegacyLevels,
    Enabled,
};
constexpr uint32_t kNumControls = 14;

struct ControlSpec {
    float fallback; // default value, also used for non-finite input
    float min;
    float max;
    bool integer; // rounded to the nearest integer, toggles included
};
const ControlSpec& controlSpec(Control control);

enum class LogLevel { Debug,
    Info,
    Warning,
    Error };

/**
 * @brief What the core needs from a plugin format
 */
class Host {
public:
    virtual ~Host() = default;

    /**
     * @brief Have `Core::work` called with a copy of the data in a non real-time
     *        thread. Some hosts do it from this function itself.
     * @return false if it can't be done now, in which case the core tries later
     */
    virtual bool scheduleWork(const void* data, uint32_t size) = 0;

    /// Called by non real-time threads, if `Core::Options::log` is set
    virtual void log(LogLevel level, const char* text) = 0;

    /**
     * @brief Message of the synth to the UI, in OSC format. Only called by the
     *        audio thread between `beginCycle` and `endCycle`.
     */
    virtual void sendMessage(const void* data, uint32_t size) = 0;
};

/// The value of all the controls, and of what else a host can set
struct Settings {
    float controls[kNumControls];
    float aftertouch = 0.0f; // from 0 to 1
    float pitchBend = 0.0f; // from -1 to 1

    Settings(); // default values
    float& control(Control control) { return controls[enumIndex(control)]; }
    float control(Control control) const { return controls[enumIndex(control)]; }
};

/// A field of the transport is only applied if its bit is set in `valid`.
struct Transport {
    enum : uint32_t {
        kBar = 1 << 0,
        kBarBeat = 1 << 1,
        kBeatsPerBar = 1 << 2,
        kBeatUnit = 1 << 3,
        kTempo = 1 << 4,
        kPlaying = 1 << 5,
        kAll = (1 << 6) - 1,
    };
    uint32_t valid = 0;
    int bar = 0;
    double barBeat = 0.0;
    int beatsPerBar = 4;
    int beatUnit = 4;
    float tempo = 120.0f;
    bool playing = false;
};

/// What a session holds, besides the controls
struct State {
    std::string files[kNumFiles]; // empty for the default
    std::vector<std::pair<int, float>> controllers;
    int lastKeyswitch = -1;
};

/**
 * @brief The sampler behind all the plugin formats
 *
 * The synth is used by the audio thread, and by other threads which load files
 * or change settings. While it is busy, the audio thread outputs silence, but
 * keeps the events which must not be lost for later.
 *
 * Functions are grouped by the threads which may call them.
 */
class Core {
public:
    struct Options {
        double sampleRate = 48000.0;
        uint32_t maxBlockSize = 0; // 0 if the host does not tell
        int channels = 2;
        bool legacyLevels = false; // default value of the control
        bool log = false;
        std::string midnamModel; // no note names are exported if empty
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
     * If `wait` is set, wait for the synth instead of rendering silence while a
     * file is loading. This is for offline rendering.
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
    bool takeNoteNamesChanged() { return take(noteNamesChanged_); }
    bool takeDescriptionChanged() { return take(descriptionChanged_); }
    /// Next controller whose value changed otherwise than by an event, or -1.
    int takeControllerChanged();

    /**
     * @brief Copy a part of the description of the instrument, in OSC format
     *        for `parseDescriptionBlob`, if this can be done without waiting.
     * @param serial set to a number which increases with each description
     * @param total set to its size
     * @return the size of the part
     */
    uint32_t readDescriptionBlob(uint32_t offset, void* data, uint32_t size, uint32_t& serial, uint32_t& total) const;

    void notifyFile(FileKind kind) { files_[enumIndex(kind)].changed = true; }
    void notifyController(int cc);
    /// Notify all those which the instrument uses
    void notifyControllers();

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

    float controllerValue(int cc) const { return ccValues_[cc].load(std::memory_order_relaxed); }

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

    struct FileStatus {
        std::string path;
        bool failed = false;
    };
    std::array<FileStatus, kNumFiles> files() const;
    FileStatus file(FileKind kind) const;

    std::string noteNames() const;
    std::shared_ptr<const InstrumentDescription> description() const;
    /**
     * @brief Default value of a controller which the instrument does not use.
     *
     * The synth has the expression at its maximum. Whether it is used depends on
     * the legacy levels, which must not change its value.
     */
    static constexpr float unusedDefault(int cc) { return cc == 11 ? 1.0f : 0.0f; }

private:
    static bool take(std::atomic<bool>& flag)
    {
        return flag.load(std::memory_order_relaxed) && flag.exchange(false, std::memory_order_acq_rel);
    }

    struct WorkHeader;
    struct FileRequest;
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

    // Non real-time threads
    void log(LogLevel level, const char* format, ...);
    void pumpSynthLog();
    void setSynthControl(Control control, float value);
    void applyWorkerControl(Control control);
    void setControlLocked(Control control, float value);
    void applyMappingControls();
    bool loadContents(FileKind kind, const char* path, bool sameFile);
    void loadFile(FileKind kind, const std::string& path);
    void instrumentLoaded(bool ok, bool sameFile);
    void restoreKeyswitch(int key);
    void reloadModifiedFiles();
    std::string path(FileKind kind) const;

    static void receive(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    Host& host_;
    const Options options_;
    const int channels_;
    float sampleRate_;
    uint32_t maxBlockSize_;

    sfizz_synth_t* synth_ = nullptr;
    sfizz_client_t* client_ = nullptr;
    SpinMutex synthMutex_;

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
    std::string noteNames_;
    // Those of a session whose instrument could not be loaded, to save them again
    std::vector<std::pair<int, float>> missingControllers_;

    std::atomic<float> ccValues_[kNumCCs];
    std::atomic<float> ccDefaults_[kNumCCs];
    std::atomic<uint64_t> ccUsed_[(kNumCCs + 63) / 64]; // one bit per controller
    std::atomic<uint64_t> ccChanged_[(kNumCCs + 63) / 64];
    std::atomic<int> lastKeyswitch_ { -1 };
    std::atomic<uint64_t> keysDown_[2] {};
    Counts counts_;
    std::atomic<uint32_t> loadSerial_ { 0 };
    std::atomic<uint32_t> failedFiles_ { 0 };
    std::atomic<bool> stateChanged_ { false };
    std::atomic<bool> noteNamesChanged_ { false };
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
