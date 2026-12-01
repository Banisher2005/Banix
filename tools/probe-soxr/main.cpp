#include <soxr.h>

#include <cmath>
#include <cstdio>
#include <vector>

int main() {
  std::printf("soxr_version: %s\n", soxr_version());

  constexpr double inRate = 44100.0;
  constexpr double outRate = 48000.0;
  constexpr unsigned channels = 2;
  constexpr double maxRatio = 2.0;

  soxr_io_spec_t io = soxr_io_spec(SOXR_FLOAT32_I, SOXR_FLOAT32_I);
  soxr_quality_spec_t q = soxr_quality_spec(SOXR_HQ, SOXR_VR);
  soxr_runtime_spec_t rt = soxr_runtime_spec(1);

  soxr_error_t err = nullptr;
  soxr_t s = soxr_create(maxRatio, 1.0, channels, &err, &io, &q, &rt);
  if (err || !s) {
    std::printf("soxr_create failed: %s\n", soxr_strerror(err));
    return 1;
  }
  std::printf("soxr_engine: %s\n", soxr_engine(s));

  const double nominalRatio = inRate / outRate;
  err = soxr_set_io_ratio(s, nominalRatio, 0);
  if (err) {
    std::printf("soxr_set_io_ratio(0) failed: %s\n", soxr_strerror(err));
    soxr_delete(s);
    return 1;
  }

  constexpr std::size_t outBlock = 480;
  constexpr std::size_t inBlock = 512;
  std::vector<float> in(inBlock * channels);
  std::vector<float> out(outBlock * channels);

  double phase = 0.0;
  const double dPhase = 2.0 * 3.14159265358979323846 * 1000.0 / inRate;
  std::size_t totalIn = 0;
  std::size_t totalOut = 0;

  for (int block = 0; block < 200; ++block) {
    for (std::size_t i = 0; i < inBlock; ++i) {
      const float v = static_cast<float>(0.5 * std::sin(phase));
      in[i * 2] = v;
      in[i * 2 + 1] = v;
      phase += dPhase;
    }
    const double ratio = nominalRatio * (1.0 + 0.0002 * std::sin(block * 0.05));
    err = soxr_set_io_ratio(s, ratio, outBlock);
    if (err) {
      std::printf("soxr_set_io_ratio(%d) failed: %s\n", block, soxr_strerror(err));
      soxr_delete(s);
      return 1;
    }
    std::size_t idone = 0;
    std::size_t odone = 0;
    err = soxr_process(s, in.data(), inBlock, &idone, out.data(), outBlock, &odone);
    if (err) {
      std::printf("soxr_process(%d) failed: %s\n", block, soxr_strerror(err));
      soxr_delete(s);
      return 1;
    }
    totalIn += idone;
    totalOut += odone;
    if (block < 5 || block == 199) {
      std::printf("block %3d: ilen=%zu idone=%zu olen=%zu odone=%zu ratio=%.8f\n",
                  block, inBlock, idone, outBlock, odone, ratio);
    }
  }
  std::printf("totals: totalIn=%zu totalOut=%zu observed_in/out=%.6f (nominal=%.6f)\n",
              totalIn, totalOut,
              static_cast<double>(totalIn) / static_cast<double>(totalOut),
              nominalRatio);

  soxr_delete(s);
  return 0;
}
