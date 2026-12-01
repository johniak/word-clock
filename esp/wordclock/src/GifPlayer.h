// The hourly animation: a small GIF downloaded once and played on the LEDs frame by frame.
#ifndef GIF_PLAYER_H
#define GIF_PLAYER_H

#include <AnimatedGIF.h>
#include <Arduino.h>

#include "tests.h"

class GifPlayer : public wc::GifSource
{
public:
    GifPlayer();
    bool download(const char *url); // blocks for the length of the download; loop task only

    bool available() override { return loaded; }
    void restart() override;
    int drawFrame(wc::Display &display) override;

private:
    static void GIFDraw(GIFDRAW *pDraw);

    AnimatedGIF gif;
    uint8_t *buffer = nullptr;
    bool loaded = false;
    wc::Display *target = nullptr;
};

#endif
