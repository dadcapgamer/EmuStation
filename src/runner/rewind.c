/* rewind.c - keeps the last minutes of play so the game can run backwards.
 *
 * Every few frames the core's state is saved to memory (a snapshot). Only the newest one is kept
 * whole; each older one is a patch holding just the words that differ, and applying the patches
 * newest first walks back in time. The patches live in a ring that forgets the oldest.
 *
 *   core's thread                         rewind thread (Vita: CPU core 1 or 2)
 *   core.run()
 *   rewind_tick(): serialize -----------> compare with the snapshot before, write the patch
 *
 * If the rewind thread hasn't got a CPU core by the time the next snapshot is due, the core's thread
 * does the comparing itself (g_job goes QUEUED -> RUNNING once, whoever gets there first).
 *
 * Saving the state is the only part that costs the game time, so rewind_tick() does it only in a
 * frame with room to spare before the next display refresh: a game that needs the Vita's full
 * speed gets fewer snapshots (coarser rewind). When none has fitted for 8 to 15 frames, one is
 * saved anyway (forced), so that going back never jumps far. The Vita has up to two finished pictures
 * queued, so a frame that runs a millisecond or two over isn't seen; where a picture was lost after a
 * forced one all the same, the next are forced less often (rewind_watch).
 *
 * Going back: rewind_step() applies patches at 1 to 8 times real time (Rewind speed), loads the result and runs
 * one frame for its picture. It is paced by time and loads only the last state it reaches, so a
 * core that loads slowly shows fewer pictures but rewinds just as fast. */
#include "runner.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#endif
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#define RING_MAX     (32u << 20)
#define RING_MIN     (8u << 20)
#define SPARE_HEAP   (16u << 20)           /* left free for the core and the menus */
#define STATE_MAX    (4u << 20)            /* bigger states would take too long to save */
#define SLOW_US      8000                  /* a state that takes this long to save: no rewind */
#define FF_STEP      4                     /* frames between snapshots in fast-forward, at least */
#define SMOOTH_US    13000                 /* one step back within this: 60 pictures a second fit */
#define MARGIN_MIN   1000                  /* kept free before the display refresh, us (g_margin) */
#define MARGIN_MAX   4000
#define FORCE_MIN    8                     /* frames without a snapshot before one is forced: at least, */
#define FORCE_USUAL  15                    /* where the average frame has little time left, */
#define FORCE_MAX    120                   /* and where forcing them costs pictures */
#define FORCE_US     4000                  /* a state that takes longer to save is never forced */
#define QUEUE        2                     /* finished pictures SDL keeps queued on the Vita */
#define ENTRIES      32768                 /* power of two */
#define BLOCK        64

typedef struct Entry { uint32_t off, len, frames; } Entry;

static uint8_t *g_ring, *g_cur, *g_new;    /* g_cur: the newest snapshot, whole; g_new: being filled */
static uint32_t g_cap, g_wr;
static Entry *g_ent;
static uint32_t g_first, g_count;          /* oldest entry, how many */
static uint64_t g_frames;                  /* game frames the entries span */
static size_t g_size, g_padded;            /* the state's size, and rounded up to whole blocks */
static bool g_on, g_have;                  /* running; g_cur holds a snapshot */
static const char *g_why;                  /* why rewind can't be used, for the player */
static uint32_t g_since;                   /* frames run since g_cur */
static int g_fails;

/* the rewind thread */
static SDL_sem *g_go;
enum { IDLE, QUEUED, RUNNING };            /* g_job: the snapshot in g_new, until it is stored */
static SDL_atomic_t g_job, g_stop;
static uint32_t g_job_frames;
static uint64_t g_job_at;                  /* when it was queued */
#ifdef __vita__
static SceUID g_thread = -1;
#define THREAD_RUNS (g_thread >= 0)
#else
static SDL_Thread *g_thread;
#define THREAD_RUNS (g_thread != NULL)
#endif

/* costs, measured as the game runs */
static float g_save_us;                    /* average time to save a state */
static float g_diff_us;                    /* average time to compare and write a patch */
static float g_core_us;                    /* average time the core takes for a frame */
static bool g_smooth;                      /* a step back fits in one display refresh */
static float g_margin = MARGIN_MIN;        /* grows when a frame with a snapshot missed its refresh */
static int g_watch;                        /* frames left in which a lost picture is a snapshot's doing */
static bool g_forced;                      /* that snapshot was forced */
static uint32_t g_force = FORCE_MIN;
static bool g_counting;                    /* lost_picture() has a value to start from */
static int g_force_ok;                     /* forced ones in a row that cost nothing */
/* no_room: no spare time in the frame; busy: the one before wasn't stored yet; own: stored by the
 * core's thread; gap: most frames between two in normal play, gap_ff: in fast-forward; queued: longest
 * wait for the rewind thread; lost: pictures the display repeated; late, forced_late: of those, just
 * after a snapshot that fitted, or a forced one; spare: time left in the frames where one was due */
static struct { unsigned n, no_room, busy, own, forced, lost, late, forced_late, gap, gap_ff, spares; float spare; uint64_t save, save_max, diff, bytes, queued; } g_stat;
static struct { unsigned n, shown; float secs; uint64_t patch, load, load_max, run, run_max; } g_back;

/* ---- patches: for each 64-byte block that changed, {blocks skipped, mask of changed words} and
 * the old value of each of those words ---- */
static inline bool same64(const uint8_t *a, const uint8_t *b) {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    uint32x4_t d = veorq_u32(vld1q_u32((const uint32_t *)a), vld1q_u32((const uint32_t *)b));
    d = vorrq_u32(d, veorq_u32(vld1q_u32((const uint32_t *)(a + 16)), vld1q_u32((const uint32_t *)(b + 16))));
    d = vorrq_u32(d, veorq_u32(vld1q_u32((const uint32_t *)(a + 32)), vld1q_u32((const uint32_t *)(b + 32))));
    d = vorrq_u32(d, veorq_u32(vld1q_u32((const uint32_t *)(a + 48)), vld1q_u32((const uint32_t *)(b + 48))));
    uint32x2_t h = vorr_u32(vget_low_u32(d), vget_high_u32(d));
    return vget_lane_u64(vreinterpret_u64_u32(h), 0) == 0;
#else
    return !memcmp(a, b, BLOCK);
#endif
}

static uint32_t patch_max(size_t size) { return (uint32_t)(size / BLOCK * (BLOCK + 4) + 4); }

static uint32_t patch_make(uint32_t *out, const uint8_t *old, const uint8_t *now, size_t size) {
    uint32_t *o = out, skip = 0;
    for (size_t i = 0; i < size; i += BLOCK) {
        __builtin_prefetch(old + i + 256);
        __builtin_prefetch(now + i + 256);
        if (same64(old + i, now + i) && skip < 0xFFFF) { skip++; continue; }
        const uint32_t *a = (const uint32_t *)(old + i), *b = (const uint32_t *)(now + i);
        uint32_t *head = o++, mask = 0;
        for (int k = 0; k < BLOCK / 4; k++) if (a[k] != b[k]) { mask |= 1u << k; *o++ = a[k]; }
        *head = skip << 16 | mask;
        skip = 0;
    }
    return (uint32_t)((uint8_t *)o - (uint8_t *)out);
}

static void patch_apply(uint8_t *state, const uint32_t *p, uint32_t len) {
    const uint32_t *end = p + len / 4;
    uint32_t *s = (uint32_t *)state;
    while (p < end) {
        uint32_t head = *p++;
        s += (head >> 16) * (BLOCK / 4);
        for (uint32_t m = head & 0xFFFF; m; m &= m - 1) s[__builtin_ctz(m)] = *p++;
        s += BLOCK / 4;
    }
}

/* ---- the ring ---- */
static Entry *entry(uint32_t i) { return &g_ent[(g_first + i) & (ENTRIES - 1)]; }
static void drop_oldest(void) { g_frames -= entry(0)->frames; g_first = (g_first + 1) & (ENTRIES - 1); g_count--; }

static uint32_t *ring_room(uint32_t need) {
    if (g_wr + need > g_cap) {   /* start over at the front; what is left up there is the oldest */
        while (g_count && entry(0)->off >= g_wr) drop_oldest();
        g_wr = 0;
    }
    while (g_count && entry(0)->off < g_wr + need && entry(0)->off + entry(0)->len > g_wr) drop_oldest();
    if (g_count == ENTRIES) drop_oldest();
    return (uint32_t *)(g_ring + g_wr);
}

static void store_job(void) {
    uint64_t t0 = plat_ticks_us();
    if (t0 - g_job_at > g_stat.queued) g_stat.queued = t0 - g_job_at;
    if (g_have) {
        uint32_t *out = ring_room(patch_max(g_padded));
        uint32_t len = patch_make(out, g_cur, g_new, g_padded);
        g_count++;
        *entry(g_count - 1) = (Entry){ g_wr, len, g_job_frames };
        g_wr += len;
        g_frames += g_job_frames;
        g_stat.bytes += len;
    }
    uint8_t *t = g_cur; g_cur = g_new; g_new = t;
    uint64_t dt = plat_ticks_us() - t0;
    if (g_have) g_diff_us += (dt - g_diff_us) * (g_diff_us ? 0.1f : 1.f);
    g_have = true;
    g_stat.diff += dt;
}

/* Stores the queued snapshot, unless another thread has it or has done it. */
static bool take_job(void) {
    if (!SDL_AtomicCAS(&g_job, QUEUED, RUNNING)) return false;
    store_job();
    SDL_AtomicSet(&g_job, IDLE);   /* a full barrier: the results are visible first */
    return true;
}

static void worker(void) {
    for (;;) {
        SDL_SemWait(g_go);
        if (SDL_AtomicGet(&g_stop)) return;
        take_job();
    }
}
#ifdef __vita__
static int worker_entry(SceSize args, void *argp) { (void)args; (void)argp; worker(); return 0; }
#else
static int worker_entry(void *p) { (void)p; worker(); return 0; }
#endif

/* Core idle: returns once the rewind thread is done too, so the ring can be read. */
static void settle(void) { take_job(); while (SDL_AtomicGet(&g_job) != IDLE) SDL_Delay(1); }

static void forget(void) {
    g_first = g_count = g_wr = g_since = 0;
    g_frames = 0;
    g_have = false;
    if (g_cur) memset(g_cur, 0, g_padded);   /* cores may leave the end of the buffer untouched */
    if (g_new) memset(g_new, 0, g_padded);
}

void rewind_shutdown(void) {
    if (THREAD_RUNS) {
        settle();
        SDL_AtomicSet(&g_stop, 1);
        SDL_SemPost(g_go);
#ifdef __vita__
        sceKernelWaitThreadEnd(g_thread, NULL, NULL);
        sceKernelDeleteThread(g_thread);
        g_thread = -1;
#else
        SDL_WaitThread(g_thread, NULL);
        g_thread = NULL;
#endif
    }
    if (g_go) SDL_DestroySemaphore(g_go);
    g_go = NULL;
    free(g_ring); free(g_cur); free(g_new); free(g_ent);
    g_ring = g_cur = g_new = NULL; g_ent = NULL;
    g_on = g_have = false;
    g_first = g_count = 0; g_frames = 0;
}

static bool start(size_t size) {
    g_size = size;
    g_padded = (size + BLOCK - 1) & ~(size_t)(BLOCK - 1);
    g_cur = malloc(g_padded);
    g_new = malloc(g_padded);
    g_ent = malloc(ENTRIES * sizeof(Entry));
    for (g_cap = RING_MAX; g_cap >= RING_MIN; g_cap /= 2) {
        void *spare = malloc(SPARE_HEAP);
        g_ring = spare ? malloc(g_cap) : NULL;
        free(spare);
        if (g_ring) break;
    }
    g_go = SDL_CreateSemaphore(0);
    if (!g_cur || !g_new || !g_ent || !g_ring || !g_go) return false;
    SDL_AtomicSet(&g_job, IDLE);
    SDL_AtomicSet(&g_stop, 0);
#ifdef __vita__
    /* Just below the priority of the emulation thread (core 1) and of the threads some cores draw
     * with (core 2), so it takes whichever has time. On core 2 alone it sometimes didn't run for a
     * second or more just after a launch, and rewinding over that stretch jumped. */
    g_thread = sceKernelCreateThread("emustation_rewind", worker_entry, 0x10000100 + 1, 0x4000, 0,
                                     SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2, NULL);
    if (g_thread < 0) return false;
    sceKernelStartThread(g_thread, 0, NULL);
#else
    g_thread = SDL_CreateThread(worker_entry, "emustation_rewind", NULL);
    if (!g_thread) return false;
#endif
    forget();
    g_fails = 0;
    g_core_us = g_diff_us = 0;
    g_margin = MARGIN_MIN;
    g_force = FORCE_MIN;
    g_force_ok = g_watch = 0;
    g_counting = false;
    g_smooth = false;
    g_save_us = size / 300.f;   /* a guess, until the first ones are measured */
    memset(&g_stat, 0, sizeof(g_stat));
    return true;
}

/* Main thread, core idle: follows the setting. Also starts afresh when an emulator option changed
 * the size of the state. */
void rewind_sync(Runner *r) {
    /* with the double tap off nothing can start it, so it doesn't cost anything either */
    if (!settings_get("emu.rewind", NULL) || (plat_has_touchscreen() && !settings_get("input.double_tap", NULL))) {
        if (g_on) LOG("rewind: off, memory freed");
        rewind_shutdown();
        g_why = "Rewind is turned off in Settings";
        return;
    }
    size_t size = r->core.serialize_size();
    if (g_on && size == g_size) return;
    rewind_shutdown();
    if (!size) g_why = "This emulator can't rewind";
    else if (size > STATE_MAX) g_why = "This game is too big to rewind";
    else if (!start(size)) { rewind_shutdown(); g_why = "Not enough memory to rewind this game"; }
    else { g_on = true; g_why = NULL; }
    if (g_on) LOG("rewind: on, state %u KB, %u MB of history", (unsigned)(size / 1024), (unsigned)(g_cap >> 20));
    else LOG("rewind: unavailable (%s; state %u KB)", g_why, (unsigned)(size / 1024));
}

/* Frames between snapshots. Rewinding at 2x covers two frames per display refresh, so 2 gives a new
 * picture at every refresh and 4 at every other one. 2 halves the history, so it is used only where
 * going back can keep up: a step loads a state (about as long as saving one), runs a frame and
 * draws it, all on the main thread. */
static uint32_t interval(Runner *r, int ff) {
    float step = g_core_us + g_save_us + r->main_us;
    if (step < SMOOTH_US) g_smooth = true;
    else if (step > SMOOTH_US + 1500) g_smooth = false;
    uint32_t n = g_smooth && g_save_us < 3000 ? 2 : g_save_us < 5000 ? 4 : 8;
    return ff > 1 ? MAX(n, FF_STEP) : n;   /* every snapshot slows fast-forward down a little */
}

/* The core's thread, after each frame; core_us is what that frame took. */
void rewind_tick(Runner *r, uint64_t core_us) {
    if (!g_on || g_why) return;
    g_since++;
    int ff = r->ff_mult > 1 ? r->ff_mult : 1;
    g_core_us += (core_us - g_core_us) * (g_core_us ? 0.05f : 1.f);
    if (g_since < interval(r, ff)) return;
    /* still queued although frames have passed: the rewind thread isn't getting a CPU core */
    float cost = g_save_us * 1.2f;
    bool forced = false;
    int job = SDL_AtomicGet(&g_job);
    if (job == QUEUED) cost += g_diff_us * 1.2f;
    if (ff == 1) {   /* fast-forward has no steady speed to protect */
        float frame = 1e6f / (float)(r->vsync_locked ? r->display_hz : r->fps);
        float others = emu_threaded() ? 0 : r->main_us;   /* the picture and overlays share this thread */
        float room = frame - core_us - others;
        g_stat.spare += room;
        g_stat.spares++;
        if (cost > room - g_margin) {
            /* wait until the time the average frame leaves over adds up to four times the cost; a
             * game that is over its time anyway can't make up for it at all */
            float left = frame - g_core_us - others;
            uint32_t after = left <= 0 ? FORCE_MAX : MAX(g_force, (uint32_t)MIN(4 * cost / left, FORCE_USUAL));
            if (job != IDLE) after *= 2;   /* storing the one before comes on top */
            forced = g_since >= after && g_save_us < FORCE_US;
            if (!forced) { if (job == IDLE) g_stat.no_room++; else g_stat.busy++; return; }
        }
    }
    uint64_t t0 = plat_ticks_us();
    if (job == QUEUED && take_job()) {
        g_stat.own++;
        r->save_us += plat_ticks_us() - t0;
    }
    if (SDL_AtomicGet(&g_job) != IDLE) { g_stat.busy++; return; }
    t0 = plat_ticks_us();
    bool ok = r->core.serialize(g_new, g_size);
    uint64_t dt = plat_ticks_us() - t0;
    r->save_us += dt;
    if (!ok) {   /* some cores refuse now and then; one that always does can't rewind */
        if (++g_fails > 300 && !g_have) { g_why = "This emulator can't rewind"; LOG("rewind: the core won't save its state"); }
        return;
    }
    g_fails = 0;
    g_stat.n++;
    g_stat.save += dt;
    if (dt > g_stat.save_max) g_stat.save_max = dt;
    g_save_us += (dt - g_save_us) * (g_have ? 0.1f : 1.f);
    unsigned *gap = ff == 1 ? &g_stat.gap : &g_stat.gap_ff;
    if (g_have && g_since > *gap) *gap = g_since;
    if (forced) g_stat.forced++;
    g_job_frames = g_since;
    g_since = 0;
    if (ff == 1) { g_watch = QUEUE + 1; g_forced = forced; }
    g_job_at = plat_ticks_us();
    SDL_AtomicSet(&g_job, QUEUED);
    SDL_SemPost(g_go);
    if (g_save_us > SLOW_US) {
        g_why = "This emulator is too slow at saving its state to rewind";
        LOG("rewind: stopped, saving a state takes %.1f ms", g_save_us / 1000);
    }
}

/* True when the display had to show a picture twice since the last call. Every refresh takes one
 * picture and the loop makes one, so refreshes minus loops only moves up and down while the queue
 * empties and fills; a new highest value means it was empty when a picture was needed. */
static bool lost_picture(Runner *r) {
    static uint32_t loops;
    static int32_t most;
    uint32_t now = plat_refreshes();
    if (!now) return r->dt > 1.5f / (float)r->display_hz;
    int32_t ahead = (int32_t)(now - ++loops);
    if (r->menu_open || r->rewinding || r->ff || !g_counting) {   /* start afresh, taking the queue as full */
        g_counting = !(r->menu_open || r->rewinding || r->ff);
        most = ahead + QUEUE;
        return false;
    }
    if (ahead <= most) return false;
    most = ahead;
    return true;
}

/* Main thread, once per display frame, with r->dt the time the last one took. Sending the picture to
 * the GPU also takes this thread's time, but can't be told apart from waiting for the refresh. So
 * when the core shares the thread and a picture was lost just after a snapshot, the next ones need
 * more room to spare, or are forced less often; both recover while nothing is lost. (On its own thread
 * the core catches up by itself.) */
void rewind_watch(Runner *r) {
    if (!g_on || emu_threaded()) return;
    bool lost = lost_picture(r);
    if (r->menu_open || r->rewinding || r->ff) { g_watch = 0; return; }
    if (lost) g_stat.lost++;
    if (!g_watch) return;
    g_watch--;
    if (lost) {
        g_watch = 0;
        if (g_forced) { g_stat.forced_late++; g_force = MIN(g_force * 2, FORCE_MAX); g_force_ok = 0; }
        else { g_stat.late++; g_margin = MIN(g_margin + 500, MARGIN_MAX); }
    } else if (!g_watch) {
        g_margin = MAX(g_margin - (g_forced ? 50 : 2), MARGIN_MIN);
        if (g_forced && ++g_force_ok >= 8) { g_force = MAX(g_force / 2, FORCE_MIN); g_force_ok = 0; }
    }
}

/* ---- going back (main thread, core idle) ---- */
static float g_due, g_back_s, g_speed;
static bool g_first_step;

const char *rewind_unavailable(void) {
    if (g_why) return g_why;
    settle();
    if (g_have) return NULL;
    return g_since > 300 ? "This game needs the Vita's full speed, so it can't rewind" : "Nothing to rewind yet";
}

float rewind_seconds(Runner *r) {
    if (!g_on) return 0;
    settle();
    return g_have ? (g_frames + g_since) / (float)r->fps : 0;
}

float rewind_gone_back(void) { return g_back_s; }

void rewind_begin(void) {
    settle();
    static const float speeds[] = { 1, 2, 3, 4, 8 };   /* settings.c's rw_ids */
    g_speed = speeds[CLAMP(settings_get("emu.rewind_speed", NULL), 0, (int)ARRAY_LEN(speeds) - 1)];
    g_due = g_speed;   /* the first step shows at once */
    g_back_s = 0;
    g_first_step = true;
    memset(&g_back, 0, sizeof(g_back));
}

/* One display frame of going back. *at_start: nothing older is left. False if the core refused. */
bool rewind_step(Runner *r, bool *at_start) {
    bool moved = false;
    uint32_t back = 0;
    uint64_t t = plat_ticks_us();
    g_due += r->dt * (float)r->fps * g_speed;
    if (g_first_step && g_due >= g_since) {   /* from the live game to the newest snapshot */
        g_first_step = false;
        back = g_since;
        moved = true;
    }
    while (!g_first_step && g_count && g_due >= back + entry(g_count - 1)->frames) {
        Entry *e = entry(g_count - 1);
        patch_apply(g_cur, (const uint32_t *)(g_ring + e->off), e->len);
        g_wr = e->off;
        back += e->frames;
        g_frames -= e->frames;
        g_count--;
        moved = true;
    }
    *at_start = !g_first_step && !g_count;
    if (!*at_start || moved) { g_back.shown++; g_back.secs += r->dt; }
    g_due = *at_start ? 0 : g_due - back;
    if (!moved) return true;
    g_back_s += back / (float)r->fps;
    uint64_t t0 = plat_ticks_us();
    if (!r->core.unserialize(g_cur, g_size)) { LOG("rewind: the core refused a state"); return false; }
    uint64_t t1 = plat_ticks_us();
    memset(&r->in_core, 0, sizeof(r->in_core));   /* no buttons: this frame is only for its picture */
    emu_run_frame(r);
    g_since = 1;
    uint64_t run = plat_ticks_us() - t1;
    g_back.n++;
    g_back.patch += t0 - t;
    g_back.load += t1 - t0;
    if (t1 - t0 > g_back.load_max) g_back.load_max = t1 - t0;
    g_back.run += run;
    if (run > g_back.run_max) g_back.run_max = run;
    return true;
}

void rewind_end(void) {
    if (!g_back.n || g_back.secs <= 0) return;
    double n = g_back.n * 1000.0;
    LOG("rewind: went back %.1f s at %.0fx (really %.1fx) in %u pictures (%.0f a second, display %.0f), patches %.1f ms, load %.1f ms (longest %.1f), frame %.1f ms (longest %.1f)",
        g_back_s, g_speed, g_back_s / g_back.secs, g_back.n, g_back.n / g_back.secs, g_back.shown / g_back.secs, g_back.patch / n,
        g_back.load / n, g_back.load_max / 1000.0, g_back.run / n, g_back.run_max / 1000.0);
}

/* With the tick log. Read without stopping the other threads: a line may be off by one snapshot. */
void rewind_log(Runner *r) {
    if (!g_on || !g_stat.n) {
        if (g_on && g_stat.no_room + g_stat.busy) LOG("rewind: no snapshots, no spare time in %u frames, thread busy in %u", g_stat.no_room, g_stat.busy);
        g_stat.no_room = g_stat.busy = 0;
        return;
    }
    float used = 0;
    if (g_count) { uint32_t a = entry(0)->off; used = (g_wr > a ? g_wr - a : g_cap - a + g_wr) / 1048576.f; }
    float s = g_frames / (float)r->fps;
    LOG("rewind: %u snapshots, every %u frames (longest gap %u, fast-forward %u), no room %u (spare %.1f ms), forced %u (at least %u frames apart), "
        "lost pictures %u (%u after a forced one, %u after another; margin %.1f ms), thread busy %u (longest queue %.1f ms, %u stored without it)",
        g_stat.n, (unsigned)interval(r, r->ff_mult), g_stat.gap, g_stat.gap_ff, g_stat.no_room, g_stat.spares ? g_stat.spare / g_stat.spares / 1000 : 0.f,
        g_stat.forced, (unsigned)g_force, g_stat.lost, g_stat.forced_late, g_stat.late, g_margin / 1000,
        g_stat.busy, g_stat.queued / 1000.0, g_stat.own);
    LOG("rewind: save %.2f ms (longest %.2f), patch %.1f KB in %.2f ms, history %.0f s in %.1f MB (full: about %.0f s)",
        g_stat.save / 1000.0 / g_stat.n, g_stat.save_max / 1000.0,
        g_stat.bytes / 1024.0 / g_stat.n, g_stat.diff / 1000.0 / g_stat.n, s, used, used > 0.01f ? s * (g_cap >> 20) / used : 0.f);
    memset(&g_stat, 0, sizeof(g_stat));
}
