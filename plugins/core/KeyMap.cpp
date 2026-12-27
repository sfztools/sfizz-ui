// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "KeyMap.h"
#include <sfizz/Instrument.h>
#include <sfizz/Layer.h>
#include <sfizz/Region.h>
#include <algorithm>
#include <array>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace sfizz2 {

namespace {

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
bool readSpan(const sfz::Region& region, KeySpan& span)
{
    if (!region.triggerOnNote)
        return false;
    span.low = region.keyRange.getStart();
    span.high = std::min<int>(127, region.keyRange.getEnd());
    if (span.low > span.high)
        return false;

    if (region.lastKeyswitch) {
        span.keyswitchLow = span.keyswitchHigh = *region.lastKeyswitch;
    } else if (region.lastKeyswitchRange) {
        span.keyswitchLow = region.lastKeyswitchRange->getStart();
        span.keyswitchHigh = region.lastKeyswitchRange->getEnd();
        if (span.keyswitchLow > span.keyswitchHigh) // never plays
            return false;
    }
    return true;
}

/// Tells if it is a sample which plays when a key is pressed
bool readRegion(const sfz::Region& source, Region& region)
{
    const std::string& sample = source.sampleId.filename();
    if (sample.empty() || sample[0] == '*') // a generator
        return false;
    if (source.isRelease())
        return false;

    KeySpan& span = region.span;
    if (source.pitchKeycenter >= span.low && source.pitchKeycenter <= span.high)
        span.root = source.pitchKeycenter;

    // Layers which are crossfaded change in the middle
    const auto middle = [](const auto& range) { return 0.5f * (range.getStart() + range.getEnd()); };
    region.velocityLow = std::max(source.velocityRange.getStart(), middle(source.crossfadeVelInRange));
    region.velocityHigh = std::min(source.velocityRange.getEnd(), middle(source.crossfadeVelOutRange));

    // No note has the velocity 0, so a region from 0 is the same as one from 1.
    // The end of the others is just before the next velocity: do so for 127.
    region.velocityLow = std::max(region.velocityLow, 1.0f / 127.0f);
    if (region.velocityHigh >= 1.0f)
        region.velocityHigh = 128.0f / 127.0f;

    if (source.sequenceLength > 1) {
        region.alternates = true;
        std::get<0>(region.alternative) = source.sequencePosition;
    }
    if (source.randRange.getStart() > 0.0f || source.randRange.getEnd() < 1.0f) {
        region.alternates = true;
        std::get<1>(region.alternative) = source.randRange.getStart();
        std::get<2>(region.alternative) = source.randRange.getEnd();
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

KeyMap getKeyMap(const sfz::Instrument& instrument)
{
    std::vector<Region> regions;
    regions.reserve(instrument.layers.size());
    KeyMap map;
    map.played.reserve(instrument.layers.size());
    for (const auto& layer : instrument.layers) {
        const sfz::Region& source = layer->getRegion();
        if (source.sampleMissing) // it keeps its number, but never plays
            continue;
        Region region;
        if (!readSpan(source, region.span))
            continue;
        map.played.push_back(region.span);
        if (readRegion(source, region))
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

} // namespace sfizz2
