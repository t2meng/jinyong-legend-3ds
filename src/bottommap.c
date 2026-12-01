#include "jymain.h"

#ifdef __3DS__
extern const unsigned char map_png[];
extern const u32 map_png_size;

extern const unsigned char map_detail_png[];
extern const u32 map_detail_png_size;

enum { ScreenW = 320, ScreenH = 240, ViewH = 204 };
enum MapZoom { Overview, Native, DoubleSize };
static enum MapZoom zoom = Native;
static SDL_Surface *detail;
static SDL_Surface *background, *frame;
static SDL_Rect mapRect;
static int playerX = -1, playerY = -1;
static bool dirty;
static bool mapVisible = true, confirming, touchHeld;
static const SDL_Rect leftButton = {4, 207, 102, 30};
static const SDL_Rect zoomButton = {110, 207, 100, 30};
static const SDL_Rect rightButton = {214, 207, 102, 30};

enum BottomAction { NoAction, LeftAction, RightAction, ZoomAction };
static enum BottomAction pressed;

static enum BottomAction HitButton(const touchPosition *p)
{
    const SDL_Rect buttons[] = {leftButton, rightButton, zoomButton};
    for (int i = 0; i < (confirming || !mapVisible ? 2 : 3); ++i) {
        SDL_Rect r = buttons[i];
        if (p->px >= r.x && p->px < r.x + r.w && p->py >= r.y && p->py < r.y + r.h)
            return (enum BottomAction)(LeftAction + i);
    }
    return NoAction;
}

// Activate on release. A drag outside cancels the tap.
bool PollBottomTouch(void)
{
    if (!frame) return false;
    if (hidKeysHeld() & KEY_TOUCH) {
        touchPosition pos;
        hidTouchRead(&pos);
        enum BottomAction hit = HitButton(&pos);
        if (!touchHeld) pressed = hit;
        else if (hit != pressed) pressed = NoAction;
        touchHeld = true;
        return false;
    }
    if (!touchHeld) return false;
    touchHeld = false;
    enum BottomAction action = pressed;
    pressed = NoAction;
    if (action == NoAction) return false;
    bool restart = confirming && action == LeftAction;
    if (confirming) confirming = false;
    else if (action == RightAction) confirming = true;
    else if (action == ZoomAction) zoom = (zoom + 1) % 3;
    else mapVisible = !mapVisible;
    dirty = true;
    DrawBottomMap(false);
    return restart;
}

bool BottomConfirming(void) { return confirming; }

void ResetBottomTouch(void)
{
    pressed = NoAction;
    touchHeld = true; // Ignore any touch held through sleep.
}

static void Caption(SDL_Rect box, const char *text)
{
    TTF_Font *font = GetFont("sdmc:/3ds/jy/font/simsun.ttf", 15);
    SDL_Color white = {255,255,255,0};
    SDL_Surface *label = font ? TTF_RenderUTF8_Blended(font, text, white) : NULL;
    if (label) {
        SDL_Rect pos = {box.x + (box.w-label->w)/2, box.y + (box.h-label->h)/2, 0, 0};
        SDL_BlitSurface(label, NULL, frame, &pos);
        SDL_FreeSurface(label);
    }
}

void InitBottomMap(void)
{
    frame = SDL_CreateRGBSurface(SDL_SWSURFACE, ScreenW, ScreenH, 16, 0xf800, 0x07e0, 0x001f, 0);
    if (!frame) return;
    background = SDL_ConvertSurface(frame, frame->format, SDL_SWSURFACE);
    SDL_RWops *source = SDL_RWFromConstMem(map_png, (int)map_png_size);
    SDL_Surface *image = source ? IMG_Load_RW(source, 1) : NULL;
    if (!image) JY_Error("Cannot decode embedded map: %s", SDL_GetError());
    if (background && image && image->w <= ScreenW && image->h <= 204) {
        SDL_FillRect(background, NULL, 0);
        mapRect.x = (ScreenW - image->w) / 2;
        mapRect.y = (204 - image->h) / 2;
        if (SDL_BlitSurface(image, NULL, background, &mapRect) < 0)
            mapRect.h = 0;
    }
    SDL_FreeSurface(image);
    source = SDL_RWFromConstMem(map_detail_png, (int)map_detail_png_size);
    image = source ? IMG_Load_RW(source, 1) : NULL;
    if (image) {
        detail = SDL_ConvertSurface(image, frame->format, SDL_SWSURFACE);
        SDL_FreeSurface(image);
    }
    if (!detail) JY_Error("Cannot prepare map detail: %s", SDL_GetError());
    dirty = true;
    gfxSetScreenFormat(GFX_BOTTOM, GSP_RGB565_OES);
}

void FreeBottomMap(void)
{
    SDL_FreeSurface(frame);
    SDL_FreeSurface(background);
    SDL_FreeSurface(detail);
    detail = NULL;
    frame = background = NULL;
}

void SetMapPosition(int x, int y)
{
    if (playerX != x || playerY != y) {
        playerX = x;
        playerY = y;
        if (mapVisible && !confirming) dirty = true;
    }
}

void DrawBottomMap(bool force)
{
    if (!frame || (!force && !dirty)) return;
    SDL_FillRect(frame, NULL, 0);
    bool located = playerX >= 0 && playerX < 480 && playerY >= 0 && playerY < 480;
    bool show = mapVisible && !confirming;
    int x = 0, y = 0;
    // Origin and 450 ticks on the printed axes, in original image pixels.
    int sourceX = 85 + (playerX * 954 + 225) / 450;
    int sourceY = 145 + (playerY * 1030 + 225) / 450;
    if (show && detail && zoom != Overview) {
        int scale = zoom == Native ? 1 : 2;
        SDL_Rect crop = {0, 0, ScreenW / scale, ViewH / scale};
        int centerX = located ? sourceX : detail->w / 2;
        int centerY = located ? sourceY : detail->h / 2;
        crop.x = limitX(centerX - crop.w / 2, 0, detail->w - crop.w);
        crop.y = limitX(centerY - crop.h / 2, 0, detail->h - crop.h);
        SDL_Rect view = {0, 0, ScreenW, ViewH};
        if (scale == 1) SDL_BlitSurface(detail, &crop, frame, &view);
        else SDL_SoftStretch(detail, &crop, frame, &view);
        x = (sourceX - crop.x) * scale;
        y = (sourceY - crop.y) * scale;
    } else if (show && background && mapRect.h) {
        SDL_BlitSurface(background, NULL, frame, NULL);
        x = mapRect.x + sourceX * mapRect.w / 1181;
        y = mapRect.y + sourceY * mapRect.h / 1331;
    } else {
        show = false;
    }
    if (show && located) {
        SDL_Rect outline = {x-3, y-3, 7, 7}, marker = {x-2, y-2, 5, 5};
        SDL_FillRect(frame, &outline, 0);
        SDL_FillRect(frame, &marker, 0xf800);
        char coords[24];
        snprintf(coords, sizeof(coords), "%d,%d", playerX, playerY);
        TTF_Font *font = GetFont("sdmc:/3ds/jy/font/simsun.ttf", 12);
        SDL_Color white = {255,255,255,0};
        SDL_Surface *label = font ? TTF_RenderText_Solid(font, coords, white) : NULL;
        if (label) {
            SDL_Rect pos = {2, 2, 0, 0};
            SDL_Rect plate = {0, 0, label->w + 4, label->h + 4};
            SDL_FillRect(frame, &plate, 0);
            SDL_BlitSurface(label, NULL, frame, &pos);
            SDL_FreeSurface(label);
        }
    }
    SDL_Rect left = leftButton, right = rightButton;
    SDL_FillRect(frame, &left, confirming ? 0x9000 : 0x2945);
    SDL_FillRect(frame, &right, 0x2945);
    Caption(left, confirming ? "确认重启" : (mapVisible ? "关闭地图" : "打开地图"));
    Caption(right, confirming ? "取消" : "重启游戏");
    if (!confirming && mapVisible) {
        static const char *const zoomLabels[] = {"缩放：全图", "缩放：原大", "缩放：2倍"};
        SDL_Rect button = zoomButton;
        SDL_FillRect(frame, &button, 0x2945);
        Caption(button, zoomLabels[detail ? zoom : Overview]);
    }
    if (confirming) {
        Caption((SDL_Rect){0, 64, ScreenW, 32}, "确定要重启游戏吗？");
        Caption((SDL_Rect){0, 96, ScreenW, 32}, "未保存的进度将丢失");
    }
    u16 *pixels = (u16 *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
    if (!pixels) return;
    for (int y = 0; y < ScreenH; ++y) {
        const u16 *row = (const u16 *)((const u8 *)frame->pixels + y * frame->pitch);
        for (int x = 0; x < ScreenW; ++x)
            pixels[x * ScreenH + ScreenH - 1 - y] = row[x];
    }
    GSPGPU_FlushDataCache(pixels, ScreenW * ScreenH * sizeof(*pixels));
    gfxScreenSwapBuffers(GFX_BOTTOM, false);
    dirty = false;
}
#endif
