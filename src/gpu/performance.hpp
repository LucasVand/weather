#pragma once
#include "gpu/metal_labels.hpp"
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

// Retain half-second buckets. Combine totals so busy intervals carry their
// actual sample weight and missing stages never contribute a zero timing.
class StageHistory {
  std::deque<StageTimes> intervals_;

public:
  static constexpr int maxIntervals = 4;

  void push(const StageTimes& times) {
    intervals_.push_back(times);
    if (intervals_.size() > maxIntervals)
      intervals_.pop_front();
  }
  void clear() { intervals_.clear(); }

  Timing recent(Stage stage) const {
    Timing sum;
    for (const auto& interval : intervals_) {
      const auto& t = interval[size_t(stage)];
      sum.record(t.totalMs, t.samples);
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
