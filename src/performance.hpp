#pragma once
#include <Metal/Metal.hpp>
#include <deque>

struct Timing {
  double totalMs = 0;
  unsigned samples = 0;

  void record(double ms, unsigned count = 1) {
    totalMs += ms;
    samples += count;
  }
  double mean() const { return samples ? totalMs / samples : 0; }
};

struct Performance {
  Timing solver, draw;
  Timing events, drawable, encode;
  unsigned solverFrames = 0;

  void submit(MTL::CommandBuffer* command, Timing& timing, unsigned steps = 1) {
    pending.push_back({NS::RetainPtr(command), &timing, steps});
    command->commit();
  }

  // Read timestamps only after completion, without blocking the render loop.
  void collect() {
    while (!pending.empty()) {
      auto& sample = pending.front();
      auto command = sample.command.get();
      auto status = command->status();
      if (status < MTL::CommandBufferStatusCompleted) break;
      if (status == MTL::CommandBufferStatusCompleted) {
        double ms = (command->GPUEndTime() - command->GPUStartTime()) * 1000;
        if (ms > 0) {
          sample.timing->record(ms, sample.steps);
          if (sample.timing == &solver) ++solverFrames;
        }
      }
      pending.pop_front();
    }
  }

  void nextInterval() {
    solver = draw = events = drawable = encode = {};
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
