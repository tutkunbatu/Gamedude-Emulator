#ifndef SKIN_H
#define SKIN_H

#include <SDL2/SDL.h>
#include <string>

// Window layout, the screen is drawn at 2x
const int SCALE = 2;
const int WIN_W = 480;
const int WIN_H = 756;
const int SCREEN_X = 80;
const int SCREEN_Y = 80;
const int SCREEN_W = 160 * SCALE;
const int SCREEN_H = 144 * SCALE;

struct ButtonStates {
    bool right = false;
    bool left = false;
    bool up = false;
    bool down = false;
    bool a = false;
    bool b = false;
    bool start = false;
    bool select = false;

    bool operator==(const ButtonStates& o) const {
        return right == o.right && left == o.left && up == o.up && down == o.down &&
               a == o.a && b == o.b && start == o.start && select == o.select;
    }
    bool operator!=(const ButtonStates& o) const { return !(*this == o); }
};

// Loads the logo and label images from assetDir. Missing images are just skipped.
void loadSkin(SDL_Renderer* renderer, const std::string& assetDir);
void freeSkin();

// Draws the console body, call before copying the game screen on top
void drawSkin(SDL_Renderer* renderer, const ButtonStates& btns);

#endif