#pragma once
#include "gpu/metal_labels.hpp"
#include "simulation/weather_parameters.h"

// Specialize once at pipeline creation. Grid indexing stays constant in GPU loops.
class GridLibrary {
  MTL::Library* library_;
  NS::SharedPtr<MTL::FunctionConstantValues> constants_;

public:
  const GridSize grid;
  GridLibrary(MTL::Library* library, GridSize size)
      : library_(library),
        constants_(NS::TransferPtr(MTL::FunctionConstantValues::alloc()->init())), grid(size) {
    constants_->setConstantValue(&size.width, MTL::DataTypeInt, NS::UInteger(0));
    constants_->setConstantValue(&size.height, MTL::DataTypeInt, NS::UInteger(1));
  }

  NS::SharedPtr<MTL::Function> function(const char* name) const {
    NS::Error* error = nullptr;
    auto result =
        NS::TransferPtr(library_->newFunction(metalLabel(name), constants_.get(), &error));
    if (!result && error)
      std::fprintf(stderr, "%s: %s\n", name, error->localizedDescription()->utf8String());
    return result;
  }
};

inline NS::SharedPtr<MTL::ComputePipelineState> makeComputePipeline(MTL::Device* device,
                                                                    const GridLibrary& library,
                                                                    Stage stage,
                                                                    const char* kernel) {
  auto function = library.function(kernel);
  if (!function) {
    std::fprintf(stderr, "Missing Metal kernel %s\n", kernel);
    return {};
  }
  auto desc = NS::TransferPtr(MTL::ComputePipelineDescriptor::alloc()->init());
  desc->setLabel(stageLabel(stage));
  desc->setComputeFunction(function.get());
  NS::Error* error = nullptr;
  auto pipeline = NS::TransferPtr(
      device->newComputePipelineState(desc.get(), MTL::PipelineOptionNone, nullptr, &error));
  if (!pipeline && error)
    std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
  return pipeline;
}
