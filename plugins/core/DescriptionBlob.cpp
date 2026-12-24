// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "DescriptionBlob.h"
#include <absl/strings/str_cat.h>
#include <sfizz.hpp>
#include <sfizz/Config.h>
#include <sfizz/utility/bit_array/BitArray.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// `parseDescriptionBlob` only reads messages up to 1024 bytes
static constexpr size_t kMaxOpcodeSize = 200;

template <class... Args>
static void bufferedStrCat(std::string* buffer, const Args&... args)
{
    buffer->clear();
    absl::StrAppend(buffer, args...);
}

static void appendMessage(std::string& blob, std::vector<char>& buffer, const char* path, const char* sig, const sfizz_arg_t* args)
{
    const uint32_t size = sfizz_prepare_message(buffer.data(), static_cast<uint32_t>(buffer.size()), path, sig, args);
    if (size > buffer.size()) {
        buffer.resize(size);
        sfizz_prepare_message(buffer.data(), size, path, sig, args);
    }
    blob.append(buffer.data(), size);
}

static void appendText(std::string& blob, std::vector<char>& buffer, const char* path, const std::string& text)
{
    sfizz_arg_t arg;
    arg.s = text.c_str();
    appendMessage(blob, buffer, path, "s", &arg);
}

std::string getDescriptionBlob(sfizz_synth_t* handle, const sfizz2::LoadLog& loadLog)
{
    std::string blob;
    blob.reserve(128 * 1024);

    std::vector<char> msgbuf;
    msgbuf.resize(1024);

    std::string pathbuf;
    pathbuf.reserve(256);

    struct ClientData {
        sfz::Sfizz* synth = nullptr;
        sfz::Client* client = nullptr;
        std::string* blob = nullptr;
        std::vector<char>* msgbuf = nullptr;
        std::string* pathbuf = nullptr;
    };

    sfz::Sfizz synth(handle);
    ClientData cdata;
    sfz::ClientPtr client = synth.createClient(&cdata);
    cdata.synth = &synth;
    cdata.client = client.get();
    cdata.blob = &blob;
    cdata.msgbuf = &msgbuf;
    cdata.pathbuf = &pathbuf;

    synth.setReceiveCallback(*client, [](void* data, int, const char* path, const char* sig, const sfizz_arg_t* args) {
        ClientData& cdata = *reinterpret_cast<ClientData*>(data);

        appendMessage(*cdata.blob, *cdata.msgbuf, path, sig, args);

        ///
        if (!strcmp(path, "/key/slots") && !strcmp(sig, "b")) {
            ConstBitSpan bits(args[0].b->data, 8 * args[0].b->size);
            for (unsigned key = 0; key < 128 && key < bits.bit_size(); ++key) {
                if (bits.test(key)) {
                    bufferedStrCat(cdata.pathbuf, "/key", key, "/label");
                    cdata.synth->sendMessage(*cdata.client, 0, cdata.pathbuf->c_str(), "", nullptr);
                }
            }
        } else if (!strcmp(path, "/sw/last/slots") && !strcmp(sig, "b")) {
            ConstBitSpan bits(args[0].b->data, 8 * args[0].b->size);
            for (unsigned key = 0; key < 128 && key < bits.bit_size(); ++key) {
                if (bits.test(key)) {
                    bufferedStrCat(cdata.pathbuf, "/sw/last/", key, "/label");
                    cdata.synth->sendMessage(*cdata.client, 0, cdata.pathbuf->c_str(), "", nullptr);
                }
            }
        } else if (!strcmp(path, "/cc/slots") && !strcmp(sig, "b")) {
            ConstBitSpan bits(args[0].b->data, 8 * args[0].b->size);
            for (unsigned cc = 0; cc < sfz::config::numCCs && cc < bits.bit_size(); ++cc) {
                if (bits.test(cc)) {
                    bufferedStrCat(cdata.pathbuf, "/cc", cc, "/label");
                    cdata.synth->sendMessage(*cdata.client, 0, cdata.pathbuf->c_str(), "", nullptr);
                    bufferedStrCat(cdata.pathbuf, "/cc", cc, "/default");
                    cdata.synth->sendMessage(*cdata.client, 0, cdata.pathbuf->c_str(), "", nullptr);
                    bufferedStrCat(cdata.pathbuf, "/cc", cc, "/value");
                    cdata.synth->sendMessage(*cdata.client, 0, cdata.pathbuf->c_str(), "", nullptr);
                }
            }
        }
    });

    synth.sendMessage(*client, 0, "/num_regions", "", nullptr);
    synth.sendMessage(*client, 0, "/num_groups", "", nullptr);
    synth.sendMessage(*client, 0, "/num_masters", "", nullptr);
    synth.sendMessage(*client, 0, "/num_curves", "", nullptr);
    synth.sendMessage(*client, 0, "/num_samples", "", nullptr);
    synth.sendMessage(*client, 0, "/root_path", "", nullptr);
    synth.sendMessage(*client, 0, "/image", "", nullptr);
    synth.sendMessage(*client, 0, "/image_controls", "", nullptr);
    synth.sendMessage(*client, 0, "/key/slots", "", nullptr);
    synth.sendMessage(*client, 0, "/sw/last/slots", "", nullptr);
    synth.sendMessage(*client, 0, "/cc/slots", "", nullptr);
    synth.sendMessage(*client, 0, "/sustain_or_sostenuto/slots", "", nullptr);

    sfizz_arg_t numProblems;
    numProblems.i = static_cast<int32_t>(loadLog.count());
    appendMessage(blob, msgbuf, "/num_problems", "i", &numProblems);
    for (const sfizz2::LoadLog::Problem& problem : loadLog.problems())
        appendText(blob, msgbuf, "/problem", problem.text);
    for (const std::string& opcode : synth.getUnknownOpcodes())
        appendText(blob, msgbuf, "/unsupported_opcode", opcode.substr(0, kMaxOpcodeSize));

    blob.shrink_to_fit();
    return blob;
}
