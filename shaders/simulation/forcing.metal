// Periodic thermal patches at several scales (roughly 0.6–2 km). Slow phase
// changes keep heat exchange correlated between steps, including across seams.
float thermalPattern(int3 p, constant WeatherParameters& w) {
  float2 q = (float2(p.xz) + 0.5) * (2 * M_PI_F / 64.0);
  if (w.flat)
    q.y = 0;
  float t = w.time * 0.01;
  return 0.50 * sin(3 * q.x + 2 * q.y + t) +
         0.30 * sin(5 * q.x - 6 * q.y - 1.3 * t) +
         0.20 * cos(11 * q.x + 4 * q.y + 0.7 * t);
}

// Sample on positive velocity faces. One periodic inflow band is balanced
// by spreading flow half a domain away. Projection supplies vertical motion.
float2 convergingWind(int3 p, constant WeatherParameters& w) {
  bool alongZ = w.convergenceZ && !w.flat;
  float face = float((alongZ ? p.z : p.x) + 1) / CellsAcross;
  float phase = 2 * M_PI_F * (face - w.convergenceCenter * 0.01);
  float fade = 1 - smoothstep(0.0, w.convergenceDepth, (p.y + 0.5) * dx);
  float speed = -w.convergence * sin(phase) * fade;
  return alongZ ? float2(0, speed) : float2(speed, 0);
}

float2 windVector(float speed, float bearing) {
  float angle = bearing * (M_PI_F / 180);
  return -speed * float2(sin(angle), cos(angle));
}
