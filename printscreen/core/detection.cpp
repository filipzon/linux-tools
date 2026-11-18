#include "detection.h"

#include <stdexcept>

namespace {
constexpr std::size_t kMaxDetectionTraceSteps = 384;

void AddTraceStep(std::vector<DetectionStep>* trace, DetectionStep step, bool keep_when_full = false) {
  if (trace == nullptr) {
    return;
  }
  if (trace->size() < kMaxDetectionTraceSteps) {
    trace->push_back(step);
  } else if (keep_when_full) {
    trace->back() = step;
  }
}
}  // namespace

ImageData LoadImage(SDL_Surface* surface) {
  if (surface == nullptr) {
    throw std::runtime_error("SDL_LoadBMP returned null surface");
  }

  SDL_Surface* converted = SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_RGBA32, 0);
  if (converted == nullptr) {
    throw std::runtime_error(std::string("SDL_ConvertSurfaceFormat failed: ") + SDL_GetError());
  }

  ImageData image;
  image.width = converted->w;
  image.height = converted->h;

  const std::size_t pixel_count =
      static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height);
  image.rgb.resize(pixel_count * 4U);
  image.pixels.resize(pixel_count);

  if (SDL_LockSurface(converted) != 0) {
    SDL_FreeSurface(converted);
    throw std::runtime_error(std::string("SDL_LockSurface failed: ") + SDL_GetError());
  }

  const auto* src = static_cast<const std::uint8_t*>(converted->pixels);
  for (int y = 0; y < image.height; ++y) {
    const auto* row = src + static_cast<std::size_t>(y) * static_cast<std::size_t>(converted->pitch);
    for (int x = 0; x < image.width; ++x) {
      const std::size_t pixel_index =
          static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x);
      const std::size_t rgba_index = pixel_index * 4U;
      image.rgb[rgba_index] = row[static_cast<std::size_t>(x) * 4U];
      image.rgb[rgba_index + 1] = row[static_cast<std::size_t>(x) * 4U + 1];
      image.rgb[rgba_index + 2] = row[static_cast<std::size_t>(x) * 4U + 2];
      image.rgb[rgba_index + 3] = row[static_cast<std::size_t>(x) * 4U + 3];

      image.pixels[pixel_index] = static_cast<ColorKey>(image.rgb[rgba_index]) |
                                  (static_cast<ColorKey>(image.rgb[rgba_index + 1]) << 8U) |
                                  (static_cast<ColorKey>(image.rgb[rgba_index + 2]) << 16U) |
                                  (static_cast<ColorKey>(image.rgb[rgba_index + 3]) << 24U);
    }
  }

  SDL_UnlockSurface(converted);
  SDL_FreeSurface(converted);
  return image;
}

bool VerticalProbeUniform(const ImageData& image, int x, int center_y, ColorKey* color_out) {
  if (!image.InBounds(x, center_y - 1) || !image.InBounds(x, center_y + 1)) {
    return false;
  }

  const ColorKey probe_color = image.PixelKey(x, center_y - 1);
  if (image.PixelKey(x, center_y) != probe_color || image.PixelKey(x, center_y + 1) != probe_color) {
    return false;
  }

  *color_out = probe_color;
  return true;
}

bool HorizontalProbeUniform(const ImageData& image, int center_x, int y, ColorKey* color_out) {
  if (!image.InBounds(center_x - 1, y) || !image.InBounds(center_x + 1, y)) {
    return false;
  }

  const ColorKey probe_color = image.PixelKey(center_x - 1, y);
  if (image.PixelKey(center_x, y) != probe_color || image.PixelKey(center_x + 1, y) != probe_color) {
    return false;
  }

  *color_out = probe_color;
  return true;
}

IntRange VerticalRun(const ImageData& image, int x, int center_y, ColorKey color) {
  if (!image.InBounds(x, center_y) || image.PixelKey(x, center_y) != color) {
    return {};
  }

  IntRange range{center_y, center_y};
  while (range.min > 0 && image.PixelKey(x, range.min - 1) == color) {
    --range.min;
  }
  while (range.max + 1 < image.height && image.PixelKey(x, range.max + 1) == color) {
    ++range.max;
  }
  return range;
}

IntRange HorizontalRun(const ImageData& image, int center_x, int y, ColorKey color) {
  if (!image.InBounds(center_x, y) || image.PixelKey(center_x, y) != color) {
    return {};
  }

  IntRange range{center_x, center_x};
  while (range.min > 0 && image.PixelKey(range.min - 1, y) == color) {
    --range.min;
  }
  while (range.max + 1 < image.width && image.PixelKey(range.max + 1, y) == color) {
    ++range.max;
  }
  return range;
}

bool RunCovers(const IntRange& range, int min_value, int max_value) {
  return range.valid() && range.min <= min_value && range.max >= max_value;
}

bool StartsFromSolidCenter3x3(const ImageData& image, int center_x, int center_y, ColorKey color) {
  for (int y = center_y - 1; y <= center_y + 1; ++y) {
    for (int x = center_x - 1; x <= center_x + 1; ++x) {
      if (!image.InBounds(x, y) || image.PixelKey(x, y) != color) {
        return false;
      }
    }
  }
  return true;
}

SearchPhase DetermineSearchPhase(const ImageData& image, int center_x, int center_y) {
  SearchPhase phase{center_x - 1, center_x + 1, center_y - 1, center_y + 1};
  const ColorKey center_color = image.PixelKey(center_x, center_y);
  if (!StartsFromSolidCenter3x3(image, center_x, center_y, center_color)) {
    return phase;
  }

  const IntRange horizontal_run = HorizontalRun(image, center_x, center_y, center_color);
  const IntRange vertical_run = VerticalRun(image, center_x, center_y, center_color);
  phase.left_probe_start = horizontal_run.min - 1;
  phase.right_probe_start = horizontal_run.max + 1;
  phase.top_probe_start = vertical_run.min - 1;
  phase.bottom_probe_start = vertical_run.max + 1;
  return phase;
}

int FindHorizontalEdge(const ImageData& image,
                       int center_x,
                       int start_y,
                       int limit_y,
                       int left_x,
                       int right_x,
                       int step_y,
                       ColorKey color,
                       std::vector<CachedProbeRun>* horizontal_cache,
                       std::vector<DetectionStep>* trace,
                       DetectionStepKind step_kind,
                       const std::function<bool()>& should_cancel) {
  (void)horizontal_cache;

  if ((step_y < 0 && start_y < limit_y) || (step_y > 0 && start_y > limit_y) || step_y == 0) {
    return -1;
  }

  for (int y = start_y;; y += step_y) {
    if (should_cancel && should_cancel()) return -1;
    AddTraceStep(trace, {step_kind, left_x, y, right_x, y});
    ColorKey probe_color = 0;
    if (HorizontalProbeUniform(image, center_x, y, &probe_color) && probe_color == color) {
      const IntRange run = HorizontalRun(image, center_x, y, color);
      if (RunCovers(run, left_x, right_x)) {
        return y;
      }
    }

    if (y == limit_y) {
      break;
    }
  }

  return -1;
}

RectDetection DetectFromQuartet(const ImageData& image,
                                int center_x,
                                int center_y,
                                const SearchPhase& phase,
                                std::vector<CachedProbeRun>* vertical_cache,
                                std::vector<CachedProbeRun>* horizontal_cache,
                                std::vector<DetectionStep>* trace,
                                const std::function<bool()>& should_cancel) {
  (void)vertical_cache;

  for (int left_x = phase.left_probe_start; left_x >= 0; --left_x) {
    if (should_cancel && should_cancel()) return {};
    AddTraceStep(trace, {DetectionStepKind::LeftProbe, left_x, center_y - 1,
                         left_x, center_y + 1});
    ColorKey color = 0;
    if (!VerticalProbeUniform(image, left_x, center_y, &color)) {
      continue;
    }

    const IntRange left_run = VerticalRun(image, left_x, center_y, color);
    if (!left_run.valid()) {
      continue;
    }

    for (int right_x = phase.right_probe_start; right_x < image.width; ++right_x) {
      if (should_cancel && should_cancel()) return {};
      if (left_x >= right_x) {
        continue;
      }

      AddTraceStep(trace, {DetectionStepKind::RightProbe, right_x, center_y - 1,
                           right_x, center_y + 1});

      ColorKey right_color = 0;
      if (!VerticalProbeUniform(image, right_x, center_y, &right_color) || right_color != color) {
        continue;
      }

      const IntRange right_run = VerticalRun(image, right_x, center_y, color);
      if (!right_run.valid()) {
        continue;
      }

      const int min_y = left_run.min > right_run.min ? left_run.min : right_run.min;
      const int max_y = left_run.max < right_run.max ? left_run.max : right_run.max;
      if (min_y >= center_y || max_y <= center_y) {
        continue;
      }

      const int top_y =
          FindHorizontalEdge(image, center_x, phase.top_probe_start, min_y, left_x, right_x, -1, color,
                             horizontal_cache, trace, DetectionStepKind::TopProbe, should_cancel);
      if (should_cancel && should_cancel()) return {};
      if (top_y < 0) {
        continue;
      }

      const int bottom_y =
          FindHorizontalEdge(image, center_x, phase.bottom_probe_start, max_y, left_x, right_x, 1, color,
                             horizontal_cache, trace, DetectionStepKind::BottomProbe, should_cancel);
      if (should_cancel && should_cancel()) return {};
      if (bottom_y < 0) {
        continue;
      }

      AddTraceStep(trace, {DetectionStepKind::Match, left_x, top_y, right_x, bottom_y}, true);
      return {true, SDL_Rect{left_x, top_y, right_x - left_x + 1, bottom_y - top_y + 1}};
    }
  }

  return {};
}

RectDetection DetectRectangle(const ImageData& image, int center_x, int center_y,
                              std::vector<DetectionStep>* trace,
                              const std::function<bool()>& should_cancel) {
  if (trace != nullptr) {
    trace->clear();
  }
  if (!image.InBounds(center_x, center_y) || center_x <= 0 || center_x >= image.width - 1 ||
      center_y <= 0 || center_y >= image.height - 1) {
    return {};
  }

  std::vector<CachedProbeRun> vertical_cache;
  std::vector<CachedProbeRun> horizontal_cache;
  const SearchPhase phase = DetermineSearchPhase(image, center_x, center_y);
  if (trace != nullptr) {
    AddTraceStep(trace, {DetectionStepKind::Center, center_x, center_y, center_x, center_y});
    AddTraceStep(trace, {DetectionStepKind::InitialHorizontalRun, phase.left_probe_start + 1,
                         center_y, phase.right_probe_start - 1, center_y});
    AddTraceStep(trace, {DetectionStepKind::InitialVerticalRun, center_x,
                         phase.top_probe_start + 1, center_x, phase.bottom_probe_start - 1});
  }
  return DetectFromQuartet(image, center_x, center_y, phase, &vertical_cache, &horizontal_cache,
                           trace, should_cancel);
}
