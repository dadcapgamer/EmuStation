/* testcore - a minimal libretro core for exercising the runner without real games.
 * Draws a moving gradient and a square you steer with the D-pad, plays a quiet tone while A is
 * held, and supports save states, a battery save and two core options. Loads any file. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "libretro.h"

#define W 240
#define H 160
static uint16_t fb[W * H];
static retro_environment_t env;
static retro_video_refresh_t video;
static retro_audio_sample_batch_t audio;
static retro_input_poll_t poll;
static retro_input_state_t input;
static struct { int x, y; unsigned frame; float phase; } st;
static uint8_t sram[8192];
static int speed = 1;
static uint16_t box_color = 0xFFFF;

RETRO_API void retro_set_environment(retro_environment_t cb) {
    env = cb;
    static const struct retro_variable vars[] = {
        { "testcore_speed", "Scroll speed; 1|2|4" },
        { "testcore_color", "Square colour; white|yellow|cyan" },
        { NULL, NULL } };
    env(RETRO_ENVIRONMENT_SET_VARIABLES, (void *)vars);
}
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { poll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { input = cb; }
RETRO_API void retro_init(void) {}
RETRO_API void retro_deinit(void) {}
RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }
RETRO_API void retro_get_system_info(struct retro_system_info *i) {
    memset(i, 0, sizeof(*i));
    i->library_name = "Test Core"; i->library_version = "1.0"; i->valid_extensions = NULL;
    i->need_fullpath = true;
}
RETRO_API void retro_get_system_av_info(struct retro_system_av_info *i) {
    memset(i, 0, sizeof(*i));
    i->geometry.base_width = W; i->geometry.base_height = H;
    i->geometry.max_width = W; i->geometry.max_height = H;
    i->geometry.aspect_ratio = 3.0f / 2.0f;
    i->timing.fps = 59.7275; i->timing.sample_rate = 32768;
}
RETRO_API void retro_set_controller_port_device(unsigned p, unsigned d) { (void)p; (void)d; }
RETRO_API void retro_reset(void) { memset(&st, 0, sizeof(st)); st.x = W / 2; st.y = H / 2; }

static void check_vars(void) {
    bool upd = false;
    if (!env(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &upd) || !upd) return;
    struct retro_variable v = { "testcore_speed", NULL };
    if (env(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value) speed = v.value[0] - '0';
    v.key = "testcore_color"; v.value = NULL;
    if (env(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value)
        box_color = !strcmp(v.value, "yellow") ? 0xFFE0 : !strcmp(v.value, "cyan") ? 0x07FF : 0xFFFF;
}

RETRO_API void retro_run(void) {
    check_vars();
    poll();
    if (input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT)) st.x -= 2;
    if (input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT)) st.x += 2;
    if (input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP)) st.y -= 2;
    if (input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN)) st.y += 2;
    if (st.x < 8) st.x = 8; if (st.x > W - 8) st.x = W - 8;
    if (st.y < 8) st.y = 8; if (st.y > H - 8) st.y = H - 8;
    st.frame += speed;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int r = ((x + st.frame) >> 3) & 31, g = ((y * 2 + st.frame / 2) >> 2) & 63, b = ((x ^ y) >> 3) & 31;
            if (((x >> 4) + (y >> 4)) & 1) { r >>= 1; g >>= 1; b >>= 1; }
            fb[y * W + x] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    /* a flat panel of pixel art with curves and diagonals, for checking the upscalers */
    for (int y = 8; y < 72; y++)
        for (int x = 8; x < 104; x++) {
            int dx = x - 40, dy = y - 40, d2 = dx * dx + dy * dy;
            uint16_t c = 0x18E3;                                    /* dark grey */
            if (d2 <= 22 * 22) c = d2 >= 18 * 18 ? 0xFFE0 : 0xF800;  /* yellow ring, red disc */
            if (x >= 70 && x < 100 && (y - 12) == (x - 70)) c = 0x07FF;   /* 1 px diagonal */
            if (x >= 70 && x < 100 && y >= 44 && y < 70 && (y - 44) >= (x - 70) / 2) c = 0x07E0;   /* steep wedge */
            fb[y * W + x] = c;
        }
    for (int y = st.y - 8; y < st.y + 8; y++)
        for (int x = st.x - 8; x < st.x + 8; x++) fb[y * W + x] = box_color;
    video(fb, W, H, W * 2);
    static int16_t buf[1100];
    int n = 549; /* 32768 / 59.7275 */
    bool tone = input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A);
    for (int i = 0; i < n; i++) {
        int16_t s = tone ? (int16_t)(sinf(st.phase) * 3000) : 0;
        st.phase += 2 * 3.14159f * 440 / 32768;
        if (st.phase > 6.2832f) st.phase -= 6.2832f;
        buf[i * 2] = buf[i * 2 + 1] = s;
    }
    audio(buf, n);
    sram[0] = (uint8_t)st.x;
}
RETRO_API size_t retro_serialize_size(void) { return sizeof(st); }
RETRO_API bool retro_serialize(void *d, size_t s) { if (s < sizeof(st)) return false; memcpy(d, &st, sizeof(st)); return true; }
RETRO_API bool retro_unserialize(const void *d, size_t s) { if (s < sizeof(st)) return false; memcpy(&st, d, sizeof(st)); return true; }
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned i, bool e, const char *c) { (void)i; (void)e; (void)c; }
RETRO_API bool retro_load_game(const struct retro_game_info *g) {
    enum retro_pixel_format f = RETRO_PIXEL_FORMAT_RGB565;
    env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &f);
    retro_reset();
    return g != NULL;
}
RETRO_API bool retro_load_game_special(unsigned t, const struct retro_game_info *g, size_t n) { (void)t; (void)g; (void)n; return false; }
RETRO_API void retro_unload_game(void) {}
RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
RETRO_API void *retro_get_memory_data(unsigned id) { return id == RETRO_MEMORY_SAVE_RAM ? sram : NULL; }
RETRO_API size_t retro_get_memory_size(unsigned id) { return id == RETRO_MEMORY_SAVE_RAM ? sizeof(sram) : 0; }
