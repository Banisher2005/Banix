#include "banix/dsp/mic_chain.hpp"
#include "banix/graph/matrix_mixer.hpp"
#include "banix/rt/rt_guard.hpp"
#include "banix/rt/spsc_ring.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

namespace {

std::atomic<bool> gTrapAlloc{false};
std::atomic<std::uint64_t> gRtNewCount{0};
std::atomic<std::uint64_t> gRtDeleteCount{0};

}  // namespace

void* operator new(std::size_t size) {
  if (gTrapAlloc.load(std::memory_order_relaxed)) {
    gRtNewCount.fetch_add(1, std::memory_order_relaxed);
  }
  void* p = std::malloc(size == 0 ? 1 : size);
  if (!p) throw std::bad_alloc();
  return p;
}

void* operator new[](std::size_t size) {
  if (gTrapAlloc.load(std::memory_order_relaxed)) {
    gRtNewCount.fetch_add(1, std::memory_order_relaxed);
  }
  void* p = std::malloc(size == 0 ? 1 : size);
  if (!p) throw std::bad_alloc();
  return p;
}

void operator delete(void* p) noexcept {
  if (p && gTrapAlloc.load(std::memory_order_relaxed)) {
    gRtDeleteCount.fetch_add(1, std::memory_order_relaxed);
  }
  std::free(p);
}

void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }

int main() {
  constexpr std::size_t kBlock = 480;
  constexpr double kRate = 48000.0;

  banix::rt::SpscFrameRing micRing(1, 8192);
  banix::rt::SpscFrameRing gameRing(2, 8192);
  banix::rt::SpscFrameRing b1Ring(2, 8192);
  // 7 slave physical outputs (A2=1, A3..A8=4..9) + direct A1=0 => 8 active physical outputs + B1
  const std::vector<std::size_t> slavePhysBuses{1, 4, 5, 6, 7, 8, 9};
  std::vector<std::unique_ptr<banix::rt::SpscFrameRing>> physRings;
  physRings.reserve(slavePhysBuses.size());
  for (std::size_t i = 0; i < slavePhysBuses.size(); ++i) {
    physRings.push_back(std::make_unique<banix::rt::SpscFrameRing>(2, 8192));
  }

  std::vector<banix::graph::MatrixSourceConfig> srcCfg{
      {0, banix::graph::SourceRole::Mic, &micRing, kRate, 1, 960.0, true},
      {2, banix::graph::SourceRole::Game, &gameRing, kRate, 2, 960.0, true},
  };
  std::vector<banix::graph::MatrixBusConfig> busCfg{
      {0, banix::graph::BusRole::A1, nullptr, true},
      {2, banix::graph::BusRole::B1, &b1Ring, true},
  };
  for (std::size_t i = 0; i < slavePhysBuses.size(); ++i) {
    const std::size_t b = slavePhysBuses[i];
    busCfg.push_back({b, static_cast<banix::graph::BusRole>(b), physRings[i].get(), true});
  }

  banix::graph::MatrixMixer mixer(kRate, 2, kBlock, srcCfg, busCfg);
  banix::graph::RoutingPolicy policy;
  policy.setSourceActive(0, true);
  policy.setSourceActive(2, true);
  policy.setBusDelayMs(0, 5.0f);
  const float delaysMs[7] = {10.0f, 50.0f, 120.0f, 200.0f, 300.0f, 400.0f, 500.0f};
  for (std::size_t i = 0; i < slavePhysBuses.size(); ++i) {
    const std::size_t b = slavePhysBuses[i];
    policy.setBusActive(b, true);
    policy.setBusMirrorSource(b, 0);
    policy.setBusDelayMs(b, delaysMs[i]);
    policy.setBusGainDb(b, -static_cast<float>(i));
    policy.setBusLinkedToMaster(b, true);
  }
  policy.setPhysicalMasterGainDb(-3.0f);
  mixer.publishRouting(policy.snapshot());

  banix::dsp::MicChain chain(kRate, 1, kBlock);
  std::vector<float> monoMic(kBlock, 0.05f);
  std::vector<float> stereoGame(kBlock * 2, 0.02f);
  std::vector<float> a1Out(kBlock * 2, 0.0f);
  std::vector<float> b1Out(kBlock * 2, 0.0f);

  // Warm up 2 blocks prior to RT trap
  for (int i = 0; i < 2; ++i) {
    micRing.write(monoMic.data(), kBlock);
    gameRing.write(stereoGame.data(), kBlock);
    mixer.processBlock(kBlock, a1Out.data(), 0);
    b1Ring.read(b1Out.data(), kBlock);
    for (auto& r : physRings) r->discard(kBlock);
    chain.process(monoMic.data(), kBlock);
  }

  gRtNewCount.store(0, std::memory_order_relaxed);
  gRtDeleteCount.store(0, std::memory_order_relaxed);

  {
    banix::rt::RtThreadScope rtScope;
    gTrapAlloc.store(true, std::memory_order_release);

    for (int iter = 0; iter < 500; ++iter) {
      micRing.write(monoMic.data(), kBlock);
      gameRing.write(stereoGame.data(), kBlock);
      mixer.processBlock(kBlock, a1Out.data(), 0);
      b1Ring.read(b1Out.data(), kBlock);
      for (auto& r : physRings) r->discard(kBlock);
      chain.process(monoMic.data(), kBlock);
    }

    gTrapAlloc.store(false, std::memory_order_release);
  }

  const auto news = gRtNewCount.load();
  const auto dels = gRtDeleteCount.load();
  if (news != 0 || dels != 0) {
    std::cerr << "FAIL: RT loop performed heap allocation/free: new=" << news << " delete=" << dels
              << "\n";
    return 1;
  }

  std::cout << "OK: 500 RT blocks (8 mirrored physical outputs + B1 + 0..500ms delays + micChain) "
               "performed 0 operator new / 0 operator delete calls.\n";
  return 0;
}
