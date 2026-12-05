#include "jymain.h"

#ifdef __3DS__
extern const unsigned char bottom_background_png[];
extern const u32 bottom_background_png_size;
extern const unsigned char map_detail_png[];
extern const u32 map_detail_png_size;
extern const unsigned char map_overview_png[];
extern const u32 map_overview_png_size;
extern const unsigned char bottom_buttons_png[];
extern const u32 bottom_buttons_png_size;

enum { ScreenW = 320, ScreenH = 240, ViewW = 232, ButtonW = 84, ButtonH = 30 };
#ifdef JY_CLZR
enum { MapLeft = 0, MapTop = 0, MapWidth = 960, MapHeight = 960 };
#else
enum { MapLeft = 38, MapTop = 104, MapWidth = 1085, MapHeight = 1130 };
#endif
enum MapZoom { Native, TwoThirds, HalfSize, OneThird, Overview };
enum ButtonStyle { Jade, Cinnabar, Disabled };
// Number of half source pixels per screen pixel at each cropped zoom level.
#ifdef JY_CLZR
static const char *const zoomMaps[] = {
    "romfs:/pic/world.png", "romfs:/pic/world-640.png",
    "romfs:/pic/world-480.png", "romfs:/pic/world-320.png"
};
#endif
static enum MapZoom zoom = Overview;
static SDL_Surface *detail, *overview, *scaledMap;
static SDL_Surface *background, *buttons, *frame;
static const SDL_Rect mapWindow = {16, 9, 201, 209};
static const SDL_Color ivory = {246, 229, 190, 0};
static const SDL_Color mutedIvory = {188, 170, 136, 0};
static const SDL_Color ink = {57, 38, 24, 0};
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

static int ViewStep(void)
{
#ifdef JY_CLZR
    // Each level has labels drawn at display resolution.
    return 2;
#else
    static const int steps[] = {2, 3, 4, 6};
    return steps[zoom];
#endif
}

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
            dragging = mapVisible && !confirming && detail && zoom != Overview &&
                pos.px >= mapWindow.x && pos.px < mapWindow.x + mapWindow.w &&
                pos.py >= mapWindow.y && pos.py < mapWindow.y + mapWindow.h;
        } else if (dragging) {
            int dx = (int)lastTouch.px - pos.px;
            int dy = (int)lastTouch.py - pos.py;
            if (dx || dy) {
                int step = ViewStep();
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
        enum MapZoom next = zoom + (action == ZoomInAction ? -1 : 1);
#ifdef JY_CLZR
        if (next != Overview) {
            SDL_Surface *map = IMG_Load(zoomMaps[next]);
            if (!map) {
                JY_Error("Cannot load %s: %s", zoomMaps[next], SDL_GetError());
                return false;
            }
            SDL_FreeSurface(detail);
            detail = map;
        }
#endif
        zoom = next;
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

static void Caption(SDL_Rect box, const char *text, int size, SDL_Color color)
{
    TTF_Font *font = GetFont("romfs:/font/simsun.ttf", size);
    SDL_Surface *label = font ? TTF_RenderUTF8_Blended(font, text, color) : NULL;
    if (label) {
        SDL_Rect pos = {box.x + (box.w-label->w)/2, box.y + (box.h-label->h)/2, 0, 0};
        SDL_BlitSurface(label, NULL, frame, &pos);
        SDL_FreeSurface(label);
    }
}

static void DrawButton(SDL_Rect box, enum ButtonStyle style, const char *text)
{
    if (buttons) {
        SDL_Rect source = {0, style * ButtonH, ButtonW, ButtonH};
        SDL_Rect dest = box;
        SDL_BlitSurface(buttons, &source, frame, &dest);
    } else {
        static const Uint16 colors[] = {0x2265, 0x6800, 0x2904};
        SDL_FillRect(frame, &box, colors[style]);
    }
    Caption(box, text, 15, style == Disabled ? mutedIvory : ivory);
}

static SDL_Surface *LoadBottomImage(const unsigned char *data, u32 size, const char *name)
{
    SDL_RWops *source = SDL_RWFromConstMem(data, (int)size);
    SDL_Surface *image = source ? IMG_Load_RW(source, 1) : NULL;
    if (!image) JY_Error("Cannot decode bottom-screen %s: %s", name, SDL_GetError());
    return image;
}

void InitBottomMap(void)
{
    frame = SDL_CreateRGBSurface(SDL_SWSURFACE, ScreenW, ScreenH, 16, 0xf800, 0x07e0, 0x001f, 0);
    if (!frame) return;
    SDL_Surface *image = LoadBottomImage(bottom_background_png, bottom_background_png_size, "background");
    if (image) background = SDL_ConvertSurface(image, frame->format, SDL_SWSURFACE);
    SDL_FreeSurface(image);
    buttons = LoadBottomImage(bottom_buttons_png, bottom_buttons_png_size, "buttons");
#ifdef JY_CLZR
    overview = IMG_Load("romfs:/pic/overview.png");
    detail = IMG_Load(zoomMaps[Native]);
#else
    overview = LoadBottomImage(map_overview_png, map_overview_png_size, "map overview");
    detail = LoadBottomImage(map_detail_png, map_detail_png_size, "detail map");
    if (detail) {
        SDL_PixelFormat *format = detail->format;
        // Stretch between matching RGBA surfaces, then blend the ink over the parchment.
        scaledMap = SDL_CreateRGBSurface(SDL_SWSURFACE, mapWindow.w, mapWindow.h,
            format->BitsPerPixel, format->Rmask, format->Gmask, format->Bmask, format->Amask);
        if (!scaledMap) {
            JY_Error("Cannot allocate scaled map: %s", SDL_GetError());
            SDL_FreeSurface(detail);
            detail = NULL;
        }
    }
#endif
    dirty = true;
    gfxSetScreenFormat(GFX_BOTTOM, GSP_RGB565_OES);
}

void FreeBottomMap(void)
{
    SDL_FreeSurface(frame);
    SDL_FreeSurface(background);
    SDL_FreeSurface(buttons);
    SDL_FreeSurface(overview);
    SDL_FreeSurface(detail);
    SDL_FreeSurface(scaledMap);
    frame = background = buttons = overview = detail = scaledMap = NULL;
}

void SetMapPosition(int x, int y)
{
    if (playerX != x || playerY != y) {
        playerX = x;
        playerY = y;
        if (!dragging || x < 0 || y < 0) followPlayer = true;
        if (mapVisible && !confirming) dirty = true;
    }
}

void DrawBottomMap(bool force)
{
    if (!frame || (!force && !dirty)) return;
    if (background) SDL_BlitSurface(background, NULL, frame, NULL);
    else SDL_FillRect(frame, NULL, 0xd5ae);
    bool located = playerX >= 0 && playerX < 480 && playerY >= 0 && playerY < 480;
    bool show = mapVisible && !confirming;
    int x = -1, y = -1;
#ifdef JY_CLZR
    int extent = zoom != Overview && detail ? detail->w : MapWidth;
    int sourceX = (playerX * 2 + 1) * extent / MapWidth;
    int sourceY = (playerY * 2 + 1) * extent / MapHeight;
#else
    // Project world coordinates using the printed origin and 450 ticks.
    int sourceX = located ? 85 + (playerX * 957 + 225) / 450 : 0;
    int sourceY = located ? 145 + (playerY * 1030 + 225) / 450 : 0;
#endif
    if (show && detail && zoom != Overview) {
        int step = ViewStep();
        SDL_Rect crop = {0, 0, mapWindow.w * step / 2, mapWindow.h * step / 2};
        if (followPlayer) {
            viewX = 2 * (located ? sourceX : detail->w / 2) - crop.w;
            viewY = 2 * (located ? sourceY : detail->h / 2) - crop.h;
        }
        viewX = limitX(viewX, 0, 2 * (detail->w - crop.w));
        viewY = limitX(viewY, 0, 2 * (detail->h - crop.h));
        crop.x = viewX / 2;
        crop.y = viewY / 2;
        SDL_Rect dest = mapWindow;
        if (step == 2) SDL_BlitSurface(detail, &crop, frame, &dest);
        else if (SDL_SoftStretch(detail, &crop, scaledMap, NULL) == 0)
            SDL_BlitSurface(scaledMap, NULL, frame, &dest);
        if (sourceX >= crop.x && sourceX < crop.x + crop.w &&
            sourceY >= crop.y && sourceY < crop.y + crop.h) {
            x = mapWindow.x + (sourceX - crop.x) * mapWindow.w / crop.w;
            y = mapWindow.y + (sourceY - crop.y) * mapWindow.h / crop.h;
        }
    } else if (show && overview) {
        SDL_Rect dest = mapWindow;
        SDL_BlitSurface(overview, NULL, frame, &dest);
        x = mapWindow.x + (sourceX - MapLeft) * overview->w / MapWidth;
        y = mapWindow.y + (sourceY - MapTop) * overview->h / MapHeight;
    }
    if (show && located) {
        if (x >= mapWindow.x && x < mapWindow.x + mapWindow.w &&
            y >= mapWindow.y && y < mapWindow.y + mapWindow.h) {
            SDL_SetClipRect(frame, &mapWindow);
            for (int dy = -4; dy <= 4; ++dy) {
                for (int dx = -4; dx <= 4; ++dx) {
                    int distance = dx * dx + dy * dy;
                    if (distance <= 16) {
                        SDL_Rect pixel = {x + dx, y + dy, 1, 1};
                        SDL_FillRect(frame, &pixel, distance <= 9 ? 0xa9a4 : 0xff59);
                    }
                }
            }
            SDL_SetClipRect(frame, NULL);
        }
        char coords[24];
        snprintf(coords, sizeof(coords), "%d, %d", playerX, playerY);
        SDL_Rect border = {15, 222, 58, 13};
        SDL_Rect plate = {16, 223, 56, 11};
        SDL_FillRect(frame, &border, 0xb44a);
        SDL_FillRect(frame, &plate, 0xd58f);
        Caption(border, coords, 10, ink);
    }
    DrawButton(visibilityButton, confirming ? Cinnabar : Jade,
               confirming ? "确认重启" : (mapVisible ? "关闭地图" : "打开地图"));
    DrawButton(restartButton, confirming ? Jade : Cinnabar, confirming ? "取消" : "重启游戏");
    if (!confirming && mapVisible) {
        static const char *const zoomLabels[] = {"原始", "2/3 倍", "0.5 倍", "1/3 倍", "全图"};
        Caption((SDL_Rect){ViewW + 2, 24, ButtonW, 24}, zoomLabels[detail ? zoom : Overview], 13, ivory);
        DrawButton(zoomInButton, detail && zoom != Native ? Jade : Disabled, "放大");
        DrawButton(zoomOutButton, detail && zoom != Overview ? Jade : Disabled, "缩小");
    }
    if (confirming) {
        Caption((SDL_Rect){16, 88, 201, 32}, "确定要重启游戏吗？", 15, ink);
        Caption((SDL_Rect){16, 120, 201, 32}, "未保存的进度将丢失", 15, ink);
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
