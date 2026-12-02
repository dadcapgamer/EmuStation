/* Vita platform: sceCtrl/sceTouch read directly (lower latency and finer control than SDL's
 * joystick mapping), SDL2 only for the window/renderer/audio.  */
#ifdef __vita__
#include "platform.h"
#include "../common/util.h"

#include <SDL.h>
#include <string.h>
#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/system_param.h>
#include <psp2/touch.h>

/* Memory budget (see docs/ARCHITECTURE.md §Memory). The frontend is light; runners override
 * these in runner_main.c because cores (gpSP's dynarec cache, ROM buffers) need more. */
#ifndef EMUSTATION_RUNNER
unsigned int _newlib_heap_size_user = 96 * 1024 * 1024;
#endif
unsigned int sceLibcHeapSize = 4 * 1024 * 1024;

static bool g_confirm_cross = true;
static uint32_t g_prev;
static SceTouchPanelInfo g_front_info, g_rear_info;

bool plat_init(Platform *p, const char *title) {
    SceAppUtilInitParam init = {0};
    SceAppUtilBootParam boot = {0};
    sceAppUtilInit(&init, &boot);
    int enter = SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS;
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &enter);
    g_confirm_cross = enter == SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS;

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
    sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &g_front_info);
    sceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK, &g_rear_info);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) { LOG("SDL_Init: %s", SDL_GetError()); return false; }
    p->window = SDL_CreateWindow(title, 0, 0, SCREEN_W, SCREEN_H, 0);
    p->renderer = SDL_CreateRenderer(p->window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC |
                                                    SDL_RENDERER_TARGETTEXTURE);
    return p->window && p->renderer;
}

void plat_shutdown(Platform *p) {
    SDL_DestroyRenderer(p->renderer);
    SDL_DestroyWindow(p->window);
    SDL_Quit();
}

static void read_touch(SceUInt32 port, const SceTouchPanelInfo *info, Touch *t) {
    SceTouchData d;
    if (sceTouchPeek(port, &d, 1) < 1 || d.reportNum < 1) { t->down = false; return; }
    /* Panel info can come back empty (seen in Vita3K); fall back to the known panel sizes:
     * front 1920x1088, rear 1920x890 (touch units are half-pixels on a 960x544 screen). */
    int x0 = info->minAaX, y0 = info->minAaY;
    int w = info->maxAaX - info->minAaX, h = info->maxAaY - info->minAaY;
    if (w <= 0 || h <= 0) { x0 = 0; y0 = 0; w = 1920; h = port == SCE_TOUCH_PORT_FRONT ? 1088 : 890; }
    t->down = true;
    t->x = (d.report[0].x - x0) * SCREEN_W / w;
    t->y = (d.report[0].y - y0) * SCREEN_H / h;
}

void plat_poll(InputState *in) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {}
    in->quit = false;

    SceCtrlData c;
    memset(&c, 0, sizeof(c));
    c.lx = c.ly = c.rx = c.ry = 128;
    sceCtrlPeekBufferPositive(0, &c, 1);
    /* PlayStation TV: port 1 reports a DualShock with L2/R2/L3/R3. Only read it when a pad is
     * actually paired there: on a handheld Vita the port is empty and the struct is not filled. */
    uint32_t extb = 0;
    static int poll_n;
    static bool ext_paired;
    if ((poll_n++ % 60) == 0) {               /* re-check pairing once a second */
        SceCtrlPortInfo info;
        memset(&info, 0, sizeof(info));
        ext_paired = sceCtrlGetControllerPortInfo(&info) >= 0 &&
                     (info.port[1] == SCE_CTRL_TYPE_DS3 || info.port[1] == SCE_CTRL_TYPE_DS4);
    }
    if (ext_paired) {
        SceCtrlData ext;
        memset(&ext, 0, sizeof(ext));
        if (sceCtrlPeekBufferPositiveExt2(1, &ext, 1) > 0) extb = ext.buttons;
    }
    uint32_t b = c.buttons | extb;
    static const struct { uint32_t sce; Button v; } map[] = {
        { SCE_CTRL_UP, BTN_UP }, { SCE_CTRL_DOWN, BTN_DOWN }, { SCE_CTRL_LEFT, BTN_LEFT },
        { SCE_CTRL_RIGHT, BTN_RIGHT }, { SCE_CTRL_CROSS, BTN_CROSS }, { SCE_CTRL_CIRCLE, BTN_CIRCLE },
        { SCE_CTRL_SQUARE, BTN_SQUARE }, { SCE_CTRL_TRIANGLE, BTN_TRIANGLE },
        { SCE_CTRL_LTRIGGER, BTN_L }, { SCE_CTRL_RTRIGGER, BTN_R }, { SCE_CTRL_SELECT, BTN_SELECT },
        { SCE_CTRL_START, BTN_START }, { SCE_CTRL_L2, BTN_L2 }, { SCE_CTRL_R2, BTN_R2 },
        { SCE_CTRL_L3, BTN_L3 }, { SCE_CTRL_R3, BTN_R3 },
    };
    uint32_t h = 0;
    for (size_t i = 0; i < ARRAY_LEN(map); i++) if (b & map[i].sce) h |= BIT(map[i].v);
    /* PSTV pads also report L1/R1 as SCE_CTRL_L1/R1 on port 1. */
    if (extb & SCE_CTRL_L1) h |= BIT(BTN_L);
    if (extb & SCE_CTRL_R1) h |= BIT(BTN_R);
    in->lx = (int16_t)((c.lx - 128) * 256);
    in->ly = (int16_t)((c.ly - 128) * 256);
    in->rx = (int16_t)((c.rx - 128) * 256);
    in->ry = (int16_t)((c.ry - 128) * 256);
    in->pressed = h & ~g_prev;
    in->released = g_prev & ~h;
    in->held = h;
    g_prev = h;

    bool was = in->front.down;
    read_touch(SCE_TOUCH_PORT_FRONT, &g_front_info, &in->front);
    read_touch(SCE_TOUCH_PORT_BACK, &g_rear_info, &in->rear);
    in->front_tapped = in->front.down && !was;
}

bool plat_system_confirm_is_cross(void) { return g_confirm_cross; }

int plat_battery(bool *charging) {
    if (charging) *charging = scePowerIsBatteryCharging();
    return scePowerGetBatteryLifePercent();
}

void plat_local_time(int *h, int *m) {
    SceDateTime t;
    sceRtcGetCurrentClockLocalTime(&t);
    *h = t.hour; *m = t.minute;
}

void plat_set_cpu_clock(int mhz) {
    scePowerSetArmClockFrequency(mhz);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(mhz >= 444 ? 222 : 166);
    scePowerSetGpuXbarClockFrequency(166);
}

uint64_t plat_ticks_us(void) { return sceKernelGetProcessTimeWide(); }
#endif
