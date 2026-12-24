// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "InstrumentDescription.h"
#include <sfizz_message.h>
#include <absl/strings/ascii.h>
#include <absl/strings/numbers.h>
#include <absl/strings/string_view.h>
#include <algorithm>
#include <iostream>
#include <cstring>
#include <cstdint>

/**
 * Simple matcher for message handling in O(N)
 * @param[in] pattern  Pattern to match, where '&' characters match positive integer numbers
 * @param[in] path     Path to match against the pattern
 * @param[out] indices Table which received the indices, with size >= the number of '&' in the pattern
 */
static bool matchOSC(const char* pattern, const char* path, unsigned* indices)
{
    unsigned nthIndex = 0;

    while (const char* endp = std::strchr(pattern, '&')) {
        size_t length = endp - pattern;
        if (std::strncmp(pattern, path, length))
            return false;
        pattern += length;
        path += length;

        length = 0;
        while (absl::ascii_isdigit(path[length]))
            ++length;

        if (!absl::SimpleAtoi(absl::string_view(path, length), &indices[nthIndex++]))
            return false;

        pattern += 1;
        path += length;
    }

    return !std::strcmp(path, pattern);
}

InstrumentDescription parseDescriptionBlob(absl::string_view blob)
{
    InstrumentDescription desc;

    const uint8_t* src = reinterpret_cast<const uint8_t*>(blob.data());
    uint32_t srcSize = blob.size();
    char buffer[1024];

    const char* path;
    const char* sig;
    const sfizz_arg_t* args;

    int32_t byteCount;
    while ((byteCount = sfizz_extract_message(src, srcSize, buffer, sizeof(buffer), &path, &sig, &args)) > 0) {
        unsigned indices[8];

        ///
        auto copyArgToBitSpan = [](const sfizz_arg_t& arg, BitSpan bits) {
            size_t size = std::min<size_t>(bits.byte_size(), arg.b->size);
            memcpy(bits.data(), arg.b->data, size);
        };

        // Counts are 32 or 64-bit integers, depending on the version of the library
        auto isCount = [](const char* sig) { return !strcmp(sig, "i") || !strcmp(sig, "h"); };
        auto toCount = [](const char* sig, const sfizz_arg_t& arg) {
            return static_cast<uint32_t>(sig[0] == 'h' ? arg.h : arg.i);
        };

        //
        if (matchOSC("/num_regions", path, indices) && isCount(sig))
            desc.numRegions = toCount(sig, args[0]);
        else if (matchOSC("/num_groups", path, indices) && isCount(sig))
            desc.numGroups = toCount(sig, args[0]);
        else if (matchOSC("/num_masters", path, indices) && isCount(sig))
            desc.numMasters = toCount(sig, args[0]);
        else if (matchOSC("/num_curves", path, indices) && isCount(sig))
            desc.numCurves = toCount(sig, args[0]);
        else if (matchOSC("/num_samples", path, indices) && isCount(sig))
            desc.numSamples = toCount(sig, args[0]);
        else if (matchOSC("/root_path", path, indices) && !strcmp(sig, "s"))
            desc.rootPath = args[0].s;
        else if (matchOSC("/image", path, indices) && !strcmp(sig, "s"))
            desc.image = args[0].s;
        else if (matchOSC("/image_controls", path, indices) && !strcmp(sig, "s"))
            desc.image_controls = args[0].s;
        else if (matchOSC("/key/slots", path, indices) && !strcmp(sig, "b"))
            copyArgToBitSpan(args[0], desc.keyUsed.span());
        else if (matchOSC("/sw/last/slots", path, indices) && !strcmp(sig, "b"))
            copyArgToBitSpan(args[0], desc.keyswitchUsed.span());
        else if (matchOSC("/cc/slots", path, indices) && !strcmp(sig, "b"))
            copyArgToBitSpan(args[0], desc.ccUsed.span());
        else if (matchOSC("/sustain_or_sostenuto/slots", path, indices) && !strcmp(sig, "b"))
            copyArgToBitSpan(args[0], desc.sustainOrSostenuto.span());
        else if (matchOSC("/key_span", path, indices) && !strcmp(sig, "iiiii")) {
            KeySpan span;
            span.low = args[0].i;
            span.high = args[1].i;
            span.root = args[2].i;
            span.keyswitchLow = args[3].i;
            span.keyswitchHigh = args[4].i;
            desc.keySpans.push_back(span);
        } else if (matchOSC("/played_keys", path, indices) && !strcmp(sig, "iiii")) {
            KeySpan span;
            span.low = args[0].i;
            span.high = args[1].i;
            span.keyswitchLow = args[2].i;
            span.keyswitchHigh = args[3].i;
            desc.playedKeys.push_back(span);
        } else if (matchOSC("/key_layers", path, indices) && !strcmp(sig, "iiiii")) {
            KeyLayers layers;
            layers.keyswitch = args[0].i;
            layers.low = args[1].i;
            layers.high = args[2].i;
            layers.velocityLayers = args[3].i;
            layers.roundRobins = args[4].i;
            desc.keyLayers.push_back(layers);
        } else if (matchOSC("/key&/label", path, indices) && !strcmp(sig, "s"))
            desc.keyLabel[indices[0]] = args[0].s;
        else if (matchOSC("/sw/last/&/label", path, indices) && !strcmp(sig, "s"))
            desc.keyswitchLabel[indices[0]] = args[0].s;
        else if (matchOSC("/cc&/label", path, indices) && !strcmp(sig, "s"))
            desc.ccLabel[indices[0]] = args[0].s;
        else if (matchOSC("/cc&/default", path, indices) && !strcmp(sig, "f"))
            desc.ccDefault[indices[0]] = args[0].f;
        else if (matchOSC("/cc&/value", path, indices) && !strcmp(sig, "f"))
            desc.ccValue[indices[0]] = args[0].f;
        else if (matchOSC("/problem", path, indices) && !strcmp(sig, "s"))
            desc.problems.push_back(args[0].s);
        else if (matchOSC("/num_problems", path, indices) && isCount(sig))
            desc.numProblems = toCount(sig, args[0]);
        else if (matchOSC("/unsupported_opcode", path, indices) && !strcmp(sig, "s"))
            desc.unsupportedOpcodes.push_back(args[0].s);

        src += byteCount;
        srcSize -= byteCount;
    }

    return desc;
}

bool isInstrumentControl(const InstrumentDescription& desc, int cc)
{
    const auto index = static_cast<size_t>(cc);
    // Every instrument uses the volume and the pan. Those with another label
    // than the default are likely to have another role.
    const std::string& label = desc.ccLabel[index];
    if ((cc == 7 && (label.empty() || label == "Volume")) || (cc == 10 && (label.empty() || label == "Pan")))
        return false;
    return desc.ccUsed.test(index);
}

std::ostream& operator<<(std::ostream& os, const InstrumentDescription& desc)
{
    os << "instrument:\n";

    os << "  regions: " << desc.numRegions << "\n";
    os << "  groups: " << desc.numGroups << "\n";
    os << "  masters: " << desc.numMasters << "\n";
    os << "  curves: " << desc.numCurves << "\n";
    os << "  samples: " << desc.numSamples << "\n";

    os << "  root_path: " << desc.rootPath << "\n";
    os << "  image: " << desc.image << "\n";
    os << "  image_controls: " << desc.image_controls << "\n";

    os << "  keys:\n";
    for (unsigned i = 0; i < 128; ++i) {
        if (desc.keyUsed.test(i)) {
            os << "  - number: " << i << "\n";
            if (!desc.keyLabel[i].empty())
                os << "    label: " << desc.keyLabel[i].c_str() << "\n";
        }
    }

    os << "  keyswitches:\n";
    for (unsigned i = 0; i < 128; ++i) {
        if (desc.keyswitchUsed.test(i)) {
            os << "  - number: " << i << "\n";
            if (!desc.keyswitchLabel[i].empty())
                os << "    label: " << desc.keyswitchLabel[i].c_str() << "\n";
        }
    }

    os << "  key_spans:\n";
    for (const KeySpan& span : desc.keySpans) {
        os << "  - range: " << span.low << " " << span.high << "\n";
        if (span.root >= 0)
            os << "    root: " << span.root << "\n";
        if (span.keyswitchLow >= 0)
            os << "    keyswitches: " << span.keyswitchLow << " " << span.keyswitchHigh << "\n";
    }

    os << "  played_keys:\n";
    for (const KeySpan& span : desc.playedKeys) {
        os << "  - range: " << span.low << " " << span.high << "\n";
        if (span.keyswitchLow >= 0)
            os << "    keyswitches: " << span.keyswitchLow << " " << span.keyswitchHigh << "\n";
    }

    os << "  key_layers:\n";
    for (const KeyLayers& layers : desc.keyLayers) {
        os << "  - range: " << layers.low << " " << layers.high << "\n";
        if (layers.keyswitch >= 0)
            os << "    keyswitch: " << layers.keyswitch << "\n";
        os << "    velocity_layers: " << layers.velocityLayers << "\n";
        os << "    round_robins: " << layers.roundRobins << "\n";
    }

    os << "  cc:\n";
    for (unsigned i = 0; i < sfz::config::numCCs; ++i) {
        if (desc.ccUsed.test(i)) {
            os << "  - number: " << i << "\n";
            os << "    default: " << desc.ccDefault[i] << "\n";
            if (!desc.ccLabel[i].empty())
                os << "    label: " << desc.ccLabel[i].c_str() << "\n";
        }
    }

    os << "  problems: " << desc.numProblems << "\n";
    for (const std::string& problem : desc.problems)
        os << "  - " << problem << "\n";

    os << "  unsupported_opcodes:\n";
    for (const std::string& opcode : desc.unsupportedOpcodes)
        os << "  - " << opcode << "\n";

    return os;
}
