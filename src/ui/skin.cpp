#include "skin.h"
#include <algorithm>
#include <cmath>

struct Col { uint8_t r, g, b; };

const Col BODY       = {183, 180, 170};
const Col BODY_DARK  = {145, 142, 133}; // top band
const Col BEZEL      = { 14,  14,  14};
const Col SCR_BORDER = { 80,  84, 100};
const Col SCREEN_OFF = { 10,  44,  10};
const Col DPAD_N     = { 28,  28,  28};
const Col DPAD_P     = { 70,  70,  70}; // pressed
const Col AB_N       = {108,  10,  40};
const Col AB_P       = {158,  48,  76};
const Col SS_N       = { 52,  52,  52}; // start/select
const Col SS_P       = { 98,  98,  98};
const Col LED_GREEN  = {  0, 190,  38};
const Col RIM        = { 12,  12,  12};

static SDL_Texture* logoTex = nullptr;
static SDL_Texture* startTex = nullptr;
static SDL_Texture* selectTex = nullptr;
static SDL_Texture* aTex = nullptr;
static SDL_Texture* bTex = nullptr;

static void set(SDL_Renderer* r, Col c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
}

static void blendColor(SDL_Renderer* r, uint8_t R, uint8_t G, uint8_t B, uint8_t A) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, R, G, B, A);
}

static void noBlend(SDL_Renderer* r) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

// Black background is keyed out so only the text shows
static SDL_Texture* loadImage(SDL_Renderer* renderer, const std::string& path) {
    SDL_Surface* surf = SDL_LoadBMP(path.c_str());
    if (!surf) return nullptr;

    SDL_SetColorKey(surf, SDL_TRUE, SDL_MapRGB(surf->format, 0, 0, 0));
    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_FreeSurface(surf);
    if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    return tex;
}

void loadSkin(SDL_Renderer* renderer, const std::string& assetDir) {
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    logoTex = loadImage(renderer, assetDir + "gamedude_logo.bmp");
    startTex = loadImage(renderer, assetDir + "gamedude_start.bmp");
    selectTex = loadImage(renderer, assetDir + "gamedude_select.bmp");
    aTex = loadImage(renderer, assetDir + "gamedude_a.bmp");
    bTex = loadImage(renderer, assetDir + "gamedude_b.bmp");
}

void freeSkin() {
    SDL_Texture* textures[] = { logoTex, startTex, selectTex, aTex, bTex };
    for (SDL_Texture* t : textures) {
        if (t) SDL_DestroyTexture(t);
    }
    logoTex = startTex = selectTex = aTex = bTex = nullptr;
}

static void fillCircle(SDL_Renderer* r, int cx, int cy, int rad) {
    for (int dy = -rad; dy <= rad; ++dy) {
        int dx = (int)std::sqrt((double)(rad * rad - dy * dy));
        SDL_RenderDrawLine(r, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

// Alpha for a pixel at distance dist from a corner center, smooths the edge
static uint8_t edgeAlpha(double dist, int rad) {
    if (dist <= rad - 0.5) return 255;
    double t = rad + 0.5 - dist;
    return (uint8_t)std::max(0.0, std::min(255.0, t * 255.0));
}

// Rounded rectangle with anti-aliased corners
static void fillRoundRectAA(SDL_Renderer* r, int x, int y, int w, int h, int rad, Col c) {
    if (rad * 2 > w) rad = w / 2;
    if (rad * 2 > h) rad = h / 2;

    set(r, c);
    SDL_Rect rects[3] = {
        {x + rad,     y,       w - rad * 2, h},
        {x,           y + rad, rad,         h - rad * 2},
        {x + w - rad, y + rad, rad,         h - rad * 2},
    };
    SDL_RenderFillRects(r, rects, 3);

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    const int cxArr[4] = {x + rad, x + w - rad, x + rad,     x + w - rad};
    const int cyArr[4] = {y + rad, y + rad,     y + h - rad, y + h - rad};
    const int sxArr[4] = {-1,  1, -1,  1};
    const int syArr[4] = {-1, -1,  1,  1};
    for (int i = 0; i < 4; ++i) {
        for (int dy = 0; dy <= rad + 1; ++dy) {
            for (int dx = 0; dx <= rad + 1; ++dx) {
                double dist = std::sqrt((double)(dx * dx + dy * dy));
                if (dist > rad + 1.0) continue;
                SDL_SetRenderDrawColor(r, c.r, c.g, c.b, edgeAlpha(dist, rad));
                SDL_RenderDrawPoint(r, cxArr[i] + sxArr[i] * dx, cyArr[i] + syArr[i] * dy);
            }
        }
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

// Same but only the top corners are rounded
static void fillTopRoundedRectAA(SDL_Renderer* r, int x, int y, int w, int h, int rad, Col c) {
    set(r, c);
    SDL_Rect rects[3] = {
        {x + rad,     y,       w - rad * 2, h},
        {x,           y + rad, rad,         h - rad},
        {x + w - rad, y + rad, rad,         h - rad},
    };
    SDL_RenderFillRects(r, rects, 3);

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    const int cxArr[2] = {x + rad, x + w - rad};
    const int sxArr[2] = {-1, 1};
    for (int i = 0; i < 2; ++i) {
        for (int dy = 0; dy <= rad + 1; ++dy) {
            for (int dx = 0; dx <= rad + 1; ++dx) {
                double dist = std::sqrt((double)(dx * dx + dy * dy));
                if (dist > rad + 1.0) continue;
                SDL_SetRenderDrawColor(r, c.r, c.g, c.b, edgeAlpha(dist, rad));
                SDL_RenderDrawPoint(r, cxArr[i] + sxArr[i] * dx, y + rad - dy);
            }
        }
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

// No anti-aliasing, for small things
static void fillRoundRect(SDL_Renderer* r, int x, int y, int w, int h, int rad) {
    if (rad * 2 > w) rad = w / 2;
    if (rad * 2 > h) rad = h / 2;
    SDL_Rect center = {x + rad,     y,       w - rad * 2, h};
    SDL_Rect left   = {x,           y + rad, rad,         h - rad * 2};
    SDL_Rect right  = {x + w - rad, y + rad, rad,         h - rad * 2};
    SDL_RenderFillRect(r, &center);
    SDL_RenderFillRect(r, &left);
    SDL_RenderFillRect(r, &right);
    fillCircle(r, x + rad,     y + rad,     rad);
    fillCircle(r, x + w - rad, y + rad,     rad);
    fillCircle(r, x + rad,     y + h - rad, rad);
    fillCircle(r, x + w - rad, y + h - rad, rad);
}

static void fillAngledPill(SDL_Renderer* r, int cx, int cy, int w, int h, int shear) {
    int halfH = h / 2;
    for (int dy = -halfH; dy <= halfH; ++dy) {
        double t = (double)dy / (halfH + 1);
        int hw = (int)(w / 2.0 * std::sqrt(1.0 - t * t * 0.7));
        int xOff = shear * dy / (halfH + 1);
        SDL_RenderDrawLine(r, cx - hw + xOff, cy + dy, cx + hw + xOff, cy + dy);
    }
}

static void drawDpad(SDL_Renderer* r, int cx, int cy, const ButtonStates& bs) {
    const int ARM = 14;
    const int LEN = 44;

    // Shadow
    blendColor(r, 0, 0, 0, 55);
    { SDL_Rect rect = {cx - ARM + 4, cy - LEN + 5, ARM * 2, LEN * 2 + 1}; SDL_RenderFillRect(r, &rect); }
    { SDL_Rect rect = {cx - LEN + 4, cy - ARM + 5, LEN * 2 + 1, ARM * 2}; SDL_RenderFillRect(r, &rect); }
    fillCircle(r, cx + 4,       cy - LEN + 5, ARM);
    fillCircle(r, cx + 4,       cy + LEN + 5, ARM);
    fillCircle(r, cx - LEN + 4, cy + 5,       ARM);
    fillCircle(r, cx + LEN + 4, cy + 5,       ARM);
    noBlend(r);

    set(r, bs.up ? DPAD_P : DPAD_N);
    { SDL_Rect rect = {cx - ARM, cy - LEN, ARM * 2, LEN}; SDL_RenderFillRect(r, &rect); }
    fillCircle(r, cx, cy - LEN, ARM);

    set(r, bs.down ? DPAD_P : DPAD_N);
    { SDL_Rect rect = {cx - ARM, cy, ARM * 2, LEN}; SDL_RenderFillRect(r, &rect); }
    fillCircle(r, cx, cy + LEN, ARM);

    set(r, bs.left ? DPAD_P : DPAD_N);
    { SDL_Rect rect = {cx - LEN, cy - ARM, LEN, ARM * 2}; SDL_RenderFillRect(r, &rect); }
    fillCircle(r, cx - LEN, cy, ARM);

    set(r, bs.right ? DPAD_P : DPAD_N);
    { SDL_Rect rect = {cx, cy - ARM, LEN, ARM * 2}; SDL_RenderFillRect(r, &rect); }
    fillCircle(r, cx + LEN, cy, ARM);

    set(r, DPAD_N);
    { SDL_Rect rect = {cx - ARM, cy - ARM, ARM * 2, ARM * 2}; SDL_RenderFillRect(r, &rect); }

    // Highlight on the end of each arm
    blendColor(r, 255, 255, 255, 18);
    { SDL_Rect hl = {cx - ARM + 2, cy - LEN + 1, ARM * 2 - 4, 2}; SDL_RenderFillRect(r, &hl); }
    { SDL_Rect hl = {cx - ARM + 2, cy + LEN - 3, ARM * 2 - 4, 2}; SDL_RenderFillRect(r, &hl); }
    { SDL_Rect hl = {cx - LEN + 1, cy - ARM + 2, 2, ARM * 2 - 4}; SDL_RenderFillRect(r, &hl); }
    { SDL_Rect hl = {cx + LEN - 3, cy - ARM + 2, 2, ARM * 2 - 4}; SDL_RenderFillRect(r, &hl); }
    noBlend(r);
}

static void drawABButton(SDL_Renderer* r, int cx, int cy, int rad, bool pressed, Col col, Col colP) {
    int ox = pressed ? 1 : 0;
    int oy = pressed ? 2 : 0;

    if (!pressed) {
        // Soft shadow in 3 layers
        blendColor(r, 0, 0, 0, 22); fillCircle(r, cx + 4, cy + 6, rad + 3);
        blendColor(r, 0, 0, 0, 38); fillCircle(r, cx + 3, cy + 5, rad + 1);
        blendColor(r, 0, 0, 0, 55); fillCircle(r, cx + 2, cy + 4, rad);
        noBlend(r);
    }

    set(r, RIM);
    fillCircle(r, cx + ox, cy + oy, rad + 1);

    set(r, pressed ? colP : col);
    fillCircle(r, cx + ox, cy + oy, rad);

    // Shine
    blendColor(r, 255, 255, 255, 28);
    fillCircle(r, cx + ox - 2, cy + oy - 3, rad - 3);
    blendColor(r, 255, 255, 255, pressed ? 12 : 65);
    fillCircle(r, cx + ox - rad / 3, cy + oy - rad / 2, rad / 4);
    noBlend(r);
}

static void drawPill(SDL_Renderer* r, int cx, int cy, bool pressed) {
    if (!pressed) {
        blendColor(r, 0, 0, 0, 45);
        fillAngledPill(r, cx + 2, cy + 3, 52, 14, -8);
        noBlend(r);
    }
    set(r, pressed ? SS_P : SS_N);
    fillAngledPill(r, cx, cy, 52, 14, -8);

    blendColor(r, 255, 255, 255, 20);
    fillAngledPill(r, cx, cy - 3, 50, 4, -8);
    noBlend(r);
}

static void drawSpeaker(SDL_Renderer* r, int x, int y) {
    for (int col = 0; col < 6; ++col) {
        for (int row = 0; row < 4; ++row) {
            int sx = x + col * 13;
            int sy = y + row * 18;
            blendColor(r, 0, 0, 0, 60);
            fillRoundRect(r, sx + 1, sy + 2, 7, 12, 3);
            noBlend(r);
            set(r, BODY_DARK);
            fillRoundRect(r, sx, sy, 7, 12, 3);
        }
    }
}

// Lighter at the top and darker at the bottom so the body doesn't look flat
static void drawBodyShading(SDL_Renderer* r) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    SDL_SetRenderDrawColor(r, 255, 252, 244, 20);
    { SDL_Rect b = {0,  0, WIN_W, 35}; SDL_RenderFillRect(r, &b); }
    SDL_SetRenderDrawColor(r, 255, 252, 244, 10);
    { SDL_Rect b = {0, 35, WIN_W, 45}; SDL_RenderFillRect(r, &b); }

    SDL_SetRenderDrawColor(r, 0, 0, 0, 12);
    { SDL_Rect b = {0, WIN_H - 220, WIN_W, 70}; SDL_RenderFillRect(r, &b); }
    SDL_SetRenderDrawColor(r, 0, 0, 0, 22);
    { SDL_Rect b = {0, WIN_H - 150, WIN_W, 55}; SDL_RenderFillRect(r, &b); }
    SDL_SetRenderDrawColor(r, 0, 0, 0, 34);
    { SDL_Rect b = {0, WIN_H - 95, WIN_W, 45}; SDL_RenderFillRect(r, &b); }
    SDL_SetRenderDrawColor(r, 0, 0, 0, 48);
    { SDL_Rect b = {0, WIN_H - 50, WIN_W, 50}; SDL_RenderFillRect(r, &b); }

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

static void drawLogo(SDL_Renderer* renderer) {
    if (!logoTex) return;

    const int DW = 400;
    const int DH = 54;
    int tx = (WIN_W - DW) / 2;
    int ty = SCREEN_Y + SCREEN_H + 26;

    // Drop shadow
    SDL_SetTextureBlendMode(logoTex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(logoTex, 0, 0, 0);
    SDL_SetTextureAlphaMod(logoTex, 155);
    { SDL_Rect d = {tx + 1, ty + 2, DW, DH}; SDL_RenderCopy(renderer, logoTex, nullptr, &d); }

    SDL_SetTextureColorMod(logoTex, 255, 255, 255);
    SDL_SetTextureAlphaMod(logoTex, 255);
    { SDL_Rect d = {tx, ty, DW, DH}; SDL_RenderCopy(renderer, logoTex, nullptr, &d); }

    // Faint highlight up and left of it
    SDL_SetTextureBlendMode(logoTex, SDL_BLENDMODE_ADD);
    SDL_SetTextureAlphaMod(logoTex, 35);
    { SDL_Rect d = {tx - 1, ty - 1, DW, DH}; SDL_RenderCopy(renderer, logoTex, nullptr, &d); }
    SDL_SetTextureBlendMode(logoTex, SDL_BLENDMODE_BLEND);
}

// src is where the text is inside the image, drawn at 2x centered on cx
static void drawLabel(SDL_Renderer* renderer, SDL_Texture* tex, SDL_Rect src, int cx, int y) {
    if (!tex) return;
    SDL_Rect dst = {cx - src.w, y, src.w * 2, src.h * 2};
    SDL_RenderCopy(renderer, tex, &src, &dst);
}

void drawSkin(SDL_Renderer* renderer, const ButtonStates& bs) {
    fillRoundRectAA(renderer, 0, 0, WIN_W, WIN_H, 32, BODY);
    fillTopRoundedRectAA(renderer, 0, 0, WIN_W, 54, 32, BODY_DARK);
    drawBodyShading(renderer);

    // Stripes on the top band
    set(renderer, BODY);
    { SDL_Rect r = {SCREEN_X, 18, SCREEN_W, 10}; SDL_RenderFillRect(renderer, &r); }
    set(renderer, BODY_DARK);
    { SDL_Rect r = {SCREEN_X, 14, SCREEN_W, 3}; SDL_RenderFillRect(renderer, &r); }
    { SDL_Rect r = {SCREEN_X, 30, SCREEN_W, 3}; SDL_RenderFillRect(renderer, &r); }

    // Power LED with a glow around it
    blendColor(renderer, 0, 200, 40, 35);
    fillCircle(renderer, 28, 44, 10);
    noBlend(renderer);
    set(renderer, LED_GREEN);
    fillCircle(renderer, 28, 44, 5);
    blendColor(renderer, 200, 255, 200, 180);
    fillCircle(renderer, 26, 42, 2);
    noBlend(renderer);

    // Screen bezel
    fillRoundRectAA(renderer, SCREEN_X - 22, SCREEN_Y - 22, SCREEN_W + 44, SCREEN_H + 44, 12, SCR_BORDER);

    // Darker top/left and lighter bottom/right edges so the screen looks sunk in
    blendColor(renderer, 0, 0, 0, 70);
    { SDL_Rect r = {SCREEN_X - 22, SCREEN_Y - 22, SCREEN_W + 44, 4}; SDL_RenderFillRect(renderer, &r); }
    { SDL_Rect r = {SCREEN_X - 22, SCREEN_Y - 22, 4, SCREEN_H + 44}; SDL_RenderFillRect(renderer, &r); }
    blendColor(renderer, 255, 255, 255, 14);
    { SDL_Rect r = {SCREEN_X - 22, SCREEN_Y + SCREEN_H + 18, SCREEN_W + 44, 4}; SDL_RenderFillRect(renderer, &r); }
    { SDL_Rect r = {SCREEN_X + SCREEN_W + 18, SCREEN_Y - 22, 4, SCREEN_H + 44}; SDL_RenderFillRect(renderer, &r); }
    noBlend(renderer);

    set(renderer, SCREEN_OFF);
    { SDL_Rect r = {SCREEN_X, SCREEN_Y, SCREEN_W, SCREEN_H}; SDL_RenderFillRect(renderer, &r); }

    set(renderer, BEZEL);
    { SDL_Rect r = {SCREEN_X - 3, SCREEN_Y - 3, SCREEN_W + 6, 2}; SDL_RenderFillRect(renderer, &r); }
    { SDL_Rect r = {SCREEN_X - 3, SCREEN_Y - 3, 2, SCREEN_H + 6}; SDL_RenderFillRect(renderer, &r); }

    drawLogo(renderer);

    drawDpad(renderer, 108, 524, bs);
    drawABButton(renderer, 332, 524, 22, bs.b, AB_N, AB_P);
    drawABButton(renderer, 384, 490, 22, bs.a, AB_N, AB_P);

    // Marks under the buttons
    set(renderer, BODY_DARK);
    { SDL_Rect r = {330, 546, 10, 3}; SDL_RenderFillRect(renderer, &r); }
    { SDL_Rect r = {382, 512, 10, 3}; SDL_RenderFillRect(renderer, &r); }

    drawPill(renderer, 193, 625, bs.select);
    drawPill(renderer, 261, 614, bs.start);

    drawLabel(renderer, startTex,  {1, 2, 25, 5}, 261, 631);
    drawLabel(renderer, selectTex, {2, 3, 30, 5}, 193, 638);
    drawLabel(renderer, aTex,      {10, 3, 4, 5}, 386, 518);
    drawLabel(renderer, bTex,      {10, 3, 4, 5}, 334, 552);

    set(renderer, BODY_DARK);
    { SDL_Rect r = {168, 636, 50, 2}; SDL_RenderFillRect(renderer, &r); }
    { SDL_Rect r = {236, 626, 50, 2}; SDL_RenderFillRect(renderer, &r); }

    drawSpeaker(renderer, 346, 588);

    // Headphone jack and link port notches on the top edge
    set(renderer, BEZEL);
    fillRoundRect(renderer, 56, 0, 20, 8, 4);
    fillRoundRect(renderer, WIN_W - 96, 0, 40, 8, 4);
}