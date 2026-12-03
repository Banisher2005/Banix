#include "banix/graph/matrix_mixer.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace banix;
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

struct SineMetrics {
  double fundRms{0.0};
  double thdnDb{0.0};
  double thdnPct{0.0};
  double snrDb{0.0};
};

// Feed interleaved stereo signal at `srcRate` through Media (4) -> B1 (2) inside real MatrixMixer
// and collect `numOutFrames` stereo frames from B1 at 48 kHz.
std::vector<float> runThroughRealMusicPath(const std::vector<float>& interleavedIn,
                                           double srcRate, bool clarityOn,
                                           double clockSkewPpm = 0.0,
                                           double micVoiceAmp = 0.0) {
  constexpr double kEngRate = 48000.0;
  constexpr std::size_t kBlock = 480;
  const std::size_t inFrames = interleavedIn.size() / 2;
  const std::size_t usableIn = (inFrames > 4096) ? (inFrames - 4096) : inFrames;
  const std::size_t outFramesEst = static_cast<std::size_t>(
      std::ceil(static_cast<double>(usableIn) * (kEngRate / srcRate) * (1.0 - clockSkewPpm * 1e-6)));
  const std::size_t callbacks = outFramesEst / kBlock;

  rt::SpscFrameRing micRing(1, 32768);
  rt::SpscFrameRing mediaRing(2, std::max<std::size_t>(32768, inFrames + 4096));
  rt::SpscFrameRing b1Ring(2, std::max<std::size_t>(32768, outFramesEst + 4096));

  const double srcTargetFill = 960.0 * (srcRate / kEngRate);
  std::vector<graph::MatrixSourceConfig> srcs{
      {0, graph::SourceRole::Mic, &micRing, kEngRate, 1, 960.0, true},
      {4, graph::SourceRole::Media, &mediaRing, srcRate, 2, srcTargetFill, true},
  };
  std::vector<graph::MatrixBusConfig> buses{
      {0, graph::BusRole::A1, nullptr, true},
      {2, graph::BusRole::B1, &b1Ring, true},
  };
  graph::MatrixMixer mixer(kEngRate, 2, kBlock, srcs, buses);

  graph::RoutingPolicy policy;
  policy.setSourceActive(0, true);
  policy.setSourceActive(4, true);
  dsp::MicChainParams mc;
  mc.hpf.enabled = clarityOn;
  mc.rnnoise.enabled = clarityOn;
  mc.gate.enabled = clarityOn;
  mc.compressor.enabled = clarityOn;
  mixer.setMicChainParams(mc);
  mixer.publishRouting(policy.snapshot());

  // Pre-fill rings to exact targetFill (matches steady-state audio pump before first pull).
  std::vector<float> micZero(960, 0.0f);
  micRing.write(micZero.data(), 960);

  const std::size_t prefillIn = std::min<std::size_t>(static_cast<std::size_t>(std::llround(srcTargetFill)), inFrames);
  mediaRing.write(interleavedIn.data(), prefillIn);
  std::size_t inPos = prefillIn;

  std::vector<float> a1Scratch(kBlock * 2, 0.0f);
  std::vector<float> micBlk(kBlock, 0.0f);
  std::vector<float> out;
  out.reserve(callbacks * kBlock * 2);

  double fracIn = 0.0;
  const double inPerBlock =
      static_cast<double>(kBlock) * (srcRate / kEngRate) * (1.0 + clockSkewPpm * 1e-6);

  double micPhase = 0.0;
  const double dMic = kTwoPi * 300.0 / kEngRate;
  for (std::size_t c = 0; c < callbacks; ++c) {
    mixer.processBlock(kBlock, a1Scratch.data(), 0);
    std::vector<float> b1Blk(kBlock * 2, 0.0f);
    const std::size_t got = b1Ring.read(b1Blk.data(), kBlock);
    out.insert(out.end(), b1Blk.begin(), b1Blk.begin() + got * 2);

    if (micVoiceAmp > 0.0) {
      for (std::size_t i = 0; i < kBlock; ++i) {
        micBlk[i] = static_cast<float>(micVoiceAmp * std::sin(micPhase));
        micPhase += dMic;
      }
      micRing.write(micBlk.data(), kBlock);
    } else {
      std::fill(micBlk.begin(), micBlk.end(), 0.0f);
      micRing.write(micBlk.data(), kBlock);
    }

    fracIn += inPerBlock;
    const std::size_t takeIn = static_cast<std::size_t>(std::floor(fracIn));
    fracIn -= static_cast<double>(takeIn);
    if (takeIn > 0 && inPos < inFrames) {
      const std::size_t avail = std::min(takeIn, inFrames - inPos);
      mediaRing.write(interleavedIn.data() + inPos * 2, avail);
      inPos += avail;
    }
  }
  const auto mEnd = mixer.readMeters();
  if (mEnd.sourceUnderruns[4] > 0) {
    std::cerr << "[warn] src4 underruns=" << mEnd.sourceUnderruns[4]
              << " driftPpm=" << mEnd.sourceDriftPpm[4] << "\n";
  }
  return out;
}

SineMetrics measureSineThdn(const std::vector<float>& interleaved, std::uint32_t channel,
                            double freqHz, double rate, std::size_t skipFrames,
                            std::size_t windowFrames) {
  const std::size_t availFrames = interleaved.size() / 2;
  if (availFrames <= skipFrames + 480) return {};
  const std::size_t N = std::min(windowFrames, availFrames - skipFrames);
  double hannSum = 0.0;
  std::vector<double> xw(N, 0.0);
  std::vector<double> wVec(N, 0.0);
  for (std::size_t n = 0; n < N; ++n) {
    const double w = 0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(n) / static_cast<double>(N)));
    const double v = interleaved[(skipFrames + n) * 2 + channel];
    wVec[n] = w;
    xw[n] = v * w;
    hannSum += w;
  }

  // Refine exact tone frequency within +/-0.06% centered at nMid so frequency and phase decouple cleanly
  const double nMid = 0.5 * static_cast<double>(N);
  auto evalTone = [&](double fHz, double& outAmp, double& outPhase) {
    double re = 0.0, im = 0.0;
    const double wStep = kTwoPi * fHz / rate;
    for (std::size_t n = 0; n < N; ++n) {
      const double ang = wStep * (static_cast<double>(n) - nMid);
      re += xw[n] * std::cos(ang);
      im += xw[n] * std::sin(ang);
    }
    outAmp = 2.0 * std::hypot(re, im) / hannSum;
    outPhase = std::atan2(im, re);
    return outAmp;
  };

  double bestFreq = freqHz;
  double bestAmp = 0.0, bestPhase = 0.0;
  for (int ppm = -600; ppm <= 600; ppm += 40) {
    double a = 0.0, p = 0.0;
    const double cand = freqHz * (1.0 + static_cast<double>(ppm) * 1e-6);
    if (evalTone(cand, a, p) > bestAmp) {
      bestAmp = a;
      bestPhase = p;
      bestFreq = cand;
    }
  }
  double lo = bestFreq * (1.0 - 50e-6);
  double hi = bestFreq * (1.0 + 50e-6);
  for (int iter = 0; iter < 24; ++iter) {
    const double m1 = lo + (hi - lo) / 3.0;
    const double m2 = hi - (hi - lo) / 3.0;
    double a1 = 0.0, p1 = 0.0, a2 = 0.0, p2 = 0.0;
    if (evalTone(m1, a1, p1) < evalTone(m2, a2, p2)) lo = m1;
    else hi = m2;
  }
  bestFreq = 0.5 * (lo + hi);
  evalTone(bestFreq, bestAmp, bestPhase);

  const double wStep = kTwoPi * bestFreq / rate;
  double residualSq = 0.0;
  double fundSq = 0.0;
  for (std::size_t n = 0; n < N; ++n) {
    const double fund = bestAmp * std::cos(wStep * (static_cast<double>(n) - nMid) - bestPhase) * wVec[n];
    const double diff = xw[n] - fund;
    fundSq += fund * fund;
    residualSq += diff * diff;
  }

  SineMetrics m{};
  m.fundRms = bestAmp / std::sqrt(2.0);
  const double ratio = std::sqrt(std::max(1e-18, residualSq) / std::max(1e-18, fundSq));
  m.thdnPct = ratio * 100.0;
  m.thdnDb = 20.0 * std::log10(ratio);
  m.snrDb = -m.thdnDb;
  return m;
}

double computeAlignedNullDb(const std::vector<float>& ref, const std::vector<float>& dut,
                            std::size_t skipOutFrames, std::size_t evalFrames,
                            std::int64_t& bestLagOut) {
  const std::size_t refFrames = ref.size() / 2;
  const std::size_t dutFrames = dut.size() / 2;
  if (dutFrames <= skipOutFrames + evalFrames || refFrames <= evalFrames + 200) return 0.0;

  // Coarse integer-sample delay search over [-500, +3500] frames (covers SOXR_VHQ VR FIR delay)
  std::int64_t bestLag = 0;
  double bestErr = 1e30;
  for (std::int64_t lag = -500; lag <= 3500; ++lag) {
    double err = 0.0;
    for (std::size_t i = 0; i < evalFrames; i += 4) {
      const std::int64_t rIdx = static_cast<std::int64_t>(skipOutFrames) + static_cast<std::int64_t>(i) - lag;
      if (rIdx < 0 || static_cast<std::size_t>(rIdx) >= refFrames) {
        err = 1e29;
        break;
      }
      const double dL = dut[(skipOutFrames + i) * 2] - ref[static_cast<std::size_t>(rIdx) * 2];
      const double dR = dut[(skipOutFrames + i) * 2 + 1] - ref[static_cast<std::size_t>(rIdx) * 2 + 1];
      err += dL * dL + dR * dR;
    }
    if (err < bestErr) {
      bestErr = err;
      bestLag = lag;
    }
  }

  // Fine fractional-sample 16-tap Hann-windowed sinc interpolation around bestLag [-1.0 .. +1.0] in 0.02 steps
  auto sincSample = [&](double pos, std::uint32_t c) -> double {
    const std::int64_t center = static_cast<std::int64_t>(std::floor(pos));
    const double frac = pos - static_cast<double>(center);
    constexpr int kHalf = 8;
    double acc = 0.0;
    double wSum = 0.0;
    for (int k = -kHalf + 1; k <= kHalf; ++k) {
      const double x = frac - static_cast<double>(k);
      const double s = (std::abs(x) < 1e-9) ? 1.0 : (std::sin(kPi * x) / (kPi * x));
      const double win = 0.5 * (1.0 + std::cos(kPi * x / static_cast<double>(kHalf)));
      const double coeff = s * win;
      acc += static_cast<double>(ref[static_cast<std::size_t>(center + k) * 2 + c]) * coeff;
      wSum += coeff;
    }
    return acc / std::max(1e-12, wSum);
  };

  double bestFracErr = 1e30;
  double bestRefEnergy = 1e-18;
  for (int step = -50; step <= 50; ++step) {
    const double fLag = static_cast<double>(bestLag) + static_cast<double>(step) * 0.02;
    double errSq = 0.0;
    double refSq = 0.0;
    bool ok = true;
    for (std::size_t i = 0; i < evalFrames; ++i) {
      const double rPos = static_cast<double>(skipOutFrames + i) - fLag;
      if (rPos < 9.0 || rPos >= static_cast<double>(refFrames - 10)) {
        ok = false;
        break;
      }
      for (std::uint32_t c = 0; c < 2; ++c) {
        const double rInterp = sincSample(rPos, c);
        const double d = dut[(skipOutFrames + i) * 2 + c] - rInterp;
        errSq += d * d;
        refSq += rInterp * rInterp;
      }
    }
    if (ok && errSq < bestFracErr) {
      bestFracErr = errSq;
      bestRefEnergy = refSq;
    }
  }
  bestLagOut = bestLag;
  return 10.0 * std::log10(std::max(1e-18, bestFracErr) / std::max(1e-18, bestRefEnergy));
}

std::vector<float> makeMusicClip(double rate, double sec) {
  const std::size_t frames = static_cast<std::size_t>(rate * sec);
  std::vector<float> out(frames * 2, 0.0f);
  for (std::size_t f = 0; f < frames; ++f) {
    const double t = static_cast<double>(f) / rate;
    const double env = 0.75 + 0.25 * std::sin(kTwoPi * 2.0 * t);
    // Rich polyphonic stereo chord (bass 110Hz + pad 220/330/554 + airy stereo shimmer 2.2k/3.3k)
    const double l = env * (0.09 * std::sin(kTwoPi * 110.0 * t) +
                            0.07 * std::sin(kTwoPi * 220.0 * t) +
                            0.05 * std::sin(kTwoPi * 554.37 * t) +
                            0.025 * std::sin(kTwoPi * 2200.0 * t));
    const double r = env * (0.09 * std::sin(kTwoPi * 110.0 * t) +
                            0.07 * std::sin(kTwoPi * 329.63 * t) +
                            0.05 * std::sin(kTwoPi * 659.25 * t) +
                            0.025 * std::sin(kTwoPi * 3300.0 * t));
    out[f * 2] = static_cast<float>(l);
    out[f * 2 + 1] = static_cast<float>(r);
  }
  return out;
}

}  // namespace

int main() {
  bool allOk = true;
  const double amp12dbfs = std::pow(10.0, -12.0 / 20.0);  // 0.251189

  // 1. 1 kHz @ -12 dBFS THD+N and SNR (48k unity, 44.1k->48k resample, and Bluetooth 44.1k +150ppm skew)
  auto runSineCase = [&](double srcRate, double skewPpm, double durSec, std::size_t skipFrames) {
    const std::size_t inFrames = static_cast<std::size_t>(srcRate * durSec);
    std::vector<float> in(inFrames * 2, 0.0f);
    for (std::size_t f = 0; f < inFrames; ++f) {
      const float v = static_cast<float>(amp12dbfs * std::sin(kTwoPi * 1000.0 * static_cast<double>(f) / srcRate));
      in[f * 2] = v;
      in[f * 2 + 1] = v;
    }
    const auto out = runThroughRealMusicPath(in, srcRate, true, skewPpm);
    return measureSineThdn(out, 0, 1000.0, 48000.0, skipFrames, 32768);
  };

  const auto sine48 = runSineCase(48000.0, 0.0, 2.0, 9600);
  const auto sine441 = runSineCase(44100.0, 0.0, 2.0, 9600);
  // Allow 12s for slow PI clock-drift loop (tau ~10s, zero audible pitch step) to lock onto +150 ppm skew
  const auto sineBt = runSineCase(44100.0, 150.0, 15.0, 624000);

  if (sine48.thdnDb > -75.0 || sine441.thdnDb > -70.0 || sineBt.thdnDb > -70.0) {
    allOk = false;
  }

  // 2. Frequency response flatness (50 Hz .. 16 kHz)
  const std::vector<double> sweepFreqs{50.0, 100.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 12000.0, 16000.0};
  double refMag = 0.0;
  double maxFlatnessDevDb = 0.0;
  std::vector<double> mags;
  for (double freq : sweepFreqs) {
    const std::size_t inFrames = static_cast<std::size_t>(44100.0 * 1.2);
    std::vector<float> in(inFrames * 2, 0.0f);
    for (std::size_t f = 0; f < inFrames; ++f) {
      const float v = static_cast<float>(amp12dbfs * std::sin(kTwoPi * freq * static_cast<double>(f) / 44100.0));
      in[f * 2] = v;
      in[f * 2 + 1] = v;
    }
    const auto out = runThroughRealMusicPath(in, 44100.0, true, 0.0);
    const auto m = measureSineThdn(out, 0, freq, 48000.0, 4800, 16384);
    mags.push_back(m.fundRms);
    if (std::abs(freq - 1000.0) < 1.0) refMag = m.fundRms;
  }
  for (double m : mags) {
    const double dev = std::abs(20.0 * std::log10(std::max(1e-12, m) / std::max(1e-12, refMag)));
    maxFlatnessDevDb = std::max(maxFlatnessDevDb, dev);
  }
  if (maxFlatnessDevDb > 1.0) allOk = false;

  // 3. Stereo music null test (Voice Clarity ON vs OFF, plus 48k unity <= -60 dB and 44.1k->48k <= -50 dB)
  const auto clip48 = makeMusicClip(48000.0, 2.5);
  const auto dut48ClarityOn = runThroughRealMusicPath(clip48, 48000.0, true, 0.0);
  const auto dut48ClarityOff = runThroughRealMusicPath(clip48, 48000.0, false, 0.0);

  double clarityDeltaMax = 0.0;
  for (std::size_t i = 0; i < std::min(dut48ClarityOn.size(), dut48ClarityOff.size()); ++i) {
    clarityDeltaMax = std::max(clarityDeltaMax, static_cast<double>(std::abs(dut48ClarityOn[i] - dut48ClarityOff[i])));
  }
  if (clarityDeltaMax > 1e-6) allOk = false;

  std::int64_t lag48 = 0;
  const double null48OnDb = computeAlignedNullDb(clip48, dut48ClarityOn, 9600, 48000, lag48);
  const double null48OffDb = computeAlignedNullDb(clip48, dut48ClarityOff, 9600, 48000, lag48);
  if (null48OnDb > -60.0 || std::abs(null48OnDb - null48OffDb) > 0.01) allOk = false;

  // Evaluate 44.1 kHz clip against exact 48 kHz analytical reference of the identical clip!
  const auto clip441 = makeMusicClip(44100.0, 2.5);
  const auto dut441On = runThroughRealMusicPath(clip441, 44100.0, true, 0.0);
  const auto dut441Off = runThroughRealMusicPath(clip441, 44100.0, false, 0.0);
  double clarityDelta441Max = 0.0;
  for (std::size_t i = 0; i < std::min(dut441On.size(), dut441Off.size()); ++i) {
    clarityDelta441Max = std::max(clarityDelta441Max, static_cast<double>(std::abs(dut441On[i] - dut441Off[i])));
  }
  std::int64_t lag441 = 0;
  const double null441Db = computeAlignedNullDb(clip48, dut441On, 24000, 48000, lag441);
  if (null441Db > -50.0 || clarityDelta441Max > 1e-6) allOk = false;

  // 4. Left-only stereo channel preservation check
  const std::size_t lrFrames = static_cast<std::size_t>(48000.0 * 1.0);
  std::vector<float> lrIn(lrFrames * 2, 0.0f);
  for (std::size_t f = 0; f < lrFrames; ++f) {
    lrIn[f * 2] = static_cast<float>(amp12dbfs * std::sin(kTwoPi * 1000.0 * static_cast<double>(f) / 48000.0));
    lrIn[f * 2 + 1] = 0.0f;
  }
  const auto lrOut = runThroughRealMusicPath(lrIn, 48000.0, true, 0.0);
  double sumL = 0.0, sumR = 0.0;
  std::size_t cnt = 0;
  for (std::size_t f = 4800; f + 480 < lrOut.size() / 2; ++f) {
    sumL += lrOut[f * 2] * lrOut[f * 2];
    sumR += lrOut[f * 2 + 1] * lrOut[f * 2 + 1];
    ++cnt;
  }
  const double lDb = 20.0 * std::log10(std::max(1e-12, std::sqrt(sumL / std::max<std::size_t>(1, cnt))));
  const double rDb = 20.0 * std::log10(std::max(1e-12, std::sqrt(sumR / std::max<std::size_t>(1, cnt))));
  const bool stereoChannelOk = (lDb > -16.0 && lDb < -14.0 && rDb < -90.0);
  if (!stereoChannelOk) allOk = false;

  std::cout << std::fixed << std::setprecision(2)
            << "{\n"
            << "  \"passed\": " << (allOk ? "true" : "false") << ",\n"
            << "  \"sine_48k_unity\": {\"thdn_db\": " << sine48.thdnDb << ", \"thdn_pct\": " << std::setprecision(5) << sine48.thdnPct << std::setprecision(2) << ", \"snr_db\": " << sine48.snrDb << "},\n"
            << "  \"sine_441_to_48k\": {\"thdn_db\": " << sine441.thdnDb << ", \"thdn_pct\": " << std::setprecision(5) << sine441.thdnPct << std::setprecision(2) << ", \"snr_db\": " << sine441.snrDb << "},\n"
            << "  \"sine_bt_441_skew_150ppm\": {\"thdn_db\": " << sineBt.thdnDb << ", \"thdn_pct\": " << std::setprecision(5) << sineBt.thdnPct << std::setprecision(2) << ", \"snr_db\": " << sineBt.snrDb << "},\n"
            << "  \"sweep_50_to_16k_max_dev_db\": " << maxFlatnessDevDb << ",\n"
            << "  \"null_48k_clarity_on_db\": " << null48OnDb << ",\n"
            << "  \"null_48k_clarity_off_db\": " << null48OffDb << ",\n"
            << "  \"null_441_to_48k_db\": " << null441Db << ",\n"
            << "  \"voice_clarity_on_vs_off_max_diff\": " << std::scientific << clarityDeltaMax << std::fixed << ",\n"
            << "  \"left_only_check\": {\"left_rms_dbfs\": " << lDb << ", \"right_crosstalk_dbfs\": " << rDb << ", \"passed\": " << (stereoChannelOk ? "true" : "false") << "}\n"
            << "}\n";
  return allOk ? 0 : 1;
}
