/* ROM folder picker, opened from Settings > ROM folder. Browses every memory card (ux0:, uma0:,
 * imc0: ... on the Vita) with media-common's folder browser and keeps the folder that is open.
 *
 * Layout: top bar (back button, where you are, status) · a line saying what to do y 88..112 ·
 * 16 · folder rows from y 128. ✕ / tap opens a folder, □ (or its hint) uses the open one,
 * ○ goes up and leaves from the card list. */
#include "app.h"
#include "../common/util.h"
#include "mc.h"

#include <stdio.h>
#include <string.h>

static McBrowser g_pick;

static void leave(App *a) {
    app_goto(a, SCR_HOME);
    settings_enter(a);
}

void picker_enter(App *a) {
    const char *cur = library_rom_root();
    mc_browser_init(&g_pick, cur, NULL, as_icon_folder);
    g_pick.dirs_only = true;
    /* open the current folder's parent with the current folder focused */
    if (mc_is_dir(cur) && !mc_is_root(cur)) {
        char parent[MC_PATH];
        mc_dirname(cur, parent, sizeof parent);
        snprintf(g_pick.remember, sizeof g_pick.remember, "%s", mc_basename(cur));
        mc_browser_go(&g_pick, parent);
    } else mc_browser_go(&g_pick, "");
    app_goto(a, SCR_PICKER);
}

static void choose(App *a, const char *dir) {
    char path[MC_PATH];
    str_copy(path, sizeof(path), dir);
    library_set_rom_root(path);
    home_enter(a);   /* rescan every system */
    leave(a);
    int games = 0;
    for (int i = 0; i < system_count(); i++) games += library_count(i);
    const char *name = mc_basename(path);
    if (!*name) name = path;
    char msg[MC_PATH + 48];
    if (games) {
        snprintf(msg, sizeof msg, "ROM folder: %s, %d game%s", name, games, games == 1 ? "" : "s");
        as_toast_show(AS_TOAST_SUCCESS, msg);
    } else if (!library_system_folders_in(path)) {
        snprintf(msg, sizeof msg, "No system folders in %s yet (gba, snes ...)", name);
        as_toast_show(AS_TOAST_INFO, msg);
    } else {
        snprintf(msg, sizeof msg, "ROM folder: %s, no games yet", name);
        as_toast_show(AS_TOAST_INFO, msg);
    }
}

void picker_frame(App *a) {
    if (a->live && as_pressed(AS_SQUARE) && !g_pick.at_roots) { choose(a, g_pick.cwd); return; }
    as_backdrop();
    AsRect bar = as_frame_top();
    /* back: the same toolbar button as a system's game list; it goes up like ○ */
    bool back = as_icon_button(as_id("picker.back"), bar.x + AS_U(5) * 0.5f, as_cy(bar), AS_U(5),
                               as_icon_chevron_left, false, false) == AS_G_TAP && a->live;
    char crumb[MC_PATH];
    mc_browser_crumb(&g_pick, crumb, sizeof crumb, AS_U(66));
    as_txt_mid(AS_T_HEADING, crumb, as_rect(bar.x + AS_U(7), bar.y, AS_U(70), bar.h), TH->text, AS_AL_LEFT);
    as_status(as_right(bar), as_cy(bar));

    AsRect body = as_frame_body();
    AsRect line = as_cut_top(&body, as_txt_h(AS_T_CALLOUT));
    as_txt_fit(AS_T_CALLOUT, g_pick.at_roots ? "Choose a memory card, then the folder that holds your system folders."
                                             : "Open the folder that holds gba, snes and the rest, then choose Use this folder.",
               line.x, line.y, line.w, TH->text2, AS_AL_LEFT);
    as_cut_top(&body, AS_U(2));
    int idx;
    McBrowserEvent ev = mc_browser_frame(&g_pick, body, a->live, &idx);
    if (back) {
        if (g_pick.at_roots) ev = MC_BR_LEAVE;
        else as_input_inject(AS_BACK);   /* up one folder, next frame, as ○ does */
    }
    if (ev == MC_BR_LEAVE) { leave(a); return; }

    AsHint h[3];
    int n = 0;
    if (g_pick.list.count) h[n++] = (AsHint){ AS_CONFIRM, 0, "Open" };
    if (!g_pick.at_roots) h[n++] = (AsHint){ AS_SQUARE, 0, "Use this folder" };
    h[n++] = (AsHint){ AS_BACK, 0, g_pick.at_roots ? "Cancel" : "Up" };
    app_hints(a, h, n);
}
