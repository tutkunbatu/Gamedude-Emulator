#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <iostream>
#include <string>
#include "gamedude.h"
#include "audio/audio_output.h"
#include "ui/skin.h"

#ifdef _WIN32
#include <windows.h>

static HWND getHWND(SDL_Window* win) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    return SDL_GetWindowWMInfo(win, &info) ? info.info.win.window : nullptr;
}

// SDL can't do a window with per pixel alpha, so the rounded corners go
// through UpdateLayeredWindow instead. We render into our own ARGB surface
// and hand that to Windows every frame.
struct LayeredWin {
    HWND hwnd = nullptr;
    HDC hdcMem = nullptr;
    HBITMAP hDib = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    uint32_t* dibPx = nullptr;
    int w = 0, h = 0;

    bool init(HWND hw, int width, int height) {
        hwnd = hw;
        w = width;
        h = height;
        SetWindowLongPtr(hwnd, GWL_EXSTYLE, GetWindowLongPtr(hwnd, GWL_EXSTYLE) | WS_EX_LAYERED);

        hdcMem = CreateCompatibleDC(nullptr);
        if (!hdcMem) return false;
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        hDib = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&dibPx), nullptr, 0);
        if (!hDib) return false;
        oldBitmap = SelectObject(hdcMem, hDib);
        return true;
    }

    // Windows wants premultiplied alpha
    void present(SDL_Surface* surf) {
        SDL_LockSurface(surf);
        for (int y = 0; y < h; y++) {
            // Rows can be padded, so go by the pitch
            const uint32_t* src = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(surf->pixels) + y * surf->pitch);
            uint32_t* dst = dibPx + y * w;
            for (int x = 0; x < w; x++) {
                uint32_t px = src[x];
                uint32_t a = (px >> 24) & 0xFF;
                if (a == 0) { dst[x] = 0; continue; }
                if (a == 255) { dst[x] = px; continue; }
                uint32_t r = ((px >> 16) & 0xFF) * a / 255;
                uint32_t g = ((px >> 8) & 0xFF) * a / 255;
                uint32_t b = (px & 0xFF) * a / 255;
                dst[x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
        SDL_UnlockSurface(surf);

        RECT rc;
        GetWindowRect(hwnd, &rc);
        POINT ptDst = {rc.left, rc.top};
        POINT ptSrc = {0, 0};
        SIZE sz = {w, h};
        BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        HDC hdcScr = GetDC(nullptr);
        UpdateLayeredWindow(hwnd, hdcScr, &ptDst, &sz, hdcMem, &ptSrc, 0, &bf, ULW_ALPHA);
        ReleaseDC(nullptr, hdcScr);
    }

    ~LayeredWin() {
        // The bitmap has to be swapped out of the DC before it can be deleted
        if (hdcMem && oldBitmap) SelectObject(hdcMem, oldBitmap);
        if (hDib) DeleteObject(hDib);
        if (hdcMem) DeleteDC(hdcMem);
    }
};
#endif

// Green DMG screen colors, lightest to darkest
const uint32_t PALETTE[4] = { 0xFF9BBC0F, 0xFF8BAC0F, 0xFF306230, 0xFF0F380F };

const double FRAME_TIME = static_cast<double>(CYCLES_PER_FRAME) / CPU_FREQUENCY; // ~16.74 ms

// 32x32 pixel art icon so we don't need another image file
static SDL_Surface* makeIcon() {
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 32, 32, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return nullptr;

    SDL_FillRect(s, nullptr, 0x00000000);

    auto fill = [&](int x, int y, int w, int h, uint32_t argb) {
        SDL_Rect r{x, y, w, h};
        SDL_FillRect(s, &r, argb);
    };

    const uint32_t BODY = 0xFFB7B4AA;
    const uint32_t BAND = 0xFF918E85;
    const uint32_t SCREEN_BORDER = 0xFF505464;
    const uint32_t SCREEN = 0xFF0A2C0A;
    const uint32_t BUTTON = 0xFF6C0A28;
    const uint32_t DPAD = 0xFF1C1C1C;
    const uint32_t LED = 0xFF00BE26;

    fill(2, 0, 28, 32, BODY);
    fill(0, 2, 32, 28, BODY);
    fill(2, 0, 28, 7, BAND);
    fill(0, 2, 32, 5, BAND);
    fill(2, 4, 2, 2, LED);
    fill(4, 3, 24, 14, SCREEN_BORDER);
    fill(6, 5, 20, 10, SCREEN);
    fill(0, 17, 32, 1, BAND);
    fill(0, 19, 32, 1, BAND);
    fill(4, 22, 10, 3, DPAD);
    fill(7, 19, 4, 9, DPAD);
    fill(22, 18, 6, 6, BUTTON); // A
    fill(21, 19, 8, 4, BUTTON);
    fill(16, 23, 6, 6, BUTTON); // B
    fill(15, 24, 8, 4, BUTTON);

    return s;
}

// Returns false for keys that aren't mapped to a button
static bool handleKey(Gamedude& gd, ButtonStates& vis, SDL_Keycode key, bool down) {
    Button btn;
    bool* flag;

    switch (key) {
        case SDLK_RIGHT:  btn = Button::Right;  flag = &vis.right;  break;
        case SDLK_LEFT:   btn = Button::Left;   flag = &vis.left;   break;
        case SDLK_UP:     btn = Button::Up;     flag = &vis.up;     break;
        case SDLK_DOWN:   btn = Button::Down;   flag = &vis.down;   break;
        case SDLK_z:      btn = Button::A;      flag = &vis.a;      break;
        case SDLK_x:      btn = Button::B;      flag = &vis.b;      break;
        case SDLK_RETURN: btn = Button::Start;  flag = &vis.start;  break;
        case SDLK_LSHIFT:
        case SDLK_RSHIFT: btn = Button::Select; flag = &vis.select; break;
        default: return false;
    }

    // Select stays held while either shift key is down
    if (btn == Button::Select) {
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        down = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    }

    if (down)
        gd.buttonDown(btn);
    else
        gd.buttonUp(btn);
    *flag = down;
    return true;
}

// Without the layered window (Linux, macOS, or if it couldn't be set up) the
// frame is copied into a normal window. The corners show black there.
static void presentToWindow(SDL_Window* window, SDL_Surface* surf) {
    SDL_Surface* windowSurf = SDL_GetWindowSurface(window);
    if (!windowSurf) return;
    SDL_BlitSurface(surf, nullptr, windowSurf, nullptr);
    SDL_UpdateWindowSurface(window);
}

// Lets the borderless window be dragged from anywhere when we don't do it ourselves
static SDL_HitTestResult dragAnywhere(SDL_Window*, const SDL_Point*, void*) {
    return SDL_HITTEST_DRAGGABLE;
}

static std::string statePath(const std::string& romPath) {
    size_t dot = romPath.find_last_of('.');
    size_t slash = romPath.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        return romPath + ".state";
    return romPath.substr(0, dot) + ".state";
}

// <rom name>_<n>.bmp next to the ROM, picks the first number not taken
static std::string screenshotPath(const std::string& romPath) {
    std::string base = statePath(romPath);
    base = base.substr(0, base.size() - 6); // drop ".state"
    for (int n = 1;; ++n) {
        std::string path = base + "_" + std::to_string(n) + ".bmp";
        SDL_RWops* f = SDL_RWFromFile(path.c_str(), "rb");
        if (!f) return path;
        SDL_RWclose(f);
    }
}

static std::string assetDir() {
    char* base = SDL_GetBasePath();
    if (!base) return "assets/";
    std::string dir = std::string(base) + "assets/";
    SDL_free(base);
    return dir;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <rom.gb>\n";
        return 1;
    }
    std::string romPath = argv[1];

    Gamedude gd;
    if (!gd.loadROM(romPath)) return 1;
    gd.loadBattery();

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        std::cerr << "Error: SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

    std::string title = "Gamedude - " + gd.getCartridge().getTitle();
    SDL_Window* window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          WIN_W, WIN_H, SDL_WINDOW_BORDERLESS);
    if (!window) {
        std::cerr << "Error: SDL_CreateWindow failed: " << SDL_GetError() << "\n";
        SDL_Quit();
        return 1;
    }

    SDL_Surface* icon = makeIcon();
    if (icon) {
        SDL_SetWindowIcon(window, icon);
        SDL_FreeSurface(icon);
    }

    // Software renderer into our own surface (see LayeredWin), fast enough at this size
    SDL_Surface* renderSurf = SDL_CreateRGBSurfaceWithFormat(0, WIN_W, WIN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer* renderer = renderSurf ? SDL_CreateSoftwareRenderer(renderSurf) : nullptr;
    SDL_Texture* screen = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                                       SDL_TEXTUREACCESS_STREAMING, SCREEN_WIDTH, SCREEN_HEIGHT)
                                   : nullptr;
    if (!screen) {
        std::cerr << "Error: Could not set up rendering: " << SDL_GetError() << "\n";
        SDL_Quit();
        return 1;
    }
    loadSkin(renderer, assetDir());

#ifdef _WIN32
    HWND hwnd = getHWND(window);
    LayeredWin layered;
    if (hwnd && !layered.init(hwnd, WIN_W, WIN_H)) hwnd = nullptr;

    // Dragging is done by hand, letting Windows do it with HTCAPTION
    // blocks our loop until the mouse is released
    bool dragging = false;
    POINT dragStartCursor = {};
    int dragStartX = 0;
    int dragStartY = 0;
#else
    void* hwnd = nullptr; // no layered window outside Windows
#endif

    AudioOutput audio;
    bool hasAudio = audio.open(44100);
    APU& apu = gd.getAPU();
    if (hasAudio) apu.setSampleRate(audio.getSampleRate());

    ButtonStates buttons;

    // The skin only changes when a button is pressed, so it's drawn once into
    // this copy and reused. Redrawing it every frame was most of the CPU time.
    SDL_Surface* skinCache = SDL_CreateRGBSurfaceWithFormat(0, WIN_W, WIN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (skinCache) SDL_SetSurfaceBlendMode(skinCache, SDL_BLENDMODE_NONE);
    SDL_SetSurfaceBlendMode(renderSurf, SDL_BLENDMODE_NONE);
    if (!hwnd) SDL_SetWindowHitTest(window, dragAnywhere, nullptr);
    ButtonStates cachedButtons;
    bool skinCached = false;
    uint32_t pixels[SCREEN_WIDTH * SCREEN_HEIGHT];
    bool running = true;
    bool fastForward = false;
    bool takeScreenshot = false;

    const uint64_t perfFreq = SDL_GetPerformanceFrequency();
    uint64_t frameStart = SDL_GetPerformanceCounter();
    uint64_t lastBatterySave = frameStart;

    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_QUIT:
                    running = false;
                    break;

                case SDL_KEYDOWN:
                    if (event.key.repeat) break;
                    if (handleKey(gd, buttons, event.key.keysym.sym, true)) break;
                    switch (event.key.keysym.sym) {
                        case SDLK_ESCAPE: running = false; break;
                        case SDLK_TAB: fastForward = true; break;
                        case SDLK_F5:
                            if (gd.saveState(statePath(romPath))) std::cout << "State saved\n";
                            break;
                        case SDLK_F8:
                            if (gd.loadState(statePath(romPath))) std::cout << "State loaded\n";
                            break;
                        case SDLK_F12:
                            takeScreenshot = true;
                            break;
                    }
                    break;

                case SDL_KEYUP:
                    if (event.key.keysym.sym == SDLK_TAB) fastForward = false;
                    handleKey(gd, buttons, event.key.keysym.sym, false);
                    break;

                case SDL_WINDOWEVENT:
                    // Key up events can get lost when another window takes focus
                    if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                        gd.releaseAllButtons();
                        buttons = ButtonStates();
                        fastForward = false;
#ifdef _WIN32
                        dragging = false;
#endif
                    }
                    break;

#ifdef _WIN32
                case SDL_MOUSEBUTTONDOWN:
                    if (event.button.button == SDL_BUTTON_LEFT && hwnd) {
                        dragging = true;
                        GetCursorPos(&dragStartCursor);
                        RECT wr;
                        GetWindowRect(hwnd, &wr);
                        dragStartX = wr.left;
                        dragStartY = wr.top;
                    }
                    break;
                case SDL_MOUSEBUTTONUP:
                    if (event.button.button == SDL_BUTTON_LEFT) dragging = false;
                    break;
                case SDL_MOUSEMOTION:
                    if (dragging && hwnd) {
                        POINT cur;
                        GetCursorPos(&cur);
                        SetWindowPos(hwnd, nullptr,
                                     dragStartX + (cur.x - dragStartCursor.x),
                                     dragStartY + (cur.y - dragStartCursor.y),
                                     0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    }
                    break;
#endif
            }
        }

        gd.runFrame();

        if (hasAudio) {
            // Video sets the pace, so the audio buffer slowly drifts. Running the
            // APU a fraction of a percent faster or slower keeps it about half full.
            double fill = audio.getFillLevel();
            apu.setSampleRate(audio.getSampleRate() * (1.0 + 0.005 * (1.0 - 2.0 * fill)));

            const std::vector<float>& samples = apu.getSamples();
            audio.push(samples.data(), samples.size());
        }
        apu.clearSamples();

        const uint8_t* fb = gd.getFramebuffer();
        for (int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; ++i) pixels[i] = PALETTE[fb[i]];
        SDL_UpdateTexture(screen, nullptr, pixels, SCREEN_WIDTH * sizeof(uint32_t));

        if (!skinCache || !skinCached || buttons != cachedButtons) {
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0); // transparent around the rounded corners
            SDL_RenderClear(renderer);
            drawSkin(renderer, buttons);
            if (skinCache) {
                SDL_RenderFlush(renderer);
                SDL_BlitSurface(renderSurf, nullptr, skinCache, nullptr);
                cachedButtons = buttons;
                skinCached = true;
            }
        } else {
            SDL_BlitSurface(skinCache, nullptr, renderSurf, nullptr);
        }
        SDL_Rect screenRect = {SCREEN_X, SCREEN_Y, SCREEN_W, SCREEN_H};
        SDL_RenderCopy(renderer, screen, nullptr, &screenRect);
        SDL_RenderPresent(renderer);
        bool presented = false;
#ifdef _WIN32
        if (hwnd) {
            layered.present(renderSurf);
            presented = true;
        }
#endif
        if (!presented) presentToWindow(window, renderSurf);

        // Saves the whole window including the skin, corners stay transparent
        if (takeScreenshot) {
            takeScreenshot = false;
            std::string path = screenshotPath(romPath);
            if (SDL_SaveBMP(renderSurf, path.c_str()) == 0)
                std::cout << "Screenshot saved to " << path << "\n";
            else
                std::cerr << "Error: Could not save screenshot: " << SDL_GetError() << "\n";
        }

        // Flush the save every 10 seconds if the game wrote to it
        uint64_t now = SDL_GetPerformanceCounter();
        if (gd.getCartridge().isSaveDirty() && now - lastBatterySave > perfFreq * 10) {
            gd.saveBattery();
            lastBatterySave = now;
        }

        // Frame limiter: sleep for most of the frame and spin for the last ms,
        // SDL_Delay oversleeps by about half a ms on average
        if (!fastForward) {
            uint64_t frameTicks = static_cast<uint64_t>(FRAME_TIME * perfFreq);
            uint64_t target = frameStart + frameTicks;
            now = SDL_GetPerformanceCounter();
            if (now < target) {
                int sleepMs = static_cast<int>((target - now) * 1000 / perfFreq) - 1;
                if (sleepMs > 0) SDL_Delay(sleepMs);
                while (SDL_GetPerformanceCounter() < target) {}
            }
            // A little late is made up on the next frame, a whole frame behind
            // (window dragged, PC busy) starts over instead of rushing to catch up
            frameStart = (now < target + frameTicks) ? target : now;
        } else {
            frameStart = SDL_GetPerformanceCounter();
        }
    }

    gd.saveBattery();

    audio.close();
    freeSkin();
    SDL_DestroyTexture(screen);
    SDL_DestroyRenderer(renderer);
    if (skinCache) SDL_FreeSurface(skinCache);
    SDL_FreeSurface(renderSurf);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}