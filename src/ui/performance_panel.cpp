#include "ui/toolbar.hpp"
#include <imgui.h>

void Toolbar::recordPerformance(const Performance& p, Uint64 now, double frameMs, unsigned steps) {
  available_ = p.stages.available();
  FrameMetrics frame{now, frameMs, steps};
  frame.cpu = p.cpu;
  frame.input = p.events;
  frame.wait = p.drawable;
  frame.encode = p.encode;
  if (sampleGpu()) {
    frame.simulation = p.stages.simulationPerFrame;
    frame.render = p.stages.renderPerFrame;
    frame.stages = p.stages.times;
    steppedSinceRefresh_ |= frame.stages[size_t(Stage::Transport)].samples ||
                            frame.stages[size_t(Stage::Acoustic)].samples ||
                            frame.stages[size_t(Stage::Dye)].samples;
  }
  history_.push(frame);
  if (now - lastRefresh_ < 500'000'000)
    return;
  lastRefresh_ = now;
  refreshPerformance();
}

void Toolbar::refreshPerformance() {
  auto totals = history_.totals(peak_);
  fps_ = totals.fps();
  if (!fps_)
    return;
  steps_ = 1000.0 * totals.steps / totals.durationMs;
  gpuSimulation_ = totals.simulation;
  gpuRender_ = totals.render;
  cpu_ = totals.cpu;
  input_ = totals.input;
  wait_ = totals.wait;
  encode_ = totals.encode;
  renderSnapshot_ = totals.stages;
  // Preserve the last measured simulation and its denominator during a pause.
  if (!paused || steppedSinceRefresh_ || !hasSimulationSample_) {
    stageFrameMs_ = 1000 / fps_;
    snapshotSeconds_ = history_.seconds;
    simulationSnapshot_ = totals.stages;
    hasSimulationSample_ = simulationSnapshot_[size_t(Stage::Transport)].samples ||
                           simulationSnapshot_[size_t(Stage::Acoustic)].samples ||
                           simulationSnapshot_[size_t(Stage::Dye)].samples;
  }
  steppedSinceRefresh_ = false;
}

void Toolbar::performancePanel() {
  ImGui::TextUnformatted("Average window");
  auto option = [&](const char* label, float seconds) {
    ImGui::SameLine();
    if (ImGui::RadioButton(label, history_.seconds == seconds)) {
      history_.seconds = seconds;
      refreshPerformance();
    }
  };
  option("0.5 s", 0.5f);
  option("2.5 s", 2.5f);
  option("5 s", 5.f);
  if (!fps_) {
    ImGui::TextUnformatted("Collecting timings...");
    return;
  }
  ImGui::Text("%.1f FPS    %.1f steps/s    %s", fps_, steps_, paused ? "Paused" : "Running");
  ImGui::Text("Frame  %.2f ms avg    %.2f ms peak", 1000 / fps_, peak_);
  ImGui::BeginDisabled(!available_);
  if (ImGui::Checkbox("GPU sampling", &gpuSampling_)) {
    gpuSimulation_ = gpuRender_ = {};
    for (auto& frame : history_.frames) {
      frame.stages = {};
      frame.simulation = frame.render = {};
    }
    renderSnapshot_ = {};
    steppedSinceRefresh_ = false;
    simulationSnapshot_ = {};
    hasSimulationSample_ = false;
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::Checkbox("% of avg frame", &framePercent_);
  if (!available_)
    ImGui::TextWrapped("Detailed Metal timestamps unavailable.");
  const double frameMs = 1000 / fps_;
  if (ImGui::BeginTable("FrameSummary", 3, ImGuiTableFlags_RowBg)) {
    ImGui::TableSetupColumn("Per frame", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Avg ms", ImGuiTableColumnFlags_WidthFixed, 65);
    ImGui::TableSetupColumn("% frame", ImGuiTableColumnFlags_WidthFixed, 65);
    ImGui::TableHeadersRow();
    auto summary = [&](const char* name, Timing time) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted(name);
      ImGui::TableSetColumnIndex(1);
      if (time.samples)
        ImGui::Text("%7.3f", time.mean());
      else
        ImGui::TextDisabled("      -");
      ImGui::TableSetColumnIndex(2);
      if (time.samples)
        ImGui::Text("%6.2f%%", 100 * time.mean() / frameMs);
      else
        ImGui::TextDisabled("      -");
    };
    summary("GPU simulation", gpuSampling_ ? gpuSimulation_ : Timing{});
    summary("GPU render", gpuSampling_ ? gpuRender_ : Timing{});
    summary("CPU (main thread)", cpu_);
    ImGui::EndTable();
  }
  auto row = [&](const char* label, Timing t, double referenceMs) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(1);
    if (!t.samples)
      ImGui::TextDisabled("      -");
    else if (framePercent_)
      ImGui::Text("%6.2f%%", 100 * t.mean() / referenceMs);
    else
      ImGui::Text("%7.3f", t.mean());
    ImGui::TableSetColumnIndex(2);
    if (t.samples)
      ImGui::Text("%5u", t.samples);
  };
  auto stage = [&](Stage id, const char* title, bool optional = false) {
    auto timing = simulationSnapshot_[size_t(id)];
    if (!optional || timing.samples)
      row(title, timing, stageFrameMs_);
  };
  auto table = [&](const char* name) {
    if (!ImGui::BeginTable(name, 3, ImGuiTableFlags_RowBg))
      return false;
    ImGui::TableSetupColumn("Operation", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(framePercent_ ? "% frame" : "Avg ms", ImGuiTableColumnFlags_WidthFixed,
                            60);
    ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, 45);
    ImGui::TableHeadersRow();
    return true;
  };
  if (!gpuSampling_)
    ImGui::TextWrapped("Enable GPU sampling for rendering and simulation timings.");
  if (!ImGui::BeginTabBar("PerformanceTabs"))
    return;
  if (ImGui::BeginTabItem("Simulation")) {
    if (available_ && gpuSampling_) {
      if (paused && hasSimulationSample_)
        ImGui::TextDisabled("Paused. Last sample window %.1f s", snapshotSeconds_);
      else if (paused)
        ImGui::TextWrapped("Press Play or Right Arrow to time a step.");
      else if (!hasSimulationSample_)
        ImGui::TextDisabled("Waiting for simulation timings...");
      if (table("Solver")) {
        stage(Stage::Initialize, "Initialization", true);
        stage(Stage::Acoustic, "Acoustic step", true);
        stage(Stage::Dye, "Dye batch", true);
        stage(Stage::Outflow, "Moisture outflow");
        stage(Stage::Transport, "Atmospheric transport");
        stage(Stage::Divergence, "Divergence");
        stage(Stage::PressureSolve, "Pressure solve / step");
        stage(Stage::Jacobi, "  Jacobi / iteration");
        stage(Stage::Restrict, "  Restrict residual", true);
        stage(Stage::Relax, "  Coarse solve (12)", true);
        stage(Stage::Correct, "  Apply correction", true);
        stage(Stage::Projection, "Projection and rain");
        stage(Stage::Faces, "Liquid transfers");
        stage(Stage::Liquid, "Liquid movement");
        stage(Stage::SunTransmission, "Sun transmission");
        stage(Stage::SunMap, "Volumetric shadow map");
        stage(Stage::Illumination, "Resolve volume lighting");
        stage(Stage::Occupancy, "Occupancy hierarchy");
        stage(Stage::Diagnostics, "Diagnostics");
        ImGui::EndTable();
      }
    }
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Rendering")) {
    if (available_ && gpuSampling_) {
      if (!renderSnapshot_[size_t(Stage::Sky)].samples)
        ImGui::TextDisabled("Collecting render timings...");
      else if (table("Draw")) {
        auto pass = [&](Stage id, const char* label) {
          auto timing = renderSnapshot_[size_t(id)];
          if (timing.samples)
            row(label, timing, frameMs);
        };
        pass(Stage::SkyLut, "Sky lookup update");
        pass(Stage::Lighting, "Terrain lighting");
        pass(Stage::Terrain, "Terrain mesh");
        pass(Stage::Water, "Water and hit queue");
        pass(Stage::Clouds, "Clouds and rain");
        pass(Stage::LakeRays, "Reflection + refraction");
        pass(Stage::Sky, "Sky and sun");
        pass(Stage::Haze, "Haze and composite");
        pass(Stage::Fields, "Volume overlay");
        pass(Stage::Slice, "Weather slice");
        pass(Stage::Pressure, "Pressure volume");
        pass(Stage::DyeView, "Dye display");
        pass(Stage::Wind, "Wind arrows");
        pass(Stage::Grid, "Cell wireframe");
        pass(Stage::Bounds, "World bounds");
        pass(Stage::UI, "Toolbar and panels");
        ImGui::EndTable();
      }
    }
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("CPU")) {
    if (table("Host")) {
      row("Input and settings", input_, frameMs);
      row("Drawable wait", wait_, frameMs);
      row("Encode and submit", encode_, frameMs);
      ImGui::EndTable();
    }
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
  if (available_)
    ImGui::TextDisabled(gpuSampling_ ? "Sampling every frame adds GPU overhead."
                                     : "Detailed GPU sampling is off.");
  if (framePercent_)
    ImGui::TextWrapped(
        "Each average is relative to frame time. Overlapping timings can exceed 100%%.");
  else
    ImGui::TextDisabled("Rolling averages refresh every 0.5 s");
}
