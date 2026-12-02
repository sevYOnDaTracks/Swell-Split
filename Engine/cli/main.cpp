// swell_split_cli - separates a WAV (any sample rate) into voice / reverb / noise with the
// same C++ engine the plugin uses.
//
//   swell_split_cli <input.wav> <output_dir> [--model <file.onnx>] [--threads N]
//
// Writes voice.wav, reverb.wav, noise.wav, reconstructed.wav (32-bit float, no
// normalisation) and prints the measured processing time.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <string>

#include "WavFile.h"
#include "swell/IsolatorEngine.h"

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    namespace fs = std::filesystem;
    if (argc < 3) {
        std::fprintf(stderr, "usage: swell_split_cli <input.wav> <output_dir> [--model <file.onnx>] [--threads N]\n");
        return 2;
    }
    try {
        const fs::path inputPath = argv[1], outDir = argv[2];
        swell::IsolatorEngineConfig config;
        config.modelPath = fs::path(argv[0]).parent_path() / "voice_isolator_offline.onnx";
        for (int i = 3; i + 1 < argc; i += 2) {
            const std::string key = fs::path(argv[i]).string();
            if (key == "--model") config.modelPath = argv[i + 1];
            else if (key == "--threads") config.threads = std::stoi(fs::path(argv[i + 1]).string());
            else { std::fprintf(stderr, "unknown option\n"); return 2; }
        }

        const swell::WavData in = swell::readWav(inputPath);
        const std::size_t frames = in.samples[0].size();
        const double seconds = static_cast<double>(frames) / in.sampleRate;

        const auto t0 = std::chrono::steady_clock::now();
        swell::IsolatorEngine engine(config);
        const auto t1 = std::chrono::steady_clock::now();
        std::printf("engine: %s, loaded in %.1f s\n", engine.name().c_str(), std::chrono::duration<double>(t1 - t0).count());

        std::vector<std::vector<float>> voice(in.channels), reverb(in.channels), noise(in.channels), sum(in.channels);
        double worst = 0.0;
        for (int c = 0; c < in.channels; ++c) {
            swell::Stems stems;
            engine.separate(in.samples[c].data(), frames, in.sampleRate, stems, [&](float p) {
                std::printf("\rchannel %d/%d: %3.0f %%", c + 1, in.channels, 100.0f * p);
                std::fflush(stdout);
                return true;
            });
            sum[c].resize(frames);
            for (std::size_t i = 0; i < frames; ++i) {
                sum[c][i] = stems.voice[i] + stems.reverb[i] + stems.noise[i];
                worst = std::max(worst, std::abs(static_cast<double>(sum[c][i]) - in.samples[c][i]));
            }
            voice[c] = std::move(stems.voice);
            reverb[c] = std::move(stems.reverb);
            noise[c] = std::move(stems.noise);
        }
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
        std::printf("\n%.1f s of audio (%d ch) in %.1f s = %.2fx realtime\n", seconds, in.channels, elapsed,
                    seconds * in.channels / elapsed);
        std::printf("reconstruction: max |sum - input| = %.3g (%.1f dBFS)\n", worst, 20.0 * std::log10(worst + 1e-30));

        fs::create_directories(outDir);
        swell::writeWav(outDir / "voice.wav", voice, in.sampleRate);
        swell::writeWav(outDir / "reverb.wav", reverb, in.sampleRate);
        swell::writeWav(outDir / "noise.wav", noise, in.sampleRate);
        swell::writeWav(outDir / "reconstructed.wav", sum, in.sampleRate);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "\nerror: %s\n", e.what());
        return 1;
    }
}
