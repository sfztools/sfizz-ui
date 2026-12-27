// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What `Core` does out of the audio thread: loading files, applying the controls
// which take time, saving and restoring sessions.

#include "Core.h"
#include "DescriptionBlob.h"
#include "sfizz/Buffer.h"
#include "sfizz/Instrument.h"
#include "sfizz/Layer.h"
#include "sfizz/Region.h"
#include "sfizz/import/sfizz_import.h"
#include "sfizz/sfizz_private.hpp"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>

namespace sfizz2 {

namespace {

    // Instrument and tuning used when no file is set
    constexpr const char* kDefaultSfz = "<region> sample=*sine ampeg_attack=0.02 ampeg_release=0.1";
    constexpr const char* kDefaultScala = "Equal temperament\n12\n"
                                          "100.0\n200.0\n300.0\n400.0\n500.0\n600.0\n"
                                          "700.0\n800.0\n900.0\n1000.0\n1100.0\n1200.0\n";

} // namespace

void Core::log(LogLevel level, const char* format, ...)
{
    if (!options_.log)
        return;
    char text[kMaxPathSize + 256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    host_.log(level, text);
}

void Core::pumpSynthLog()
{
    if (!options_.log)
        return;
    sfizz_pump_log(
        synth_,
        [](void* data, const sfizz_log_record_t* record) {
            LogLevel level = LogLevel::Error;
            if (record->level == SFIZZ_LOG_DEBUG)
                level = LogLevel::Debug;
            else if (record->level == SFIZZ_LOG_INFO)
                level = LogLevel::Info;
            else if (record->level == SFIZZ_LOG_WARNING)
                level = LogLevel::Warning;
            static_cast<Core*>(data)->log(level, "%.*s", static_cast<int>(record->length), record->text);
        },
        this);
}

// Also called by the audio thread, for those which are not worker controls.
void Core::setSynthControl(Control control, float value)
{
    const int integer = static_cast<int>(value);
    switch (control) {
    case Control::Volume:
        sfizz_set_option(synth_, "/volume", sfizz_value_float(value));
        break;
    case Control::Polyphony:
        sfizz_set_num_voices(synth_, integer);
        break;
    case Control::SustainCancelsRelease:
        sfizz_set_option(synth_, "/sustain_cancels_release", sfizz_value_bool(integer != 0));
        break;
    case Control::PreloadSize:
        sfizz_set_preload_size(synth_, static_cast<unsigned>(integer));
        break;
    case Control::SampleQuality:
        sfizz_set_option(synth_, "/sample_quality", sfizz_value_int(integer));
        break;
    case Control::OscillatorQuality:
        sfizz_set_option(synth_, "/oscillator_quality", sfizz_value_int(integer));
        break;
    case Control::FreewheelingSampleQuality:
        sfizz_set_option(synth_, "/freewheeling_sample_quality", sfizz_value_int(integer));
        break;
    case Control::FreewheelingOscillatorQuality:
        sfizz_set_option(synth_, "/freewheeling_oscillator_quality", sfizz_value_int(integer));
        break;
    case Control::TuningFrequency:
        sfizz_set_option(synth_, "/tuning_frequency", sfizz_value_float(value));
        break;
    case Control::ScalaRootKey:
        sfizz_set_option(synth_, "/scala_root_key", sfizz_value_int(integer));
        break;
    case Control::StretchedTuning:
        sfizz_set_option(synth_, "/stretch_tuning", sfizz_value_float(value));
        break;
    case Control::Freewheeling:
        if (integer != 0)
            sfizz_enable_freewheeling(synth_);
        else
            sfizz_disable_freewheeling(synth_);
        break;
    case Control::LegacyLevels:
        sfizz_set_option(synth_, "/legacy_levels", sfizz_value_bool(integer != 0));
        break;
    case Control::Enabled:
    case Control::VelocityCurve: // applied by the core
        break;
    }
}

void Core::work(const void* data, uint32_t size)
{
    WorkHeader header;
    if (!data || size < sizeof(header))
        return;
    std::memcpy(&header, data, sizeof(header));

    switch (header.type) {
    case WorkHeader::LoadFile: {
        const char* path = static_cast<const char*>(data) + sizeof(header);
        if (header.target >= kNumFiles || !std::memchr(path, '\0', size - sizeof(header)))
            return;
        if (header.session == sessionSerial_)
            setFile(static_cast<FileKind>(header.target), path);
        break;
    }
    case WorkHeader::ApplyControl:
        if (header.target < kNumControls)
            applyWorkerControl(static_cast<Control>(header.target));
        break;
    case WorkHeader::CheckFiles:
        reloadModifiedFiles();
        filesCheckPending_ = false;
        break;
    case WorkHeader::NumTypes:
        break;
    }
}

void Core::applyWorkerControl(Control control)
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    const float value = wanted_[enumIndex(control)]; // it may have changed since the request
    // The connection of CC 11 only changes with the next file: load it again,
    // so that a session with legacy levels sounds as it did.
    sfizz_value_t legacyLevels = sfizz_value_bool(false);
    sfizz_get_option(synth_, "/legacy_levels", &legacyLevels);
    const bool reload = control == Control::LegacyLevels && (legacyLevels.type == 'T') != (static_cast<int>(value) != 0);
    setSynthControl(control, value);
    if (reload)
        loadFile(FileKind::Sfz, path(FileKind::Sfz));
}

// The audio thread switches to the new instrument when it next calls the synth,
// and lets the notes of the previous one end.
bool Core::loadInstrument(const char* path)
{
    loadLog_.begin(synth_);
    const bool ok = path[0] == '\0' ? sfizz_load_string(synth_, "default.sfz", kDefaultSfz)
                                    : sfizz_load_or_import_file(synth_, path, nullptr);
    loadLog_.end(synth_);
    for (const LoadLog::Problem& problem : loadLog_.problems())
        log(problem.level, "%s", problem.text.c_str());
    return ok;
}

bool Core::loadContents(FileKind kind, const char* path, bool sameFile, bool keepControllers)
{
    if (kind == FileKind::Sfz) {
        const bool ok = loadInstrument(path);
        // As the synth. This is done first, since the audio thread now sends its
        // events to the new instrument.
        if (!keepControllers)
            controllers_.forgetHost();
        instrumentLoaded(ok, sameFile);
        return ok;
    }

    const bool isDefault = path[0] == '\0';
    switch (kind) {
    case FileKind::Scala:
        return isDefault ? sfizz_load_scala_string(synth_, kDefaultScala)
                         : sfizz_load_scala_file(synth_, path);
    case FileKind::Kbm:
        // The mapping follows the tuning controls unless there is a valid file:
        // the audio thread then sets them again, which removes the file. It must
        // not do it as soon as the file is loaded, so this is set before.
        kbmLoaded_ = !isDefault;
        if (!isDefault)
            kbmLoaded_ = sfizz_load_kbm_file(synth_, path);
        if (!kbmLoaded_) { // NaN differs from any value of the controls
            applied_[enumIndex(Control::ScalaRootKey)] = std::numeric_limits<float>::quiet_NaN();
            applied_[enumIndex(Control::TuningFrequency)] = std::numeric_limits<float>::quiet_NaN();
        }
        return isDefault || kbmLoaded_;
    default:
        return false;
    }
}

// The caller must hold `loadMutex_`.
void Core::loadFile(FileKind kind, const std::string& path, bool ofSession)
{
    // A file which fails to load is kept, since it may only be missing for now:
    // the session must not lose it.
    File& file = files_[enumIndex(kind)];
    bool sameFile;
    {
        std::lock_guard<SpinMutex> lock(pathsMutex_);
        sameFile = path == file.path;
        const size_t length = std::min(path.size(), kMaxPathSize - 1);
        std::memcpy(file.path, path.data(), length);
        file.path[length] = '\0';
    }

    const bool ok = loadContents(kind, path.c_str(), sameFile && !ofSession, sameFile || ofSession);
    pumpSynthLog();
    const char* name = path.empty() ? "default" : path.c_str();
    if (ok)
        log(LogLevel::Info, "Loaded %s: %s", fileKindName(kind), name);
    else
        log(LogLevel::Error, "Failed to load %s: %s", fileKindName(kind), name);

    if (ok && kind == FileKind::Sfz) {
        log(LogLevel::Info, "%d regions, %d preloaded samples", counts_.regions.load(), counts_.samples.load());
        std::string unknown;
        sfizz_value_t opcode;
        for (int i = 0; sfizz_query_instrument(synth_, ("/unknown_opcode" + std::to_string(i)).c_str(), &opcode); ++i)
            unknown += (i > 0 ? "," : "") + std::string(opcode.s);
        if (!unknown.empty())
            log(LogLevel::Info, "Unknown opcodes: %s", unknown.c_str());
    }

    {
        std::lock_guard<SpinMutex> lock(pathsMutex_);
        file.failed = !ok;
    }
    const uint32_t bit = 1u << enumIndex(kind);
    ok ? failedFiles_.fetch_and(~bit) : failedFiles_.fetch_or(bit);
    if (kind == FileKind::Sfz)
        descriptionChanged_ = true;
    loadSerial_.fetch_add(1, std::memory_order_release);
}

void Core::setFile(FileKind kind, const std::string& path)
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    loadFile(kind, path);
    files_[enumIndex(kind)].changed = true;
    stateChanged_ = true;
}

// The same file is loaded again if it is modified, or if a control requires it.
// The musician must then find what was set before, even if the file is missing.
// The synth can't be asked, since the audio thread uses it, but it doesn't
// change the instrument.
void Core::instrumentLoaded(bool ok, bool sameFile)
{
    const sfz::Instrument& instrument = synth_->synth.getInstrument();
    auto description = std::make_shared<InstrumentDescription>(describeInstrument(instrument, loadLog_));
    std::string blob = makeDescriptionBlob(*description);
    controllers_.instrumentLoaded(*description, instrument.ccDefinedInFile);
    counts_.curves = static_cast<int>(description->numCurves);
    counts_.masters = static_cast<int>(description->numMasters);
    counts_.groups = static_cast<int>(description->numGroups);
    counts_.regions = static_cast<int>(description->numRegions);
    counts_.samples = static_cast<int>(description->numSamples);

    const int previousKeyswitch = sameFile ? lastKeyswitch_.load() : -1;
    if (previousKeyswitch >= 0 && (!ok || description->keyswitchUsed.test(previousKeyswitch))) {
        keyswitchToRestore_ = previousKeyswitch;
    } else {
        int defaultKeyswitch = -1; // the last one, as in the synth
        for (const auto& layer : instrument.layers) {
            if (layer->getRegion().defaultSwitch)
                defaultKeyswitch = *layer->getRegion().defaultSwitch;
        }
        keyswitchToRestore_ = -1;
        lastKeyswitch_ = defaultKeyswitch;
    }

    {
        std::lock_guard<std::mutex> lock(descriptionMutex_);
        description_ = std::move(description);
        descriptionBlob_ = std::move(blob);
        ++descriptionSerial_;
        if (ok || !sameFile)
            missingControllers_.clear();
    }
}

void Core::reloadModifiedFiles()
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    pumpSynthLog();
    const bool modified[kNumFiles] = {
        sfizz_should_reload_file(synth_),
        sfizz_should_reload_scala(synth_),
        sfizz_should_reload_kbm(synth_),
    };

    for (FileKind kind : kAllFiles) {
        if (!modified[enumIndex(kind)])
            continue;
        const std::string modifiedPath = path(kind);
        log(LogLevel::Info, "Reloading modified file: %s", modifiedPath.c_str());
        loadFile(kind, modifiedPath);
    }
}

void Core::setSampleRate(double sampleRate)
{
    const float rate = static_cast<float>(sampleRate);
    if (rate == sampleRate_)
        return;
    sampleRate_ = rate;
    sfizz_set_sample_rate(synth_, rate);
    rms_.init(rate);
}

// It never decreases: the synth can render smaller blocks.
void Core::setMaxBlockSize(uint32_t maxBlockSize)
{
    maxBlockSize = std::min<uint32_t>(maxBlockSize, sfz::config::maxBlockSize);
    if (maxBlockSize <= maxBlockSize_)
        return;
    maxBlockSize_ = maxBlockSize;
    sfizz_set_samples_per_block(synth_, static_cast<int>(maxBlockSize));
}

std::string Core::path(FileKind kind) const
{
    std::lock_guard<SpinMutex> lock(pathsMutex_);
    return files_[enumIndex(kind)].path;
}

// That of the session, with the controllers which have changed since
bool Core::stateWhileLoading(State& state) const
{
    std::lock_guard<std::mutex> lock(descriptionMutex_);
    if (!loadingState_)
        return false;
    state = *loadingState_;
    controllers_.forEachSetByHost([&state](int cc, float value) {
        const auto saved = std::find_if(state.controllers.begin(), state.controllers.end(),
            [cc](const std::pair<int, float>& controller) { return controller.first == cc; });
        if (saved != state.controllers.end())
            saved->second = value;
        else if (cc != 64 && cc != 66) // the usual pedals, since the instrument is not known yet: see `state`
            state.controllers.emplace_back(cc, value);
    });
    return true;
}

State Core::state(bool unusedControllers) const
{
    State state;
    if (stateWhileLoading(state))
        return state;
    for (FileKind kind : kAllFiles)
        state.files[enumIndex(kind)] = path(kind);
    state.lastKeyswitch = lastKeyswitch_;

    {
        std::lock_guard<std::mutex> lock(descriptionMutex_);
        state.controllers = missingControllers_;
        if (!state.controllers.empty())
            return state;
    }

    // Leave out the default values: they follow the instrument if it is edited.
    // The pedals are not a part of the sound: a session must not open with one
    // pressed.
    const auto instrument = description();
    for (int cc = 0; cc < kNumCCs; ++cc) {
        const bool pedal = cc < 128 && instrument->sustainOrSostenuto.test(cc);
        const float value = controllerValue(cc);
        const bool saved = instrument->ccUsed.test(cc) ? value != instrument->ccDefault[cc] : unusedControllers && value != unusedControllerDefault(cc);
        if (saved && !pedal)
            state.controllers.emplace_back(cc, value);
    }
    return state;
}

void Core::setState(const State& state, const Settings* settings)
{
    beginState(state, settings);
    finishState();
}

void Core::beginState(const State& state, const Settings* settings)
{
    // Until the end, since `finishState` can already run in another thread
    std::lock_guard<std::mutex> lock(descriptionMutex_);
    loadingState_ = state;
    ++sessionSerial_;
    sessionLoading_ = true;
    soundOff_ = true;

    for (uint32_t i = 0; settings && i < kNumControls; ++i) {
        const Control control = static_cast<Control>(i);
        if (control != Control::Freewheeling) // not a setting
            wanted_[i] = validValue(control, settings->controls[i]);
    }
    constexpr float none = std::numeric_limits<float>::quiet_NaN();
    sessionAftertouch_ = settings ? settings->aftertouch : none;
    sessionPitchBend_ = settings ? settings->pitchBend : none;

    controllers_.reset();
    for (const auto& [cc, value] : state.controllers) {
        if (cc < 0 || cc >= kNumCCs || !std::isfinite(value))
            continue;
        controllers_.set(cc, value);
        notifyController(cc);
    }
}

void Core::finishState()
{
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    State state;
    uint32_t serial;
    {
        std::lock_guard<std::mutex> lock(descriptionMutex_);
        if (!loadingState_)
            return;
        state = *loadingState_;
        serial = sessionSerial_;
        missingControllers_.clear();
    }

    for (uint32_t i = 0; i < kNumControls; ++i) {
        const Control control = static_cast<Control>(i);
        if (!isWorkerControl(control))
            continue;
        const float value = wanted_[i];
        setSynthControl(control, value);
        applied_[i] = value;
    }
    for (FileKind kind : kAllFiles) {
        loadFile(kind, state.files[enumIndex(kind)], true);
        files_[enumIndex(kind)].changed = true;
    }

    // Another file which was still loading at `beginState` can have reset them
    for (const auto& [cc, value] : state.controllers) {
        if (cc >= 0 && cc < kNumCCs && std::isfinite(value) && !controllers_.isSetByHost(cc))
            controllers_.set(cc, value);
    }
    if (state.lastKeyswitch >= 0 && state.lastKeyswitch < 128) {
        lastKeyswitch_ = state.lastKeyswitch;
        keyswitchToRestore_ = state.lastKeyswitch;
    }
    sessionLoaded_ = true;

    const bool failed = file(FileKind::Sfz).failed;
    std::lock_guard<std::mutex> lock(descriptionMutex_);
    if (failed)
        missingControllers_ = std::move(state.controllers);
    if (serial == sessionSerial_) { // or else there is another one to load
        loadingState_.reset();
        sessionLoading_ = false;
    }
}

std::array<FileStatus, kNumFiles> Core::files() const
{
    std::array<FileStatus, kNumFiles> result;
    std::lock_guard<SpinMutex> lock(pathsMutex_);
    for (uint32_t k = 0; k < kNumFiles; ++k)
        result[k] = { files_[k].path, files_[k].failed };
    return result;
}

FileStatus Core::file(FileKind kind) const
{
    std::lock_guard<SpinMutex> lock(pathsMutex_);
    const File& file = files_[enumIndex(kind)];
    return { file.path, file.failed };
}

size_t Core::memory()
{
    return static_cast<size_t>(sfz::BufferCounter::counter().getTotalBytes());
}

uint32_t Core::readDescriptionBlob(uint32_t offset, void* data, uint32_t size, uint32_t& serial, uint32_t& total) const
{
    std::unique_lock<std::mutex> lock(descriptionMutex_, std::try_to_lock);
    if (!lock || offset >= descriptionBlob_.size())
        return 0;
    serial = descriptionSerial_;
    total = static_cast<uint32_t>(descriptionBlob_.size());
    size = std::min(size, total - offset);
    std::memcpy(data, descriptionBlob_.data() + offset, size);
    return size;
}

std::shared_ptr<const InstrumentDescription> Core::description() const
{
    std::lock_guard<std::mutex> lock(descriptionMutex_);
    return description_;
}

} // namespace sfizz2
