// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_GEOMETRY_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_GEOMETRY_H_

// Scene D ("Mischung") of the sail background, in pixels of
// empty_workspace_background.png (1774 x 887) and seconds. Shared by the still
// image that Views paints and the moving Core Animation scene, so both agree
// at rest. Kept free of any dependency so a measurement harness can include
// it. Every value mirrors SceneD in
// docs/design/2026-11-17-segel-entwuerfe/project/segel.js; see
// docs/design/2026-11-17-segel-hintergrund-lebendig.md.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "base/containers/span.h"

namespace ahoi::empty_state::sail {

struct Region {
  int x;
  int y;
  int width;
  int height;
};

struct Point {
  float x;
  float y;
};

// sRGB components in [0, 1].
struct Rgb {
  float r;
  float g;
  float b;
};

constexpr Rgb Hex(uint32_t rgb) {
  return {static_cast<float>((rgb >> 16) & 0xff) / 255.0f,
          static_cast<float>((rgb >> 8) & 0xff) / 255.0f,
          static_cast<float>(rgb & 0xff) / 255.0f};
}

inline constexpr double kTau = 6.283185307179586;

// The stage of design D: 111 px of sky above the drawing (1774 x 998, 16:9),
// fitted into the view as a whole.
inline constexpr float kStageSky = 111.0f;

// A stop of the sky behind the drawing: from `y` (drawing pixels) down, the
// colour laid over the surface at `alpha`. Above the first and below the
// last stop the sky holds their colour.
struct SkyStop {
  float y;
  Rgb color;
  float alpha;
};

inline constexpr size_t kSkyStopCount = 6;

// Colours of the light per appearance. The drawing itself keeps the theme's
// ink. Dark is a clear night: moon high up, stars and shooting stars over a
// deep blue sky. Light is a warm sunset: the sun low above the horizon in
// apricot and rose, no stars. Neither draws outlines or rings around its
// body; the light falls off softly (#94 F1 to F4).
struct Palette {
  float drawing_alpha;  // opacity of the line drawing
  Rgb light;            // glow, path of light, glints
  Rgb lit;              // drawn lines where the light falls
  Rgb moon;             // the disc of the moon or the sun
  Rgb halo;
  float halo_alpha;
  float glow_alpha;
  float path_alpha;
  std::array<Rgb, 2> speck;  // glitter, every third speck in speck[1]
  float star_alpha;          // 0: no stars
  // Shooting star: in `light` on dark surfaces; 0: none.
  bool shooting_star_in_ink;
  float shooting_star_alpha;
  // Where the moon or sun stands and how large its light is.
  Point body_center;
  float body_radius;
  float glow_radius;
  float halo_radius;
  // The disc's opacity over the sky.
  float disc_alpha;
  std::array<SkyStop, kSkyStopCount> sky;
};

inline constexpr Palette kDarkPalette{
    .drawing_alpha = 0.36f,
    .light = Hex(0xfff3d8),
    .lit = Hex(0xffffff),
    .moon = Hex(0xfffaf0),
    .halo = Hex(0xaebfe0),
    // A clear night's moon is sharp: no halo, only the faint brightening of
    // the sky right at its rim (user 22 Nov: "scharf, ohne Halo"; review
    // 23 Nov measured a 90 px glow).
    .halo_alpha = 0.0f,
    .glow_alpha = 0.10f,
    .path_alpha = 0.16f,
    .speck = {Hex(0xffffff), Hex(0xffe9b8)},
    .star_alpha = 1.0f,
    .shooting_star_in_ink = false,
    .shooting_star_alpha = 1.0f,
    .body_center = {900.0f, 118.0f},
    .body_radius = 36.0f,
    .glow_radius = 56.0f,
    .halo_radius = 56.0f,
    .disc_alpha = 0.98f,
    // Night: deep blue overhead, a faint pale band at the horizon, dark water.
    .sky = {{{-111.0f, Hex(0x050c24), 0.72f},
             {300.0f, Hex(0x0b1838), 0.55f},
             {640.0f, Hex(0x1b2b52), 0.42f},
             {668.0f, Hex(0x2a3a62), 0.40f},
             {690.0f, Hex(0x0a1530), 0.50f},
             {887.0f, Hex(0x040916), 0.62f}}},
};
inline constexpr Palette kLightPalette{
    .drawing_alpha = 0.5f,
    .light = Hex(0xd9982b),
    .lit = Hex(0xb06f0c),
    .moon = Hex(0xf6c860),
    .halo = Hex(0xe2a53a),
    .halo_alpha = 0.14f,
    .glow_alpha = 0.36f,
    .path_alpha = 0.26f,
    .speck = {Hex(0xffffff), Hex(0xc98a1b)},
    .star_alpha = 0.0f,
    .shooting_star_in_ink = true,
    .shooting_star_alpha = 0.0f,
    // The sun stands low over the horizon, behind the cloud streaks.
    .body_center = {900.0f, 500.0f},
    .body_radius = 44.0f,
    .glow_radius = 170.0f,
    .halo_radius = 600.0f,
    .disc_alpha = 0.97f,
    // Sunset: dusky rose overhead, peach and apricot to a golden horizon;
    // the water mirrors the gold near the horizon and deepens to a dusky
    // blue-violet towards the viewer (22 Nov: a realistic, coherent day).
    .sky = {{{-111.0f, Hex(0xd7c3dc), 0.70f},
             {260.0f, Hex(0xf3c9bd), 0.78f},
             {560.0f, Hex(0xf9c590), 0.86f},
             {668.0f, Hex(0xfdd7a0), 0.92f},
             {690.0f, Hex(0xefc191), 0.80f},
             {887.0f, Hex(0x9d93b4), 0.58f}}},
};

inline const Palette& PaletteFor(bool dark) {
  return dark ? kDarkPalette : kLightPalette;
}

// The sky's colour and alpha at drawing row `y`, linear between its stops.
inline SkyStop SkyAt(const Palette& palette, float y) {
  const auto& sky = palette.sky;
  if (y <= sky.front().y) {
    return sky.front();
  }
  for (size_t i = 1; i < sky.size(); ++i) {
    if (y <= sky[i].y) {
      const float k = (y - sky[i - 1].y) / (sky[i].y - sky[i - 1].y);
      const auto mix = [k](float a, float b) { return a + (b - a) * k; };
      return {y,
              {mix(sky[i - 1].color.r, sky[i].color.r),
               mix(sky[i - 1].color.g, sky[i].color.g),
               mix(sky[i - 1].color.b, sky[i].color.b)},
              mix(sky[i - 1].alpha, sky[i].alpha)};
    }
  }
  return sky.back();
}

// The surface with the sky laid over it at row `y`.
inline Rgb SkyOverSurface(const Palette& palette, Rgb surface, float y) {
  const SkyStop sky = SkyAt(palette, y);
  const auto over = [&](float s, float c) {
    return s * (1 - sky.alpha) + c * sky.alpha;
  };
  return {over(surface.r, sky.color.r), over(surface.g, sky.color.g),
          over(surface.b, sky.color.b)};
}

// Deterministic pseudo random value in [0, 1), as hash() in segel.js.
inline double Hash(double n) {
  const double s = std::sin(n * 127.1 + 311.7) * 43758.5453;
  return s - std::floor(s);
}

inline float SmoothStep(float value, float from, float to) {
  const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// One flash per period: up within `rise`, down within `fall`, dark for the
// rest. `u` is the fraction of the period.
inline double Flash(double u, double rise, double fall) {
  if (u < rise) {
    return u / rise;
  }
  return u < rise + fall ? 1.0 - (u - rise) / fall : 0.0;
}

inline double Fraction(double value) {
  return value - std::floor(value);
}

// ---------------------------------------------------------------------------
// Soft light. Radial falloff of glow() in segel.js: full inside `core`
// (fraction of the radius), 30 % halfway between core and edge, clear at the
// edge of the ellipse with radii (rx, ry).
// ---------------------------------------------------------------------------
struct Glow {
  Point center;
  float rx;
  float ry;
  float alpha;
  float core;
};

// Gradient stops of a glow as (position, alpha factor), positions in [0, 1].
inline std::vector<std::array<float, 2>> GlowStops(float core) {
  std::vector<std::array<float, 2>> stops = {{0.0f, 1.0f}};
  if (core > 0) {
    stops.push_back({core, 1.0f});
  }
  stops.push_back({core + (1.0f - core) * 0.5f, 0.3f});
  stops.push_back({1.0f, 0.0f});
  return stops;
}

inline float GlowAlphaAt(const Glow& glow, float x, float y) {
  const float dx = (x - glow.center.x) / glow.rx;
  const float dy = (y - glow.center.y) / glow.ry;
  const float d = std::sqrt(dx * dx + dy * dy);
  if (d >= 1.0f) {
    return 0.0f;
  }
  const auto stops = GlowStops(glow.core);
  for (size_t i = 1; i < stops.size(); ++i) {
    if (d <= stops[i][0]) {
      const float span = stops[i][0] - stops[i - 1][0];
      const float k = span > 0 ? (d - stops[i - 1][0]) / span : 1.0f;
      return glow.alpha *
             (stops[i - 1][1] + (stops[i][1] - stops[i - 1][1]) * k);
    }
  }
  return 0.0f;
}

// ---------------------------------------------------------------------------
// Cut of the drawing into parts that move separately.
// ---------------------------------------------------------------------------

// Boat: sail, and hull down to its waterline; soft borders.
inline constexpr Region kSailRegion{1250, 200, 365, 460};
inline constexpr int kSailFeather = 16;
inline constexpr Region kHullRegion{1230, 650, 264, 71};
inline constexpr int kHullFeather = 8;

// Two cloud groups with their streaks; soft border of 24 px.
inline constexpr Region kCloudFarRegions[] = {{0, 350, 750, 135},
                                              {540, 530, 320, 32}};
inline constexpr Region kCloudNearRegions[] = {{1590, 495, 184, 60},
                                               {1030, 578, 250, 34}};
inline constexpr int kCloudFeather = 24;

// The water fades in below the horizon, where the swell is still zero.
inline constexpr int kWaterFadeTop = 669;
inline constexpr int kWaterFadeBottom = 678;

// Parts of the drawing in paint order.
enum Part : size_t {
  kStillPart = 0,
  kCloudFarPart,
  kCloudNearPart,
  kWaterPart,
  kHullPart,
  kSailPart,
  kPartCount,
};

// 1 inside `region`, fading to 0 across a band of `feather` on its border.
inline float SoftBox(const Region& region, int feather, float x, float y) {
  const float half = static_cast<float>(feather) / 2.0f;
  const float left = static_cast<float>(region.x);
  const float top = static_cast<float>(region.y);
  const float right = static_cast<float>(region.x + region.width);
  const float bottom = static_cast<float>(region.y + region.height);
  return SmoothStep(x, left - half, left + half) *
         (1.0f - SmoothStep(x, right - half, right + half)) *
         SmoothStep(y, top - half, top + half) *
         (1.0f - SmoothStep(y, bottom - half, bottom + half));
}

// How much of the drawing's pixel at (x, y) belongs to each part. Strokes
// cross part borders, so borders are soft instead of hard cuts. The weights
// add up to 1, so the parts at rest are the drawing.
inline std::array<float, kPartCount> PartWeights(float x, float y) {
  std::array<float, kPartCount> weights{};
  // The sail bellies on its own; the hull takes the rest of the boat.
  const float sail = SoftBox(kSailRegion, kSailFeather, x, y);
  const float boat = std::max(sail, SoftBox(kHullRegion, kHullFeather, x, y));
  weights[kSailPart] = sail;
  weights[kHullPart] = boat - sail;
  float rest = 1.0f - boat;
  const auto cloud = [&](const Region(&regions)[2]) {
    float weight = 0.0f;
    for (const Region& region : regions) {
      weight = std::max(weight, SoftBox(region, kCloudFeather, x, y));
    }
    return weight * rest;
  };
  weights[kCloudFarPart] = cloud(kCloudFarRegions);
  weights[kCloudNearPart] = cloud(kCloudNearRegions);
  rest =
      std::max(0.0f, rest - weights[kCloudFarPart] - weights[kCloudNearPart]);
  weights[kWaterPart] = SmoothStep(y, static_cast<float>(kWaterFadeTop),
                                   static_cast<float>(kWaterFadeBottom)) *
                        rest;
  weights[kStillPart] = rest - weights[kWaterPart];
  return weights;
}

// ---------------------------------------------------------------------------
// Swell: a wave running to the right through the drawn water lines. Between
// the anchor rows the lines are stretched, so nothing tears or doubles.
// ---------------------------------------------------------------------------
inline constexpr std::array<float, 5> kSwellRows = {669, 678, 714, 790, 887};
inline constexpr std::array<float, 5> kSwellAmplitudes = {0, 0, 6, 9.5f, 14};
inline constexpr double kSwellLength = 820;
inline constexpr double kSwellPeriod = 5.6;
inline constexpr double kSwellSway = 6;
inline constexpr double kSwellHarmonic = 0.22;
inline constexpr double kSwellHarmonicPhase = 1.7;
// The wave reaches deeper rows a little later (radians per pixel).
inline constexpr double kSwellDepthLag = 0.0035;

inline double SwellAmplitude(double y) {
  for (size_t i = 1; i < kSwellRows.size(); ++i) {
    if (y <= kSwellRows[i]) {
      const double from = kSwellRows[i - 1];
      const double k = std::max(0.0, (y - from) / (kSwellRows[i] - from));
      return kSwellAmplitudes[i - 1] +
             (kSwellAmplitudes[i] - kSwellAmplitudes[i - 1]) * k;
    }
  }
  return kSwellAmplitudes.back();
}

inline double SwellPhase(double x, double y, double t) {
  return kTau * (x / kSwellLength - t / kSwellPeriod) -
         kSwellDepthLag * (y - kSwellRows[0]);
}

// Cross sea (#94 F6): a shorter wave against the swell, twice per swell
// period, so the water never moves as one sheet.
inline constexpr double kChop = 0.3;
inline constexpr double kChopLength = 340;

inline double ChopPhase(double x, double y, double t) {
  return kTau * (x / kChopLength + 2 * t / kSwellPeriod) +
         0.011 * (y - kSwellRows[0]);
}

// Vertical displacement of the water at (x, y).
inline double SwellDy(double x, double y, double t) {
  const double phase = SwellPhase(x, y, t);
  return SwellAmplitude(y) *
         (std::sin(phase) +
          kSwellHarmonic * std::sin(2 * phase + kSwellHarmonicPhase) +
          kChop * std::sin(ChopPhase(x, y, t)));
}

// Horizontal sway: the water at x shows the drawing from x + SwellDx.
inline double SwellDx(double x, double t) {
  return kSwellSway * std::cos(SwellPhase(x, kSwellRows[2], t));
}

// Water tiles: columns of kWaveColumnWidth over the bands between the rows
// 669, 714, 790 and 887. Each tile is mapped onto the quad that the swell
// makes of its corners.
inline constexpr int kWaveColumnWidth = 64;
inline constexpr std::array<int, 4> kWaveBandEdges = {669, 714, 790, 887};

// ---------------------------------------------------------------------------
// Boat: rides the swell at its pivot and leans with the slope of the water.
// ---------------------------------------------------------------------------
inline constexpr Point kBoatPivot{1365.0f, 708.0f};
inline constexpr Point kBoatBow{1486.0f, 707.0f};
inline constexpr Point kBoatRidePoint{1365.0f, 714.0f};
inline constexpr std::array<Point, 5> kHull = {
    {{1238, 683}, {1488, 676}, {1492, 689}, {1477, 721}, {1248, 714}}};
inline constexpr double kBoatHeave = 2.2;
inline constexpr double kBoatLean = 2.6;
inline constexpr double kWindRoll = 0.045;  // radians
inline constexpr double kWindPeriod = 7.3;
inline constexpr double kBoatDrift = 26;
inline constexpr double kBoatDriftPeriod = 19;

struct Pose {
  double x = 0;
  double y = 0;
  double roll = 0;  // radians, clockwise on screen
};

// Heave and lean from the swell alone, without wind and drift.
inline Pose WavePose(double t) {
  const double x = kBoatRidePoint.x, y = kBoatRidePoint.y;
  const double slope = (SwellDy(x + 24, y, t) - SwellDy(x - 24, y, t)) / 48;
  return {0, SwellDy(x, y, t) * kBoatHeave, std::atan(slope) * kBoatLean};
}

inline double WindRoll(double t) {
  return kWindRoll * std::sin(kTau * t / kWindPeriod);
}

inline double BoatDrift(double t) {
  return kBoatDrift * std::sin(kTau * t / kBoatDriftPeriod);
}

// A slow camera drift over the whole drawing (22 Nov), in drawing pixels; 0
// at rest, so the still image stays the drawing.
inline constexpr double kCameraDriftX = 12;
inline constexpr double kCameraDriftXPeriod = 23;
inline constexpr double kCameraDriftY = 5;
inline constexpr double kCameraDriftYPeriod = 16;

inline Pose RidePose(double t) {
  Pose pose = WavePose(t);
  pose.x = BoatDrift(t);
  pose.roll += WindRoll(t);
  return pose;
}

// Where a point of the boat at rest is in `pose`.
inline Point BoatPoint(const Pose& pose, Point p) {
  const double dx = p.x - kBoatPivot.x, dy = p.y - kBoatPivot.y;
  const double c = std::cos(pose.roll), s = std::sin(pose.roll);
  return {static_cast<float>(kBoatPivot.x + pose.x + dx * c - dy * s),
          static_cast<float>(kBoatPivot.y + pose.y + dx * s + dy * c)};
}

// ---------------------------------------------------------------------------
// Wind in the sails (#94 F5): gusts fill the sails and heel the boat; between
// them the leech of the mainsail flutters. Gust(0) is 0 and the sails are
// then exactly the drawing, so the rest picture stays the drawing.
// ---------------------------------------------------------------------------
inline constexpr double kGustLoop = 11.2;
inline constexpr double kFlutterPeriod = kGustLoop / 24;

// About -0.9 (lull) .. 0.9 (gust), mean 0; a long gust and a short one per
// loop.
inline double Gust(double t) {
  const double a = kTau * t / kGustLoop;
  return 0.62 * std::sin(a) + 0.38 * std::sin(2 * a);
}

// Mast, head, foot and the outer edges of mainsail and jib in the drawing.
inline constexpr float kSailMastX = 1438;
inline constexpr float kSailHeadY = 228;
inline constexpr float kSailFootY = 652;
inline constexpr float kSailLeechX = 1604;
inline constexpr float kJibLuffX = 1280;
// The cloth's own motion must read apart from the hull's heel (review
// 23 Nov: "Segel bewegen sich nicht"), so belly and flutter are several
// pixels at any fitted size.
inline constexpr double kSailBelly = 24;  // px at full gust
inline constexpr double kSailTwist = 10;  // head falls off in a gust
inline constexpr double kJibBelly = 13;
inline constexpr double kLeechFlutter = 7;
inline constexpr double kHeel = 0.07;  // radians at full gust

// Sideways displacement of the sails at drawing pixel (x, y): zero at the
// mast, at the head and along the foot, largest in the belly.
inline double SailDx(double x, double y, double t) {
  const double v =
      std::clamp((y - kSailHeadY) / (kSailFootY - kSailHeadY), 0.0, 1.0);
  const double height = std::sin(kTau / 2 * v);
  const double gust = Gust(t);
  if (x >= kSailMastX) {
    const double u =
        std::clamp((x - kSailMastX) / (kSailLeechX - kSailMastX), 0.0, 1.2);
    const double belly = std::sin(kTau / 2 * std::min(u, 1.0) * 0.82);
    // The leech flutters most in a lull, travelling up the sail.
    const double flutter =
        kLeechFlutter * SmoothStep(static_cast<float>(u), 0.65f, 1.0f) *
        (0.55 - 0.45 * gust) * std::sin(kTau * (t / kFlutterPeriod - 2.5 * v));
    return height * (kSailBelly * gust * belly +
                     kSailTwist * gust * (1 - v) * std::min(u, 1.0) + flutter);
  }
  const double u =
      std::clamp((kSailMastX - x) / (kSailMastX - kJibLuffX), 0.0, 1.0);
  return -kJibBelly * gust * std::sin(kTau / 2 * u) * height;
}

// Sail tiles: a grid over the sail region with its feather.
inline constexpr int kSailColumns = 7;
inline constexpr int kSailRows = 7;

// The boat heels with each gust, about its pivot at the waterline.
inline double HeelRoll(double t) {
  return kHeel * Gust(t);
}

// Spray every time the bow comes down.
inline constexpr double kSplashAt = kSwellPeriod * 0.54;

// Clouds drift to and fro: -amount * sin(2 pi t / period).
inline constexpr double kCloudFarDrift = 34;
inline constexpr double kCloudFarPeriod = 44;
inline constexpr double kCloudNearDrift = 24;
inline constexpr double kCloudNearPeriod = 31;

// ---------------------------------------------------------------------------
// Moon (dark) or sun (light) with glow and halo, and its path of light on the
// water. No rings and no edge line (#94 F1); the disc itself is sharp, with
// the moon's surface (sail_scene_body.h, 22 Nov). The palette places the
// body; the moon of design D stands here.
// ---------------------------------------------------------------------------
inline constexpr Point kMoonCenter{900.0f, 118.0f};
inline constexpr float kMoonGlowCore = 0.2f;
// The glow breathes by 16 %.
inline constexpr double kMoonBreathPeriod = 7;
inline constexpr double kMoonBreath = 0.16;

// The path of light on the water, in the palette's path alpha (the second
// ellipse at 1.3 times it). It shimmers by 18 %.
inline Glow PathGlow(size_t i, float path_alpha) {
  return i == 0 ? Glow{{900, 800}, 200, 125, path_alpha, 0}
                : Glow{{900, 710}, 76, 34, path_alpha * 1.3f, 0};
}
inline constexpr double kShimmerPeriod = 3.3;
inline constexpr double kShimmer = 0.18;

// Where the drawn lines are lit, in the palette's lit colour: under the
// moon's path of light. Union of two glows as in segel.js (source-over).
inline constexpr std::array<Glow, 2> kLitGlows = {
    {{{900, 800}, 186, 128, 0.85f, 0.2f}, {{900, 708}, 66, 30, 0.85f, 0.2f}}};

inline float LitMaskAt(float x, float y) {
  float alpha = 0;
  for (const Glow& glow : kLitGlows) {
    const float a = GlowAlphaAt(glow, x, y);
    alpha = a + alpha * (1 - a);
  }
  return alpha;
}

// ---------------------------------------------------------------------------
// Glints: 70 stretches of the drawn water lines that flash, 44 of them in the
// path of light. [x, y, under the moon]
// ---------------------------------------------------------------------------
}  // namespace ahoi::empty_state::sail

#include "ahoi/browser/ui/empty_state/sail_scene_sky_geometry.h"

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_GEOMETRY_H_
