// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Robustness tests of sfizz through a minimal in-process LV2 host:
// - minimal host features and unconnected control ports
// - non-finite and out-of-range control values, with a real WAV sample
// - a real-time paced audio thread running concurrently with a worker thread and a host
//   thread that saves, restores (state:threadSafeRestore) and exports note names
// - parallel instantiation and destruction of many instances

#include "Lv2TestHost.h"

#include <limits>

using namespace lv2test;

namespace {

// 16-bit stereo 440 Hz WAV.
std::string wav_440(int sample_rate = 48000, int frames = 24000)
{
    std::string out;
    auto u16 = [&](uint16_t v) { out.append(reinterpret_cast<const char*>(&v), 2); };
    auto u32 = [&](uint32_t v) { out.append(reinterpret_cast<const char*>(&v), 4); };
    const uint32_t data_bytes = static_cast<uint32_t>(frames) * 4;
    out += "RIFF";
    u32(36 + data_bytes);
    out += "WAVEfmt ";
    u32(16);
    u16(1); // PCM
    u16(2); // channels
    u32(static_cast<uint32_t>(sample_rate));
    u32(static_cast<uint32_t>(sample_rate) * 4);
    u16(4); // block align
    u16(16); // bits
    out += "data";
    u32(data_bytes);
    for (int i = 0; i < frames; ++i) {
        const auto s = static_cast<int16_t>(std::sin(2.0 * M_PI * 440.0 * i / sample_rate) * 16000.0);
        u16(static_cast<uint16_t>(s));
        u16(static_cast<uint16_t>(s));
    }
    return out;
}

bool bounded(const Instance& host, uint32_t frames)
{
    return host.peak(frames) < 100.0;
}

int test_minimal_host(const Library& lib, const TempDir&)
{
    InstanceConfig config;
    config.minimal_features = true;
    config.connect_controls = false;
    Instance host(config);
    CHECK(host.init(lib));

    host.note_on(0, 60);
    host.run(256);
    CHECK(bounded(host, 256));
    CHECK(host.rms(256) > 0.01);
    return 0;
}

int test_control_fuzzing(const Library& lib, const TempDir& dir)
{
    dir.write("tone440.wav", wav_440());
    const std::string sfz = dir.write("wav.sfz",
        "<region> sample=tone440.wav pitch_keycenter=69 ampeg_attack=0.002 ampeg_release=0.05\n");

    InstanceConfig config;
    config.threaded_worker = true;
    Instance host(config);
    CHECK(host.init(lib));

    host.set_sfz(sfz);
    host.run_and_settle(128);

    const float nasty[] = {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        -1e9f,
        1e9f,
        0.0f,
    };

    double peak_rms = 0.0;
    for (float v : nasty) {
        for (float& c : host.controls)
            c = v;
        host.note_on(0, 69, 110);
        host.run(256);
        CHECK(bounded(host, 256));
        peak_rms = std::max(peak_rms, host.rms(256));
    }
    CHECK(peak_rms > 0.05);
    return 0;
}

int test_concurrent_host_threads(const Library& lib, const TempDir& dir)
{
    const std::string sfz_synth = dir.write("synth.sfz",
        "<control> label_cc74=Cutoff set_cc74=64\n"
        "<global> fil_type=lpf_2p cutoff=500 cutoff_oncc74=4000 ampeg_attack=0.005 ampeg_release=0.08\n"
        "<region> sample=*saw lokey=24 hikey=96\n");
    const std::string sfz_bad = dir.write("malformed.sfz",
        "<region> sample=does_not_exist_12345.wav unknown_opcode_xyz=999\n");
    const std::string scl = dir.write("just.scl",
        "Just intonation\n12\n16/15\n9/8\n6/5\n5/4\n4/3\n45/32\n3/2\n8/5\n5/3\n9/5\n15/8\n2/1\n");
    const std::string kbm = dir.write("a432.kbm", "! A4 = 432 Hz\n12\n0\n127\n60\n69\n432.0\n12\n"
                                                  "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");
    const std::vector<std::string> sfz_cycle = { sfz_synth, dir.file("nonexistent.sfz"), sfz_bad, "" };

    InstanceConfig config;
    config.threaded_worker = true;
    Instance host(config);
    CHECK(host.init(lib));

    host.set_sfz(sfz_synth);
    host.run_and_settle(128);
    StateStore synth_state;
    CHECK(synth_state.save(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);

    // Host thread: save, restore and midnam export, concurrently with run() and the worker.
    std::atomic<bool> stop { false };
    std::atomic<bool> failed { false };
    std::atomic<int> host_iterations { 0 };
    std::thread host_thread([&] {
        StateStore state;
        if (state.save(host.state_iface, host.handle()) != LV2_STATE_SUCCESS)
            failed = true;
        for (int i = 0; !stop; ++i) {
            if (i % 3 == 0) {
                if (state.save(host.state_iface, host.handle()) != LV2_STATE_SUCCESS)
                    failed = true;
            } else if (i % 3 == 1) {
                if (state.restore(host.state_iface, host.handle()) != LV2_STATE_SUCCESS)
                    failed = true;
            } else {
                char* xml = host.midnam_iface->midnam(host.handle());
                if (!xml)
                    failed = true;
                host.midnam_iface->free(xml);
            }
            host_iterations++;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    });

    // Audio thread: real-time paced blocks with MIDI, control sweeps, transport and file changes.
    std::mt19937 rng(42);
    const uint32_t block_sizes[] = { 0, 1, 7, 32, 64, 128, 256, 512, 1024, 2048 };
    const int num_blocks = 600;
    const int min_host_iterations = 11;
    int audible_blocks = 0;
    auto next_deadline = std::chrono::steady_clock::now();

    // Longer if the machine is so slow that the host thread did little
    for (int b = 0; b < num_blocks || host_iterations < min_host_iterations; ++b) {
        const uint32_t frames = (b % 2 == 0) ? 128 : block_sizes[rng() % std::size(block_sizes)];

        host.control(PORT_VOLUME) = -12.0f + static_cast<float>(b % 18);
        host.control(PORT_POLYPHONY) = static_cast<float>(1 + (b / 100) % 4); // 16..128 voices, resets voices
        host.control(PORT_SUSTAIN_CANCELS_RELEASE) = (b % 7 == 0) ? 1.0f : 0.0f;
        host.control(PORT_SAMPLE_QUALITY) = static_cast<float>(b % 11);
        host.control(PORT_OSCILLATOR_QUALITY) = static_cast<float>(b % 4);
        host.control(PORT_TUNING_FREQUENCY) = 432.0f + static_cast<float>(b % 16);
        host.control(PORT_SCALA_ROOT_KEY) = static_cast<float>(48 + (b % 24));
        host.control(PORT_STRETCHED_TUNING) = static_cast<float>(b % 10) * 0.1f;

        // Sustained chord so that most blocks should be audible, plus random MIDI.
        if (b % 50 == 0)
            for (uint8_t key : { 48, 55, 60, 64 })
                host.note_on(0, key, 90);
        std::vector<uint32_t> times(1 + rng() % 5);
        for (auto& t : times)
            t = frames > 0 ? rng() % frames : 0;
        std::sort(times.begin(), times.end());
        for (uint32_t t : times) {
            switch (rng() % 6) {
            case 0:
                host.note_on(t, 36 + rng() % 48, 40 + rng() % 80);
                break;
            case 1:
                host.note_off(t, 36 + rng() % 48);
                break;
            case 2:
                host.midi(t, 0xB0, (rng() % 2) ? 74 : 64, rng() % 128);
                break;
            case 3:
                host.midi(t, 0xE0, rng() % 128, rng() % 128);
                break;
            case 4:
                host.midi(t, 0xD0, rng() % 128);
                break;
            default:
                host.midi(t, 0xA0, 60, rng() % 128);
                break;
            }
        }

        if (b % 40 == 0)
            host.time_position(110.0f + static_cast<float>(b % 40), b / 40, 1.5f, 1.0f);
        if (b % 100 == 50)
            host.set_sfz(sfz_cycle[(b / 100) % sfz_cycle.size()]);
        if (b % 100 == 99)
            host.set_sfz(sfz_synth);
        if (b % 150 == 0)
            host.set_scala((b % 300 == 0) ? scl : "");
        if (b % 120 == 60)
            host.set_kbm((b % 240 == 60) ? kbm : "");
        host.control(PORT_LEGACY_LEVELS) = (b % 400 >= 200) ? 1.0f : 0.0f; // reloads the SFZ
        if (b % 50 == 0)
            host.patch_get();

        host.run(frames);
        if (frames > 0) {
            CHECK(bounded(host, frames));
            audible_blocks += (host.rms(frames) > 1e-6);
        }

        next_deadline += std::chrono::microseconds(static_cast<int64_t>(frames) * 1000000 / 48000);
        std::this_thread::sleep_until(next_deadline);
    }

    stop = true;
    host_thread.join();
    host.worker.wait_idle();

    CHECK(!failed);
    // The files and some of the controls need the worker
    CHECK(host.worker.jobs_executed() > num_blocks / 50);
    // Not checked: a restore cuts the sound until its files are loaded, so there is almost
    // none when a load takes longer than the time between two restores.
    std::cout << "  audible blocks: " << audible_blocks << "/" << num_blocks
              << ", worker jobs: " << host.worker.jobs_executed()
              << ", host iterations: " << host_iterations << "\n";

    // But once everything is loaded, a restore must bring the sound back
    CHECK(synth_state.restore(host.state_iface, host.handle()) == LV2_STATE_SUCCESS);
    host.run_and_settle(128);
    host.note_on(0, 60);
    host.run(1024);
    CHECK(bounded(host, 1024));
    CHECK(host.rms(1024) > 1e-3);
    return 0;
}

int test_parallel_lifecycle(const Library& lib, const TempDir&)
{
    std::atomic<bool> failed { false };
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < 5; ++i) {
                InstanceConfig config;
                config.threaded_worker = true;
                Instance host(config);
                if (!host.init(lib)) {
                    failed = true;
                    return;
                }
                host.note_on(0, static_cast<uint8_t>(55 + t * 4));
                for (int b = 0; b < 8; ++b) {
                    host.run(128);
                    if (!bounded(host, 128))
                        failed = true;
                }
            }
        });
    }
    for (auto& th : threads)
        th.join();
    CHECK(!failed);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "Usage: lv2_stress_test <plugin binary>\n";
        return 1;
    }

    Library lib(argv[1]);
    CHECK(lib.descriptor() != nullptr);
    TempDir dir("sfizz-stress-test");

    struct Test {
        const char* name;
        int (*fn)(const Library&, const TempDir&);
    };
    const Test tests[] = {
        { "minimal host features, unconnected controls", &test_minimal_host },
        { "non-finite and out-of-range controls with a WAV sample", &test_control_fuzzing },
        { "concurrent audio, worker and host threads", &test_concurrent_host_threads },
        { "parallel instance lifecycle", &test_parallel_lifecycle },
    };

    int failures = 0;
    for (const auto& t : tests) {
        const int r = t.fn(lib, dir);
        std::cout << (r == 0 ? "[PASS] " : "[FAIL] ") << t.name << "\n";
        failures += (r != 0);
    }
    return failures == 0 ? 0 : 1;
}
