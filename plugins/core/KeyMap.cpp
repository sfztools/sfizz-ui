// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "KeyMap.h"
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <array>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

/// Reads the values of the regions, from the replies to its messages
class RegionReader {
public:
    explicit RegionReader(sfz::Sfizz& synth)
        : synth_(synth)
        , client_(synth.createClient(this))
    {
        synth_.setReceiveCallback(*client_, [](void* data, int, const char*, const char* sig, const sfizz_arg_t* args) {
            static_cast<RegionReader*>(data)->receive(sig, args);
        });
    }

    void select(unsigned region) { prefix_ = absl::StrCat("/region", region, "/"); }

    /// Ask for a value, whose types are returned
    const std::string& ask(const char* name)
    {
        path_.assign(prefix_).append(name);
        sig_.clear();
        synth_.sendMessage(*client_, 0, path_.c_str(), "", nullptr);
        return sig_;
    }
    /// Ask for a value, and tell if it has these types
    bool ask(const char* name, const char* sig) { return ask(name) == sig; }

    // Values of the last reply
    int integer(size_t index) const { return args_[index].i; }
    float real(size_t index) const { return args_[index].f; }
    const std::string& text() const { return text_; }

private:
    void receive(const char* sig, const sfizz_arg_t* args)
    {
        sig_ = sig;
        std::copy_n(args, std::min(sig_.size(), args_.size()), args_.begin());
        if (sig_ == "s")
            text_ = args[0].s;
    }

    sfz::Sfizz& synth_;
    sfz::ClientPtr client_;
    std::string prefix_;
    std::string path_;
    std::string sig_;
    std::string text_;
    std::array<sfizz_arg_t, 2> args_ {};
};

using Alternative = std::tuple<int, float, float>; // position in the sequence, random range

struct Region {
    KeySpan span;
    // Normalized velocities
    float velocityLow = 0.0f;
    float velocityHigh = 1.0f;
    bool alternates = false; // with others, at each note
    Alternative alternative { 1, 0.0f, 1.0f };
};

/// Tells if notes make it play, whether it is a sample or not
bool readSpan(RegionReader& reader, KeySpan& span)
{
    if (reader.ask("trigger_on_note", "F") || !reader.ask("key_range", "ii"))
        return false;
    span.low = std::max(0, reader.integer(0));
    span.high = std::min(127, reader.integer(1));
    if (span.low > span.high)
        return false;

    const std::string& keyswitchTypes = reader.ask("sw_last");
    if (keyswitchTypes == "ii") {
        span.keyswitchLow = reader.integer(0);
        span.keyswitchHigh = reader.integer(1);
        if (span.keyswitchLow > span.keyswitchHigh) // never plays
            return false;
    } else if (keyswitchTypes == "i") {
        span.keyswitchLow = span.keyswitchHigh = reader.integer(0);
    }
    return true;
}

/// Tells if it is a sample which plays when a key is pressed
bool readRegion(RegionReader& reader, Region& region)
{
    if (!reader.ask("sample", "s") || reader.text().empty() || reader.text()[0] == '*') // a generator
        return false;
    if (reader.ask("trigger", "s") && reader.text().compare(0, 7, "release") == 0)
        return false;

    KeySpan& span = region.span;
    if (reader.ask("pitch_keycenter", "i") && reader.integer(0) >= span.low && reader.integer(0) <= span.high)
        span.root = reader.integer(0);

    if (reader.ask("vel_range", "ff")) {
        region.velocityLow = reader.real(0);
        region.velocityHigh = reader.real(1);
    }
    // Layers which are crossfaded change in the middle
    if (reader.ask("xfin_vel_range", "ff"))
        region.velocityLow = std::max(region.velocityLow, 0.5f * (reader.real(0) + reader.real(1)));
    if (reader.ask("xfout_vel_range", "ff"))
        region.velocityHigh = std::min(region.velocityHigh, 0.5f * (reader.real(0) + reader.real(1)));

    // No note has the velocity 0, so a region from 0 is the same as one from 1.
    // The end of the others is just before the next velocity: do so for 127.
    region.velocityLow = std::max(region.velocityLow, 1.0f / 127.0f);
    if (region.velocityHigh >= 1.0f)
        region.velocityHigh = 128.0f / 127.0f;

    if (reader.ask("seq_length", "i") && reader.integer(0) > 1) {
        region.alternates = true;
        if (reader.ask("seq_position", "i"))
            std::get<0>(region.alternative) = reader.integer(0);
    }
    if (reader.ask("rand_range", "ff") && (reader.real(0) > 0.0f || reader.real(1) < 1.0f)) {
        region.alternates = true;
        std::get<1>(region.alternative) = reader.real(0);
        std::get<2>(region.alternative) = reader.real(1);
    }
    return true;
}

/// Velocity layers and round robins of the regions of a key
std::pair<int, int> countLayers(const std::vector<const Region*>& regions)
{
    if (regions.size() <= 1)
        return { 1, 1 };

    // The layers change where a region starts or ends. This way a sample of all
    // the velocities, such as a noise, is not another layer.
    std::vector<float> bounds;
    bounds.reserve(2 * regions.size());
    for (const Region* region : regions) {
        bounds.push_back(region->velocityLow);
        bounds.push_back(region->velocityHigh);
    }
    std::sort(bounds.begin(), bounds.end());

    int layers = 0;
    int roundRobins = 1;
    std::vector<const Region*> previous;
    std::vector<const Region*> current;
    std::set<Alternative> alternatives;
    for (size_t i = 0; i + 1 < bounds.size(); ++i) {
        const float low = bounds[i];
        const float high = bounds[i + 1];
        if (high - low < 0.5f / 127.0f) // the same, or the end of a layer and the start of the next
            continue;
        const float velocity = 0.5f * (low + high);
        current.clear();
        alternatives.clear();
        for (const Region* region : regions) {
            if (velocity < region->velocityLow || velocity > region->velocityHigh)
                continue;
            current.push_back(region);
            if (region->alternates)
                alternatives.insert(region->alternative);
        }
        if (!current.empty() && current != previous)
            ++layers;
        roundRobins = std::max(roundRobins, static_cast<int>(alternatives.size()));
        previous.swap(current);
    }
    return { std::max(1, layers), roundRobins };
}

void removeDuplicates(std::vector<KeySpan>& spans)
{
    const auto values = [](const KeySpan& span) {
        return std::make_tuple(span.keyswitchLow, span.keyswitchHigh, span.low, span.high, span.root);
    };
    std::sort(spans.begin(), spans.end(), [&values](const KeySpan& a, const KeySpan& b) { return values(a) < values(b); });
    spans.erase(std::unique(spans.begin(), spans.end(), [&values](const KeySpan& a, const KeySpan& b) { return values(a) == values(b); }),
        spans.end());
}

} // namespace

KeyMap getKeyMap(sfz::Sfizz& synth)
{
    std::vector<Region> regions;
    const int numRegions = synth.getNumRegions();
    regions.reserve(static_cast<size_t>(std::max(0, numRegions)));
    KeyMap map;
    map.played.reserve(regions.capacity());
    RegionReader reader(synth);
    for (int i = 0; i < numRegions; ++i) {
        reader.select(static_cast<unsigned>(i));
        Region region;
        if (!readSpan(reader, region.span))
            continue;
        map.played.push_back(region.span);
        if (readRegion(reader, region))
            regions.push_back(region);
    }

    map.spans.reserve(regions.size());
    for (const Region& region : regions)
        map.spans.push_back(region.span);
    removeDuplicates(map.spans);
    removeDuplicates(map.played);
    if (std::none_of(map.played.begin(), map.played.end(), [](const KeySpan& span) { return span.keyswitchLow >= 0; }))
        map.played.clear();

    // What plays depends on the key switch
    std::set<int> keyswitches { -1 };
    for (const KeySpan& span : map.spans) {
        for (int key = span.keyswitchLow; key >= 0 && key <= span.keyswitchHigh; ++key)
            keyswitches.insert(key);
    }
    for (const int keyswitch : keyswitches) {
        std::array<std::vector<const Region*>, 128> regionsOfKeys;
        for (const Region& region : regions) {
            if (!region.span.selectedBy(keyswitch))
                continue;
            for (int key = region.span.low; key <= region.span.high; ++key)
                regionsOfKeys[static_cast<size_t>(key)].push_back(&region);
        }
        std::pair<int, int> counts { 1, 1 };
        for (int key = 0; key < 128; ++key) {
            const auto index = static_cast<size_t>(key);
            const bool same = key > 0 && regionsOfKeys[index] == regionsOfKeys[index - 1];
            const auto previous = counts;
            if (!same)
                counts = countLayers(regionsOfKeys[index]);
            if (counts == std::pair<int, int>(1, 1))
                continue;
            if (key > 0 && counts == previous) {
                map.layers.back().high = key;
                continue;
            }
            KeyLayers layers;
            layers.keyswitch = keyswitch;
            layers.low = layers.high = key;
            layers.velocityLayers = counts.first;
            layers.roundRobins = counts.second;
            map.layers.push_back(layers);
        }
    }
    return map;
}
