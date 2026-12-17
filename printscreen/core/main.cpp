#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_syswm.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "detection.h"

#include <cerrno>
#include <cstring>
#include <chrono>
#include <fstream>
#include <signal.h>
#include <spawn.h>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>

extern char** environ;


struct DisplayWindow {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    Uint32 windowId = 0;
    std::string outputName;
    SDL_Rect displayBounds{0, 0, 0, 0};
    SDL_Rect imageBounds{0, 0, 0, 0};
    ImageData image;
    SDL_Rect selection{0, 0, 0, 0};
    SDL_Rect pendingSelection{0, 0, 0, 0};
    bool hasPendingSelection = false;
    std::vector<DetectionStep> detectionTrace;
    std::size_t visibleDetectionSteps = 0;
    Uint32 nextDetectionStepAt = 0;
};

enum class OutputFormat { Magick, WfRecorder };

static void SetStepColor(SDL_Renderer* renderer, DetectionStepKind kind) {
    switch (kind) {
        case DetectionStepKind::Center: SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255); break;
        case DetectionStepKind::InitialHorizontalRun:
        case DetectionStepKind::InitialVerticalRun:
            SDL_SetRenderDrawColor(renderer, 255, 210, 40, 255); break;
        case DetectionStepKind::LeftProbe: SDL_SetRenderDrawColor(renderer, 255, 80, 80, 255); break;
        case DetectionStepKind::RightProbe: SDL_SetRenderDrawColor(renderer, 80, 220, 255, 255); break;
        case DetectionStepKind::TopProbe: SDL_SetRenderDrawColor(renderer, 255, 140, 40, 255); break;
        case DetectionStepKind::BottomProbe: SDL_SetRenderDrawColor(renderer, 80, 255, 120, 255); break;
        case DetectionStepKind::Match: SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255); break;
    }
}

static void DrawSelection(SDL_Renderer* renderer, const SDL_Rect& rect) {
    constexpr int dotSize = 2;
    constexpr int dotSpacing = 4;
    const int thicknessX = std::min(dotSize, rect.w);
    const int thicknessY = std::min(dotSize, rect.h);
    for (int x = 0; x < rect.w; x += dotSpacing) {
        const int width = std::min(dotSize, rect.w - x);
        SDL_Rect top{rect.x + x, rect.y, width, thicknessY};
        SDL_Rect bottom{rect.x + x, rect.y + rect.h - thicknessY, width, thicknessY};
        SDL_RenderFillRect(renderer, &top);
        SDL_RenderFillRect(renderer, &bottom);
    }
    for (int y = 0; y < rect.h; y += dotSpacing) {
        const int height = std::min(dotSize, rect.h - y);
        SDL_Rect left{rect.x, rect.y + y, thicknessX, height};
        SDL_Rect right{rect.x + rect.w - thicknessX, rect.y + y, thicknessX, height};
        SDL_RenderFillRect(renderer, &left);
        SDL_RenderFillRect(renderer, &right);
    }
}

static void DrawDetectionTrace(DisplayWindow& display) {
    for (std::size_t i = 0; i < display.visibleDetectionSteps; ++i) {
        const DetectionStep& step = display.detectionTrace[i];
        SetStepColor(display.renderer, step.kind);
        const int ox = display.imageBounds.x;
        const int oy = display.imageBounds.y;
        if (step.kind == DetectionStepKind::Match) {
            SDL_Rect rect{ox + step.x1, oy + step.y1,
                          step.x2 - step.x1 + 1, step.y2 - step.y1 + 1};
            SDL_RenderDrawRect(display.renderer, &rect);
        } else if (step.kind == DetectionStepKind::Center) {
            SDL_Rect marker{ox + step.x1 - 2, oy + step.y1 - 2, 5, 5};
            SDL_RenderDrawRect(display.renderer, &marker);
        } else {
            SDL_RenderDrawLine(display.renderer, ox + step.x1, oy + step.y1,
                               ox + step.x2, oy + step.y2);
        }
    }
}

static DisplayWindow* FindWindow(std::vector<DisplayWindow>& windows, Uint32 windowId) {
    for (auto& display : windows) {
        if (display.windowId == windowId) {
            return &display;
        }
    }
    return nullptr;
}

static SDL_Point WindowToImage(const DisplayWindow& display, int x, int y) {
    return {
        std::clamp(x - display.imageBounds.x, 0, display.image.width - 1),
        std::clamp(y - display.imageBounds.y, 0, display.image.height - 1),
    };
}

static void SetTextureColor(std::vector<DisplayWindow>& windows, Uint8 r, Uint8 g, Uint8 b) {
    for (auto& display : windows) {
        SDL_SetTextureColorMod(display.texture, r, g, b);
    }
}

static void DestroyWindows(std::vector<DisplayWindow>& windows) {
    for (auto& display : windows) {
        SDL_DestroyTexture(display.texture);
        SDL_DestroyRenderer(display.renderer);
        SDL_DestroyWindow(display.window);
    }
}

static SDL_Rect ScriptOverlayRect(const DisplayWindow& display, const SDL_Rect& crop) {
    return {display.imageBounds.x + crop.x, display.imageBounds.y + crop.y,
            crop.w, crop.h};
}

static void DrawScriptPreview(DisplayWindow& display, const SDL_Rect& crop, bool transparent,
                              Uint64 previewStart) {
    const SDL_Rect frame = ScriptOverlayRect(display, crop);
    SDL_SetRenderDrawColor(display.renderer, 0, 0, 0, 0);
    SDL_RenderClear(display.renderer);
    if (!transparent) SDL_RenderCopy(display.renderer, display.texture, &crop, &frame);
    constexpr Uint64 flipIntervalMs = 400;
    const bool flipped = ((SDL_GetTicks64() - previewStart) / flipIntervalMs) % 2 != 0;
    const SDL_Color red{255, 45, 45, 255};
    const SDL_Color blue{40, 110, 255, 255};
    const SDL_Color base = flipped ? blue : red;
    const SDL_Color alternate = flipped ? red : blue;
    SDL_SetRenderDrawColor(display.renderer, base.r, base.g, base.b, base.a);
    SDL_RenderDrawRect(display.renderer, &frame);

    constexpr int dashLength = 16;
    constexpr int dashPeriod = 2 * dashLength;
    SDL_SetRenderDrawColor(display.renderer, alternate.r, alternate.g, alternate.b, alternate.a);
    for (int x = 0; x < frame.w; x += dashPeriod) {
        const int right = frame.x + std::min(x + dashLength, frame.w) - 1;
        SDL_RenderDrawLine(display.renderer, frame.x + x, frame.y, right, frame.y);
        SDL_RenderDrawLine(display.renderer, frame.x + x, frame.y + frame.h - 1,
                           right, frame.y + frame.h - 1);
    }
    for (int y = 1; y < frame.h - 1; y += dashPeriod) {
        const int bottom = frame.y + std::min(y + dashLength, frame.h - 1) - 1;
        SDL_RenderDrawLine(display.renderer, frame.x, frame.y + y, frame.x, bottom);
        SDL_RenderDrawLine(display.renderer, frame.x + frame.w - 1, frame.y + y,
                           frame.x + frame.w - 1, bottom);
    }
    SDL_RenderPresent(display.renderer);
}

struct WaylandCompositorBinding {
    wl_compositor* compositor = nullptr;
};

static void HandleWaylandGlobal(void* data, wl_registry* registry, uint32_t name,
                               const char* interface, uint32_t version) {
    auto* binding = static_cast<WaylandCompositorBinding*>(data);
    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
        binding->compositor = static_cast<wl_compositor*>(wl_registry_bind(
            registry, name, &wl_compositor_interface, std::min(version, 1u)));
    }
}

static void HandleWaylandGlobalRemove(void*, wl_registry*, uint32_t) {}

static bool SetWaylandInputRegion(SDL_Window* window, int x, int y, int width, int height) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(window, &info) != SDL_TRUE ||
        info.subsystem != SDL_SYSWM_WAYLAND || info.info.wl.display == nullptr ||
        info.info.wl.surface == nullptr) {
        return false;
    }

    wl_registry* registry = wl_display_get_registry(info.info.wl.display);
    if (registry == nullptr) return false;
    WaylandCompositorBinding binding;
    const wl_registry_listener listener{HandleWaylandGlobal, HandleWaylandGlobalRemove};
    wl_registry_add_listener(registry, &listener, &binding);
    bool success = wl_display_roundtrip(info.info.wl.display) >= 0 &&
                   binding.compositor != nullptr;
    wl_region* region = success ? wl_compositor_create_region(binding.compositor) : nullptr;
    if (region == nullptr) success = false;
    if (success) {
        wl_region_add(region, x, y, width, height);
        wl_surface_set_input_region(info.info.wl.surface, region);
        success = wl_display_roundtrip(info.info.wl.display) >= 0;
    }
    if (region != nullptr) wl_region_destroy(region);
    if (binding.compositor != nullptr) wl_compositor_destroy(binding.compositor);
    wl_registry_destroy(registry);
    return success;
}

static bool ProcessGroupExists(pid_t processGroup) {
    if (kill(-processGroup, 0) == 0) return true;
    return errno == EPERM;
}

static bool RunBeforeOutputScript(const std::string& path, std::string selection,
                                 std::vector<DisplayWindow>& windows,
                                 DisplayWindow& selected, const SDL_Rect& crop,
                                 bool transparent) {
    selection.pop_back();
    // Keep only the selected monitor's fullscreen overlay.
    for (auto& other : windows) {
        if (&other == &selected) continue;
        SDL_DestroyTexture(other.texture);
        SDL_DestroyRenderer(other.renderer);
        SDL_DestroyWindow(other.window);
        other.texture = nullptr;
        other.renderer = nullptr;
        other.window = nullptr;
    }
    const Uint64 previewStart = SDL_GetTicks64();
    SDL_ShowWindow(selected.window);

    const SDL_Rect frame = ScriptOverlayRect(selected, crop);
    if (!SetWaylandInputRegion(selected.window, frame.x, frame.y, frame.w, frame.h)) {
        std::cerr << "Can't set Wayland input region for --script overlay; closing overlay\n";
        SDL_DestroyTexture(selected.texture);
        SDL_DestroyRenderer(selected.renderer);
        SDL_DestroyWindow(selected.window);
        selected.texture = nullptr;
        selected.renderer = nullptr;
        selected.window = nullptr;
    }
    if (selected.window != nullptr) DrawScriptPreview(selected, crop, transparent, previewStart);

    // Discard input queued during the transition so only a new click cancels.
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    int error = posix_spawn_file_actions_init(&actions);
    bool actionsInitialized = error == 0;
    pid_t child;
    bool attributesInitialized = false;
    if (error == 0) {
        error = posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDOUT_FILENO);
        if (error == 0) {
            error = posix_spawnattr_init(&attributes);
            attributesInitialized = error == 0;
        }
        if (error == 0) error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
        if (error == 0) error = posix_spawnattr_setpgroup(&attributes, 0);
        if (error == 0) {
            char* args[] = {const_cast<char*>(path.c_str()), selection.data(), nullptr};
            error = posix_spawn(&child, path.c_str(), &actions, &attributes, args, environ);
        }
    }
    if (attributesInitialized) posix_spawnattr_destroy(&attributes);
    if (actionsInitialized) posix_spawn_file_actions_destroy(&actions);
    if (error != 0) {
        std::cerr << "Can't run --script script " << path << ": "
                  << std::strerror(error) << '\n';
        return false;
    }

    int status = 0;
    pid_t result = 0;
    bool cancelled = false;
    while (result == 0) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT &&
                selected.window != nullptr && event.button.windowID == selected.windowId &&
                event.button.x >= frame.x && event.button.y >= frame.y &&
                event.button.x < frame.x + frame.w && event.button.y < frame.y + frame.h) {
                cancelled = true;
                break;
            }
        }
        if (cancelled) break;
        if (selected.window != nullptr) DrawScriptPreview(selected, crop, transparent, previewStart);
        result = waitpid(child, &status, WNOHANG);
        if (result == 0) SDL_Delay(16);
        else if (result == -1 && errno == EINTR) result = 0;
    }

    if (cancelled) {
        kill(-child, SIGTERM);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        bool groupStillExists = ProcessGroupExists(child);
        bool deadlineReached = false;
        while (groupStillExists) {
            if (std::chrono::steady_clock::now() >= deadline) {
                deadlineReached = true;
                break;
            }
            if (result == 0) {
                result = waitpid(child, &status, WNOHANG);
                if (result == -1 && errno == EINTR) result = 0;
            }
            groupStillExists = ProcessGroupExists(child);
            if (groupStillExists) SDL_Delay(20);
        }
        if (deadlineReached && ProcessGroupExists(child)) {
            kill(-child, SIGKILL);
        }
        if (result == 0) {
            do {
                result = waitpid(child, &status, 0);
            } while (result == -1 && errno == EINTR);
        }
    }

    if (cancelled) {
        // Cancellation is expected; omit the script status and selection output.
    } else if (result == -1) {
        std::cerr << "Can't wait for --script script " << path << ": "
                  << std::strerror(errno) << '\n';
    } else if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
        std::cerr << "--script script " << path << " exited with status "
                  << WEXITSTATUS(status) << '\n';
    } else if (WIFSIGNALED(status)) {
        std::cerr << "--script script " << path << " terminated by signal "
                  << WTERMSIG(status) << '\n';
    }
    return cancelled;
}

static void PrintHelp(const char* program) {
    std::cout << "Usage: " << program
              << " [--debug] [--transparent] [--format magick|wf-recorder] [--script SCRIPT]\n"
              << "Options:\n"
              << "  --debug      Show the detection steps.\n"
              << "  --transparent  Show the desktop behind selection frames and lines.\n"
              << "  --format       magick: monitor and monitor-relative crop (default).\n"
              << "                 wf-recorder: absolute x,y WxH geometry.\n"
              << "  --script SCRIPT  Pass the selection to an executable script before printing it.\n"
              << "  --help, --halp Show this help.\n";
}

int main(int argc, char** argv) {
    bool animate = false;
    bool transparent = false;
    std::string scriptPath;
    OutputFormat outputFormat = OutputFormat::Magick;
    for (int i = 1; i < argc; ++i) {
        const std::string argument(argv[i]);
        if (argument == "--debug") {
            animate = true;
        } else if (argument == "--transparent") {
            transparent = true;
        } else if (argument == "--script") {
            if (++i >= argc || argv[i][0] == '\0' || std::string(argv[i]).rfind("--", 0) == 0) {
                std::cerr << "Missing script path for --script\n";
                PrintHelp(argv[0]);
                return 1;
            }
            scriptPath = argv[i];
        } else if (argument == "--format") {
            if (++i >= argc) {
                std::cerr << "Missing value for --format\n";
                PrintHelp(argv[0]);
                return 1;
            }
            const std::string value(argv[i]);
            if (value == "magick") {
                outputFormat = OutputFormat::Magick;
            } else if (value == "wf-recorder") {
                outputFormat = OutputFormat::WfRecorder;
            } else {
                std::cerr << "Unknown format: " << value << '\n';
                PrintHelp(argv[0]);
                return 1;
            }
        } else if (argument == "--help" || argument == "--halp") {
            PrintHelp(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown argument: " << argv[i] << '\n';
            PrintHelp(argv[0]);
            return 1;
        }
    }
    // Use native Wayland rather than XWayland for transparent EGL surfaces.
    SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "wayland", SDL_HINT_OVERRIDE);
    const bool needAlpha = transparent || !scriptPath.empty();
    if (needAlpha) SDL_SetHint(SDL_HINT_VIDEO_EGL_ALLOW_TRANSPARENCY, "1");
    // A click that focuses a monitor's overlay must also select its region.
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::cerr << "Can't initialize SDL: " << SDL_GetError() << '\n';
        return 1;
    }
    const int displayCount = SDL_GetNumVideoDisplays();
    if (displayCount < 1) {
        std::cerr << "No displays found: " << SDL_GetError() << '\n';
        IMG_Quit();
        SDL_Quit();
        return 1;
    }

    std::vector<DisplayWindow> windows;
    windows.reserve(static_cast<std::size_t>(displayCount));

    if (needAlpha && SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8) != 0) {
        std::cerr << "Can't request an alpha channel: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }
    for (int index = 0; index < displayCount; ++index) {
        DisplayWindow display;
        const char* displayName = SDL_GetDisplayName(index);
        if (displayName == nullptr || displayName[0] == '\0') {
            std::cerr << "Can't get name for display " << index << ": " << SDL_GetError() << '\n';
            DestroyWindows(windows);
            IMG_Quit();
            SDL_Quit();
            return 1;
        }
        const std::string displayLabel(displayName);
        const std::size_t connectorStart = displayLabel.rfind(" (");
        if (connectorStart == std::string::npos || displayLabel.back() != ')') {
            std::cerr << "Can't determine Wayland connector from display name: "
                      << displayLabel << '\n';
            DestroyWindows(windows);
            SDL_Quit();
            return 1;
        }
        const std::string outputName = displayLabel.substr(
            connectorStart + 2, displayLabel.size() - connectorStart - 3);
        display.outputName = outputName;
        const std::string filepath = "/tmp/captures/" + outputName + ".ppm";
        SDL_Surface* loadedSurface = IMG_Load(filepath.c_str());
        if (loadedSurface == nullptr) {
            std::cerr << "Can't load " << filepath << ": " << IMG_GetError() << '\n';
            DestroyWindows(windows);
            IMG_Quit();
            SDL_Quit();
            return 1;
        }
        SDL_Surface* surface = SDL_ConvertSurfaceFormat(loadedSurface, SDL_PIXELFORMAT_RGB24, 0);
        SDL_FreeSurface(loadedSurface);
        if (surface == nullptr) {
            std::cerr << "Can't convert " << filepath << " to RGB: " << SDL_GetError() << '\n';
            DestroyWindows(windows);
            IMG_Quit();
            SDL_Quit();
            return 1;
        }
        if (SDL_GetDisplayBounds(index, &display.displayBounds) != 0) {
            std::cerr << "Can't get bounds for display " << index << ": " << SDL_GetError() << '\n';
            SDL_FreeSurface(surface);
            DestroyWindows(windows);
            IMG_Quit();
            SDL_Quit();
            return 1;
        }

        display.image = LoadImage(surface);
        display.imageBounds = {
            (display.displayBounds.w - display.image.width) / 2,
            (display.displayBounds.h - display.image.height) / 2,
            display.image.width,
            display.image.height,
        };
        display.window = SDL_CreateWindow(
            "Screen region selector", SDL_WINDOWPOS_UNDEFINED_DISPLAY(index),
            SDL_WINDOWPOS_UNDEFINED_DISPLAY(index),
            display.displayBounds.w, display.displayBounds.h,
            SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_BORDERLESS |
                SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_SKIP_TASKBAR |
                (needAlpha ? SDL_WINDOW_OPENGL : 0));
        if (display.window != nullptr) {
            display.renderer = SDL_CreateRenderer(
                display.window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        }
        if (display.renderer != nullptr) {
            display.texture = SDL_CreateTextureFromSurface(display.renderer, surface);
        }
        SDL_FreeSurface(surface);

        if (display.window == nullptr || display.renderer == nullptr || display.texture == nullptr) {
            std::cerr << "Can't create window for display " << index << ": " << SDL_GetError() << '\n';
            SDL_DestroyTexture(display.texture);
            SDL_DestroyRenderer(display.renderer);
            SDL_DestroyWindow(display.window);
            DestroyWindows(windows);
            IMG_Quit();
            SDL_Quit();
            return 1;
        }

        display.windowId = SDL_GetWindowID(display.window);
        SDL_SetTextureColorMod(display.texture, 255, 255, 255);
        SDL_ShowWindow(display.window);
        windows.push_back(std::move(display));
    }

    bool running = true;
    Uint32 lastDetectedWindowId = 0;
    bool selecting = false;
    Uint32 selectingWindowId = 0;
    Uint32 detectedWindowAtPress = 0;
    SDL_Point selectionStart{0, 0};
    SDL_Rect detectedAtPress{0, 0, 0, 0};
    char mode = 'd';
    std::ostringstream selectionOutput;
    Uint32 scriptWindowId = 0;
    SDL_Rect scriptCrop{0, 0, 0, 0};
    SDL_Event event;

    while (running) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            } else if (event.type == SDL_KEYDOWN) {
                if (event.key.keysym.sym == SDLK_ESCAPE) {
                    running = false;
                    std::cout << "esc";
                } else if (event.key.keysym.sym == SDLK_f) {
                    mode = 'f'; SetTextureColor(windows, 255, 255, 180);
                } else if (event.key.keysym.sym == SDLK_g) {
                    mode = 'g'; SetTextureColor(windows, 180, 255, 180);
                } else if (event.key.keysym.sym == SDLK_o) {
                    mode = 'o'; SetTextureColor(windows, 180, 180, 255);
                } else if (event.key.keysym.sym == SDLK_v) {
                    mode = 'v'; SetTextureColor(windows, 255, 204, 204);
                } else if (event.key.keysym.sym == SDLK_q) {
                    mode = 'q'; SetTextureColor(windows, 180, 180, 255);
                } else if (event.key.keysym.sym == SDLK_r) {
                    mode = 'r';
                    std::cout << mode << '\n';
                    running = false;
                }
            } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                       event.button.button == SDL_BUTTON_LEFT) {
                if (DisplayWindow* display = FindWindow(windows, event.button.windowID)) {
                    selecting = true;
                    selectingWindowId = display->windowId;
                    selectionStart = WindowToImage(*display, event.button.x, event.button.y);
                    detectedWindowAtPress = lastDetectedWindowId;
                    if (DisplayWindow* detected = FindWindow(windows, detectedWindowAtPress)) {
                        detectedAtPress = detected->hasPendingSelection
                            ? detected->pendingSelection : detected->selection;
                    } else {
                        detectedAtPress = {0, 0, 0, 0};
                    }
                    display->detectionTrace.clear();
                    display->visibleDetectionSteps = 0;
                    display->hasPendingSelection = false;
                    if (SDL_CaptureMouse(SDL_TRUE) != 0) {
                        std::cerr << "SDL_CaptureMouse failed: " << SDL_GetError() << '\n';
                    }
                }
            } else if (event.type == SDL_MOUSEMOTION) {
                if (DisplayWindow* display = FindWindow(windows, event.motion.windowID)) {
                    const SDL_Point point = WindowToImage(*display, event.motion.x, event.motion.y);
                    if (selecting) {
                        if (display->windowId == selectingWindowId) {
                            display->selection = {
                                std::min(selectionStart.x, point.x),
                                std::min(selectionStart.y, point.y),
                                std::abs(selectionStart.x - point.x),
                                std::abs(selectionStart.y - point.y)};
                        }
                    } else {
                        if (DisplayWindow* detected = FindWindow(windows, lastDetectedWindowId)) {
                            const SDL_Rect& rect = detected->hasPendingSelection
                                ? detected->pendingSelection : detected->selection;
                            const SDL_Point cursor{
                                event.motion.x - detected->imageBounds.x,
                                event.motion.y - detected->imageBounds.y};
                            if (detected != display || !SDL_PointInRect(&cursor, &rect)) {
                                detected->selection = {0, 0, 0, 0};
                                detected->hasPendingSelection = false;
                                detected->detectionTrace.clear();
                                detected->visibleDetectionSteps = 0;
                                lastDetectedWindowId = 0;
                            }
                        }
                        if (display->hasPendingSelection) {
                            display->selection = display->pendingSelection;
                            display->hasPendingSelection = false;
                        }
                        // Pump events during the search. Motion starts a new search;
                        // Escape and quit events are handled by the event loop.
                        bool cancelled = false;
                        Uint32 lastPumpAt = 0;
                        const auto shouldCancel = [&]() {
                            const Uint32 now = SDL_GetTicks();
                            if (lastPumpAt == 0 || now - lastPumpAt >= 2) {
                                SDL_PumpEvents();
                                lastPumpAt = now;
                            }
                            cancelled = SDL_HasEvent(SDL_MOUSEMOTION) ||
                                        SDL_HasEvent(SDL_MOUSEBUTTONDOWN) ||
                                        SDL_HasEvent(SDL_KEYDOWN) ||
                                        SDL_HasEvent(SDL_QUIT);
                            return cancelled;
                        };
                        display->detectionTrace.clear();
                        const RectDetection result = DetectRectangle(
                            display->image, point.x, point.y,
                            animate ? &display->detectionTrace : nullptr,
                            shouldCancel);
                        if (cancelled) {
                            display->detectionTrace.clear();
                            display->visibleDetectionSteps = 0;
                        } else if (result.found) {
                            lastDetectedWindowId = display->windowId;
                            for (auto& other : windows) {
                                if (other.windowId != display->windowId) {
                                    other.selection = {0, 0, 0, 0};
                                    other.hasPendingSelection = false;
                                    other.detectionTrace.clear();
                                    other.visibleDetectionSteps = 0;
                                }
                            }
                            if (animate && !display->detectionTrace.empty()) {
                                display->pendingSelection = result.rect;
                                display->hasPendingSelection = true;
                                display->visibleDetectionSteps = std::min<std::size_t>(
                                    3, display->detectionTrace.size());
                                display->nextDetectionStepAt = SDL_GetTicks() + 12;
                            } else {
                                display->selection = result.rect;
                            }
                        } else if (animate) {
                            display->visibleDetectionSteps = std::min<std::size_t>(
                                3, display->detectionTrace.size());
                            display->nextDetectionStepAt = SDL_GetTicks() + 12;
                        }
                    }
                }
            } else if (event.type == SDL_WINDOWEVENT &&
                       event.window.event == SDL_WINDOWEVENT_LEAVE && !selecting &&
                       event.window.windowID == lastDetectedWindowId) {
                if (DisplayWindow* detected = FindWindow(windows, lastDetectedWindowId)) {
                    detected->selection = {0, 0, 0, 0};
                    detected->hasPendingSelection = false;
                    detected->detectionTrace.clear();
                    detected->visibleDetectionSteps = 0;
                }
                lastDetectedWindowId = 0;
            } else if (event.type == SDL_MOUSEBUTTONUP &&
                       event.button.button == SDL_BUTTON_LEFT && selecting) {
                SDL_CaptureMouse(SDL_FALSE);
                DisplayWindow* display = FindWindow(windows, selectingWindowId);
                if (display != nullptr) {
                    SDL_Rect rect = detectedAtPress;
                    DisplayWindow* outputDisplay = FindWindow(windows, detectedWindowAtPress);
                    {
                        int globalX = 0;
                        int globalY = 0;
                        if (DisplayWindow* releaseDisplay = FindWindow(windows, event.button.windowID)) {
                            globalX = releaseDisplay->displayBounds.x + event.button.x;
                            globalY = releaseDisplay->displayBounds.y + event.button.y;
                        } else {
                            SDL_GetGlobalMouseState(&globalX, &globalY);
                        }
                        const SDL_Point end = WindowToImage(
                            *display, globalX - display->displayBounds.x,
                            globalY - display->displayBounds.y);
                        const SDL_Rect custom{
                            std::min(selectionStart.x, end.x),
                            std::min(selectionStart.y, end.y),
                            std::abs(selectionStart.x - end.x),
                            std::abs(selectionStart.y - end.y)};
                        if (custom.w > 0 && custom.h > 0) {
                            rect = custom;
                            outputDisplay = display;
                        }
                    }
                    if (outputDisplay != nullptr && rect.w > 0 && rect.h > 0) {
                        scriptWindowId = outputDisplay->windowId;
                        scriptCrop = rect;
                        if (outputFormat == OutputFormat::Magick) {
                            selectionOutput << outputDisplay->outputName << ' '
                                      << rect.w << 'x' << rect.h << '+'
                                      << rect.x << '+' << rect.y << '\n';
                        } else {
                            const int x = outputDisplay->displayBounds.x +
                                          outputDisplay->imageBounds.x + rect.x;
                            const int y = outputDisplay->displayBounds.y +
                                          outputDisplay->imageBounds.y + rect.y;
                            selectionOutput << x << ',' << y << ' '
                                      << rect.w << 'x' << rect.h << '\n';
                        }
                    }
                }
                running = false;
            }
            if (!running) break;
        }

        if (!running) break;


        for (auto& display : windows) {
            const Uint32 now = SDL_GetTicks();
            if (animate && display.visibleDetectionSteps < display.detectionTrace.size() &&
                static_cast<Sint32>(now - display.nextDetectionStepAt) >= 0) {
                // Reveal several operations per frame so long searches remain readable
                // without making the selector feel slow.
                display.visibleDetectionSteps = std::min(
                    display.visibleDetectionSteps + 4, display.detectionTrace.size());
                display.nextDetectionStepAt = now + 12;
            }
            if (display.hasPendingSelection &&
                display.visibleDetectionSteps == display.detectionTrace.size()) {
                display.selection = display.pendingSelection;
                display.hasPendingSelection = false;
            }
            // Compositors expect premultiplied RGB for translucent windows.
            if (SDL_SetRenderDrawColor(display.renderer, transparent ? 51 : 0,
                                       transparent ? 51 : 0, transparent ? 51 : 0,
                                       transparent ? 51 : 255) != 0) {
                std::cerr << "SDL_SetRenderDrawColor failed: "
                          << SDL_GetError() << '\n';
            }

            if (SDL_RenderClear(display.renderer) != 0) {
                std::cerr << "SDL_RenderClear failed: "
                          << SDL_GetError() << '\n';
            }

            if (!transparent) {
                if (SDL_RenderCopy(
                        display.renderer,
                        display.texture,
                        nullptr,
                        &display.imageBounds) != 0) {
                    std::cerr << "SDL_RenderCopy failed: "
                              << SDL_GetError() << '\n';
                }
                SDL_SetRenderDrawBlendMode(display.renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(display.renderer, 255, 255, 255, 51);
                SDL_RenderFillRect(display.renderer, &display.imageBounds);
                SDL_SetRenderDrawBlendMode(display.renderer, SDL_BLENDMODE_NONE);
            }

            SDL_Rect windowSelection{
                display.imageBounds.x + display.selection.x,
                display.imageBounds.y + display.selection.y,
                display.selection.w,
                display.selection.h,
            };

            if (SDL_SetRenderDrawColor(display.renderer, 0, 255, 0, 255) != 0) {
                std::cerr << "SDL_SetRenderDrawColor failed: "
                          << SDL_GetError() << '\n';
            }

            if (display.selection.w > 0 && display.selection.h > 0) {
                DrawSelection(display.renderer, windowSelection);
            }

            if (animate) DrawDetectionTrace(display);

            SDL_RenderPresent(display.renderer);
        }
    }

    



    const std::string selection = selectionOutput.str();
    bool scriptCancelled = false;
    if (!selection.empty()) {
        if (!scriptPath.empty()) {
            if (DisplayWindow* selected = FindWindow(windows, scriptWindowId)) {
                scriptCancelled = RunBeforeOutputScript(scriptPath, selection, windows, *selected,
                                                        scriptCrop, transparent);
            }
        }
    }
    DestroyWindows(windows);
    IMG_Quit();
    SDL_Quit();
    if (!selection.empty() && !scriptCancelled) std::cout << selection;
    return 0;
}
