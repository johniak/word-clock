#include "GifPlayer.h"

#include <HTTPClient.h>
#include <WiFi.h>

#include "SerialHelper.h"
#include "words.h"

#define MAX_GIF_SIZE 32768 // 32KB limit
#define MIN_FRAME_MS 20    // a GIF that asks for no delay would otherwise hog the loop

GifPlayer::GifPlayer()
{
    gif.begin(GIF_PALETTE_RGB888);
}

bool GifPlayer::download(const char *url)
{
    if (WiFi.status() != WL_CONNECTED)
        return false;

    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(5000);
    http.begin(url);
    if (http.GET() != HTTP_CODE_OK)
    {
        SERIAL_PRINTLN("Failed to download GIF");
        http.end();
        return false;
    }
    int size = http.getSize();
    if (size <= 0 || size > MAX_GIF_SIZE)
    {
        SERIAL_PRINTLN("GIF is missing its size or is over 32KB.");
        http.end();
        return false;
    }
    uint8_t *data = (uint8_t *)malloc(size);
    if (data == nullptr)
    {
        SERIAL_PRINTLN("Memory allocation failed for GIF");
        http.end();
        return false;
    }
    // readBytes waits for the rest of the body; half a GIF is not kept
    size_t got = http.getStream().readBytes(data, size);
    http.end();
    if (got != (size_t)size || !gif.open(data, size, GIFDraw))
    {
        SERIAL_PRINTLN("GIF did not arrive whole or cannot be read");
        free(data);
        return false;
    }
    free(buffer);
    buffer = data;
    loaded = true;
    SERIAL_PRINTLN("GIF downloaded and loaded successfully.");
    return true;
}

void GifPlayer::restart()
{
    if (loaded)
        gif.reset();
}

int GifPlayer::drawFrame(wc::Display &display)
{
    if (!loaded)
        return MIN_FRAME_MS;
    target = &display;
    int delayMs = 0;
    // false: don't wait here for the frame's delay, the caller holds the frame without blocking the loop
    if (gif.playFrame(false, &delayMs, this) <= 0)
        gif.reset(); // that was the last frame (or a broken one): start over
    display.show();
    return delayMs < MIN_FRAME_MS ? MIN_FRAME_MS : delayMs;
}

void GifPlayer::GIFDraw(GIFDRAW *pDraw)
{
    GifPlayer *self = (GifPlayer *)pDraw->pUser;
    if (self == nullptr || self->target == nullptr)
        return;
    wc::Display &display = *self->target;
    auto set = [&](int x, int y, const uint8_t *rgb)
    {
        display.setPixel(wc::ledIndex(pDraw->iX + x, y), ((uint32_t)rgb[0] << 16) | ((uint32_t)rgb[1] << 8) | rgb[2]);
    };

    uint8_t *s = pDraw->pPixels;
    uint8_t *pPal = (uint8_t *)pDraw->pPalette;
    int y = pDraw->iY + pDraw->y;

    if (pDraw->ucDisposalMethod == 2) // restore to background colour
    {
        for (int x = 0; x < pDraw->iWidth; x++)
        {
            if (s[x] == pDraw->ucTransparent)
                set(x, y, &pPal[pDraw->ucBackground * 3]);
        }
        pDraw->ucHasTransparency = 0;
    }

    for (int x = 0; x < pDraw->iWidth; x++)
    {
        if (pDraw->ucHasTransparency && s[x] == pDraw->ucTransparent)
            continue;
        set(x, y, &pPal[s[x] * 3]);
    }
}
