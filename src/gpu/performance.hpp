#pragma once
#include "gpu/metal_labels.hpp"
#include <algorithm>
#include <deque>
#include <array>
#include <vector>

struct Timing {
  double totalMs = 0;
  unsigned samples = 0;

  void record(double ms, unsigned count = 1) {
    totalMs += ms;
    samples += count;
  }
  double mean() const { return samples ? totalMs / samples : 0; }
};

using StageTimes = std::array<Timing, size_t(Stage::Count)>;

struct FrameMetrics {
  uint64_t endNs = 0;
  double durationMs = 0;
  unsigned steps = 0;
  Timing simulation, render, cpu, input, wait, encode;
  StageTimes stages{};
};

struct PerformanceWindow {
  static constexpr float minSeconds = 0.5f, maxSeconds = 5.f;
  float seconds = maxSeconds;
  // Keep enough history to expand the selected window immediately.
  std::deque<FrameMetrics> frames;

  void push(const FrameMetrics& frame) {
    frames.push_back(frame);
    while (frame.endNs - frames.front().endNs >= uint64_t(maxSeconds * 1e9))
      frames.pop_front();
  }

  // Weight each execution equally, including stages that only run occasionally.
  struct Totals : FrameMetrics {
    unsigned frameCount = 0;
    double fps() const { return durationMs > 0 ? 1000.0 * frameCount / durationMs : 0; }
  };

  Totals totals(double& peakMs) const {
    Totals sum;
    peakMs = 0;
    const auto durationNs = uint64_t(std::clamp(seconds, minSeconds, maxSeconds) * 1e9);
    for (auto it = frames.rbegin(); it != frames.rend(); ++it) {
      const auto& frame = *it;
      if (frames.back().endNs - frame.endNs >= durationNs)
        break;
      ++sum.frameCount;
      sum.durationMs += frame.durationMs;
      sum.steps += frame.steps;
      peakMs = std::max(peakMs, frame.durationMs);
      for (auto field : {&FrameMetrics::simulation, &FrameMetrics::render, &FrameMetrics::cpu,
                         &FrameMetrics::input, &FrameMetrics::wait, &FrameMetrics::encode}) {
        const auto& t = frame.*field;
        (sum.*field).record(t.totalMs, t.samples);
      }
      for (size_t i = 0; i < sum.stages.size(); ++i) {
        const auto& t = frame.stages[i];
        sum.stages[i].record(t.totalMs, t.samples);
      }
    }
    return sum;
  }
};

// Keep counters separate for each in-flight simulation batch.
class StageProfiler {
  struct Pass {
    Stage stage;
    unsigned start, end, calls;
  };
  static constexpr unsigned capacity = 256;
  struct Frame {
    NS::SharedPtr<MTL::CounterSampleBuffer> buffer;
    NS::SharedPtr<MTL::Buffer> results;
    NS::SharedPtr<MTL::CommandBuffer> pending;
    std::vector<Pass> passes;
    unsigned used = 0;
    unsigned renderStart = capacity;
    bool overflow = false;
  };
  std::array<Frame, 3> frames_;
  unsigned current_ = 0;
  void collect(Frame& frame);

public:
  StageTimes times{};
  Timing simulationPerFrame, renderPerFrame;
  void beginRendering() { frames_[current_].renderStart = frames_[current_].used; }
  bool available() const { return frames_.back().buffer && frames_.back().results; }
  void initialize(MTL::Device* device);
  StageProfiler* begin(bool enabled);
  MTL::ComputeCommandEncoder* compute(MTL::CommandBuffer* command, Stage stage, unsigned calls = 1);
  void render(MTL::RenderPassDescriptor* pass, Stage stage);
  void finish(MTL::CommandBuffer* command);
  void collect();
};

struct Performance {
  StageProfiler stages;
  Timing solver, draw;
  Timing events, drawable, encode, cpu;
  unsigned solverFrames = 0;

  void submit(MTL::CommandBuffer* command, Timing& timing, unsigned steps = 1) {
    pending.push_back({NS::RetainPtr(command), &timing, steps});
    command->commit();
  }

  // Read timestamps only after completion, without blocking the render loop.
  void collect() {
    stages.collect();
    while (!pending.empty()) {
      auto& sample = pending.front();
      auto command = sample.command.get();
      auto status = command->status();
      if (status < MTL::CommandBufferStatusCompleted)
        break;
      if (status == MTL::CommandBufferStatusCompleted) {
        double ms = (command->GPUEndTime() - command->GPUStartTime()) * 1000;
        if (ms > 0) {
          sample.timing->record(ms, sample.steps);
          if (sample.timing == &solver)
            ++solverFrames;
        }
      }
      pending.pop_front();
    }
  }

  void nextInterval() {
    solver = draw = events = drawable = encode = {};
    cpu = {};
    stages.simulationPerFrame = stages.renderPerFrame = {};
    stages.times = {};
    solverFrames = 0;
  }

private:
  struct Sample {
    NS::SharedPtr<MTL::CommandBuffer> command;
    Timing* timing;
    unsigned steps;
  };
  std::deque<Sample> pending;
};
