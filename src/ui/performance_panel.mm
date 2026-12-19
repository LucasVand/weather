#include "ui/toolbar.hpp"
#include "ui/form.hpp"
#include "ui/timing_table.hpp"

void Toolbar::recordPerformance(const Performance& p, uint64_t now, double frameMs, unsigned steps) {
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
                            frame.stages[size_t(Stage::Acoustic)].samples;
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
                           simulationSnapshot_[size_t(Stage::Acoustic)].samples;
  }
  steppedSinceRefresh_ = false;
}

void Toolbar::setSampling(bool enabled) {
  gpuSampling_ = enabled;
  gpuSimulation_ = gpuRender_ = {};
  for (auto& frame : history_.frames) {
    frame.stages = {};
    frame.simulation = frame.render = {};
  }
  renderSnapshot_ = simulationSnapshot_ = {};
  steppedSinceRefresh_ = hasSimulationSample_ = false;
}

static TimingTable* table(NativeForm& f, NSArray* titles, CGFloat height) {
  auto scroll = [NSScrollView new];
  scroll.hasVerticalScroller = YES;
  scroll.autohidesScrollers = YES;
  scroll.borderType = NSBezelBorder;
  f.place(scroll, 0, f.width, height);
  auto view = [[TimingTable alloc] initWithTitles:titles];
  scroll.documentView = view;
  f.y += height + 12;
  return view;
}

void Toolbar::performancePanel(NativeForm& f) {
  f.section(@"Averaging window");
  f.tabs(@[@"0.5 s", @"2.5 s", @"5 s"], history_.seconds == .5 ? 0 : history_.seconds == 2.5 ? 1 : 2,
         @"Adjust the time window for FPS, CPU and GPU averages.", ^(int n) {
    history_.seconds = n == 0 ? .5 : n == 1 ? 2.5 : 5;
    refreshPerformance();
  });
  auto fps = f.note(@"", 20);
  fps.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium];
  fps.textColor = NSColor.labelColor;
  auto summary = table(f, @[@"Per frame", @"Avg ms", @"% frame"], 96);
  auto sampling = f.check(@"Sample GPU every frame", gpuSampling_,
      @"Collect individual stage timings. Sampling adds GPU overhead.", ^(bool on) { setSampling(on); });
  f.check(@"Show stages as a percentage of frame time", framePercent_,
      @"Overlapping work can add up to more than 100%.", ^(bool on) { framePercent_ = on; });
  f.tabs(@[@"Simulation", @"Rendering", @"CPU"], performanceTab_,
      @"Choose which pipeline timings to inspect.", ^(int n) { performanceTab_ = n; });
  auto info = f.note(@"", 20);
  auto details = table(f, @[@"Operation", @"Avg ms", @"Samples"], 260);
  [f.updates addObject:^{
    sampling.enabled = available_;
    fps.stringValue = fps_ ? [NSString stringWithFormat:@"%.1f fps    %.1f steps/s    %.2f ms avg    %.2f ms peak",
        fps_, steps_, 1000 / fps_, peak_] : @"Collecting timings…";
    double frameMs = fps_ ? 1000 / fps_ : 0;
    auto values = [NSMutableArray array];
    auto total = [&](NSString* label, Timing t) {
      [values addObject:@[label, t.samples ? [NSString stringWithFormat:@"%.3f",t.mean()] : @"—",
          t.samples && frameMs ? [NSString stringWithFormat:@"%.2f",100*t.mean()/frameMs] : @"—"]];
    };
    total(@"GPU simulation", gpuSimulation_);
    total(@"GPU rendering", gpuRender_);
    total(@"CPU main thread", cpu_);
    summary.rows = values;
    [summary reloadData];
    details.tableColumns[1].title = framePercent_ ? @"% frame" : @"Avg ms";
    auto rows = [NSMutableArray array];
    auto row = [&](const char* label, Timing t) {
      if (!t.samples) return;
      double reference = performanceTab_ ? frameMs : stageFrameMs_;
      double value = framePercent_ && reference ? 100*t.mean()/reference : t.mean();
      [rows addObject:@[str(label), [NSString stringWithFormat:@"%.3f",value], @(t.samples).stringValue]];
    };
    auto stage = [&](Stage id, const char* label) {
      row(label, (performanceTab_ ? renderSnapshot_ : simulationSnapshot_)[size_t(id)]);
    };
    if (!performanceTab_) {
      stage(Stage::Initialize, "Initialization");
      stage(Stage::Acoustic, "Acoustic step");
      stage(Stage::Transport, "Atmospheric transport");
      stage(Stage::Divergence, "Divergence");
      stage(Stage::PressureSolve, "Pressure solve / step");
      stage(Stage::Jacobi, "  Jacobi / iteration");
      stage(Stage::Restrict, "  Restrict residual");
      stage(Stage::Relax, "  Coarse solve (12)");
      stage(Stage::Correct, "  Apply correction");
      stage(Stage::Projection, "Projection, outflow, rain");
      stage(Stage::LiquidTiles, "Active liquid tiles");
      stage(Stage::Faces, "Liquid transfers");
      stage(Stage::Liquid, "Liquid movement");
      stage(Stage::SunTransmission, "Sun transmission");
      stage(Stage::SunMap, "Volumetric shadow map");
      stage(Stage::Illumination, "Resolve volume lighting");
      stage(Stage::Occupancy, "Occupancy hierarchy");
      stage(Stage::Diagnostics, "Diagnostics");
    } else if (performanceTab_ == 1) {
      stage(Stage::SkyLut, "Sky lookup update");
      stage(Stage::Lighting, "Terrain lighting");
      stage(Stage::Terrain, "Terrain mesh");
      stage(Stage::Water, "Water and hit queue");
      stage(Stage::Clouds, "Clouds and rain");
      stage(Stage::LakeRays, "Reflection + refraction");
      stage(Stage::Sky, "Sky and sun");
      stage(Stage::Haze, "Haze and composite");
      stage(Stage::Fields, "Volume overlay");
      stage(Stage::Slice, "Weather slice");
      stage(Stage::Pressure, "Pressure volume");
      stage(Stage::Wind, "Wind arrows");
      stage(Stage::Grid, "Cell wireframe");
      stage(Stage::Bounds, "World bounds");
    } else {
      row("Input and settings", input_);
      row("Drawable wait", wait_);
      row("Encode and submit", encode_);
    }
    NSString* hint = @"Only operations with samples are shown.";
    if (performanceTab_ != 2 && (!gpuSampling_ || !available_)) {
      hint = available_ ? @"Enable GPU sampling to see stage timings." : @"Metal timestamps unavailable.";
      [rows removeAllObjects];
    } else if (!performanceTab_ && paused) {
      hint = hasSimulationSample_ ? [NSString stringWithFormat:@"Paused · last %.1f s sample",snapshotSeconds_]
                                  : @"Step forward to collect a sample.";
    }
    info.stringValue = hint;
    details.rows = rows;
    [details reloadData];
  }];
}
