// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "DescriptionBlob.h"
#include "KeyMap.h"
#include "LoadLog.h"
#include <absl/strings/str_cat.h>
#include <sfizz/Instrument.h>
#include <sfizz/Layer.h>
#include <sfizz/Region.h>
#include <sfizz_message.h>
#include <utility>

namespace sfizz2 {

InstrumentDescription describeInstrument(const sfz::Instrument& instrument, const LoadLog& loadLog)
{
    InstrumentDescription desc;
    desc.numRegions = static_cast<uint32_t>(instrument.layers.size());
    desc.numGroups = static_cast<uint32_t>(instrument.numGroups);
    desc.numMasters = static_cast<uint32_t>(instrument.numMasters);
    desc.numCurves = static_cast<uint32_t>(instrument.curves.getNumCurves());
    desc.numSamples = static_cast<uint32_t>(instrument.numPreloadedSamples);
    desc.rootPath = instrument.rootPath;
    desc.image = instrument.image;
    desc.image_controls = instrument.imageControls;

    for (const auto& layer : instrument.layers) {
        const sfz::Region& region = layer->getRegion();
        for (unsigned key = region.keyRange.getStart(); key <= region.keyRange.getEnd(); ++key)
            desc.keyUsed.set(key);
        if (region.lastKeyswitch) {
            desc.keyswitchUsed.set(*region.lastKeyswitch);
        } else if (region.lastKeyswitchRange) {
            for (unsigned key = region.lastKeyswitchRange->getStart(); key <= region.lastKeyswitchRange->getEnd(); ++key)
                desc.keyswitchUsed.set(key);
        }
    }
    for (const auto& label : instrument.keyLabels.entries())
        desc.keyLabel[label.first] = label.second;
    for (const auto& label : instrument.keyswitchLabels.entries())
        desc.keyswitchLabel[label.first] = label.second;

    desc.sustainOrSostenuto = instrument.sustainOrSostenuto;
    desc.ccUsed = instrument.usedCCs;
    desc.ccDefault = instrument.defaultCCValues;
    for (const auto& label : instrument.ccLabels.entries())
        desc.ccLabel[label.first] = label.second;

    KeyMap keyMap = getKeyMap(instrument);
    desc.keySpans = std::move(keyMap.spans);
    desc.playedKeys = std::move(keyMap.played);
    desc.keyLayers = std::move(keyMap.layers);

    desc.numProblems = loadLog.count();
    for (const LoadLog::Problem& problem : loadLog.problems())
        desc.problems.push_back(problem.text);
    desc.unsupportedOpcodes = instrument.unknownOpcodes;
    return desc;
}

namespace {

class BlobWriter {
public:
    void write(const std::string& path, const char* sig, const sfizz_arg_t* args)
    {
        const size_t start = blob.size();
        const uint32_t size = sfizz_prepare_message(nullptr, 0, path.c_str(), sig, args);
        blob.resize(start + size);
        sfizz_prepare_message(&blob[start], size, path.c_str(), sig, args);
    }
    void write(const std::string& path, uint32_t value)
    {
        sfizz_arg_t arg;
        arg.i = static_cast<int32_t>(value);
        write(path, "i", &arg);
    }
    void write(const std::string& path, float value)
    {
        sfizz_arg_t arg;
        arg.f = value;
        write(path, "f", &arg);
    }
    void write(const std::string& path, const std::string& value)
    {
        sfizz_arg_t arg;
        arg.s = value.c_str();
        write(path, "s", &arg);
    }
    template <size_t N>
    void write(const std::string& path, const BitArray<N>& bits)
    {
        const sfizz_blob_t data { bits.data(), static_cast<uint32_t>(bits.byte_size()) };
        sfizz_arg_t arg;
        arg.b = &data;
        write(path, "b", &arg);
    }

    template <size_t N>
    void write(const std::string& path, const int (&values)[N])
    {
        sfizz_arg_t args[N];
        for (size_t i = 0; i < N; ++i)
            args[i].i = values[i];
        write(path, std::string(N, 'i').c_str(), args);
    }

    std::string blob;
};

} // namespace

std::string makeDescriptionBlob(const InstrumentDescription& desc)
{
    BlobWriter writer;
    writer.blob.reserve(32 * 1024);
    writer.write("/num_regions", desc.numRegions);
    writer.write("/num_groups", desc.numGroups);
    writer.write("/num_masters", desc.numMasters);
    writer.write("/num_curves", desc.numCurves);
    writer.write("/num_samples", desc.numSamples);
    writer.write("/root_path", desc.rootPath);
    writer.write("/image", desc.image);
    writer.write("/image_controls", desc.image_controls);
    writer.write("/key/slots", desc.keyUsed);
    writer.write("/sw/last/slots", desc.keyswitchUsed);
    writer.write("/cc/slots", desc.ccUsed);
    writer.write("/sustain_or_sostenuto/slots", desc.sustainOrSostenuto);

    for (size_t key = 0; key < desc.keyLabel.size(); ++key) {
        if (!desc.keyLabel[key].empty())
            writer.write(absl::StrCat("/key", key, "/label"), desc.keyLabel[key]);
        if (!desc.keyswitchLabel[key].empty())
            writer.write(absl::StrCat("/sw/last/", key, "/label"), desc.keyswitchLabel[key]);
    }
    for (size_t cc = 0; cc < desc.ccLabel.size(); ++cc) {
        if (!desc.ccUsed.test(cc))
            continue;
        if (!desc.ccLabel[cc].empty())
            writer.write(absl::StrCat("/cc", cc, "/label"), desc.ccLabel[cc]);
        writer.write(absl::StrCat("/cc", cc, "/default"), desc.ccDefault[cc]);
    }

    for (const KeySpan& span : desc.keySpans)
        writer.write("/key_span", { span.low, span.high, span.root, span.keyswitchLow, span.keyswitchHigh });
    for (const KeySpan& span : desc.playedKeys)
        writer.write("/played_keys", { span.low, span.high, span.keyswitchLow, span.keyswitchHigh });
    for (const KeyLayers& layers : desc.keyLayers)
        writer.write("/key_layers", { layers.keyswitch, layers.low, layers.high, layers.velocityLayers, layers.roundRobins });

    writer.write("/num_problems", desc.numProblems);
    for (const std::string& problem : desc.problems)
        writer.write("/problem", problem);
    for (const std::string& opcode : desc.unsupportedOpcodes)
        writer.write("/unsupported_opcode", opcode);
    return std::move(writer.blob);
}

} // namespace sfizz2
