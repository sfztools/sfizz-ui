// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Session.h"
#include "../platform/NativeHelpers.h"
#include <cstring>

namespace sfizz2 {

namespace {

    constexpr uint64_t kCurrentVersion = 7;
    // Written unless the session needs a later one, for the previous versions of
    // the plugin
    constexpr uint64_t kBaseVersion = 6;
    constexpr uint64_t kLastVersionOfSfizz1 = 5;
    constexpr int32_t kMaxStringSize = 1 << 20;

    // Everything is little-endian. Booleans take 16 bits, strings have a 32-bit
    // size which includes a terminating zero.
    class Writer {
    public:
        template <class T>
        void integer(T value)
        {
            for (size_t i = 0; i < sizeof(T); ++i)
                data.push_back(static_cast<char>(static_cast<uint64_t>(value) >> (8 * i)));
        }
        void real(float value)
        {
            uint32_t bits;
            std::memcpy(&bits, &value, sizeof(bits));
            integer(bits);
        }
        void path(const std::string& value)
        {
            const std::string text = pathToUtf8(toPlatformAgnosticPath(value));
            integer(static_cast<int32_t>(text.size() + 1));
            data.append(text.c_str(), text.size() + 1);
        }
        void controlInteger(float value) { integer(static_cast<int32_t>(value)); }
        void controlBoolean(float value) { integer(static_cast<int16_t>(value != 0.0f)); }

        std::string data;
    };

    class Reader {
    public:
        explicit Reader(const std::string& data)
            : data_(data)
        {
        }
        bool ok() const { return ok_; }

        template <class T>
        T integer()
        {
            uint64_t value = 0;
            if (!has(sizeof(T)))
                return {};
            for (size_t i = 0; i < sizeof(T); ++i)
                value |= static_cast<uint64_t>(static_cast<uint8_t>(data_[position_++])) << (8 * i);
            return static_cast<T>(value);
        }
        float real()
        {
            const uint32_t bits = integer<uint32_t>();
            float value;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }
        std::string path()
        {
            const int32_t size = integer<int32_t>();
            if (size < 0 || size > kMaxStringSize || !has(static_cast<size_t>(size))) {
                ok_ = false;
                return {};
            }
            const std::string text(data_, position_, static_cast<size_t>(size));
            position_ += static_cast<size_t>(size);
            const std::string path = text.c_str(); // up to the terminating zero
            return path.empty() ? path : pathToUtf8(fromPlatformAgnosticPath(path.c_str()));
        }
        float controlInteger() { return static_cast<float>(integer<int32_t>()); }
        float controlBoolean() { return integer<int16_t>() != 0 ? 1.0f : 0.0f; }

    private:
        bool has(size_t size) { return ok_ = ok_ && size <= data_.size() - position_; }

        const std::string& data_;
        size_t position_ = 0;
        bool ok_ = true;
    };

    std::string& file(State& state, FileKind kind) { return state.files[enumIndex(kind)]; }
    const std::string& file(const State& state, FileKind kind) { return state.files[enumIndex(kind)]; }

} // namespace

std::string Session::serialize() const
{
    const uint64_t version = control(Control::VelocityCurve) != 0.0f ? kCurrentVersion : kBaseVersion;

    Writer out;
    out.integer(version);
    out.path(file(state, FileKind::Sfz));
    out.real(control(Control::Volume));
    out.controlInteger(control(Control::Polyphony));
    out.integer(static_cast<int32_t>(oversampling));
    out.controlInteger(control(Control::PreloadSize));
    out.path(file(state, FileKind::Scala));
    out.controlInteger(control(Control::ScalaRootKey));
    out.real(control(Control::TuningFrequency));
    out.real(control(Control::StretchedTuning));
    out.controlInteger(control(Control::SampleQuality));
    out.controlInteger(control(Control::OscillatorQuality));
    out.controlInteger(control(Control::FreewheelingSampleQuality));
    out.controlInteger(control(Control::FreewheelingOscillatorQuality));
    out.controlBoolean(control(Control::SustainCancelsRelease));
    out.integer(static_cast<int32_t>(state.lastKeyswitch));
    out.integer(static_cast<uint32_t>(state.controllers.size()));
    for (const auto& [cc, value] : state.controllers) {
        out.integer(static_cast<uint16_t>(cc));
        out.real(value);
    }

    // Since version 6
    out.path(file(state, FileKind::Kbm));
    out.controlBoolean(control(Control::LegacyLevels));
    out.controlBoolean(control(Control::Enabled));
    out.real(aftertouch);
    out.real(pitchBend);
    if (version >= 7)
        out.real(control(Control::VelocityCurve));
    return out.data;
}

bool Session::deserialize(const std::string& data)
{
    Reader in(data);
    Session session;

    const uint64_t version = in.integer<uint64_t>();
    if (!in.ok() || version > kCurrentVersion)
        return false;

    file(session.state, FileKind::Sfz) = in.path();
    session.control(Control::Volume) = in.real();
    session.control(Control::Polyphony) = in.controlInteger();
    session.oversampling = in.integer<int32_t>();
    session.control(Control::PreloadSize) = in.controlInteger();
    if (version >= 1) {
        file(session.state, FileKind::Scala) = in.path();
        session.control(Control::ScalaRootKey) = in.controlInteger();
        session.control(Control::TuningFrequency) = in.real();
        session.control(Control::StretchedTuning) = in.real();
    }
    if (version >= 3) {
        session.control(Control::SampleQuality) = in.controlInteger();
        session.control(Control::OscillatorQuality) = in.controlInteger();
    }
    if (version >= 5) {
        session.control(Control::FreewheelingSampleQuality) = in.controlInteger();
        session.control(Control::FreewheelingOscillatorQuality) = in.controlInteger();
        session.control(Control::SustainCancelsRelease) = in.controlBoolean();
    }
    if (version >= 4)
        session.state.lastKeyswitch = in.integer<int32_t>();
    if (version >= 2) {
        const uint32_t count = in.integer<uint32_t>();
        for (uint32_t i = 0; i < count && in.ok(); ++i) {
            const int cc = in.integer<uint16_t>();
            const float value = in.real();
            session.state.controllers.emplace_back(cc, value);
        }
    }
    if (version >= 6) {
        file(session.state, FileKind::Kbm) = in.path();
        session.control(Control::LegacyLevels) = in.controlBoolean();
        session.control(Control::Enabled) = in.controlBoolean();
        session.aftertouch = in.real();
        session.pitchBend = in.real();
    }
    if (version >= 7)
        session.control(Control::VelocityCurve) = in.real();
    // The projects of sfizz 1 must sound as they did
    if (version <= kLastVersionOfSfizz1)
        session.control(Control::LegacyLevels) = 1.0f;

    if (!in.ok())
        return false;
    *this = session;
    return true;
}

} // namespace sfizz2
