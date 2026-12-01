#include "banix/graph/m1_mixer.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr double kTwoPi = 2.0 * 3.14159265358979323846;

struct WavHeaderFloat32 {
  char riff[4] = {'R', 'I', 'F', 'F'};
  std::uint32_t riffSize = 0;
  char wave[4] = {'W', 'A', 'V', 'E'};
  char fmt[4] = {'f', 'm', 't', ' '};
  std::uint32_t fmtSize = 16;
  std::uint16_t audioFormat = 3;
  std::uint16_t channels = 2;
  std::uint32_t sampleRate = 48000;
  std::uint32_t byteRate = 0;
  std::uint16_t blockAlign = 0;
  std::uint16_t bitsPerSample = 32;
  char data[4] = {'d', 'a', 't', 'a'};
  std::uint32_t dataSize = 0;
};

struct ToneGen {
  double rate = 48000.0;
  std::uint32_t channels = 2;
  double freqHz = 0.0;
  double amp = 0.0;
  double phase = 0.0;

  void generate(float* dst, std::size_t frames) {
    if (amp <= 0.0 || freqHz <= 0.0) {
      std::memset(dst, 0, frames * channels * sizeof(float));
      return;
    }
    const double dPhase = kTwoPi * freqHz / rate;
    for (std::size_t f = 0; f < frames; ++f) {
      const float v = static_cast<float>(amp * std::sin(phase));
      for (std::uint32_t ch = 0; ch < channels; ++ch) {
        dst[f * channels + ch] = v;
      }
      phase += dPhase;
      if (phase >= kTwoPi) phase -= kTwoPi;
    }
  }
};

}  // namespace

int main(int argc, char** argv) {
  double rateA = 44100.0;
  double skewAPpm = 200.0;
  double freqA = 1000.0;
  double ampA = 0.5;
  std::uint32_t chA = 1;

  double rateB = 48000.0;
  double skewBPpm = -200.0;
  double freqB = 0.0;
  double ampB = 0.0;
  std::uint32_t chB = 2;

  double outRate = 48000.0;
  std::uint32_t outCh = 2;
  double durationSec = 60.0;
  std::string outPath = "skew_sim.wav";

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto nextVal = [&](std::string& dst) -> bool {
      if (i + 1 >= argc) return false;
      dst = argv[++i];
      return true;
    };
    std::string v;
    if (arg == "--rate-a" && nextVal(v)) {
      rateA = std::stod(v);
    } else if (arg == "--skew-a-ppm" && nextVal(v)) {
      skewAPpm = std::stod(v);
    } else if (arg == "--freq-a" && nextVal(v)) {
      freqA = std::stod(v);
    } else if (arg == "--amp-a" && nextVal(v)) {
      ampA = std::stod(v);
    } else if (arg == "--ch-a" && nextVal(v)) {
      chA = static_cast<std::uint32_t>(std::stoul(v));
    } else if (arg == "--rate-b" && nextVal(v)) {
      rateB = std::stod(v);
    } else if (arg == "--skew-b-ppm" && nextVal(v)) {
      skewBPpm = std::stod(v);
    } else if (arg == "--freq-b" && nextVal(v)) {
      freqB = std::stod(v);
    } else if (arg == "--amp-b" && nextVal(v)) {
      ampB = std::stod(v);
    } else if (arg == "--ch-b" && nextVal(v)) {
      chB = static_cast<std::uint32_t>(std::stoul(v));
    } else if (arg == "--out-rate" && nextVal(v)) {
      outRate = std::stod(v);
    } else if (arg == "--duration-sec" && nextVal(v)) {
      durationSec = std::stod(v);
    } else if (arg == "--out" && nextVal(v)) {
      outPath = v;
    } else {
      std::cerr << "Unknown or incomplete argument: " << arg << "\n";
      return 2;
    }
  }

  constexpr std::size_t kOutBlock = 480;
  const std::size_t totalCallbacks =
      static_cast<std::size_t>(std::ceil(durationSec * outRate / static_cast<double>(kOutBlock)));

  banix::rt::SpscFrameRing ringA(chA, 8192);
  banix::rt::SpscFrameRing ringB(chB, 8192);

  const double targetA = 960.0;
  const double targetB = 960.0;

  ToneGen genA{rateA, chA, freqA, ampA, 0.0};
  ToneGen genB{rateB, chB, freqB, ampB, 0.0};

  std::vector<float> preA(static_cast<std::size_t>(targetA) * chA);
  std::vector<float> preB(static_cast<std::size_t>(targetB) * chB);
  genA.generate(preA.data(), static_cast<std::size_t>(targetA));
  genB.generate(preB.data(), static_cast<std::size_t>(targetB));
  ringA.write(preA.data(), static_cast<std::size_t>(targetA));
  ringB.write(preB.data(), static_cast<std::size_t>(targetB));

  banix::graph::MixerInputSpec specA{&ringA, rateA, chA, targetA, true};
  banix::graph::MixerInputSpec specB{&ringB, rateB, chB, targetB, true};
  banix::graph::M1Mixer mixer(specA, specB, outRate, outCh, kOutBlock);
  if (!mixer.valid()) {
    std::cerr << "Failed to initialize M1Mixer\n";
    return 1;
  }

  std::ofstream ofs(outPath, std::ios::binary | std::ios::trunc);
  if (!ofs) {
    std::cerr << "Failed to open output WAV: " << outPath << "\n";
    return 1;
  }
  WavHeaderFloat32 hdr{};
  hdr.channels = static_cast<std::uint16_t>(outCh);
  hdr.sampleRate = static_cast<std::uint32_t>(outRate);
  hdr.blockAlign = static_cast<std::uint16_t>(outCh * sizeof(float));
  hdr.byteRate = hdr.sampleRate * hdr.blockAlign;
  ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));

  std::vector<float> bufA(2048 * chA);
  std::vector<float> bufB(2048 * chB);
  std::vector<float> outBuf(kOutBlock * outCh);

  double fracA = 0.0;
  double fracB = 0.0;
  const double stepA =
      static_cast<double>(kOutBlock) * (rateA / outRate) * (1.0 + skewAPpm * 1e-6);
  const double stepB =
      static_cast<double>(kOutBlock) * (rateB / outRate) * (1.0 + skewBPpm * 1e-6);

  std::uint64_t bytesWritten = 0;

  for (std::size_t c = 0; c < totalCallbacks; ++c) {
    mixer.pull(outBuf.data(), kOutBlock);
    const std::size_t bytes = kOutBlock * outCh * sizeof(float);
    ofs.write(reinterpret_cast<const char*>(outBuf.data()), static_cast<std::streamsize>(bytes));
    bytesWritten += bytes;

    fracA += stepA;
    const auto prodA = static_cast<std::size_t>(std::floor(fracA));
    fracA -= static_cast<double>(prodA);
    if (prodA > 0) {
      genA.generate(bufA.data(), prodA);
      ringA.write(bufA.data(), prodA);
    }

    fracB += stepB;
    const auto prodB = static_cast<std::size_t>(std::floor(fracB));
    fracB -= static_cast<double>(prodB);
    if (prodB > 0) {
      genB.generate(bufB.data(), prodB);
      ringB.write(bufB.data(), prodB);
    }
  }

  hdr.dataSize = static_cast<std::uint32_t>(
      std::min<std::uint64_t>(bytesWritten, 0xFFFFFFFFu - sizeof(WavHeaderFloat32)));
  hdr.riffSize = hdr.dataSize + sizeof(WavHeaderFloat32) - 8;
  ofs.seekp(0, std::ios::beg);
  ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));

  const std::uint64_t totalXruns = ringA.underruns() + ringA.overruns() +
                                   mixer.resamplerUnderruns(0) + ringB.underruns() +
                                   ringB.overruns() + mixer.resamplerUnderruns(1);

  const bool checkDrift = (durationSec >= 60.0);
  const bool driftOkA = !checkDrift || (std::abs(mixer.driftPpm(0) - skewAPpm) <= 5.0);
  const bool driftOkB = !checkDrift || (std::abs(mixer.driftPpm(1) - skewBPpm) <= 5.0);

  std::cout << "clock-skew-sim summary: duration=" << durationSec << "s callbacks=" << totalCallbacks
            << " A(skew=" << skewAPpm << "ppm, measured=" << mixer.driftPpm(0)
            << "ppm, fill=" << ringA.sizeFrames() << ")"
            << " B(skew=" << skewBPpm << "ppm, measured=" << mixer.driftPpm(1)
            << "ppm, fill=" << ringB.sizeFrames() << ")"
            << " xruns=" << totalXruns << "\n";

  if (!driftOkA || !driftOkB) {
    std::cerr << "ERROR: drift controller did not converge within +/-5 ppm of simulated skew.\n";
    return 1;
  }

  return totalXruns == 0 ? 0 : 1;
}
