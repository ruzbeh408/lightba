// DS4 LightBar Studio - PS4 homebrew (OpenOrbis Toolchain)
// Controls: D-Pad = move | X = apply | L1/R1 = brightness | O = exit
// Link: -lkernel -lSceVideoOut -lScePad -lSceUserService

#include <stdint.h>
#include <string.h>
#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>

#define W 1920
#define H 1080
#define COLS 6
#define ROWS 3
#define COUNT (COLS * ROWS)

static uint32_t *fb;

typedef struct { uint8_t r, g, b; } RGB;

// 15 colors + 3 effects (indexes 15..17)
static const RGB PALETTE[15] = {
    {255, 0, 0},     {255, 80, 0},    {255, 200, 0},  {160, 255, 0},  {0, 255, 0},
    {0, 255, 140},   {0, 255, 255},   {0, 120, 255},  {0, 0, 255},    {120, 0, 255},
    {200, 0, 255},   {255, 0, 160},   {255, 255, 255},{255, 120, 160},{40, 40, 60}
};

static void rect(int x, int y, int w, int h, uint32_t c) {
    for (int j = y; j < y + h && j < H; j++)
        for (int i = x; i < x + w && i < W; i++)
            if (i >= 0 && j >= 0) fb[j * W + i] = c;
}

static uint32_t pack(int r, int g, int b) {
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static RGB hsv(int h) { // h: 0..767
    h %= 768;
    int s = h / 128, f = (h % 128) * 2;
    RGB c;
    switch (s) {
        case 0: c = (RGB){255, f, 0}; break;
        case 1: c = (RGB){255 - f, 255, 0}; break;
        case 2: c = (RGB){0, 255, f}; break;
        case 3: c = (RGB){0, 255 - f, 255}; break;
        case 4: c = (RGB){f, 0, 255}; break;
        default: c = (RGB){255, 0, 255 - f}; break;
    }
    return c;
}

static int tri(int t, int period) { // triangle wave 0..255
    int p = t % period, half = period / 2;
    return (p < half ? p : period - p) * 255 / half;
}

int main(void) {
    // --- video ---
    int vh = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, NULL);
    size_t size = 0x400000 * 4; // 16MB, enough for 1920x1080x4
    off_t phys;
    void *addr = NULL;
    sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, 0x200000, 3, &phys);
    sceKernelMapDirectMemory(&addr, size, 0x33, 0, phys, 0x200000);
    fb = (uint32_t *)addr;

    OrbisVideoOutBufferAttribute attr;
    sceVideoOutSetBufferAttribute(&attr, ORBIS_VIDEO_OUT_PIXEL_FORMAT_B8_G8_R8_A8_SRGB,
                                  ORBIS_VIDEO_OUT_TILING_MODE_LINEAR,
                                  ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9, W, H, W);
    void *addrs[1] = { fb };
    sceVideoOutRegisterBuffers(vh, 0, addrs, 1, &attr);

    // --- pad ---
    sceUserServiceInitialize(NULL);
    int userId;
    sceUserServiceGetInitialUser(&userId);
    scePadInit();
    int pad = scePadOpen(userId, 0, 0, NULL);

    int sel = 0, applied = 0, bright = 255, tick = 0;
    unsigned int prev = 0;
    RGB cur = PALETTE[0];

    for (;;) {
        OrbisPadData d;
        scePadReadState(pad, &d);
        unsigned int b = d.buttons, press = b & ~prev;
        prev = b;

        if (press & ORBIS_PAD_BUTTON_RIGHT) sel = (sel + 1) % COUNT;
        if (press & ORBIS_PAD_BUTTON_LEFT)  sel = (sel + COUNT - 1) % COUNT;
        if (press & ORBIS_PAD_BUTTON_DOWN)  sel = (sel + COLS) % COUNT;
        if (press & ORBIS_PAD_BUTTON_UP)    sel = (sel + COUNT - COLS) % COUNT;
        if (press & ORBIS_PAD_BUTTON_CROSS) applied = sel;
        if (b & ORBIS_PAD_BUTTON_R1) { bright += 3; if (bright > 255) bright = 255; }
        if (b & ORBIS_PAD_BUTTON_L1) { bright -= 3; if (bright < 5) bright = 5; }
        if (press & ORBIS_PAD_BUTTON_CIRCLE) break;

        // --- compute current light color ---
        tick++;
        if (applied < 15) cur = PALETTE[applied];
        else if (applied == 15) cur = hsv(tick * 3);                       // Rainbow
        else if (applied == 16) { RGB c = PALETTE[sel < 15 ? sel : 8];     // Breathing
                                  int k = tri(tick * 2, 240);
                                  cur = (RGB){c.r * k / 255, c.g * k / 255, c.b * k / 255}; }
        else cur = ((tick / 8) % 2) ? (RGB){255, 0, 0} : (RGB){0, 0, 255}; // Police

        OrbisPadColor lc = { cur.r * bright / 255, cur.g * bright / 255, cur.b * bright / 255, 0 };
        scePadSetLightBar(pad, &lc);

        // --- draw UI ---
        for (int y = 0; y < H; y += 8) rect(0, y, W, 8, pack(10, 10 + y / 60, 28 + y / 40));
        // big preview bar
        rect(360, 80, 1200, 90, pack(30, 30, 40));
        rect(370, 90, 1180, 70, pack(lc.red, lc.green, lc.blue));
        // brightness meter
        rect(360, 190, 1200, 14, pack(40, 40, 55));
        rect(360, 190, 1200 * bright / 255, 14, pack(255, 255, 255));

        int tw = 240, th = 200, gx = 30, ox = (W - (COLS * tw + (COLS - 1) * gx)) / 2, oy = 290;
        for (int i = 0; i < COUNT; i++) {
            int x = ox + (i % COLS) * (tw + gx), y = oy + (i / COLS) * (th + gx);
            if (i == sel) rect(x - 10, y - 10, tw + 20, th + 20, pack(255, 255, 255));
            else if (i == applied) rect(x - 5, y - 5, tw + 10, th + 10, pack(120, 120, 140));
            rect(x, y, tw, th, pack(20, 20, 30));
            if (i < 15) {
                rect(x + 8, y + 8, tw - 16, th - 16, pack(PALETTE[i].r, PALETTE[i].g, PALETTE[i].b));
            } else if (i == 15) { // rainbow tile
                for (int k = 0; k < tw - 16; k += 4) {
                    RGB c = hsv(k * 3 + tick * 3);
                    rect(x + 8 + k, y + 8, 4, th - 16, pack(c.r, c.g, c.b));
                }
            } else if (i == 16) { // breathing tile
                for (int k = 0; k < th - 16; k += 4) {
                    int v = tri(k * 3 + tick * 4, 400);
                    rect(x + 8, y + 8 + k, tw - 16, 4, pack(v, v / 2, v));
                }
            } else { // police tile
                rect(x + 8, y + 8, (tw - 16) / 2, th - 16, pack(255, 0, 0));
                rect(x + 8 + (tw - 16) / 2, y + 8, (tw - 16) / 2, th - 16, pack(0, 0, 255));
            }
        }

        sceVideoOutSubmitFlip(vh, 0, ORBIS_VIDEO_OUT_FLIP_MODE_VSYNC, 0);
        sceKernelUsleep(16000);
    }

    OrbisPadColor off = { 0, 0, 255, 0 }; // back to default blue
    scePadSetLightBar(pad, &off);
    return 0;
}
