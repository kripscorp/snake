#include "game.hpp"
#include "gl_loader.hpp"
#include "renderer.hpp"

#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace {

struct BeepState {
    std::atomic<float> startFreq{0.0f};
    std::atomic<float> endFreq{0.0f};
    std::atomic<float> remaining{0.0f};
    std::atomic<float> totalDuration{0.08f};
    std::atomic<float> amplitude{0.12f};
    double phase = 0.0;
    int sampleRate = 48000;
};

void audioCallback(void* userdata, Uint8* stream, int len) {
    auto* state = static_cast<BeepState*>(userdata);
    auto* out = reinterpret_cast<float*>(stream);
    const int samples = len / static_cast<int>(sizeof(float));

    constexpr double kTwoPi = 6.2831853071795864769;
    const float dt = 1.0f / static_cast<float>(state->sampleRate);

    for (int i = 0; i < samples; ++i) {
        float rem = state->remaining.load(std::memory_order_relaxed);
        float f0 = state->startFreq.load(std::memory_order_relaxed);
        float f1 = state->endFreq.load(std::memory_order_relaxed);
        float dur = std::max(0.001f, state->totalDuration.load(std::memory_order_relaxed));

        if (rem > 0.0f && f0 > 0.0f) {
            float progress = std::clamp(1.0f - (rem / dur), 0.0f, 1.0f);
            float freq = f0 + (f1 - f0) * progress;
            float env = std::min(1.0f, rem * 18.0f);
            out[i] = static_cast<float>(std::sin(state->phase)) *
                     state->amplitude.load(std::memory_order_relaxed) * env;
            state->phase += kTwoPi * static_cast<double>(freq) / static_cast<double>(state->sampleRate);
            if (state->phase >= kTwoPi) {
                state->phase -= kTwoPi;
            }
            state->remaining.store(std::max(0.0f, rem - dt), std::memory_order_relaxed);
        } else {
            out[i] = 0.0f;
        }
    }
}

bool audioDisabledByEnv() {
    const char* env = std::getenv("SNAKE_AUDIO");
    if (!env) return false;
    std::string value(env);
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value == "0" || value == "false" || value == "no" || value == "off";
}

} // namespace

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    SDL_SetHint(SDL_HINT_VIDEODRIVER, "wayland,x11");

    const bool audioEnabled = !audioDisabledByEnv();
    Uint32 initFlags = SDL_INIT_VIDEO | (audioEnabled ? SDL_INIT_AUDIO : 0u);

    if (SDL_Init(initFlags) != 0) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }

    SDL_AudioDeviceID audioDev = 0;
    BeepState beepState;
    if (audioEnabled) {
        SDL_AudioSpec desired{};
        desired.freq = 48000;
        desired.format = AUDIO_F32SYS;
        desired.channels = 1;
        desired.samples = 512;
        desired.callback = audioCallback;
        desired.userdata = &beepState;

        SDL_AudioSpec obtained{};
        audioDev = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
        if (audioDev != 0) {
            beepState.sampleRate = obtained.freq > 0 ? obtained.freq : desired.freq;
            SDL_PauseAudioDevice(audioDev, 0);
            std::cout << "Optional SDL2 audio enabled (device " << audioDev << ")\n";
        } else {
            std::cerr << "Warning: Could not open SDL2 audio device: " << SDL_GetError() << "\n";
        }
    } else {
        std::cout << "Audio disabled (SNAKE_AUDIO=0)\n";
    }

    const char* activeDriver = SDL_GetCurrentVideoDriver();
    std::cout << "SDL video driver: " << (activeDriver ? activeDriver : "none") << "\n";
    if (!activeDriver || std::string(activeDriver) != "wayland") {
        std::cerr << "Warning: Expected 'wayland' video driver, got '"
                  << (activeDriver ? activeDriver : "null")
                  << "'. Run with SDL_VIDEODRIVER=wayland under a Wayland session.\n";
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    constexpr int kGridCols = 24;
    constexpr int kGridRows = 20;
    constexpr int kDefaultWindowedW = 960;
    constexpr int kDefaultWindowedH = 800;

    SDL_DisplayMode displayMode{};
    int initW = 1280;
    int initH = 720;
    if (SDL_GetDesktopDisplayMode(0, &displayMode) == 0 &&
        displayMode.w > 0 && displayMode.h > 0) {
        initW = displayMode.w;
        initH = displayMode.h;
    }

    bool isFullscreen = true;
    int windowedW = std::min(kDefaultWindowedW, std::max(640, initW - 120));
    int windowedH = std::min(kDefaultWindowedH, std::max(540, initH - 120));

    SDL_Window* window = SDL_CreateWindow(
        "Snake (SDL2 Wayland + OpenGL 3.3)",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        initW,
        initH,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_FULLSCREEN_DESKTOP
    );

    if (!window) {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
        if (audioDev != 0) SDL_CloseAudioDevice(audioDev);
        SDL_Quit();
        return 1;
    }

    int actualW = initW;
    int actualH = initH;
    SDL_GL_GetDrawableSize(window, &actualW, &actualH);
    if (actualW <= 0 || actualH <= 0) {
        SDL_GetWindowSize(window, &actualW, &actualH);
    }

    SDL_GLContext glContext = SDL_GL_CreateContext(window);
    if (!glContext) {
        std::cerr << "SDL_GL_CreateContext failed: " << SDL_GetError() << "\n";
        SDL_DestroyWindow(window);
        if (audioDev != 0) SDL_CloseAudioDevice(audioDev);
        SDL_Quit();
        return 1;
    }

    SDL_GL_MakeCurrent(window, glContext);
    SDL_GL_SetSwapInterval(1);

    GLFunctions gl;
    if (!gl.load()) {
        SDL_GL_DeleteContext(glContext);
        SDL_DestroyWindow(window);
        if (audioDev != 0) SDL_CloseAudioDevice(audioDev);
        SDL_Quit();
        return 1;
    }

    BatchRenderer2D renderer;
    if (!renderer.init(gl, actualW, actualH)) {
        renderer.shutdown();
        SDL_GL_DeleteContext(glContext);
        SDL_DestroyWindow(window);
        if (audioDev != 0) SDL_CloseAudioDevice(audioDev);
        SDL_Quit();
        return 1;
    }

    SnakeGame game(kGridCols, kGridRows, actualW, actualH);

    auto syncViewport = [&]() {
        int dw = 0;
        int dh = 0;
        SDL_GL_GetDrawableSize(window, &dw, &dh);
        if (dw <= 0 || dh <= 0) {
            SDL_GetWindowSize(window, &dw, &dh);
        }
        if (dw > 0 && dh > 0) {
            renderer.setViewport(dw, dh);
            game.setViewportSize(dw, dh);
        }
    };

    auto toggleFullscreen = [&]() {
        if (isFullscreen) {
            if (SDL_SetWindowFullscreen(window, 0) != 0) {
                std::cerr << "Warning: Failed to exit fullscreen: " << SDL_GetError() << "\n";
                return;
            }
            isFullscreen = false;
            SDL_SetWindowSize(window, windowedW, windowedH);
            SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        } else {
            int curW = 0;
            int curH = 0;
            SDL_GetWindowSize(window, &curW, &curH);
            if (curW > 0 && curH > 0) {
                windowedW = curW;
                windowedH = curH;
            }
            if (SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0) {
                std::cerr << "Warning: Failed to enter fullscreen: " << SDL_GetError() << "\n";
                return;
            }
            isFullscreen = true;
        }
        syncViewport();
        std::cout << "[Event] Display mode: " << (isFullscreen ? "FULLSCREEN" : "WINDOWED") << "\n";
    };

    auto triggerTone = [&](float startHz, float endHz, float sec) {
        if (audioDev == 0) return;
        beepState.startFreq.store(startHz, std::memory_order_relaxed);
        beepState.endFreq.store(endHz, std::memory_order_relaxed);
        beepState.totalDuration.store(sec, std::memory_order_relaxed);
        beepState.remaining.store(sec, std::memory_order_relaxed);
    };

    auto triggerFruitTone = [&](FruitType type) {
        switch (type) {
            case FruitType::Apple:
                triggerTone(660.0f, 660.0f, 0.07f);
                break;
            case FruitType::Grape:
                triggerTone(784.0f, 880.0f, 0.09f);
                break;
            case FruitType::Banana:
                triggerTone(520.0f, 880.0f, 0.13f);
                break;
            case FruitType::Cherry:
                triggerTone(988.0f, 1175.0f, 0.11f);
                break;
            case FruitType::Orange:
                triggerTone(494.0f, 440.0f, 0.09f);
                break;
            case FruitType::Strawberry:
                triggerTone(587.0f, 784.0f, 0.10f);
                break;
            case FruitType::Watermelon:
                triggerTone(440.0f, 330.0f, 0.12f);
                break;
            case FruitType::Lemon:
                triggerTone(880.0f, 1175.0f, 0.08f);
                break;
            case FruitType::Blueberry:
                triggerTone(523.0f, 659.0f, 0.09f);
                break;
            case FruitType::Pineapple:
                triggerTone(392.0f, 784.0f, 0.16f);
                break;
        }
    };

    bool running = true;
    uint64_t lastCounter = SDL_GetPerformanceCounter();
    const double perfFreq = static_cast<double>(SDL_GetPerformanceFrequency());

    while (running) {
        uint64_t now = SDL_GetPerformanceCounter();
        float dt = static_cast<float>(static_cast<double>(now - lastCounter) / perfFreq);
        lastCounter = now;
        dt = std::min(dt, 0.05f);

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            } else if (event.type == SDL_WINDOWEVENT &&
                       (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                        event.window.event == SDL_WINDOWEVENT_RESIZED)) {
                if (!isFullscreen && event.window.data1 > 0 && event.window.data2 > 0) {
                    windowedW = event.window.data1;
                    windowedH = event.window.data2;
                }
                syncViewport();
            } else if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                switch (event.key.keysym.sym) {
                    case SDLK_ESCAPE:
                        running = false;
                        break;
                    case SDLK_F11:
                    case SDLK_f:
                        toggleFullscreen();
                        break;
                    case SDLK_p: {
                        bool wasGameOver = game.isGameOver();
                        game.togglePause();
                        if (!wasGameOver) {
                            triggerTone(game.isPaused() ? 330.0f : 520.0f,
                                        game.isPaused() ? 330.0f : 520.0f, 0.07f);
                        }
                        break;
                    }
                    case SDLK_b: {
                        game.toggleWrapMode();
                        triggerTone(game.isWrapMode() ? 587.0f : 392.0f,
                                    game.isWrapMode() ? 784.0f : 392.0f, 0.07f);
                        break;
                    }
                    case SDLK_UP:
                    case SDLK_w:
                        game.queueDirection(Direction::Up);
                        break;
                    case SDLK_DOWN:
                    case SDLK_s:
                        game.queueDirection(Direction::Down);
                        break;
                    case SDLK_LEFT:
                    case SDLK_a:
                        game.queueDirection(Direction::Left);
                        break;
                    case SDLK_RIGHT:
                    case SDLK_d:
                        game.queueDirection(Direction::Right);
                        break;
                    case SDLK_r:
                    case SDLK_RETURN:
                    case SDLK_SPACE:
                        if (game.isGameOver()) {
                            std::cout << "[Event] Restarting game (previous score: " << game.score() << ")\n";
                            game.reset();
                            triggerTone(440.0f, 440.0f, 0.08f);
                        }
                        break;
                    default:
                        break;
                }
            }
        }

        bool wasGameOver = game.isGameOver();
        game.update(dt);
        if (game.hasEatenFruitThisStep()) {
            triggerFruitTone(game.lastEatenFruit());
        } else if (!wasGameOver && game.isGameOver()) {
            triggerTone(190.0f, 130.0f, 0.22f);
        }

        renderer.beginFrame({0.07f, 0.09f, 0.11f, 1.0f});
        game.render(renderer);
        renderer.flush();

        SDL_GL_SwapWindow(window);
    }

    renderer.shutdown();
    SDL_GL_DeleteContext(glContext);
    SDL_DestroyWindow(window);
    if (audioDev != 0) {
        SDL_CloseAudioDevice(audioDev);
    }
    SDL_Quit();
    return 0;
}
