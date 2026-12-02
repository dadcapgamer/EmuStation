/* core.c - loading the libretro core and answering its environment calls. */
#include "runner.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/ini.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef EMUSTATION_STATIC_CORE
/* Vita: the core is linked into this executable. */
static void bind_static(CoreApi *c) {
    c->init = retro_init; c->deinit = retro_deinit; c->api_version = retro_api_version;
    c->get_system_info = retro_get_system_info; c->get_system_av_info = retro_get_system_av_info;
    c->set_environment = retro_set_environment; c->set_video_refresh = retro_set_video_refresh;
    c->set_audio_sample = retro_set_audio_sample; c->set_audio_sample_batch = retro_set_audio_sample_batch;
    c->set_input_poll = retro_set_input_poll; c->set_input_state = retro_set_input_state;
    c->set_controller_port_device = retro_set_controller_port_device; c->reset = retro_reset;
    c->run = retro_run; c->serialize_size = retro_serialize_size; c->serialize = retro_serialize;
    c->unserialize = retro_unserialize; c->load_game = retro_load_game; c->unload_game = retro_unload_game;
    c->get_memory_data = retro_get_memory_data; c->get_memory_size = retro_get_memory_size;
}
#else
#include <dlfcn.h>
#endif

static char g_sys_dir[PATH_MAX_LEN], g_save_dir[PATH_MAX_LEN];

static void core_log(enum retro_log_level level, const char *fmt, ...) {
    if (level < RETRO_LOG_WARN && !getenv("EMUSTATION_CORE_DEBUG")) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    size_t n = strlen(buf);
    if (n && buf[n - 1] == '\n') buf[n - 1] = 0;
    LOG("core: %s", buf);
}

/* ---- core options (legacy SET_VARIABLES: "Description; default|other|...") ---- */
static void vars_set(Runner *r, const struct retro_variable *v) {
    r->nvars = 0;
    for (; v && v->key && r->nvars < MAX_CORE_VARS; v++) {
        CoreVar *cv = &r->vars[r->nvars++];
        memset(cv, 0, sizeof(*cv));
        str_copy(cv->key, sizeof(cv->key), v->key);
        const char *semi = strchr(v->value, ';');
        if (!semi) { str_copy(cv->desc, sizeof(cv->desc), v->key); semi = v->value - 1; }
        else snprintf(cv->desc, sizeof(cv->desc), "%.*s", (int)(semi - v->value), v->value);
        const char *p = semi + 1;
        while (*p == ' ') p++;
        while (*p && cv->nvalues < 24) {
            const char *bar = strchr(p, '|');
            int n = bar ? (int)(bar - p) : (int)strlen(p);
            snprintf(cv->values[cv->nvalues++], 48, "%.*s", n, p);
            if (!bar) break;
            p = bar + 1;
        }
    }
    core_vars_load(r);
    r->vars_dirty = true;
}

static void core_opts_path(Runner *r, char *dst, int cap) {
    char rel[96];
    snprintf(rel, sizeof(rel), "core_options/%s.ini", r->core_id);
    paths_data(dst, cap, rel);
}

/* EmuStation's defaults where a core's own default is slower than it needs to be on the Vita. They
 * apply until you pick something else in Emulator options (only changed values are saved). */
static const struct { const char *key, *value; } k_speed_defaults[] = {
    { "snes9x_2010_threaded_ppu", "enabled" },              /* draws the picture on another CPU core */
    { "snes9x_2010_superfx_cycle_accuracy", "disabled" },   /* much cheaper Super FX, rare glitches */
    { "picodrive_renderer", "good" },                       /* line renderer: faster, near-identical */
    { "picodrive_sound_rate", "32000" },                    /* FM synthesis at 32 kHz instead of 44.1 */
};

static int default_index(const CoreVar *v) {
    for (size_t i = 0; i < ARRAY_LEN(k_speed_defaults); i++)
        if (!strcmp(k_speed_defaults[i].key, v->key))
            for (int k = 0; k < v->nvalues; k++)
                if (!strcmp(v->values[k], k_speed_defaults[i].value)) return k;
    return 0;   /* the core's own default comes first in its list */
}

void core_vars_load(Runner *r) {
    Ini ini;
    ini_init(&ini);
    char p[PATH_MAX_LEN];
    core_opts_path(r, p, sizeof(p));
    ini_load(&ini, p);
    for (int i = 0; i < r->nvars; i++) {
        const char *v = ini_get(&ini, r->vars[i].key, NULL);
        r->vars[i].cur = default_index(&r->vars[i]);
        for (int k = 0; v && k < r->vars[i].nvalues; k++)
            if (!strcmp(r->vars[i].values[k], v)) r->vars[i].cur = k;
    }
    ini_free(&ini);
}

void core_vars_save(Runner *r) {
    if (!r->vars_changed) return;
    Ini ini;
    ini_init(&ini);
    for (int i = 0; i < r->nvars; i++)
        if (r->vars[i].nvalues && r->vars[i].cur != default_index(&r->vars[i]))   /* only what you changed */
            ini_set(&ini, r->vars[i].key, r->vars[i].values[r->vars[i].cur]);
    char p[PATH_MAX_LEN];
    core_opts_path(r, p, sizeof(p));
    ini_save(&ini, p);
    ini_free(&ini);
    r->vars_changed = false;
}

static bool environment(unsigned cmd, void *data) {
    Runner *r = &g_run;
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_VFS_INTERFACE:   /* fast file access for cores that read files themselves */
        return vfs_provide((struct retro_vfs_interface_info *)data);
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **)data = g_sys_dir;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = g_save_dir;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        enum retro_pixel_format f = *(enum retro_pixel_format *)data;
        if (f > RETRO_PIXEL_FORMAT_RGB565) return false;
        r->fmt = f;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_VARIABLES:
        vars_set(r, data);
        return true;
    case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK: {
        const struct retro_audio_buffer_status_callback *cb = data;
        r->audio_status_cb = cb ? cb->callback : NULL;
        if (cb) LOG("core: frame skipping by audio buffer available");
        return true;
    }
    case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
        return true;   /* the ring holds ~170 ms; cores ask for ~100 ms */
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        v->value = NULL;
        /* EmuStation's Frame skip setting drives every core's own "<core>_frameskip" option */
        size_t kl = strlen(v->key);
        if (kl > 10 && !strcmp(v->key + kl - 10, "_frameskip")) {
            const char *want = settings_get("emu.frameskip", r->sys->id) == 0 ? "auto" : "disabled";
            for (int i = 0; i < r->nvars; i++)
                if (!strcmp(r->vars[i].key, v->key))
                    for (int k = 0; k < r->vars[i].nvalues; k++)
                        if (!strcmp(r->vars[i].values[k], want)) { v->value = r->vars[i].values[k]; return true; }
        }
        for (int i = 0; i < r->nvars; i++)
            if (!strcmp(r->vars[i].key, v->key) && r->vars[i].nvalues) {
                v->value = r->vars[i].values[r->vars[i].cur];
                return true;
            }
        return false;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = r->vars_dirty;
        r->vars_dirty = false;
        return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        /* Report v0 so cores built on libretro_core_options.h fall back to SET_VARIABLES. */
        *(unsigned *)data = 0;
        return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: {
        const struct retro_game_geometry *g = data;
        r->av.geometry.base_width = g->base_width;
        r->av.geometry.base_height = g->base_height;
        r->av.geometry.aspect_ratio = g->aspect_ratio;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
        r->av = *(const struct retro_system_av_info *)data;
        r->fps = r->av.timing.fps;
        audio_set_rate(r->av.timing.sample_rate, r->fps, r->display_hz);
        r->av_changed = true;   /* may run on the emulation thread: the main thread reallocates */
        return true;
    case RETRO_ENVIRONMENT_SET_ROTATION:
        r->rotation = *(const unsigned *)data & 3;
        return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE:
        *(unsigned *)data = RETRO_LANGUAGE_ENGLISH;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
        /* bit 0 video, bit 1 audio. While fast-forwarding, intermediate frames skip video. */
        *(int *)data = 3;
        return true;
    case RETRO_ENVIRONMENT_GET_FASTFORWARDING:
        *(bool *)data = r->ff || r->ff_hold;
        return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE:
        as_toast_show(AS_TOAST_INFO, ((const struct retro_message *)data)->msg);
        return true;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
    case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
        return true;
    default:
        return false;
    }
}

bool core_load(Runner *r, const char *core_id) {
    str_copy(r->core_id, sizeof(r->core_id), core_id);
    paths_data(g_sys_dir, sizeof(g_sys_dir), "system");
    snprintf(g_save_dir, sizeof(g_save_dir), "%s/saves/%s", paths_root(), r->sys ? r->sys->id : "misc");
    mkdir_p(g_save_dir);
    CoreApi *c = &r->core;
#ifdef EMUSTATION_STATIC_CORE
    bind_static(c);
#else
    char path[PATH_MAX_LEN];
#if defined(__APPLE__)
    const char *ext = "dylib";
#elif defined(_WIN32)
    const char *ext = "dll";
#else
    const char *ext = "so";
#endif
    snprintf(path, sizeof(path), "%s/%s_libretro.%s", launch_core_dir(), core_id, ext);
    c->handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!c->handle) { LOG("dlopen %s: %s", path, dlerror()); return false; }
#define SYM(field, name) do { *(void **)&c->field = dlsym(c->handle, name); if (!c->field) { LOG("missing %s", name); return false; } } while (0)
    SYM(init, "retro_init"); SYM(deinit, "retro_deinit"); SYM(api_version, "retro_api_version");
    SYM(get_system_info, "retro_get_system_info"); SYM(get_system_av_info, "retro_get_system_av_info");
    SYM(set_environment, "retro_set_environment"); SYM(set_video_refresh, "retro_set_video_refresh");
    SYM(set_audio_sample, "retro_set_audio_sample"); SYM(set_audio_sample_batch, "retro_set_audio_sample_batch");
    SYM(set_input_poll, "retro_set_input_poll"); SYM(set_input_state, "retro_set_input_state");
    SYM(set_controller_port_device, "retro_set_controller_port_device"); SYM(reset, "retro_reset");
    SYM(run, "retro_run"); SYM(serialize_size, "retro_serialize_size"); SYM(serialize, "retro_serialize");
    SYM(unserialize, "retro_unserialize"); SYM(load_game, "retro_load_game"); SYM(unload_game, "retro_unload_game");
    SYM(get_memory_data, "retro_get_memory_data"); SYM(get_memory_size, "retro_get_memory_size");
#undef SYM
#endif
    r->fmt = RETRO_PIXEL_FORMAT_0RGB1555; /* libretro default */
    c->set_environment(environment);
    c->init();
    c->set_video_refresh(video_refresh);
    c->set_audio_sample(audio_sample);
    c->set_audio_sample_batch(audio_sample_batch);
    c->set_input_poll(input_poll_cb);
    c->set_input_state(input_state_cb);
    c->get_system_info(&r->info);
    LOG("core %s %s", r->info.library_name, r->info.library_version);
    return true;
}

bool core_load_game(Runner *r, const char *path) {
    struct retro_game_info gi = { path, NULL, 0, NULL };
    if (r->info.need_fullpath) {   /* the core reads the file itself: still refuse an empty one */
        struct stat st;
        if (stat(path, &st) == 0 && st.st_size == 0) { LOG("empty file %s", path); return false; }
    }
    if (!r->info.need_fullpath) {
        size_t size = 0;
        r->rom_data = file_read_all(path, &size);
        if (!r->rom_data) { LOG("cannot read %s", path); return false; }
        if (size == 0) { LOG("empty file %s", path); return false; }   /* some cores hang on 0 bytes (Supafaust) */
        gi.data = r->rom_data;
        gi.size = size;
        r->rom_size = size;
        LOG("runner: ROM read from memory card (%u KB)", (unsigned)(size / 1024));
    }
    if (!r->core.load_game(&gi)) { LOG("core rejected %s", path); return false; }
    r->game_loaded = true;
    r->core.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    r->core.get_system_av_info(&r->av);
    r->fps = r->av.timing.fps > 0 ? r->av.timing.fps : 60.0;
    return true;
}

void core_unload(Runner *r) {
    if (r->game_loaded) r->core.unload_game();
    r->game_loaded = false;
    r->core.deinit();
    free(r->rom_data);
    r->rom_data = NULL;
#ifndef EMUSTATION_STATIC_CORE
    if (r->core.handle) dlclose(r->core.handle);
#endif
}
