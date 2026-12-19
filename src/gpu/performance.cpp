#include "gpu/performance.hpp"

void StageProfiler::initialize(MTL::Device* device) {
  if (!device->supportsCounterSampling(MTL::CounterSamplingPointAtStageBoundary))
    return;
  auto sets = device->counterSets();
  if (!sets)
    return;
  for (NS::UInteger index = 0; index < sets->count(); ++index) {
    auto set = sets->object<MTL::CounterSet>(index);
    if (!set->name()->isEqualToString(MTL::CommonCounterSetTimestamp))
      continue;
    auto desc = NS::TransferPtr(MTL::CounterSampleBufferDescriptor::alloc()->init());
    desc->setCounterSet(set);
    desc->setStorageMode(MTL::StorageModeShared);
    desc->setSampleCount(capacity);
    NS::Error* error = nullptr;
    for (size_t i = 0; i < frames_.size(); ++i) {
      auto& frame = frames_[i];
      char label[80];
      std::snprintf(label, sizeof(label), "Profiler / GPU timestamp counters %zu", i);
      desc->setLabel(metalLabel(label));
      std::snprintf(label, sizeof(label), "Profiler / Resolved GPU timestamps %zu", i);
      frame.results = makeLabeledBuffer(device, label, capacity * sizeof(uint64_t),
                                        MTL::ResourceStorageModeShared);
      frame.buffer = NS::TransferPtr(device->newCounterSampleBuffer(desc.get(), &error));
      if (!frame.buffer || !frame.results)
        return;
    }
    break;
  }
}

StageProfiler* StageProfiler::begin(bool enabled) {
  if (!enabled || !available())
    return nullptr;
  auto& frame = frames_[current_];
  // Normally collect() has already retired this slot. Never overwrite live counters.
  if (frame.pending) {
    frame.pending->waitUntilCompleted();
    collect(frame);
  }
  frame.used = 0;
  frame.renderStart = capacity;
  frame.overflow = false;
  frame.passes.clear();
  return this;
}

MTL::ComputeCommandEncoder* StageProfiler::compute(MTL::CommandBuffer* command, Stage stage,
                                                   unsigned calls) {
  auto& frame = frames_[current_];
  if (frame.used + 2 > capacity) {
    frame.overflow = true;
    return command->computeCommandEncoder();
  }
  auto desc = MTL::ComputePassDescriptor::computePassDescriptor();
  auto a = desc->sampleBufferAttachments()->object(0);
  a->setSampleBuffer(frame.buffer.get());
  a->setStartOfEncoderSampleIndex(frame.used);
  a->setEndOfEncoderSampleIndex(frame.used + 1);
  frame.passes.push_back({stage, frame.used, frame.used + 1, calls});
  frame.used += 2;
  return command->computeCommandEncoder(desc);
}

void StageProfiler::render(MTL::RenderPassDescriptor* pass, Stage stage) {
  auto& frame = frames_[current_];
  auto attachment = pass->sampleBufferAttachments()->object(0);
  if (frame.used + 4 > capacity) {
    frame.overflow = true;
    attachment->setSampleBuffer(nullptr);
    return;
  }
  attachment->setSampleBuffer(frame.buffer.get());
  attachment->setStartOfVertexSampleIndex(frame.used);
  attachment->setEndOfVertexSampleIndex(frame.used + 1);
  attachment->setStartOfFragmentSampleIndex(frame.used + 2);
  attachment->setEndOfFragmentSampleIndex(frame.used + 3);
  frame.passes.push_back({stage, frame.used, frame.used + 3, 1});
  frame.used += 4;
}

void StageProfiler::finish(MTL::CommandBuffer* command) {
  auto& frame = frames_[current_];
  if (!frame.used)
    return;
  auto blit = command->blitCommandEncoder();
  blit->setLabel(metalLabel("Profiler / Resolve GPU stage timestamps"));
  blit->resolveCounters(frame.buffer.get(), NS::Range::Make(0, frame.used), frame.results.get(), 0);
  blit->endEncoding();
  frame.pending = NS::RetainPtr(command);
  current_ = (current_ + 1) % frames_.size();
}

void StageProfiler::collect() {
  for (auto& frame : frames_)
    collect(frame);
}

void StageProfiler::collect(Frame& frame) {
  if (!frame.pending || frame.pending->status() < MTL::CommandBufferStatusCompleted)
    return;
  bool ok = frame.pending->status() == MTL::CommandBufferStatusCompleted;
  frame.pending.reset();
  if (!ok || !frame.used)
    return;
  auto ticks = static_cast<const uint64_t*>(frame.results->contents());
  bool pressureValid = true;
  unsigned pressureSteps = 0;
  double pressureMs = 0;
  bool complete = !frame.overflow && frame.renderStart < frame.used;
  double simulationMs = 0, renderMs = 0;
  for (auto pass : frame.passes) {
    uint64_t a = ticks[pass.start], b = ticks[pass.end];
    bool pressure = pass.stage == Stage::Jacobi || pass.stage == Stage::Restrict ||
                    pass.stage == Stage::Relax || pass.stage == Stage::Correct;
    if (!a || b <= a || b == MTL::CounterErrorValue) {
      complete = false;
      if (pressure || pass.stage == Stage::Divergence)
        pressureValid = false;
      continue;
    }
    uint64_t elapsed = b - a;
    if (pass.end == pass.start + 3) {
      // Count overlapping vertex and fragment work once, excluding any gap.
      auto vertexEnd = ticks[pass.start + 1], fragmentStart = ticks[pass.start + 2];
      if (vertexEnd < a || vertexEnd > b || fragmentStart < a || fragmentStart > b) {
        complete = false;
        continue;
      }
      if (fragmentStart > vertexEnd)
        elapsed -= fragmentStart - vertexEnd;
    }
    double ms = double(elapsed) * 1e-6;
    // Add each encoder once, before deriving per-iteration and pressure averages.
    if (pass.start < frame.renderStart)
      simulationMs += ms;
    else
      renderMs += ms;
    times[size_t(pass.stage)].record(ms, pass.calls);
    if (pressure)
      pressureMs += ms;
    if (pass.stage == Stage::Divergence)
      ++pressureSteps;
  }
  if (complete) {
    simulationPerFrame.record(simulationMs);
    renderPerFrame.record(renderMs);
  }
  if (pressureValid && pressureSteps)
    times[size_t(Stage::PressureSolve)].record(pressureMs, pressureSteps);
}
