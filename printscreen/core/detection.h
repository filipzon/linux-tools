#ifndef DETECTION_H
#define DETECTION_H
#include <cstring>
#include <SDL2/SDL.h>
#include <cstdint>
#include <functional>
#include <vector>

using ColorKey = std::uint32_t;

struct ImageData {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgb;
  std::vector<ColorKey> pixels;

  bool InBounds(int x, int y) const {
    return x >= 0 && x < width && y >= 0 && y < height;
  }

  ColorKey PixelKey(int x, int y) const {
    return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                  static_cast<std::size_t>(x)];
  }
};

struct IntRange {
  int min = 1;
  int max = 0;

  bool valid() const { return min <= max; }
};

struct RectDetection {
  bool found = false;
  SDL_Rect rect{0, 0, 0, 0};
};

enum class DetectionStepKind {
  Center,
  InitialHorizontalRun,
  InitialVerticalRun,
  LeftProbe,
  RightProbe,
  TopProbe,
  BottomProbe,
  Match,
};

// A line in image coordinates showing one operation performed by the detector.
struct DetectionStep {
  DetectionStepKind kind = DetectionStepKind::Center;
  int x1 = 0;
  int y1 = 0;
  int x2 = 0;
  int y2 = 0;
};

struct SearchPhase {
  int left_probe_start = 0;
  int right_probe_start = 0;
  int top_probe_start = 0;
  int bottom_probe_start = 0;
};

struct CachedProbeRun {
  int axis = 0;
  IntRange range;
  ColorKey color = 0;
};

ImageData LoadImage(SDL_Surface* surface);

bool VerticalProbeUniform(const ImageData& image, int x, int center_y, ColorKey* color_out);

bool HorizontalProbeUniform(const ImageData& image, int center_x, int y, ColorKey* color_out);

IntRange VerticalRun(const ImageData& image, int x, int center_y, ColorKey color);

IntRange HorizontalRun(const ImageData& image, int center_x, int y, ColorKey color);

bool RunCovers(const IntRange& range, int min_value, int max_value);

bool StartsFromSolidCenter3x3(const ImageData& image, int center_x, int center_y, ColorKey color);

SearchPhase DetermineSearchPhase(const ImageData& image, int center_x, int center_y);

int FindHorizontalEdge(const ImageData& image,
                       int center_x,
                       int start_y,
                       int limit_y,
                       int left_x,
                       int right_x,
                       int step_y,
                       ColorKey color,
                       std::vector<CachedProbeRun>* horizontal_cache,
                       std::vector<DetectionStep>* trace = nullptr,
                       DetectionStepKind step_kind = DetectionStepKind::TopProbe,
                       const std::function<bool()>& should_cancel = {});

RectDetection DetectFromQuartet(const ImageData& image,
                                int center_x,
                                int center_y,
                                const SearchPhase& phase,
                                std::vector<CachedProbeRun>* vertical_cache,
                                std::vector<CachedProbeRun>* horizontal_cache,
                                std::vector<DetectionStep>* trace = nullptr,
                                const std::function<bool()>& should_cancel = {});

RectDetection DetectRectangle(const ImageData& image,
                              int center_x,
                              int center_y,
                              std::vector<DetectionStep>* trace = nullptr,
                              const std::function<bool()>& should_cancel = {});

#endif
