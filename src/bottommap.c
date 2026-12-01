#include "jymain.h"

#ifdef __3DS__
extern const unsigned char map_png[];
extern const u32 map_png_size;

extern const unsigned char map_detail_png[];
extern const u32 map_detail_png_size;

enum { ScreenW = 320, ScreenH = 240, ViewW = 232, ViewH = ScreenH };
enum MapZoom { Native, TwoThirds, HalfSize, OneThird, Overview };
// Number of half source pixels per screen pixel at each cropped zoom level.
static const int zoomSteps[] = {2, 3, 4, 6};
static enum MapZoom zoom = Native;
static SDL_Surface *detail;
static SDL_Surface *background, *frame;
static SDL_Rect mapRect;
static int playerX = -1, playerY = -1;
static int viewX, viewY;
static bool followPlayer = true, dragging;
static touchPosition lastTouch;
static bool dirty;
static bool mapVisible = true, confirming, touchHeld;
static const SDL_Rect visibilityButton = {ViewW + 2, 52, 84, 30};
static const SDL_Rect zoomInButton = {ViewW + 2, 90, 84, 30};
static const SDL_Rect zoomOutButton = {ViewW + 2, 128, 84, 30};
static const SDL_Rect restartButton = {ViewW + 2, 166, 84, 30};

enum BottomAction { NoAction, VisibilityAction, RestartAction, ZoomInAction, ZoomOutAction };
static enum BottomAction pressed;

static enum BottomAction HitButton(const touchPosition *p)
{
    const SDL_Rect buttons[] = {visibilityButton, restartButton, zoomInButton, zoomOutButton};
    for (int i = 0; i < (confirming || !mapVisible ? 2 : 4); ++i) {
        enum BottomAction action = VisibilityAction + i;
        if (action == ZoomInAction && (!detail || zoom == Native)) continue;
        if (action == ZoomOutAction && (!detail || zoom == Overview)) continue;
        SDL_Rect r = buttons[i];
        if (p->px >= r.x && p->px < r.x + r.w && p->py >= r.y && p->py < r.y + r.h)
            return action;
    }
    return NoAction;
}

bool PollBottomTouch(void)
{
    if (!frame) return false;
    if (hidKeysHeld() & KEY_TOUCH) {
        touchPosition pos;
        hidTouchRead(&pos);
        enum BottomAction hit = HitButton(&pos);
        if (!touchHeld) {
            pressed = hit;
            dragging = mapVisible && !confirming && detail && zoom != Overview && pos.px < ViewW;
        } else if (dragging) {
            int dx = (int)lastTouch.px - pos.px;
            int dy = (int)lastTouch.py - pos.py;
            if (dx || dy) {
                int step = zoomSteps[zoom];
                followPlayer = false;
                // Keep half-pixel offsets so short drags accumulate at 2/3 scale.
                viewX += dx * step;
                viewY += dy * step;
                dirty = true;
                DrawBottomMap(false);
            }
        } else if (hit != pressed) {
            pressed = NoAction;
        }
        lastTouch = pos;
        touchHeld = true;
        return false;
    }
    if (!touchHeld) return false;
    touchHeld = false;
    dragging = false;
    enum BottomAction action = pressed;
    pressed = NoAction;
    if (action == NoAction) return false;
    bool restart = confirming && action == VisibilityAction;
    if (confirming) confirming = false;
    else if (action == RestartAction) confirming = true;
    else if (action == ZoomInAction || action == ZoomOutAction) {
        zoom += action == ZoomInAction ? -1 : 1;
        followPlayer = true;
    }
    else mapVisible = !mapVisible;
    dirty = true;
    DrawBottomMap(false);
    return restart;
}

bool BottomConfirming(void) { return confirming; }

void ResetBottomTouch(void)
{
    pressed = NoAction;
    dragging = false;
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
    if (background && image && image->w <= ViewW && image->h <= ViewH) {
        SDL_FillRect(background, NULL, 0);
        mapRect = (SDL_Rect){(ViewW - image->w) / 2, (ViewH - image->h) / 2,
                            image->w, image->h};
        SDL_Rect dest = mapRect;
        if (SDL_BlitSurface(image, NULL, background, &dest) < 0)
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
        if (x < 0 || y < 0) followPlayer = true;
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
    // Project world coordinates using the printed origin and 450 ticks.
    int sourceX = located ? 85 + (playerX * 957 + 225) / 450 : 0;
    int sourceY = located ? 145 + (playerY * 1030 + 225) / 450 : 0;
    SDL_Rect view = {0, 0, ViewW, ViewH};
    if (show && detail && zoom != Overview) {
        int step = zoomSteps[zoom];
        SDL_Rect crop = {0, 0, ViewW * step / 2, ViewH * step / 2};
        if (followPlayer) {
            viewX = 2 * (located ? sourceX : detail->w / 2) - crop.w;
            viewY = 2 * (located ? sourceY : detail->h / 2) - crop.h;
        }
        viewX = limitX(viewX, 0, 2 * (detail->w - crop.w));
        viewY = limitX(viewY, 0, 2 * (detail->h - crop.h));
        crop.x = viewX / 2;
        crop.y = viewY / 2;
        SDL_Rect dest = view;
        if (zoom == Native) SDL_BlitSurface(detail, &crop, frame, &dest);
        else SDL_SoftStretch(detail, &crop, frame, &dest);
        if (sourceX >= crop.x && sourceY >= crop.y) {
            x = (sourceX - crop.x) * 2 / step;
            y = (sourceY - crop.y) * 2 / step;
        } else {
            x = y = -1;
        }
    } else if (show && background && mapRect.h) {
        SDL_BlitSurface(background, NULL, frame, NULL);
        x = mapRect.x + sourceX * mapRect.w / (detail ? detail->w : 1181);
        y = mapRect.y + sourceY * mapRect.h / (detail ? detail->h : 1331);
    } else {
        show = false;
    }
    if (show && located) {
        if (x >= 0 && x < ViewW && y >= 0 && y < ViewH) {
            SDL_Rect outline = {x-4, y-4, 9, 9};
            SDL_Rect ring = {x-3, y-3, 7, 7};
            SDL_Rect marker = {x-2, y-2, 5, 5};
            SDL_SetClipRect(frame, &view);
            SDL_FillRect(frame, &outline, 0);
            SDL_FillRect(frame, &ring, 0xffff);
            SDL_FillRect(frame, &marker, 0xf800);
            SDL_SetClipRect(frame, NULL);
        }
        char coords[24];
        snprintf(coords, sizeof(coords), "%d,%d", playerX, playerY);
        TTF_Font *font = GetFont("sdmc:/3ds/jy/font/simsun.ttf", 12);
        SDL_Color white = {255,255,255,0};
        SDL_Surface *label = font ? TTF_RenderText_Solid(font, coords, white) : NULL;
        if (label) {
            int top = x >= 0 && x < label->w + 8 && y >= 0 && y < label->h + 8
                ? ViewH - label->h - 4 : 0;
            SDL_Rect pos = {2, top + 2, 0, 0};
            SDL_Rect plate = {0, top, label->w + 4, label->h + 4};
            SDL_FillRect(frame, &plate, 0);
            SDL_BlitSurface(label, NULL, frame, &pos);
            SDL_FreeSurface(label);
        }
    }
    SDL_Rect visibility = visibilityButton, restart = restartButton;
    SDL_FillRect(frame, &visibility, confirming ? 0x9000 : 0x2945);
    SDL_FillRect(frame, &restart, 0x2945);
    Caption(visibility, confirming ? "确认重启" : (mapVisible ? "关闭地图" : "打开地图"));
    Caption(restart, confirming ? "取消" : "重启游戏");
    if (!confirming && mapVisible) {
        static const char *const zoomLabels[] = {"原始", "2/3 倍", "0.5 倍", "1/3 倍", "全图"};
        SDL_Rect in = zoomInButton, out = zoomOutButton;
        SDL_FillRect(frame, &in, detail && zoom != Native ? 0x2945 : 0x1082);
        SDL_FillRect(frame, &out, detail && zoom != Overview ? 0x2945 : 0x1082);
        Caption((SDL_Rect){ViewW + 2, 24, 84, 24}, zoomLabels[detail ? zoom : Overview]);
        Caption(in, "放大");
        Caption(out, "缩小");
    }
    if (confirming) {
        Caption((SDL_Rect){0, 88, ViewW, 32}, "确定要重启游戏吗？");
        Caption((SDL_Rect){0, 120, ViewW, 32}, "未保存的进度将丢失");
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
