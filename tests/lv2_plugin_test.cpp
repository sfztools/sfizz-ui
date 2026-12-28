// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Functional tests of sfizz through a minimal in-process LV2 host.

#include "Lv2TestHost.h"

#include <sys/stat.h>

#include <fstream>

using namespace lv2test;

namespace {

int test_descriptor(const Library& lib, const TempDir&)
{
    CHECK(lib.descriptor() != nullptr);
    CHECK(std::strcmp(lib.descriptor()->URI, SFIZZ2_URI) == 0);
    for (const char* uri : { SFIZZ2_URI, SFIZZ2_MULTI_URI, SFIZZ1_URI, SFIZZ1_MULTI_URI })
        CHECK(lib.find(uri) != nullptr);
    CHECK(lib.descriptor_fn()(4) == nullptr);
    return 0;
}

int test_default_instrument(const Library& lib, const TempDir&)
{
    Instance host;
    CHECK(host.init(lib));
    CHECK(host.state_iface && host.options_iface && host.midnam_iface);

    // The default sine instrument sounds on note on.
    host.note_on(0, 60);
    double peak_rms = 0.0;
    for (int b = 0; b < 10; ++b) {
        host.run(128);
        peak_rms = std::max(peak_rms, host.rms(128));
    }
    CHECK(peak_rms > 0.05);
    CHECK(host.midnam_updates > 0); // activate() announces the note names

    // Note off + All Sound Off silences it.
    host.note_off(0, 60);
    host.midi(1, 0xB0, 120, 0);
    for (int b = 0; b < 5; ++b)
        host.run(128);
    CHECK(host.rms(128) < 1e-4);

    // patch:Get with no property reports all files, empty for the defaults. Also checks run(0).
    host.patch_get();
    host.run(0);
    CHECK(host.reported_paths().size() == 3);
    CHECK(host.reported(SFIZZ2__sfzFile, ""));
    CHECK(host.reported(SFIZZ2__scalaFile, ""));
    CHECK(host.reported(SFIZZ2__kbmFile, ""));
    return 0;
}

int test_load_sfz(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("saw.sfz",
        "<control> label_key64=TestSawNote\n"
        "<region> key=64 sample=*saw ampeg_attack=0.001 ampeg_release=0.01\n");

    Instance host;
    CHECK(host.init(lib));
    const int midnam_before = host.midnam_updates;

    host.set_sfz(sfz);
    host.run(128); // schedules the load, which the synchronous worker runs right after
    host.run(128); // reports the loaded file
    CHECK(host.reported(SFIZZ2__sfzFile, sfz));
    CHECK(host.count_output_objects(LV2_STATE__StateChanged) == 1);
    CHECK(host.midnam_updates > midnam_before);

    char* xml = host.midnam_iface->midnam(host.handle());
    CHECK(xml != nullptr);
    CHECK(std::strstr(xml, "TestSawNote") != nullptr);
    host.midnam_iface->free(xml);

    // Only key 64 is mapped.
    host.note_on(0, 60);
    host.run(128);
    CHECK(host.rms(128) == 0.0);
    host.note_on(0, 64);
    host.run(128);
    CHECK(host.rms(128) > 0.05);

    // patch:Get for a single property reports only that one.
    host.patch_get(host.urid(SFIZZ2__sfzFile));
    host.run(128);
    CHECK(host.reported_paths().size() == 1);
    CHECK(host.reported(SFIZZ2__sfzFile, sfz));
    return 0;
}

int test_midnam(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("names.sfz",
        "<control> label_key24=Low label_key64=Bell & \"Whistle\" label_cc20=Cutoff label_cc300=Extended\n"
        "<global> sw_lokey=24 sw_hikey=25 sw_default=24\n"
        "<region> sw_last=24 sw_label=Sustain key=64 sample=*saw cutoff=500 cutoff_cc20=100 pan_cc21=10 pan_cc300=10\n"
        "<region> key=24 sample=*saw\n");
    Instance host;
    CHECK(host.init(lib));
    host.set_sfz(sfz);
    host.run(128);
    host.run(128);

    const auto take = [&](char* text) {
        const std::string result = text ? text : "";
        host.midnam_iface->free(text);
        return result;
    };
    const std::string model = take(host.midnam_iface->model(host.handle()));
    const std::string xml = take(host.midnam_iface->midnam(host.handle()));
    CHECK(!model.empty());
    const auto has = [&](const std::string& part) { return xml.find(part) != std::string::npos; };
    CHECK(has("<!DOCTYPE MIDINameDocument PUBLIC"));
    CHECK(has("<Model>" + model + "</Model>"));
    CHECK(has("<AvailableChannel Channel=\"16\" Available=\"true\" />"));
    CHECK(has("<Control Type=\"7bit\" Number=\"20\" Name=\"Cutoff\" />"));
    CHECK(has("<Control Type=\"7bit\" Number=\"21\" Name=\"Unnamed CC 21\" />"));
    CHECK(!has("Extended")); // MIDI has no such controller
    CHECK(has("<Note Number=\"24\" Name=\"Sustain\" />"));
    CHECK(!has("Low")); // a key has a single name, and this one is a key switch
    CHECK(has("<Note Number=\"64\" Name=\"Bell &amp; &quot;Whistle&quot;\" />"));

    // The host is told to ask again after an activation, and only then.
    const int updates = host.midnam_updates;
    host.run(128);
    CHECK(host.midnam_updates == updates);
    host.reactivate();
    host.run(128);
    CHECK(host.midnam_updates == updates + 1);
    return 0;
}

int test_long_block_event_timing(const Library& lib, const TempDir&)
{
    // run() longer than the block size is rendered in chunks; events must land at their frame.
    Instance host;
    CHECK(host.init(lib));

    host.note_on(300, 60);
    host.run(512);
    CHECK(host.rms(0, 300) == 0.0);
    CHECK(host.rms(300, 512) > 0.0);
    CHECK(host.rms(512) >= 0.0); // all samples finite
    return 0;
}

int test_options(const Library& lib, const TempDir&)
{
    Instance host;
    CHECK(host.init(lib));

    int32_t new_block = 256;
    LV2_Options_Option set_opts[2] = {
        { LV2_OPTIONS_INSTANCE, 0, host.urid(LV2_BUF_SIZE__maxBlockLength), sizeof(int32_t),
            host.urid(LV2_ATOM__Int), &new_block },
        { LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr },
    };
    CHECK(host.options_iface->set(host.handle(), set_opts) == LV2_OPTIONS_SUCCESS);
    set_opts[0].size = 2;
    CHECK(host.options_iface->set(host.handle(), set_opts) == LV2_OPTIONS_ERR_BAD_VALUE);

    // Rendering follows the new block size, with events still landing at their frame.
    host.note_on(200, 60);
    host.run(256);
    CHECK(host.rms(0, 200) == 0.0);
    CHECK(host.rms(200, 256) > 0.0);
    return 0;
}

int test_state_roundtrip(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("state.sfz", "<region> key=64 sample=*saw\n");

    StateStore store;
    {
        Instance host;
        CHECK(host.init(lib));

        // Defaults are not saved.
        StateStore empty;
        CHECK(empty.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        CHECK(empty.size() == 0);

        host.set_sfz(sfz);
        host.run(128);
        CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        CHECK(store.abstract_calls == 1);
        CHECK(store.free_calls == 1);

        std::string saved;
        CHECK(store.get_path(host.urid(SFIZZ2__sfzFile), &saved));
        CHECK(saved == sfz);
    }

    // Restore into a fresh instance. Both hosts map URIs in the same order, so keys match.
    Instance host;
    CHECK(host.init(lib));
    CHECK(store.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    CHECK(store.absolute_calls == 1);
    CHECK(store.free_calls == 2);
    host.run(128); // which has the files loaded

    host.note_on(0, 64);
    host.run(128);
    CHECK(host.rms(128) > 0.05);
    CHECK(host.reported(SFIZZ2__sfzFile, sfz));
    return 0;
}

int test_block_size_limits(const Library& lib, const TempDir&)
{
    // Blocks larger than what sfizz supports, and a host that gives no block size at all.
    for (const int32_t max_block : { 16384, 0 }) {
        InstanceConfig config;
        config.max_block = max_block;
        config.nominal_block = 0;
        config.audio_capacity = 16384;
        Instance host(config);
        CHECK(host.init(lib));

        host.note_on(10000, 60);
        host.run(16384);
        CHECK(host.rms(0, 10000) == 0.0);
        CHECK(host.rms(10000, 16384) > 0.05);
    }
    return 0;
}

int test_small_worker_ring(const Library& lib, const TempDir& dir)
{
    // jalv's worker ring buffer holds 4096 bytes.
    const std::string sfz = dir.write("ring.sfz", "<region> key=64 sample=*saw\n");
    InstanceConfig config;
    config.worker_ring_size = 4096;
    Instance host(config);
    CHECK(host.init(lib));

    host.set_sfz(sfz);
    host.run(128);
    host.run(128);
    CHECK(host.worker.jobs_rejected() == 0);
    CHECK(host.reported(SFIZZ2__sfzFile, sfz));
    host.note_on(0, 64);
    host.run(128);
    CHECK(host.rms(128) > 0.05);
    return 0;
}

int test_failed_load_keeps_requested_path(const Library& lib, const TempDir& dir)
{
    const std::string good = dir.write("good.sfz", "<region> sample=*saw\n");
    const std::string missing_sfz = dir.file("missing.sfz");
    const std::string missing_scl = dir.file("missing.scl");

    Instance host;
    CHECK(host.init(lib));
    host.set_sfz(good);
    host.run(128);

    // The missing file is reported and saved: the instrument is empty, but the session
    // keeps referring to the file the user chose.
    host.set_sfz(missing_sfz);
    host.set_scala(missing_scl);
    host.run(128);
    host.run(128);
    CHECK(host.reported(SFIZZ2__sfzFile, missing_sfz));
    CHECK(host.reported(SFIZZ2__scalaFile, missing_scl));

    host.note_on(0, 60);
    host.run(128);
    CHECK(host.rms(128) == 0.0);

    StateStore store;
    CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    std::string saved;
    CHECK(store.get_path(host.urid(SFIZZ2__sfzFile), &saved) && saved == missing_sfz);
    CHECK(store.get_path(host.urid(SFIZZ2__scalaFile), &saved) && saved == missing_scl);

    // Loading a valid file again works.
    host.set_sfz(good);
    host.run(128);
    host.note_on(0, 60);
    host.run(128);
    CHECK(host.rms(128) > 0.05);
    return 0;
}

int test_restore_in_worker(const Library& lib, const TempDir& dir)
{
    // The synth reads this file until the test writes it
    const std::string part = dir.write("slow-part.sfz", "");
    const std::string sfz = dir.write("slow.sfz", "<region> sample=*sine\n#include \"slow-part.sfz\"\n");

    for (const bool offline : { false, true }) {
        std::filesystem::remove(part);
        CHECK(mkfifo(part.c_str(), 0600) == 0);

        InstanceConfig config;
        config.threaded_worker = true;
        Instance host(config);
        CHECK(host.init(lib));
        StateStore session;
        session.set_path(host.urid(SFIZZ2__sfzFile), host.urid(LV2_ATOM__Path), sfz);
        const float cc = 0.25f;
        session.set(host.urid(SFIZZ2_URI "#cc020"), host.urid(LV2_ATOM__Float), &cc, sizeof(cc));
        CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);

        // The host can already save it again
        StateStore resaved;
        CHECK(resaved.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        std::string saved;
        CHECK(resaved.get_path(host.urid(SFIZZ2__sfzFile), &saved) && saved == sfz);
        CHECK(resaved.get(host.urid(SFIZZ2_URI "#cc020")) != nullptr);

        const auto finish = [&part] { std::ofstream(part) << "\n"; };
        if (offline) {
            // An export waits for the instrument, and has its first note
            host.control(PORT_FREEWHEELING) = 1.0f;
            std::thread writer(finish);
            host.note_on(0, 60);
            host.run(128);
            writer.join();
        } else {
            host.note_on(0, 60);
            host.run(128);
            CHECK(host.worker.wait_busy());
            host.run(128);
            CHECK(host.rms(128) == 0.0);
            CHECK(host.worker.busy());
            finish();
            CHECK(host.worker.wait_idle());
            host.note_on(0, 60);
            host.run(128);
        }
        CHECK(host.rms(128) > 0.05);
    }
    return 0;
}

int test_restore_then_export(const Library& lib, const TempDir& dir)
{
    // The export begins after the plugin asked for the session, but before the worker
    // loads it: it has its first note all the same
    Instance host;
    CHECK(host.init(lib));
    StateStore session;
    session.set_path(host.urid(SFIZZ2__sfzFile), host.urid(LV2_ATOM__Path), dir.write("export.sfz", "<region> sample=*sine\n"));
    CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    host.worker.held = true;
    host.run(128);

    host.control(PORT_FREEWHEELING) = 1.0f;
    host.note_on(0, 60);
    host.run(128);
    CHECK(host.rms(128) > 0.05);

    // It is not loaded again, which would stop the note
    host.worker.held = false;
    host.run(128);
    host.run(128);
    CHECK(host.rms(128) > 0.05);
    return 0;
}

int test_restore_missing_file(const Library& lib, const TempDir& dir)
{
    // A session whose instrument is not available on this machine is restored, then saved
    // again: the file and the controllers must remain in the session.
    const std::string missing = dir.file("unmounted/sfizz test missing instrument.sfz");

    Instance host;
    CHECK(host.init(lib));
    StateStore session;
    session.set_path(host.urid(SFIZZ2__sfzFile), host.urid(LV2_ATOM__Path), missing);
    const float cc = 0.25f;
    session.set(host.urid(SFIZZ2_URI "#cc020"), host.urid(LV2_ATOM__Float), &cc, sizeof(cc));
    CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);

    host.run(128); // which has the files loaded
    host.run(128);
    CHECK(host.reported(SFIZZ2__sfzFile, missing));

    StateStore resaved;
    CHECK(resaved.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    std::string saved;
    CHECK(resaved.get_path(host.urid(SFIZZ2__sfzFile), &saved) && saved == missing);
    CHECK(resaved.get(host.urid(SFIZZ2_URI "#cc020")) != nullptr);
    return 0;
}

#if defined(SFIZZ2_LOCATE_FILES)
/// Sets an environment variable until the end of the scope
class ScopedVariable {
public:
    ScopedVariable(const char* name, const std::string& value)
        : name_(name)
    {
        if (const char* previous = std::getenv(name)) {
            wasSet_ = true;
            previous_ = previous;
        }
        setenv(name, value.c_str(), 1);
    }
    ~ScopedVariable()
    {
        if (wasSet_)
            setenv(name_, previous_.c_str(), 1);
        else
            unsetenv(name_);
    }
    ScopedVariable(const ScopedVariable&) = delete;
    ScopedVariable& operator=(const ScopedVariable&) = delete;

private:
    const char* name_;
    bool wasSet_ = false;
    std::string previous_;
};

int test_restore_moved_file(const Library& lib, const TempDir& dir)
{
    // Two instruments with the same name have moved to the SFZ folders
    const std::string name = "sfizz test sustain.sfz";
    for (const char* folder : { "library/Violins", "library/Cellos", "session" })
        std::filesystem::create_directories(dir.file(folder));
    const std::string violins = dir.write("library/Violins/" + name, "<region> key=64 sample=*saw\n");
    const std::string cellos = dir.write("library/Cellos/" + name, "<region> key=64 sample=*saw\n");
    const ScopedVariable folders("SFZ_PATH", dir.file("library"));

    // Hosts save links to the files in the folder of the session, with other names
    // if there are several with the same one. They are now broken.
    std::filesystem::create_symlink(dir.file("old/Violins/" + name), dir.file("session/sfizz test sustain.sfz"));
    std::filesystem::create_symlink("../old/Cellos/" + name, dir.file("session/sfizz test sustain-2.sfz"));

    const struct {
        std::string saved, found;
    } files[] = {
        { dir.file("old/Violins/" + name), violins },
        { dir.file("old/Cellos/" + name), cellos },
        { dir.file("session/sfizz test sustain.sfz"), violins },
        { dir.file("session/sfizz test sustain-2.sfz"), cellos },
    };
    for (const auto& file : files) {
        Instance host;
        CHECK(host.init(lib));
        StateStore session;
        session.set_path(host.urid(SFIZZ2__sfzFile), host.urid(LV2_ATOM__Path), file.saved);
        CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        host.run(128); // which has the files loaded

        host.note_on(0, 64);
        host.run(128);
        CHECK(host.rms(128) > 0.05);
        CHECK(host.reported(SFIZZ2__sfzFile, file.found));

        StateStore resaved;
        CHECK(resaved.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        std::string saved;
        CHECK(resaved.get_path(host.urid(SFIZZ2__sfzFile), &saved) && saved == file.found);
    }
    return 0;
}
#endif

int test_small_output_buffer(const Library& lib, const TempDir& dir)
{
    // Notifications that do not fit in the output buffer must be left out entirely,
    // leaving a valid sequence.
    const std::string sfz = dir.write(std::string(200, 'x') + ".sfz", "<region> sample=*saw\n");

    Instance host;
    CHECK(host.init(lib));
    host.set_sfz(sfz);
    host.run(128);

    for (uint32_t capacity = sizeof(LV2_Atom_Sequence); capacity <= 512; capacity += 8) {
        host.patch_get();
        host.run(16, capacity);

        const LV2_Atom_Sequence* seq = host.output();
        CHECK(sizeof(LV2_Atom) + seq->atom.size <= capacity);
        int sets = 0;
        int paths = 0;
        LV2_ATOM_SEQUENCE_FOREACH(seq, ev)
        {
            const auto* obj = reinterpret_cast<const LV2_Atom_Object*>(&ev->body);
            CHECK(ev->body.type == host.urid(LV2_ATOM__Object));
            if (obj->body.otype == host.urid(LV2_STATE__StateChanged))
                continue;
            CHECK(obj->body.otype == host.urid(LV2_PATCH__Set));
            ++sets;
            const LV2_Atom* value = nullptr;
            lv2_atom_object_get(obj, host.urid(LV2_PATCH__value), &value, 0);
            CHECK(value != nullptr);
            paths += value->type == host.urid(LV2_ATOM__Path);
        }
        // Every patch:Set in the output is complete.
        CHECK(static_cast<int>(host.reported_paths().size()) == paths);
        if (capacity == 512)
            CHECK(sets > 0);
    }
    return 0;
}

int test_load_while_playing(const Library& lib, const TempDir& dir)
{
    // A large instrument keeps the worker loading for a while. On key 60, it only
    // sounds once CC 20 is at least 64.
    std::string heavy = "<region> key=60 sample=*sine locc20=64\n";
    for (int i = 0; i < 40000; ++i)
        heavy += "<region> key=" + std::to_string(i % 12) + " lovel=" + std::to_string(1 + i % 127) + " hivel=" + std::to_string(1 + i % 127) + " sample=*saw\n";
    const std::string heavy_sfz = dir.write("heavy.sfz", heavy);

    InstanceConfig config;
    config.threaded_worker = true;
    Instance host(config);
    CHECK(host.init(lib));

    host.note_on(0, 72);
    host.run(128);
    CHECK(host.rms(128) > 0.0);

    host.set_sfz(heavy_sfz);
    host.run(128);
    CHECK(host.worker.wait_busy());
    std::this_thread::sleep_for(std::chrono::milliseconds(30));

    // The host thread reads the note names and saves the state without waiting for the load.
    char* xml = host.midnam_iface->midnam(host.handle());
    CHECK(xml != nullptr);
    host.midnam_iface->free(xml);
    StateStore state;
    CHECK(state.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    CHECK(host.worker.busy());

    // The previous instrument plays meanwhile, and gets the events.
    host.midi(0, 0xB0, 20, 127);
    host.patch_get(host.urid(SFIZZ2__sfzFile));
    host.run(128);
    CHECK(host.worker.busy()); // otherwise the load was too fast for this test
    CHECK(host.rms(128) > 0.01);
    CHECK(host.reported(SFIZZ2__sfzFile, heavy_sfz));
    while (host.worker.busy()) {
        host.run(128);
        CHECK(host.rms(128) > 0.01);
    }
    CHECK(host.worker.wait_idle());
    host.worker.deliver_responses();

    // Its note plays on after the switch, until it is released. The new instrument
    // starts with its own controllers.
    host.run(128);
    CHECK(host.rms(128) > 0.01);
    host.midi(0, 0x80, 72, 0);
    for (int b = 0; b < 400; ++b)
        host.run(128);
    CHECK(host.rms(128) < 1e-4);
    host.note_on(0, 60);
    host.run(128);
    CHECK(host.rms(128) < 1e-4);
    host.midi(0, 0xB0, 20, 127);
    host.note_on(1, 60);
    host.run(128);
    CHECK(host.rms(128) > 0.01);

    // Loads work, however many instruments have notes
    for (int i = 0; i < 10; ++i) {
        const std::string path = dir.write("held" + std::to_string(i) + ".sfz", "<region> sample=*sine\n");
        host.set_sfz(path);
        host.run(128);
        CHECK(host.worker.wait_idle());
        host.worker.deliver_responses();
        host.note_on(0, 60 + i);
        host.run(128);
        CHECK(host.output_atom(SFIZZ2__FilesFailed) == nullptr);
        CHECK(host.rms(128) > 0.01);
        CHECK(!host.log.contains({ "Failed to load" }));
    }
    return 0;
}

int test_reload_modified_file(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("reload.sfz", "<region> key=64 sample=*saw\n");

    InstanceConfig config;
    config.max_block = 1024;
    Instance host(config);
    CHECK(host.init(lib));
    host.set_sfz(sfz);
    host.run(1024);
    host.run(1024);
    CHECK(host.reported(SFIZZ2__sfzFile, sfz));

    // An unmodified file is not reloaded.
    const int midnam_before = host.midnam_updates;
    for (int b = 0; b < 100; ++b)
        host.run(1024);
    CHECK(host.midnam_updates == midnam_before);
    host.note_on(0, 60);
    host.run(1024);
    CHECK(host.rms(1024) == 0.0);

    // Edit the file. Its modification time is moved forward explicitly, since the file
    // system may only store it with a coarse resolution.
    const auto mtime = std::filesystem::last_write_time(sfz);
    dir.write("reload.sfz", "<region> key=60 sample=*saw\n");
    std::filesystem::last_write_time(sfz, mtime + std::chrono::seconds(10));

    // It is reloaded within about a second of audio, without marking the state as changed.
    int state_changes = 0;
    for (int b = 0; b < 50; ++b) {
        host.run(1024);
        state_changes += host.count_output_objects(LV2_STATE__StateChanged);
    }
    CHECK(state_changes == 0);
    CHECK(host.midnam_updates > midnam_before);
    host.note_on(0, 60);
    host.run(1024);
    CHECK(host.rms(1024) > 0.05);
    return 0;
}

// --- Tuning: KBM files ---

// Maps note 69 to 432 Hz, with 12 keys per octave.
std::string write_kbm(const TempDir& dir, const std::string& name, double frequency)
{
    return dir.write(name,
        "! Test keyboard mapping\n12\n0\n127\n60\n69\n" + std::to_string(frequency) + "\n12\n0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");
}

bool near(double value, double expected, double tolerance = 0.5)
{
    if (std::fabs(value - expected) <= tolerance)
        return true;
    std::cerr << "  measured " << value << ", expected " << expected << "\n";
    return false;
}

// Loads a file and waits until the plugin reports it.
void load(Instance& host, const char* property_uri, const std::string& path)
{
    host.patch_set_path(host.urid(property_uri), path);
    host.run_and_settle(128);
    host.run(128);
}

int test_kbm(const Library& lib, const TempDir& dir)
{
    const std::string kbm = write_kbm(dir, "a432.kbm", 432.0);

    Instance host;
    CHECK(host.init(lib));
    CHECK(near(host.measure_frequency(69, 128), 440.0));

    load(host, SFIZZ2__kbmFile, kbm);
    CHECK(host.reported(SFIZZ2__kbmFile, kbm));
    CHECK(near(host.measure_frequency(69, 128), 432.0));
    CHECK(near(host.measure_frequency(81, 128), 864.0, 1.0));

    StateStore store;
    CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    std::string saved;
    CHECK(store.get_path(host.urid(SFIZZ2__kbmFile), &saved) && saved == kbm);

    // Restored into a fresh instance.
    {
        Instance restored;
        CHECK(restored.init(lib));
        CHECK(store.restore(restored.state_iface, restored.handle()) == LV2_STATE_SUCCESS);
        restored.run(128); // which has the files loaded
        restored.run(128);
        CHECK(restored.reported(SFIZZ2__kbmFile, kbm));
        CHECK(near(restored.measure_frequency(69, 128), 432.0));
    }

    // Clearing the KBM file goes back to the tuning ports.
    load(host, SFIZZ2__kbmFile, "");
    CHECK(host.reported(SFIZZ2__kbmFile, ""));
    CHECK(near(host.measure_frequency(69, 128), 440.0));
    host.patch_get(host.urid(SFIZZ2__kbmFile));
    host.run(128);
    CHECK(host.reported(SFIZZ2__kbmFile, ""));
    StateStore cleared;
    CHECK(cleared.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    CHECK(!cleared.get_path(host.urid(SFIZZ2__kbmFile), &saved));
    return 0;
}

int test_kbm_failed_load(const Library& lib, const TempDir& dir)
{
    const std::string kbm = write_kbm(dir, "failed-a432.kbm", 432.0);
    const std::string missing = dir.file("missing.kbm");
    const std::string invalid = dir.write("invalid.kbm", "not a keyboard mapping\n");

    Instance host;
    CHECK(host.init(lib));
    load(host, SFIZZ2__kbmFile, kbm);
    CHECK(near(host.measure_frequency(69, 128), 432.0));

    const std::pair<std::string, const char*> failures[] = {
        { missing, "[sfizz] Cannot open KBM file" },
        { invalid, "[sfizz] Tuning: Invalid line 1" },
    };
    for (const auto& [bad, reason] : failures) {
        host.log.clear();
        load(host, SFIZZ2__kbmFile, bad);

        // The requested path is kept, and the mapping goes back to the tuning ports.
        CHECK(host.reported(SFIZZ2__kbmFile, bad));
        StateStore store;
        CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        std::string saved;
        CHECK(store.get_path(host.urid(SFIZZ2__kbmFile), &saved) && saved == bad);
        CHECK(near(host.measure_frequency(69, 128), 440.0));

        // The reason given by sfizz reaches the host log.
        CHECK(host.log.contains({ reason }));
        CHECK(host.log.contains({ "[sfizz] Failed to load KBM", bad.c_str() }));
    }
    return 0;
}

int test_kbm_overrides_tuning_ports(const Library& lib, const TempDir& dir)
{
    const std::string kbm = write_kbm(dir, "ports-a432.kbm", 432.0);

    Instance host;
    CHECK(host.init(lib));
    load(host, SFIZZ2__kbmFile, kbm);

    // While the KBM file is loaded, the tuning frequency and root key ports do not apply,
    // and the file stays loaded and saved.
    host.control(PORT_TUNING_FREQUENCY) = 450.0f;
    host.run_and_settle(128);
    CHECK(near(host.measure_frequency(69, 128), 432.0));
    host.control(PORT_SCALA_ROOT_KEY) = 62.0f;
    host.run_and_settle(128);
    CHECK(near(host.measure_frequency(69, 128), 432.0));
    StateStore store;
    CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    std::string saved;
    CHECK(store.get_path(host.urid(SFIZZ2__kbmFile), &saved) && saved == kbm);

    // They apply again once it is cleared.
    load(host, SFIZZ2__kbmFile, "");
    CHECK(near(host.measure_frequency(69, 128), 450.0));
    host.control(PORT_TUNING_FREQUENCY) = 440.0f;
    host.run_and_settle(128);
    CHECK(near(host.measure_frequency(69, 128), 440.0));
    return 0;
}

int test_kbm_reload_modified_file(const Library& lib, const TempDir& dir)
{
    const std::string kbm = write_kbm(dir, "reload.kbm", 432.0);

    InstanceConfig config;
    config.max_block = 1024;
    Instance host(config);
    CHECK(host.init(lib));
    load(host, SFIZZ2__kbmFile, kbm);
    CHECK(near(host.measure_frequency(69, 1024), 432.0));

    const auto mtime = std::filesystem::last_write_time(kbm);
    write_kbm(dir, "reload.kbm", 446.0);
    std::filesystem::last_write_time(kbm, mtime + std::chrono::seconds(10));
    for (int b = 0; b < 50; ++b)
        host.run(1024);
    CHECK(near(host.measure_frequency(69, 1024), 446.0));
    CHECK(host.log.contains({ "Reloading modified file", kbm.c_str() }));
    return 0;
}

int test_scala_and_kbm(const Library& lib, const TempDir& dir)
{
    // 150 cents per key: an octave every 8 keys, 1.5 octaves every 12 keys.
    std::string scale = "Wide steps\n12\n";
    for (int i = 1; i <= 12; ++i)
        scale += std::to_string(150 * i) + ".0\n";
    const std::string scl = dir.write("wide.scl", scale);
    const std::string kbm = write_kbm(dir, "scala-a432.kbm", 432.0);

    StateStore store;
    {
        Instance host;
        CHECK(host.init(lib));
        load(host, SFIZZ2__scalaFile, scl);
        load(host, SFIZZ2__kbmFile, kbm);

        // The KBM file sets the reference note, the Scala file the intervals.
        CHECK(near(host.measure_frequency(69, 128), 432.0));
        CHECK(near(host.measure_frequency(81, 128), 432.0 * std::pow(2.0, 1.5), 1.0));
        CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);

        // Clearing the Scala file keeps the KBM file.
        load(host, SFIZZ2__scalaFile, "");
        CHECK(near(host.measure_frequency(81, 128), 864.0, 1.0));
    }

    Instance host;
    CHECK(host.init(lib));
    CHECK(store.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    host.run(128); // which has the files loaded
    CHECK(near(host.measure_frequency(69, 128), 432.0));
    CHECK(near(host.measure_frequency(81, 128), 432.0 * std::pow(2.0, 1.5), 1.0));
    return 0;
}

// --- Legacy levels ---

// RMS of a held note, in the steady state.
double note_level(Instance& host, uint8_t key, uint8_t velocity = 127)
{
    host.note_on(0, key, velocity);
    for (int b = 0; b < 20; ++b)
        host.run(128);
    const double level = host.rms(128);
    host.note_off(0, key);
    host.midi(0, 0xB0, 120, 0);
    host.run(128);
    return level;
}

int test_legacy_levels(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("legacy.sfz", "<region> sample=*sine\n");

    Instance host;
    CHECK(host.init(lib));
    load(host, SFIZZ2__sfzFile, sfz);

    host.midi(0, 0xB0, 11, 0); // expression has no effect by default
    const double normal = note_level(host, 60);
    CHECK(normal > 0.05);

    // A centered mono region gets +3 dB, and CC 11 controls the amplitude, which needs
    // the instrument to be reloaded.
    host.control(PORT_LEGACY_LEVELS) = 1.0f;
    host.run_and_settle(128);
    host.midi(0, 0xB0, 11, 127);
    const double legacy = note_level(host, 60);
    CHECK(near(legacy / normal, 1.4125, 0.01));
    host.midi(0, 0xB0, 11, 0);
    CHECK(note_level(host, 60) < 1e-4);
    CHECK(host.reported_paths().empty()); // the reload does not change the file

    // And back.
    host.control(PORT_LEGACY_LEVELS) = 0.0f;
    host.run_and_settle(128);
    CHECK(near(note_level(host, 60) / normal, 1.0, 0.01));
    return 0;
}

int test_velocity_curve(const Library& lib, const TempDir& dir)
{
    // The amplitude is the velocity
    const std::string sfz = dir.write("velocity.sfz", "<region> sample=*sine lovel=1 amp_velcurve_1=0.007874 amp_velcurve_127=1\n");

    Instance host;
    CHECK(host.init(lib));
    load(host, SFIZZ2__sfzFile, sfz);

    const double full = note_level(host, 60);
    CHECK(full > 0.05);
    CHECK(near(note_level(host, 60, 64) / full, 64.0 / 127.0, 0.01));
    host.velocity_curve = 1.0f;
    CHECK(near(note_level(host, 60, 64) / full, 1.0 / 127.0 + 126.0 / 127.0 * std::pow(0.5, 3.0), 0.01));
    CHECK(near(note_level(host, 60) / full, 1.0, 0.01));
    // The quietest notes still play the region, each louder than the previous
    CHECK(note_level(host, 60, 1) > 0.0);
    CHECK(note_level(host, 60, 10) > note_level(host, 60, 2));
    CHECK(note_level(host, 60, 25) > note_level(host, 60, 10));
    CHECK(near(note_level(host, 60, 255) / full, 1.0, 0.01)); // not valid
    host.velocity_curve = -1.0f;
    CHECK(near(note_level(host, 60, 64) / full, 1.0 / 127.0 + 126.0 / 127.0 * std::cbrt(0.5), 0.01));
    return 0;
}

int test_legacy_levels_restored_session(const Library& lib, const TempDir& dir)
{
    // A session saved with legacy levels: the host sets the port and restores the state,
    // in either order. The instrument must get the CC 11 connection in both cases.
    const std::string sfz = dir.write("legacy-session.sfz", "<region> sample=*sine\n");

    for (const bool restore_first : { true, false }) {
        Instance host;
        CHECK(host.init(lib));
        StateStore session;
        session.set_path(host.urid(SFIZZ2__sfzFile), host.urid(LV2_ATOM__Path), sfz);

        host.control(PORT_LEGACY_LEVELS) = 1.0f;
        if (restore_first)
            CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        host.run_and_settle(128);
        if (!restore_first)
            CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        host.run(128);

        host.midi(0, 0xB0, 11, 127);
        CHECK(note_level(host, 60) > 0.05);
        host.midi(0, 0xB0, 11, 0);
        CHECK(note_level(host, 60) < 1e-4);
    }
    return 0;
}

int test_legacy_levels_keep_session(const Library& lib, const TempDir& dir)
{
    // The port loads the instrument again after the session is restored: it must keep
    // the key switch, and the controllers even if the instrument is missing.
    const std::string sfz = dir.write("legacy-keys.sfz",
        "<global> sw_lokey=24 sw_hikey=25 sw_default=24 volume_oncc20=-6\n"
        "<region> sw_last=24 sample=*sine\n<region> sw_last=25 sample=*silence\n");
    const int32_t key = 25;
    const float cc = 0.25f;

    for (const bool missing : { false, true }) {
        const std::string path = missing ? dir.file("unmounted/legacy.sfz") : sfz;
        Instance host;
        CHECK(host.init(lib));
        StateStore session;
        session.set_path(host.urid(SFIZZ2__sfzFile), host.urid(LV2_ATOM__Path), path);
        session.set(host.urid(SFIZZ2__lastKeyswitch), host.urid(LV2_ATOM__Int), &key, sizeof(key));
        session.set(host.urid(SFIZZ2_URI "#cc020"), host.urid(LV2_ATOM__Float), &cc, sizeof(cc));
        CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        host.control(PORT_LEGACY_LEVELS) = 1.0f;
        host.run_and_settle(128);
        host.run(128);

        StateStore resaved;
        CHECK(resaved.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        const auto* saved_key = resaved.get(host.urid(SFIZZ2__lastKeyswitch));
        CHECK(saved_key && *reinterpret_cast<const int32_t*>(saved_key->data.data()) == key);
        CHECK(resaved.get(host.urid(SFIZZ2_URI "#cc020")) != nullptr);
        if (!missing)
            CHECK(note_level(host, 60) == 0.0);
    }
    return 0;
}

int test_freewheeling(const Library& lib, const TempDir& dir)
{
    // An export waits while the worker loads an instrument, instead of being silent.
    // On a machine which loads it too fast for this test, try a larger one.
    for (int num_regions = 40000; num_regions <= 640000; num_regions *= 2) {
        std::string heavy;
        for (int i = 0; i < num_regions; ++i)
            heavy += "<region> key=" + std::to_string(i % 128) + " lovel=" + std::to_string(1 + i % 127) + " hivel=" + std::to_string(1 + i % 127) + " sample=*saw\n";
        heavy += "<region> key=60 sample=*sine\n";
        const std::string sfz = dir.write("freewheeling.sfz", heavy);

        InstanceConfig config;
        config.threaded_worker = true;
        Instance host(config);
        CHECK(host.init(lib));
        host.control(PORT_FREEWHEELING) = 1.0f;
        host.set_sfz(sfz);
        host.run(128);
        CHECK(host.worker.wait_busy());
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        if (!host.worker.busy())
            continue;

        host.note_on(0, 60);
        host.run(128);
        CHECK(host.rms(128) > 0.01);
        CHECK(host.worker.wait_idle());
        return 0;
    }
    CHECK(!"The load was always too fast for this test");
    return 0;
}

int test_host_errors(const Library& lib, const TempDir& dir)
{
    Instance host;
    CHECK(host.init(lib));

    const int32_t size = 256;
    const float bad_size = 256.0f;
    const LV2_URID length = host.urid(LV2_BUF_SIZE__maxBlockLength);
    const auto set = [&](LV2_Options_Context context, LV2_URID key, LV2_URID type, const void* value) {
        const LV2_Options_Option options[] = {
            { context, 0, key, sizeof(size), type, value },
            { LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr },
        };
        return host.options_iface->set(host.handle(), options);
    };
    CHECK(set(LV2_OPTIONS_INSTANCE, length, host.urid(LV2_ATOM__Int), &size) == LV2_OPTIONS_SUCCESS);
    CHECK(set(LV2_OPTIONS_INSTANCE, length, host.urid(LV2_ATOM__Float), &bad_size) == LV2_OPTIONS_ERR_BAD_VALUE);
    CHECK(set(LV2_OPTIONS_INSTANCE, host.urid("urn:unknown"), host.urid(LV2_ATOM__Int), &size) == LV2_OPTIONS_ERR_BAD_KEY);
    CHECK(set(LV2_OPTIONS_PORT, length, host.urid(LV2_ATOM__Int), &size) == LV2_OPTIONS_ERR_BAD_SUBJECT);

    // The host must know if the session is not entirely saved
    load(host, SFIZZ2__sfzFile, dir.write("errors.sfz", "<region> sample=*sine volume_oncc20=-6 sw_last=24 sw_lokey=24 sw_hikey=25 sw_default=24\n"));
    host.patch_set_number(host.urid(SFIZZ2_URI "#cc020"), 0.5f);
    host.run(128);
    for (const char* key : { SFIZZ2__sfzFile, SFIZZ2__lastKeyswitch, SFIZZ2_URI "#cc020" }) {
        StateStore store;
        store.failing_key = host.urid(key);
        CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_ERR_NO_SPACE);
    }
    return 0;
}

int test_bypass(const Library& lib, const TempDir& dir)
{
    // Key 60 only sounds once CC 20 is at least 64.
    const std::string sfz = dir.write("bypass.sfz",
        "<region> key=60 sample=*sine locc20=64\n"
        "<region> key=64 sample=*sine\n");

    Instance host;
    CHECK(host.init(lib));
    host.set_sfz(sfz);
    host.run(128);
    host.note_on(0, 64);
    for (int b = 0; b < 10; ++b)
        host.run(128);
    CHECK(host.rms(128) > 0.05);
    CHECK(host.active_voices == 1.0f);

    // Bypassing fades out within 5 ms (240 frames), then cuts the sound.
    host.enabled = 0.0f;
    host.run(512);
    CHECK(host.rms(0, 64) > 0.05);
    CHECK(host.rms(240, 512) == 0.0);
    const auto peak = [&](uint32_t begin, uint32_t end) {
        float p = 0.0f;
        for (uint32_t i = begin; i < end; ++i)
            p = std::max(p, std::fabs(host.left[i]));
        return p;
    };
    CHECK(peak(0, 146) > 2.0f * peak(146, 240)); // one period of E4 at 48 kHz is 146 frames
    for (uint32_t i = 1; i < 512; ++i)
        CHECK(std::fabs(host.left[i] - host.left[i - 1]) < 0.1f); // no click
    host.run(128);
    CHECK(host.active_voices == 0.0f);

    // While bypassed, notes do not start, but other events are applied, over many blocks.
    host.note_on(0, 64);
    for (int b = 0; b < 50; ++b) {
        host.midi(b, 0xB0, 20, static_cast<uint8_t>(b % 64)); // below the threshold
        host.run(128);
        CHECK(host.rms(128) == 0.0);
    }
    host.midi(0, 0xB0, 20, 127);
    host.run(128);
    CHECK(host.active_voices == 0.0f);

    // Enabling again: the note held during the bypass is not playing, the controller is.
    host.enabled = 1.0f;
    host.run(128);
    CHECK(host.rms(128) == 0.0);
    host.note_on(0, 60);
    for (int b = 0; b < 5; ++b)
        host.run(128);
    CHECK(host.rms(128) > 0.05);
    CHECK(host.active_voices == 1.0f);
    return 0;
}

uint64_t hash_surface(const LV2_Inline_Display_Image_Surface* surface)
{
    uint64_t hash = 1469598103934665603ull;
    for (int y = 0; y < surface->height; ++y)
        for (int x = 0; x < surface->stride; ++x)
            hash = (hash ^ surface->data[y * surface->stride + x]) * 1099511628211ull;
    return hash;
}

int test_inline_display(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("display.sfz", "<region> sample=*saw\n");

    InstanceConfig config;
    config.inline_display = true;
    Instance host(config);
    CHECK(host.init(lib));
    CHECK(host.inline_display_iface != nullptr);

    // Too small to draw anything
    CHECK(host.inline_display_iface->render(host.handle(), 16, 16) == nullptr);

    const LV2_Inline_Display_Image_Surface* surface = host.inline_display_iface->render(host.handle(), 160, 100);
    CHECK(surface && surface->width == 160 && surface->height == 40 && surface->stride == 160 * 4);
    const uint64_t default_hash = hash_surface(surface);

    // Redraws are requested when the status changes, at most about 15 times per second.
    const auto run_for_one_second = [&] {
        for (int b = 0; b < 375; ++b)
            host.run(128);
    };
    run_for_one_second();
    host.draw_requests = 0;
    run_for_one_second();
    CHECK(host.draw_requests == 0); // nothing changed

    host.set_sfz(sfz);
    run_for_one_second();
    CHECK(host.draw_requests >= 1);
    const uint64_t loaded_hash = hash_surface(host.inline_display_iface->render(host.handle(), 160, 100));
    CHECK(loaded_hash != default_hash);

    host.draw_requests = 0;
    for (int b = 0; b < 375; ++b) {
        if (b % 4 == 0)
            host.note_on(0, static_cast<uint8_t>(40 + b / 4 % 40));
        host.run(128);
    }
    CHECK(host.draw_requests >= 2 && host.draw_requests <= 16);
    const uint64_t playing_hash = hash_surface(host.inline_display_iface->render(host.handle(), 160, 100));
    CHECK(playing_hash != loaded_hash);

    host.enabled = 0.0f;
    host.draw_requests = 0;
    run_for_one_second();
    CHECK(host.draw_requests >= 1);
    CHECK(hash_surface(host.inline_display_iface->render(host.handle(), 160, 100)) != playing_hash);

    // A failed load shows up.
    host.enabled = 1.0f;
    run_for_one_second();
    const uint64_t before_failure = hash_surface(host.inline_display_iface->render(host.handle(), 160, 100));
    host.set_sfz(dir.file("display.sfz.missing"));
    run_for_one_second();
    CHECK(hash_surface(host.inline_display_iface->render(host.handle(), 160, 100)) != before_failure);
    return 0;
}

int test_mod_hmi(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("hmi.sfz", "<region> sample=*saw\n");

    InstanceConfig config;
    config.hmi = true;
    Instance host(config);
    CHECK(host.init(lib));
    CHECK(host.hmi_iface != nullptr);
    host.set_sfz(sfz);
    host.run(128);

    // A failed load before anything is addressed is not shown later, out of context.
    host.set_sfz(dir.file("early.missing.sfz"));
    host.run(128);
    for (int b = 0; b < 100; ++b)
        host.run(128);
    CHECK(host.hmi.take().empty());

    int root_key_control = 1;
    int voices_control = 2;
    MOD_HMI_AddressingInfo info {};
    info.caps = MOD_HMI_AddressingCapability_Value;
    host.hmi_iface->addressed(host.handle(), PORT_SCALA_ROOT_KEY, &root_key_control, &info);
    info.caps = static_cast<MOD_HMI_AddressingCapabilities>(MOD_HMI_AddressingCapability_Value | MOD_HMI_AddressingCapability_Indicator);
    host.hmi_iface->addressed(host.handle(), PORT_ACTIVE_VOICES, &voices_control, &info);
    host.set_sfz(sfz);
    for (int b = 0; b < 100; ++b)
        host.run(128);

    // The root key is shown as a note name, the voices as a count and an indicator.
    auto calls = host.hmi.take();
    const auto has = [&](const char* function, void* addressing, const std::string& text) {
        for (const auto& c : calls)
            if (c.function == function && c.addressing == addressing && (text.empty() || c.text == text))
                return true;
        return false;
    };
    CHECK(has("value", &root_key_control, "C4"));
    CHECK(has("value", &voices_control, "0/64"));
    CHECK(!has("popup", nullptr, ""));

    host.control(PORT_SCALA_ROOT_KEY) = 69.0f;
    host.note_on(0, 60);
    host.note_on(0, 64);
    for (int b = 0; b < 100; ++b)
        host.run(128);
    calls = host.hmi.take();
    CHECK(has("value", &root_key_control, "A4"));
    CHECK(has("value", &voices_control, "2/64"));
    CHECK(has("indicator", &voices_control, ""));

    // Only changes are sent.
    for (int b = 0; b < 400; ++b)
        host.run(128);
    CHECK(host.hmi.take().empty());

    // Updates are limited to about 10 per second while voices change.
    for (int b = 0; b < 375; ++b) {
        host.note_on(0, static_cast<uint8_t>(30 + b % 60));
        host.run(128);
    }
    calls = host.hmi.take();
    int voice_values = 0;
    for (const auto& c : calls)
        voice_values += (c.function == "value" && c.addressing == &voices_control);
    CHECK(voice_values >= 2 && voice_values <= 11);
    CHECK(!has("led", nullptr, ""));

    // A failed load while something is addressed pops up once.
    host.set_scala(dir.file("missing.scl"));
    for (int b = 0; b < 100; ++b)
        host.run(128);
    calls = host.hmi.take();
    int popups = 0;
    for (const auto& c : calls)
        popups += (c.function == "popup" && c.text == "Scala file: Cannot load missing");
    CHECK(popups == 1);

    // Nothing is sent to a control once it is unaddressed.
    host.hmi_iface->unaddressed(host.handle(), PORT_SCALA_ROOT_KEY);
    host.hmi_iface->unaddressed(host.handle(), PORT_ACTIVE_VOICES);
    host.control(PORT_SCALA_ROOT_KEY) = 60.0f;
    host.set_scala(dir.file("missing2.scl"));
    for (int b = 0; b < 100; ++b)
        host.run(128);
    CHECK(host.hmi.take().empty());
    return 0;
}

int test_without_display_features(const Library& lib, const TempDir&)
{
    // A host without the Inline Display and HMI features may still call their interfaces.
    Instance host;
    CHECK(host.init(lib));
    int control = 1;
    MOD_HMI_AddressingInfo info {};
    info.caps = MOD_HMI_AddressingCapability_Value;
    host.hmi_iface->addressed(host.handle(), PORT_SCALA_ROOT_KEY, &control, &info);
    host.note_on(0, 60);
    for (int b = 0; b < 100; ++b)
        host.run(128);
    host.hmi_iface->unaddressed(host.handle(), PORT_SCALA_ROOT_KEY);
    CHECK(host.hmi.take().empty());
    CHECK(host.inline_display_iface->render(host.handle(), 160, 40) != nullptr);
    CHECK(host.active_voices == 1.0f);
    return 0;
}

int test_inline_worker(const Library& lib, const TempDir& dir)
{
    // Ardour and REAPER run the work from schedule_work() itself when they export, and
    // REAPER also does when its audio device is closed. run() must not hold the synth then.
    const std::string sfz = dir.write("inline.sfz", "<region> sample=*saw ampeg_release=0.01\n");
    std::string scale = "! inline.scl\n12-TET\n 12\n!\n";
    for (int step = 1; step <= 12; ++step)
        scale += " " + std::to_string(step * 100) + ".0\n";
    const std::string scl = dir.write("inline.scl", scale);

    InstanceConfig config;
    config.inline_worker = true;
    Instance host(config);
    CHECK(host.init(lib));

    // If run() deadlocks, the test can't recover: stop the whole program.
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    std::thread watchdog([&] {
        std::unique_lock<std::mutex> lock(mutex);
        if (!cv.wait_for(lock, std::chrono::seconds(10), [&] { return done; })) {
            std::cerr << "[FAIL] inline worker: run() deadlocked\n";
            std::_Exit(1);
        }
    });

    host.set_sfz(sfz);
    host.set_scala(scl);
    host.control(PORT_TUNING_FREQUENCY) = 432.0f;
    host.control(PORT_POLYPHONY) = 4.0f; // 128 voices
    host.run(128);
    // The loads ran in that cycle: it reports them already.
    const bool reported_sfz = host.reported(SFIZZ2__sfzFile, sfz);
    const bool reported_scl = host.reported(SFIZZ2__scalaFile, scl);
    const int jobs = host.worker.jobs_executed();

    host.note_on(0, 60);
    host.run(128);
    const double rms = host.rms(128);

    // A control change in a later cycle, as with automation during an export.
    host.control(PORT_POLYPHONY) = 3.0f;
    host.run(128);
    const int later_jobs = host.worker.jobs_executed();

    {
        std::lock_guard<std::mutex> lock(mutex);
        done = true;
    }
    cv.notify_all();
    watchdog.join();

    CHECK(reported_sfz);
    CHECK(reported_scl);
    CHECK(jobs >= 3); // two loads and the polyphony
    CHECK(rms > 0.05);
    CHECK(later_jobs > jobs);
    return 0;
}

// --- Outputs, controllers and messages ---

// Every control of the plugin of sfizz 2 at its default value, with the voices before the last.
const std::vector<float> kDefaultPorts { 0, 3, 0, 3, 2, 1, 440, 60, 0, 0, 0, 1, -1, 0 };
// Same for sfizz 1, in the order of its ports.
const std::vector<float> kDefaultPorts1 { 0, 64, 1, 8192, 0, 60, 440, 0, 2, 1, -1, -1, -1, -1, -1, -1, 10, 3, 0 };

double rms(const std::vector<float>& samples, uint32_t frames)
{
    double sum = 0.0;
    for (uint32_t i = 0; i < frames; ++i)
        sum += static_cast<double>(samples[i]) * samples[i];
    return std::sqrt(sum / frames);
}

int test_multiple_outputs(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("outputs.sfz",
        "<region> key=60 sample=*sine output=0\n"
        "<region> key=62 sample=*sine output=7\n");

    for (const bool sfizz1 : { false, true }) {
        InstanceConfig config;
        config.uri = sfizz1 ? SFIZZ1_MULTI_URI : SFIZZ2_MULTI_URI;
        config.channels = 16;
        config.ports = sfizz1 ? kDefaultPorts1 : kDefaultPorts;
        Instance host(config);
        CHECK(host.init(lib));
        load(host, sfizz1 ? SFIZZ1__sfzFile : SFIZZ2__sfzFile, sfz);

        host.note_on(0, 60);
        for (int b = 0; b < 5; ++b)
            host.run(128);
        CHECK(host.rms(128) > 0.05);
        for (const auto& channel : host.others)
            CHECK(rms(channel, 128) == 0.0);

        host.midi(0, 0xB0, 120, 0);
        host.note_on(1, 62);
        for (int b = 0; b < 5; ++b)
            host.run(128);
        CHECK(host.rms(128) < 1e-4);
        for (size_t c = 0; c < host.others.size(); ++c) {
            const double level = rms(host.others[c], 128);
            CHECK(c < 12 ? level < 1e-4 : level > 0.05);
        }
    }
    return 0;
}

int test_controllers(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("controllers.sfz",
        "<control> set_cc20=64\n<region> sample=*sine locc200=64 volume_oncc20=6\n");

    Instance host;
    CHECK(host.init(lib));
    const auto controller = [&](const char* uri) {
        const void* value = host.reported_value(uri, LV2_ATOM__Float);
        return value ? *static_cast<const float*>(value) : -1.0f;
    };

    // Once loaded, the controllers which the instrument uses are reported, if
    // they are properties: hosts complain about the others.
    load(host, SFIZZ2__sfzFile, sfz);
    CHECK(controller(SFIZZ2_URI "#cc020") == -1.0f);
    CHECK(!host.output_atom(SFIZZ2__ControllerValue));
    CHECK(controller(SFIZZ2_URI "#cc200") == 0.0f);
    CHECK(controller(SFIZZ2_URI "#cc021") == -1.0f);
    host.note_on(0, 60);
    host.run(128);
    CHECK(host.rms(128) == 0.0);

    // An extended controller is set as a property, at its frame. It is not echoed.
    host.patch_set_number(host.urid(SFIZZ2_URI "#cc200"), 1.0f);
    host.midi(0, 0xB0, 20, 127);
    host.note_on(1, 60);
    host.run(128);
    CHECK(host.rms(128) > 0.0);
    CHECK(controller(SFIZZ2_URI "#cc200") == -1.0f);
    host.patch_get(host.urid(SFIZZ2_URI "#cc200"));
    host.run(128);
    CHECK(controller(SFIZZ2_URI "#cc200") == 1.0f);

    // The state holds them, and the restored instance reports them.
    StateStore store;
    CHECK(store.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    Instance restored;
    CHECK(restored.init(lib));
    const StateStore::Item* saved = store.get(host.urid(SFIZZ2_URI "#cc020"));
    CHECK(saved && saved->type == host.urid(LV2_ATOM__Float));
    CHECK(near(*reinterpret_cast<const float*>(saved->data.data()), 1.0, 0.001));
    CHECK(store.restore(restored.state_iface, restored.handle()) == LV2_STATE_SUCCESS);
    restored.run(128);
    const void* value = restored.reported_value(SFIZZ2_URI "#cc200", LV2_ATOM__Float);
    CHECK(value && *static_cast<const float*>(value) == 1.0f);
    restored.note_on(0, 60);
    restored.run(128);
    CHECK(restored.rms(128) > 0.0);
    return 0;
}

int test_ui_messages_buffers(const Library& lib, const TempDir& dir)
{
    // The description comes with other events, in buffers of any size: all of them must be
    // entire, and where the host expects them.
    for (int length = 1; length <= 8; ++length) {
        std::string text = "<control>";
        for (int cc = 20; cc < 100; ++cc)
            text += " label_cc" + std::to_string(cc) + "=" + std::string(60, 'x');
        text += " label_key60=" + std::string(size_t(length), 'y') + "\n<region> sample=*sine";
        for (int cc = 20; cc < 100; ++cc)
            text += " amplitude_oncc" + std::to_string(cc) + "=10";
        const std::string sfz = dir.write("description.sfz", text + "\n");

        for (const uint32_t capacity : { 0u, 4096u, 1021u, 256u, 128u }) {
            Instance host;
            CHECK(host.init(lib));
            load(host, SFIZZ2__sfzFile, sfz);
            host.patch_set_number(host.urid(SFIZZ2__uiActive), 1.0f);

            uint32_t received = 0, total = 0;
            int with_others = 0;
            for (int b = 0; b < 400 && (total == 0 || received < total); ++b) {
                if (b % 2)
                    host.note_off(0, 60);
                else
                    host.note_on(0, 60);
                host.run(2048, capacity);

                const LV2_Atom_Sequence* seq = host.output();
                const auto* end = reinterpret_cast<const uint8_t*>(&seq->body) + seq->atom.size;
                CHECK(seq->atom.size % 8 == 0); // the last event has its padding
                int events = 0;
                bool part = false;
                LV2_ATOM_SEQUENCE_FOREACH(seq, ev)
                {
                    const auto* body = reinterpret_cast<const uint8_t*>(ev + 1);
                    CHECK(body + ev->body.size <= end);
                    ++events;
                    const uint32_t type = ev->body.type;
                    if (type == host.urid(SFIZZ2__DescriptionPart)) {
                        sfizz2::DescriptionPart header;
                        CHECK(ev->body.size > sizeof(header));
                        std::memcpy(&header, body, sizeof(header));
                        CHECK(header.offset == received);
                        received += ev->body.size - uint32_t(sizeof(header));
                        total = header.total;
                        part = true;
                    } else if (type == host.urid(SFIZZ2__AudioLevels)) {
                        CHECK(ev->body.size == sizeof(LV2_Atom_Vector_Body) + 4 * sizeof(float));
                    } else if (type == host.urid(SFIZZ2__KeysDown)) {
                        CHECK(ev->body.size == 2 * sizeof(uint64_t));
                    } else {
                        CHECK(type == host.urid(LV2_ATOM__Object));
                    }
                }
                with_others += part && events > 1;
            }
            CHECK(total > 4096 && received == total);
            CHECK(capacity != 0 || with_others > 0);
        }
    }

    // Nor are the levels cut
    for (uint32_t capacity = 16; capacity < 256; ++capacity) {
        Instance host;
        CHECK(host.init(lib));
        host.patch_set_number(host.urid(SFIZZ2__uiActive), 1.0f);
        for (int b = 0; b < 4; ++b) {
            host.note_on(0, uint8_t(60 + b));
            host.run(2048, capacity);
            const LV2_Atom_Sequence* seq = host.output();
            const auto* end = reinterpret_cast<const uint8_t*>(&seq->body) + seq->atom.size;
            LV2_ATOM_SEQUENCE_FOREACH(seq, ev)
                CHECK(reinterpret_cast<const uint8_t*>(ev + 1) + ev->body.size <= end);
        }
    }
    return 0;
}

int test_ui_messages(const Library& lib, const TempDir& dir)
{
    const std::string sfz = dir.write("ui.sfz", "<region> sample=*sine\n<region> sample=*saw key=1\n");
    Instance host;
    CHECK(host.init(lib));
    load(host, SFIZZ2__sfzFile, sfz);

    // "/num_regions" with no argument, in OSC format
    const char query[] = "/num_regions\0\0\0\0,\0\0"; // and the last zero
    CHECK(sizeof(query) == 20);

    // Without a UI, nothing is measured nor answered.
    host.atom(0, SFIZZ2__OSCBlob, query, sizeof(query));
    host.run(128);
    CHECK(!host.output_atom(SFIZZ2__OSCBlob));
    CHECK(!host.output_atom(SFIZZ2__AudioLevels));

    host.patch_set_number(host.urid(SFIZZ2__uiActive), 1.0f);
    host.run(128);
    const LV2_Atom* part = host.output_atom(SFIZZ2__DescriptionPart);
    CHECK(part && part->size > sizeof(sfizz2::DescriptionPart));
    sfizz2::DescriptionPart header;
    std::memcpy(&header, LV2_ATOM_BODY_CONST(part), sizeof(header));
    CHECK(header.offset == 0 && header.total == part->size - sizeof(header));

    host.note_on(0, 60);
    host.run(128);
    const LV2_Atom* keys = host.output_atom(SFIZZ2__KeysDown);
    uint64_t masks[2] {};
    CHECK(keys && keys->size == sizeof(masks));
    std::memcpy(masks, LV2_ATOM_BODY_CONST(keys), sizeof(masks));
    CHECK(masks[0] == uint64_t(1) << 60 && masks[1] == 0);
    CHECK(!host.output_atom(SFIZZ2__DescriptionPart)); // only when it changes

    // The UI knows when a file can't be loaded
    const auto failed_files = [&host](const std::string& scala) {
        host.patch_set_path(host.urid(SFIZZ2__scalaFile), scala);
        std::vector<uint32_t> masks;
        for (int b = 0; b < 5; ++b) {
            host.run_and_settle(128);
            const LV2_Atom* atom = host.output_atom(SFIZZ2__FilesFailed);
            if (atom && atom->size == sizeof(uint32_t))
                masks.push_back(*static_cast<const uint32_t*>(LV2_ATOM_BODY_CONST(atom)));
        }
        return masks;
    };
    CHECK(failed_files("/missing/file.scl") == std::vector<uint32_t> { 2 }); // only when it changes
    CHECK(failed_files("") == std::vector<uint32_t> { 0 });
    for (int b = 0; b < 20; ++b)
        host.run(128);
    host.atom(0, SFIZZ2__OSCBlob, query, sizeof(query));
    host.run(128);
    const LV2_Atom* reply = host.output_atom(SFIZZ2__OSCBlob);
    CHECK(reply && reply->size == 24); // path, ",i", and the number
    CHECK(!std::strcmp(static_cast<const char*>(LV2_ATOM_BODY_CONST(reply)), "/num_regions"));
    CHECK(static_cast<const uint8_t*>(LV2_ATOM_BODY_CONST(reply))[23] == 2);

    // These are sent about 30 times per second
    const LV2_Atom* levels = nullptr;
    for (int b = 0; b < 20 && !levels; ++b) {
        host.run(128);
        levels = host.output_atom(SFIZZ2__AudioLevels);
    }
    CHECK(levels && levels->size == sizeof(LV2_Atom_Vector_Body) + 4 * sizeof(float));
    const auto* values = reinterpret_cast<const float*>(static_cast<const LV2_Atom_Vector_Body*>(LV2_ATOM_BODY_CONST(levels)) + 1);
    CHECK(values[0] > 0.01f && values[1] > 0.01f); // RMS
    CHECK(values[2] > values[0] && values[2] < 1.0f && values[3] > values[1] && values[3] < 1.0f); // peaks

    // The UI gets the controllers which are not properties
    const std::string controllers = dir.write("ui_controllers.sfz", "<control> set_cc20=127\n<region> sample=*sine volume_oncc20=0\n");
    host.patch_set_path(host.urid(SFIZZ2__sfzFile), controllers);
    bool received = false;
    for (int b = 0; b < 5; ++b) {
        host.run_and_settle(128);
        LV2_ATOM_SEQUENCE_FOREACH(host.output(), event)
        {
            sfizz2::ControllerValue data;
            if (event->body.type != host.urid(SFIZZ2__ControllerValue) || event->body.size != sizeof(data))
                continue;
            std::memcpy(&data, event + 1, sizeof(data));
            received = received || (data.controller == 20 && data.value == 1.0f);
        }
    }
    CHECK(received);

    // It sends them the same way. Wrong ones are ignored.
    const auto runLong = [&] {
        for (int b = 0; b < 32; ++b)
            host.run(128);
    };
    const auto sendController = [&](int32_t cc, float value) {
        const sfizz2::ControllerValue data { cc, value };
        host.atom(0, SFIZZ2__ControllerValue, &data, sizeof(data));
    };
    const std::string silent = dir.write("ui_silent.sfz", "<region> sample=*sine volume=-144 volume_oncc21=144\n");
    host.midi(0, 0x80, 60, 0); // or its note plays on
    host.patch_set_path(host.urid(SFIZZ2__sfzFile), silent);
    for (int b = 0; b < 5; ++b)
        host.run_and_settle(128);
    host.note_on(0, 60);
    runLong();
    CHECK(host.rms(128) < 1e-4);
    sendController(-1, 1.0f);
    sendController(512, 1.0f);
    sendController(21, NAN);
    runLong();
    CHECK(host.rms(128) < 1e-4);
    sendController(21, 1.0f);
    runLong();
    CHECK(host.rms(128) > 0.05);

    host.patch_set_number(host.urid(SFIZZ2__uiActive), 0.0f);
    host.run(128);
    CHECK(!host.output_atom(SFIZZ2__AudioLevels));
    return 0;
}

// --- Compatibility with sfizz 1 ---

int test_sfizz1_ports(const Library& lib, const TempDir&)
{
    InstanceConfig config;
    config.uri = SFIZZ1_URI;
    config.ports = kDefaultPorts1;
    Instance host(config);
    CHECK(host.init(lib));
    CHECK(near(host.measure_frequency(69, 128), 440.0));
    host.ports[6] = 432.0f; // tuning frequency
    host.run_and_settle(128);
    CHECK(near(host.measure_frequency(69, 128), 432.0));

    host.ports[1] = 8.0f; // polyphony, in voices
    host.run_and_settle(128);
    for (uint8_t key = 40; key < 60; ++key)
        host.note_on(0, key);
    host.run(128);
    CHECK(host.ports[10] >= 1.0f && host.ports[10] <= 8.0f); // active voices
    CHECK(host.ports[14] == 1.0f); // regions
    return 0;
}

int test_sfizz1_levels(const Library& lib, const TempDir& dir)
{
    // Its sessions keep the levels they had, whereas new ones get those of the
    // other samplers.
    const std::string sfz = dir.write("levels.sfz", "<region> sample=*sine\n");
    double levels[2];
    for (const bool sfizz1 : { false, true }) {
        InstanceConfig config;
        if (sfizz1) {
            config.uri = SFIZZ1_URI;
            config.ports = kDefaultPorts1;
        }
        Instance host(config);
        CHECK(host.init(lib));
        load(host, sfizz1 ? SFIZZ1__sfzFile : SFIZZ2__sfzFile, sfz);
        host.midi(0, 0xB0, 11, 127);
        levels[sfizz1] = note_level(host, 60);
    }
    CHECK(near(levels[1] / levels[0], 1.4125, 0.01));
    return 0;
}

int test_sfizz1_state(const Library& lib, const TempDir& dir)
{
    // Its sessions refer to the default files, and hosts warn if they are missing.
#if !defined(SFIZZ2_TEST_MOD) // whose bundle only has sfizz 2
    for (const char* name : { "DefaultInstrument.sfz", "DefaultScale.scl" })
        CHECK(std::filesystem::exists(lib.bundle_path() + "../Resources/" + name));
#endif

    // The state of sfizz 1 can be restored by its successor too.
    const std::string sfz = dir.write("sfizz1.sfz", "<region> sample=*saw locc200=64\n");
    const float cc = 1.0f;
    for (const char* uri : { SFIZZ1_URI, SFIZZ2_URI }) {
        const bool sfizz1 = !std::strcmp(uri, SFIZZ1_URI);
        InstanceConfig config;
        config.uri = uri;
        if (sfizz1)
            config.ports = kDefaultPorts1;
        Instance host(config);
        CHECK(host.init(lib));
        StateStore session;
        const LV2_URID path = host.urid(LV2_ATOM__Path);
        session.set_path(host.urid(SFIZZ1__sfzFile), path, sfz);
        session.set_path(host.urid(SFIZZ1__scalaFile), path, sfizz1 ? "/old/sfizz.lv2/Contents/Resources/DefaultScale.scl" : "C:\\old\\sfizz.lv2\\Contents\\Resources\\DefaultScale.scl");
        session.set(host.urid(SFIZZ1_URI "#cc200"), host.urid(LV2_ATOM__Float), &cc, sizeof(cc));
        CHECK(session.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        host.run(128); // which has the files loaded
        host.note_on(0, 60);
        host.run(128);
        CHECK(host.rms(128) > 0.05);

        // Each saves with its own properties. The default files are not saved.
        StateStore saved;
        CHECK(saved.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
        std::string saved_path;
        CHECK(saved.get_path(host.urid(sfizz1 ? SFIZZ1__sfzFile : SFIZZ2__sfzFile), &saved_path) && saved_path == sfz);
        CHECK(saved.get(host.urid(sfizz1 ? SFIZZ1_URI "#cc200" : SFIZZ2_URI "#cc200")) != nullptr);
        CHECK(!saved.get(host.urid(SFIZZ1__scalaFile)));
        CHECK(!saved.get(host.urid(SFIZZ2__scalaFile)));
        CHECK(!saved.get(host.urid(sfizz1 ? SFIZZ2__sfzFile : SFIZZ1__sfzFile)));
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "Usage: lv2_plugin_test <plugin binary>\n";
        return 1;
    }

    Library lib(argv[1]);
    TempDir dir("sfizz-host-test");

    struct Test {
        const char* name;
        int (*fn)(const Library&, const TempDir&);
    };
    const Test tests[] = {
        { "descriptor", &test_descriptor },
        { "default instrument", &test_default_instrument },
        { "load sfz", &test_load_sfz },
        { "note and controller names", &test_midnam },
        { "long block event timing", &test_long_block_event_timing },
        { "options", &test_options },
        { "state roundtrip", &test_state_roundtrip },
        { "block size limits", &test_block_size_limits },
        { "small worker ring", &test_small_worker_ring },
        { "failed load keeps the requested path", &test_failed_load_keeps_requested_path },
#if defined(SFIZZ2_LOCATE_FILES)
        // Before any other missing file, since the list of the folders is kept for 10 seconds
        { "restore of a file which has moved", &test_restore_moved_file },
#endif
        { "restore in the worker", &test_restore_in_worker },
        { "restore then export", &test_restore_then_export },
        { "restore of a missing file", &test_restore_missing_file },
        { "small output buffer", &test_small_output_buffer },
        { "load while playing", &test_load_while_playing },
        { "reload of a modified file", &test_reload_modified_file },
        { "KBM file", &test_kbm },
        { "failed KBM load", &test_kbm_failed_load },
        { "KBM overrides the tuning ports", &test_kbm_overrides_tuning_ports },
        { "reload of a modified KBM file", &test_kbm_reload_modified_file },
        { "Scala and KBM files together", &test_scala_and_kbm },
        { "legacy levels", &test_legacy_levels },
        { "velocity curve", &test_velocity_curve },
        { "legacy levels in a restored session", &test_legacy_levels_restored_session },
        { "legacy levels keep the session", &test_legacy_levels_keep_session },
        { "freewheeling", &test_freewheeling },
        { "errors told to the host", &test_host_errors },
        { "bypass", &test_bypass },
        { "inline display", &test_inline_display },
        { "MOD HMI", &test_mod_hmi },
        { "without display features", &test_without_display_features },
        { "inline worker", &test_inline_worker },
        { "multiple outputs", &test_multiple_outputs },
        { "controllers", &test_controllers },
        { "messages of the UI", &test_ui_messages },
        { "messages of the UI in any buffer", &test_ui_messages_buffers },
        { "ports of sfizz 1", &test_sfizz1_ports },
        { "levels of sfizz 1", &test_sfizz1_levels },
        { "state of sfizz 1", &test_sfizz1_state },
    };

    int failures = 0;
    for (const auto& t : tests) {
        const int r = t.fn(lib, dir);
        std::cout << (r == 0 ? "[PASS] " : "[FAIL] ") << t.name << "\n";
        failures += (r != 0);
    }
    return failures == 0 ? 0 : 1;
}
