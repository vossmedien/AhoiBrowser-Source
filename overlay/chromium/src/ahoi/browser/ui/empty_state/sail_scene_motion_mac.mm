// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#import "ahoi/browser/ui/empty_state/sail_scene_motion_mac.h"

#include <array>

namespace ahoi::empty_state::sail {

NSValue* TransformValue(const CATransform3D& transform) {
  return [NSValue valueWithCATransform3D:transform];
}

NSValue* PointValue(Point point) {
  return [NSValue valueWithPoint:NSMakePoint(point.x, point.y)];
}

CALayer* Group() {
  CALayer* layer = [CALayer layer];
  layer.allowsGroupOpacity = NO;
  return layer;
}

CALayer* ImageLayer(id contents, CGRect frame, float opacity) {
  CALayer* layer = [CALayer layer];
  layer.contents = contents;
  layer.frame = frame;
  layer.opacity = opacity;
  return layer;
}

CGRect Frame(const AlphaImage& image, CGPoint origin) {
  return CGRectMake(image.x - origin.x, image.y - origin.y, image.width,
                    image.height);
}

CAShapeLayer* ShapeLayer(CGPathRef path,
                         CGColorRef fill,
                         CGColorRef stroke,
                         CGFloat width) {
  CAShapeLayer* layer = [CAShapeLayer layer];
  layer.path = path;
  layer.fillColor = fill;
  layer.strokeColor = stroke;
  layer.lineWidth = width;
  layer.lineCap = kCALineCapRound;
  layer.lineJoin = kCALineJoinRound;
  layer.contentsScale = 2;
  return layer;
}

CATransform3D TileTransform(const WaterTile& tile, double t) {
  const std::array<Point, 4> corners = {
      {{static_cast<float>(tile.left), static_cast<float>(tile.top)},
       {static_cast<float>(tile.right), static_cast<float>(tile.top)},
       {static_cast<float>(tile.right), static_cast<float>(tile.bottom)},
       {static_cast<float>(tile.left), static_cast<float>(tile.bottom)}}};
  std::array<Point, 4> moved;
  for (size_t i = 0; i < 4; ++i) {
    const double x = corners[i].x - SwellDx(corners[i].x, t);
    const double y = corners[i].y + SwellDy(x, corners[i].y, t);
    moved[i] = {static_cast<float>(x - tile.left),
                static_cast<float>(y - tile.top)};
  }
  return QuadTransform(tile.right - tile.left, tile.bottom - tile.top, moved);
}

CATransform3D SailTileTransform(const WaterTile& tile, double t) {
  const std::array<Point, 4> corners = {
      {{static_cast<float>(tile.left), static_cast<float>(tile.top)},
       {static_cast<float>(tile.right), static_cast<float>(tile.top)},
       {static_cast<float>(tile.right), static_cast<float>(tile.bottom)},
       {static_cast<float>(tile.left), static_cast<float>(tile.bottom)}}};
  std::array<Point, 4> moved;
  for (size_t i = 0; i < 4; ++i) {
    moved[i] = {static_cast<float>(corners[i].x - tile.left +
                                   SailDx(corners[i].x, corners[i].y, t)),
                static_cast<float>(corners[i].y - tile.top)};
  }
  return QuadTransform(tile.right - tile.left, tile.bottom - tile.top, moved);
}

CATransform3D RideTransform(double t) {
  const Pose pose = WavePose(t);
  return CATransform3DConcat(CATransform3DMakeRotation(pose.roll, 0, 0, 1),
                             CATransform3DMakeTranslation(0, pose.y, 0));
}

}  // namespace ahoi::empty_state::sail
