// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_SKY_GEOMETRY_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_SKY_GEOMETRY_H_

#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"

#include "base/containers/span.h"

namespace ahoi::empty_state::sail {
struct GlintSpot {
  int x;
  int y;
  bool cone;
};

inline constexpr GlintSpot kGlintSpots[] = {
    {892, 831, 1},  {802, 826, 1},  {930, 710, 1},  {969, 830, 1},
    {913, 852, 1},  {852, 785, 1},  {951, 781, 1},  {940, 831, 1},
    {873, 853, 1},  {906, 709, 1},  {863, 830, 1},  {793, 850, 1},
    {917, 785, 1},  {873, 786, 1},  {891, 737, 1},  {838, 852, 1},
    {840, 829, 1},  {890, 853, 1},  {934, 783, 1},  {894, 787, 1},
    {872, 738, 1},  {908, 736, 1},  {914, 831, 1},  {773, 849, 1},
    {784, 824, 1},  {853, 852, 1},  {825, 789, 1},  {1011, 827, 1},
    {1015, 845, 1}, {942, 851, 1},  {829, 783, 1},  {842, 739, 1},
    {808, 789, 1},  {984, 848, 1},  {989, 782, 1},  {967, 779, 1},
    {985, 829, 1},  {960, 850, 1},  {815, 851, 1},  {1037, 842, 1},
    {985, 776, 1},  {825, 828, 1},  {857, 739, 1},  {758, 848, 1},
    {297, 696, 0},  {1547, 778, 0}, {652, 804, 0},  {434, 760, 0},
    {154, 754, 0},  {555, 718, 0},  {616, 797, 0},  {1209, 763, 0},
    {249, 800, 0},  {1632, 842, 0}, {1575, 762, 0}, {305, 786, 0},
    {1307, 743, 0}, {1369, 789, 0}, {378, 700, 0},  {644, 714, 0},
    {144, 728, 0},  {1601, 799, 0}, {1118, 728, 0}, {471, 703, 0},
    {1574, 726, 0}, {1521, 776, 0}, {675, 724, 0},  {652, 721, 0},
    {719, 760, 0},  {118, 733, 0}};

struct Glint {
  GlintSpot spot;
  double period;
  double offset;
  float peak;
  float radius;  // of the lit stretch of line
};

inline constexpr double kGlintRise = 0.14;
inline constexpr double kGlintFall = 0.42;

inline Glint GlintAt(size_t i) {
  const GlintSpot& spot = base::span(kGlintSpots)[i];
  const double n = static_cast<double>(i);
  return {spot, 1.9 + 2.1 * Hash(n + 7), 9 * Hash(n + 31),
          spot.cone ? 1.0f : 0.8f, spot.cone ? 18.0f : 14.0f};
}

inline double GlintLevel(const Glint& glint, double t) {
  return glint.peak * Flash(Fraction((t + glint.offset) / glint.period),
                            kGlintRise, kGlintFall);
}

// ---------------------------------------------------------------------------
// Glitter: 170 small specks of light in the cone below the moon, larger and
// wider spread towards the viewer, with a wave of light running towards them.
// ---------------------------------------------------------------------------
struct Speck {
  double u;  // depth, 0 at the horizon
  double g;  // sideways, -1 .. 1
  float x;
  float y;
  float len;
  float thick;
  double period;
  double offset;
  int tone;
};

inline constexpr int kSpeckCount = 170;
inline constexpr double kSpeckWavePeriod = 3.6;

inline std::vector<Speck> Specks() {
  std::vector<Speck> specks;
  specks.reserve(kSpeckCount);
  for (int i = 0; i < kSpeckCount; ++i) {
    const double u = std::pow(Hash(i * 5 + 1), 1.25);
    const double g =
        (Hash(i * 5 + 2) + Hash(i * 5 + 3) + Hash(i * 5 + 7) - 1.5) / 1.5;
    specks.push_back(
        {u, g, static_cast<float>(kMoonCenter.x + g * (10 + u * 170)),
         static_cast<float>(683 + u * 198), static_cast<float>(2 + u * 6),
         static_cast<float>(0.8 + u * 0.9), 0.9 + 1.9 * Hash(i * 5 + 4),
         7 * Hash(i * 5 + 5), i % 3 == 0 ? 1 : 0});
  }
  return specks;
}

// Strength of a speck before its flash; at rest only tone 1 stays, at half.
inline double SpeckWeight(const Speck& speck) {
  return 1 - 0.5 * speck.g * speck.g;
}
inline constexpr double kSpeckRestLevel = 0.5;

// ---------------------------------------------------------------------------
// Stars (dark only), shooting star and gulls in the sky. The sky reaches
// 111 px above the drawing (negative y).
// ---------------------------------------------------------------------------
struct Star {
  float x;
  float y;
  float size;
  double period;
  double offset;
};

inline std::vector<Star> Stars() {
  std::vector<Star> stars;
  for (int i = 0; stars.size() < 16 && i < 80; ++i) {
    const double x = 40 + 1690 * Hash(i * 3 + 1);
    const double y = -98 + 330 * Hash(i * 3 + 2);
    if (std::hypot(x - kMoonCenter.x, y - kMoonCenter.y) < 200 ||
        (x > 1380 && y > 190)) {
      continue;
    }
    stars.push_back({static_cast<float>(x), static_cast<float>(y),
                     static_cast<float>(2.5 + 3.5 * Hash(i * 3 + 3)),
                     2.6 + 3.4 * Hash(i + 40), 5 * Hash(i + 60)});
  }
  return stars;
}

// Twinkle level of a star; the rest picture holds 0.6.
inline double StarLevel(const Star& star, double t) {
  return std::pow(0.5 + 0.5 * std::sin(kTau * (t + star.offset) / star.period),
                  1.5);
}
inline constexpr double kStarRestLevel = 0.6;

// Four-pointed drawn star of `size` around the origin: eight corners.
inline std::array<Point, 8> SparkleCorners(float size) {
  const float q = size * 0.17f;
  return {{{0, -size},
           {q, -q},
           {size, 0},
           {q, q},
           {0, size},
           {-q, q},
           {-size, 0},
           {-q, -q}}};
}

// One shooting star every kShootingStarPeriod, 0.8 s long, each on its own
// track. Head and tail in drawing pixels.
inline constexpr double kShootingStarPeriod = 9;
inline constexpr double kShootingStarDelay = 1.2;
inline constexpr double kShootingStarDuration = 0.8;
inline constexpr double kShootingStarRun = 620;
inline constexpr double kShootingStarTail = 180;
inline constexpr Point kShootingStarDirection{0.928f, 0.371f};

struct ShootingStar {
  bool visible = false;
  Point head;
  double tail = 0;
  double level = 0;  // brightness 0 .. 1
};

inline ShootingStar ShootingStarAt(double t) {
  const double cycle = std::floor(t / kShootingStarPeriod);
  const double age = (t - cycle * kShootingStarPeriod - kShootingStarDelay) /
                     kShootingStarDuration;
  ShootingStar star;
  if (age <= 0 || age >= 1) {
    return star;
  }
  const double sx = 250 + 700 * Hash(cycle + 3);
  const double sy = -85 + 60 * Hash(cycle + 5);
  const double run = kShootingStarRun * (1 - std::pow(1 - age, 2));
  star.visible = true;
  star.head = {static_cast<float>(sx + run * kShootingStarDirection.x),
               static_cast<float>(sy + run * kShootingStarDirection.y)};
  star.tail = std::min(run, kShootingStarTail);
  star.level = std::sin(kTau / 2 * age);
  return star;
}

// Gulls cross the sky from left to right, beating their wings and gliding in
// turns.
struct Gull {
  float y;
  float span;  // half span
  double period;
  double offset;
  double bob;
};

inline constexpr Gull kGulls[] = {{168, 26, 30, 7.5, 9.5},
                                  {112, 19, 30, 9.6, 8.1},
                                  {30, 15, 41, 22, 11}};
// Beat and glide alternate every kGullFlapCycle; eight beats fit into one
// cycle (0.9125 s, segel.js 0.95 s) so the wings loop seamlessly.
inline constexpr double kGullFlapCycle = 7.3;
inline constexpr double kGullBeat = kGullFlapCycle / 8;
inline constexpr float kGullLineWidth = 1.8f;

inline double GullX(const Gull& gull, double t) {
  return -120 + (1774 + 240) * Fraction((t + gull.offset) / gull.period);
}

inline double GullY(const Gull& gull, size_t i, double t) {
  return gull.y + 20 * std::sin(kTau * t / gull.bob + static_cast<double>(i));
}

// Gulls bank into their climbs and dives (radians).
inline double GullBank(const Gull& gull, size_t i, double t) {
  return 0.16 * std::cos(kTau * t / gull.bob + static_cast<double>(i));
}

// How far the wing tips are raised.
inline double GullLift(const Gull& gull, size_t i, double t) {
  const double n = static_cast<double>(i);
  const double beat = std::sin(kTau * t / kGullBeat + n * 2);
  const double flapping = SmoothStep(
      static_cast<float>(std::sin(kTau * t / kGullFlapCycle + n)), -0.2f, 0.5f);
  return gull.span * (0.15 + 0.5 * beat * flapping + 0.12 * (1 - flapping));
}


}  // namespace ahoi::empty_state::sail

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_SKY_GEOMETRY_H_
