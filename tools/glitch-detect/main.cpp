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

struct WavData {
  std::uint32_t sampleRate = 0;
  std::uint16_t channels = 0;
  std::vector<float> samples;  // interleaved float32
};

bool loadWav(const std::string& path, WavData& out) {
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs) {
    std::cerr << "Failed to open WAV: " << path << "\n";
    return false;
  }

  char riff[12]{};
  ifs.read(riff, 12);
  if (!ifs || std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) {
    std::cerr << "Invalid RIFF/WAVE header: " << path << "\n";
    return false;
  }

  std::uint16_t audioFormat = 0;
  std::uint16_t bitsPerSample = 0;
  bool gotFmt = false;
  bool gotData = false;
  std::vector<std::uint8_t> rawData;

  while (ifs && !(gotFmt && gotData)) {
    char chunkId[4]{};
    std::uint32_t chunkSize = 0;
    ifs.read(chunkId, 4);
    ifs.read(reinterpret_cast<char*>(&chunkSize), 4);
    if (!ifs) break;

    if (std::memcmp(chunkId, "fmt ", 4) == 0) {
      std::vector<std::uint8_t> fmtBuf(chunkSize);
      ifs.read(reinterpret_cast<char*>(fmtBuf.data()), chunkSize);
      if (chunkSize >= 16) {
        std::memcpy(&audioFormat, fmtBuf.data() + 0, 2);
        std::memcpy(&out.channels, fmtBuf.data() + 2, 2);
        std::memcpy(&out.sampleRate, fmtBuf.data() + 4, 4);
        std::memcpy(&bitsPerSample, fmtBuf.data() + 14, 2);
        if (audioFormat == 0xFFFE && chunkSize >= 40) {
          std::uint16_t subFmt = 0;
          std::memcpy(&subFmt, fmtBuf.data() + 24, 2);
          audioFormat = subFmt;
        }
        gotFmt = true;
      }
    } else if (std::memcmp(chunkId, "data", 4) == 0) {
      rawData.resize(chunkSize);
      ifs.read(reinterpret_cast<char*>(rawData.data()), chunkSize);
      gotData = true;
    } else {
      ifs.seekg(chunkSize, std::ios::cur);
    }
    if (chunkSize & 1u) {
      ifs.seekg(1, std::ios::cur);
    }
  }

  if (!gotFmt || !gotData || out.channels == 0 || out.sampleRate == 0) {
    std::cerr << "Missing fmt or data chunk in WAV: " << path << "\n";
    return false;
  }

  const std::size_t bytesPerSample = bitsPerSample / 8;
  if (bytesPerSample == 0) return false;
  const std::size_t totalSamples = rawData.size() / bytesPerSample;
  out.samples.resize(totalSamples);

  if (audioFormat == 3 && bitsPerSample == 32) {
    std::memcpy(out.samples.data(), rawData.data(), totalSamples * sizeof(float));
  } else if (audioFormat == 1 && bitsPerSample == 16) {
    for (std::size_t i = 0; i < totalSamples; ++i) {
      std::int16_t v = 0;
      std::memcpy(&v, rawData.data() + i * 2, 2);
      out.samples[i] = static_cast<float>(v) / 32768.0f;
    }
  } else if (audioFormat == 1 && bitsPerSample == 32) {
    for (std::size_t i = 0; i < totalSamples; ++i) {
      std::int32_t v = 0;
      std::memcpy(&v, rawData.data() + i * 4, 4);
      out.samples[i] = static_cast<float>(static_cast<double>(v) / 2147483648.0);
    }
  } else {
    std::cerr << "Unsupported WAV format tag=" << audioFormat << " bits=" << bitsPerSample << "\n";
    return false;
  }
  return true;
}

double estimateFreqZeroCrossings(const std::vector<float>& chSamples, double sampleRate,
                                 std::size_t start, std::size_t end) {
  std::size_t crossings = 0;
  std::size_t firstCross = 0;
  std::size_t lastCross = 0;
  for (std::size_t i = start + 1; i < end; ++i) {
    if (chSamples[i - 1] <= 0.0f && chSamples[i] > 0.0f) {
      if (crossings == 0) firstCross = i;
      lastCross = i;
      ++crossings;
    }
  }
  if (crossings < 2 || lastCross <= firstCross) return 0.0;
  const double periods = static_cast<double>(crossings - 1);
  return (periods * sampleRate) / static_cast<double>(lastCross - firstCross);
}

}  // namespace

int main(int argc, char** argv) {
  std::string inputPath;
  double freqHz = 0.0;
  std::uint32_t channel = 0;
  double skipMs = 250.0;
  double threshold = 0.002;
  bool loopCheck = false;
  double loopThresh = 0.35;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto nextVal = [&](std::string& dst) -> bool {
      if (i + 1 >= argc) return false;
      dst = argv[++i];
      return true;
    };
    if (arg == "--input") {
      if (!nextVal(inputPath)) return 2;
    } else if (arg == "--freq") {
      std::string v;
      if (!nextVal(v)) return 2;
      freqHz = std::stod(v);
    } else if (arg == "--channel") {
      std::string v;
      if (!nextVal(v)) return 2;
      channel = static_cast<std::uint32_t>(std::stoul(v));
    } else if (arg == "--skip-ms") {
      std::string v;
      if (!nextVal(v)) return 2;
      skipMs = std::stod(v);
    } else if (arg == "--threshold") {
      std::string v;
      if (!nextVal(v)) return 2;
      threshold = std::stod(v);
    } else if (arg == "--loop-check") {
      loopCheck = true;
    } else if (arg == "--loop-thresh") {
      std::string v;
      if (!nextVal(v)) return 2;
      loopThresh = std::stod(v);
    } else {
      std::cerr << "Unknown argument: " << arg << "\n";
      return 2;
    }
  }

  if (inputPath.empty()) {
    std::cerr << "Usage: glitch-detect --input <wav> [--freq <hz>] [--channel <n>] "
                 "[--skip-ms <ms>] [--threshold <val>]\n";
    return 2;
  }

  WavData wav;
  if (!loadWav(inputPath, wav)) {
    return 1;
  }
  if (channel >= wav.channels) {
    std::cerr << "Channel " << channel << " out of range (channels=" << wav.channels << ")\n";
    return 1;
  }

  const std::size_t totalFrames = wav.samples.size() / wav.channels;
  std::vector<float> mono(totalFrames);
  for (std::size_t f = 0; f < totalFrames; ++f) {
    mono[f] = wav.samples[f * wav.channels + channel];
  }

  const std::size_t skipFrames =
      static_cast<std::size_t>(std::max(0.0, skipMs * 0.001 * wav.sampleRate));
  if (totalFrames <= skipFrames + 16) {
    std::cerr << "WAV too short (" << totalFrames << " frames)\n";
    return 1;
  }

  const std::size_t endFrame = totalFrames - std::min<std::size_t>(64, totalFrames / 100);
  double sumSq = 0.0;
  for (std::size_t f = skipFrames; f < endFrame; ++f) {
    sumSq += static_cast<double>(mono[f]) * static_cast<double>(mono[f]);
  }
  const double rms = std::sqrt(sumSq / static_cast<double>(endFrame - skipFrames));
  if (rms < 0.005) {
    std::cerr << "Signal RMS too low (" << rms << ") — expected active audio signal.\n";
    return 1;
  }

  if (loopCheck) {
    // 1. Detect repeated 240-frame segments across non-silent frames (buffer repeat / stuck ring)
    std::size_t repeatedBlocks = 0;
    constexpr std::size_t kBlock = 240;
    for (std::size_t pos = skipFrames; pos + kBlock * 2 <= endFrame; pos += kBlock) {
      double blockEnergy = 0.0;
      double diffEnergy = 0.0;
      for (std::size_t k = 0; k < kBlock; ++k) {
        const double a = mono[pos + k];
        const double b = mono[pos + kBlock + k];
        blockEnergy += a * a;
        const double d = a - b;
        diffEnergy += d * d;
      }
      if (blockEnergy > 1e-4 && diffEnergy < blockEnergy * 1e-5) {
        ++repeatedBlocks;
      }
    }

    // 2. Normalized autocorrelation over lags 20 ms .. 500 ms (echo / feedback loop detector)
    const std::size_t minLag = static_cast<std::size_t>(0.020 * wav.sampleRate);
    const std::size_t maxLag = static_cast<std::size_t>(0.500 * wav.sampleRate);
    const std::size_t stepLag = std::max<std::size_t>(1, wav.sampleRate / 1000);  // 1 ms resolution
    double peakAc = 0.0;
    std::size_t peakLag = 0;
    const std::size_t analyzeEnd = std::min<std::size_t>(endFrame, skipFrames + wav.sampleRate * 4);
    for (std::size_t lag = minLag; lag <= maxLag && skipFrames + lag + 16 < analyzeEnd; lag += stepLag) {
      double num = 0.0, e1 = 0.0, e2 = 0.0;
      for (std::size_t f = skipFrames; f + lag < analyzeEnd; ++f) {
        const double x = mono[f];
        const double y = mono[f + lag];
        num += x * y;
        e1 += x * x;
        e2 += y * y;
      }
      const double denom = std::sqrt(e1 * e2);
      const double ac = (denom > 1e-12) ? std::abs(num / denom) : 0.0;
      if (ac > peakAc) {
        peakAc = ac;
        peakLag = lag;
      }
    }
    const double peakLagMs = (static_cast<double>(peakLag) * 1000.0) / static_cast<double>(wav.sampleRate);
    std::cout << "glitch-detect loop-check: file=" << inputPath << " rate=" << wav.sampleRate
              << "Hz rms=" << rms << " autocorr_peak=" << peakAc << " autocorr_lag_ms=" << peakLagMs
              << " repeated_blocks=" << repeatedBlocks << " thresh=" << loopThresh << "\n";
    return (peakAc < loopThresh && repeatedBlocks == 0) ? 0 : 1;
  }

  if (freqHz <= 0.0) {
    freqHz = estimateFreqZeroCrossings(mono, wav.sampleRate, skipFrames, endFrame);
  }
  if (freqHz <= 0.0) {
    std::cerr << "Failed to determine tone frequency.\n";
    return 1;
  }

  const double omega = kTwoPi * freqHz / static_cast<double>(wav.sampleRate);
  const double twoCosOmega = 2.0 * std::cos(omega);

  std::size_t glitches = 0;
  double maxResidual = 0.0;
  std::size_t zeroRun = 0;
  std::size_t dropouts = 0;
  std::size_t lastGlitchFrame = 0;

  for (std::size_t f = skipFrames + 2; f < endFrame; ++f) {
    const double r =
        static_cast<double>(mono[f]) - twoCosOmega * mono[f - 1] + static_cast<double>(mono[f - 2]);
    const double absR = std::abs(r);
    maxResidual = std::max(maxResidual, absR);

    if (absR > threshold) {
      if (glitches == 0 || (f - lastGlitchFrame) > 8) {
        if (glitches < 10) {
          std::cout << "Glitch at frame " << f << " ("
                    << static_cast<double>(f) / wav.sampleRate << "s): residual=" << absR << "\n";
        }
      }
      lastGlitchFrame = f;
      ++glitches;
    }

    if (std::abs(mono[f]) < 1e-5f) {
      ++zeroRun;
      if (zeroRun == 4) {
        ++dropouts;
      }
    } else {
      zeroRun = 0;
    }
  }

  std::cout << "glitch-detect summary: file=" << inputPath << " rate=" << wav.sampleRate
            << "Hz freq=" << freqHz << "Hz rms=" << rms << " max_residual=" << maxResidual
            << " glitches=" << glitches << " dropouts=" << dropouts << "\n";

  return (glitches == 0 && dropouts == 0) ? 0 : 1;
}
