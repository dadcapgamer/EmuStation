# Hardware test checklist: EmuStation

Run through this on a real console before each release and note the model and firmware. Testers:
anything you can tick off, or anything that fails, is a useful report.

Console: ______ (PCH-1000 / PCH-2000 / PS TV)   Firmware: ______   Build: 0.9.3

## First launch
- [ ] Installs from VitaShell and the bubble shows the EmuStation art.
- [ ] Upgrading from Crescent: `ux0:data/Crescent` moves to `ux0:data/EmuStation`, and the library, favourites and saves are all there.
- [ ] Games in `ux0:data/EmuStation/roms/<system>/` and `ux0:roms/<system>/` both appear.

## Each system (one game each)
For each: the game starts, picture and sound are right, it runs at full speed, and the controls respond.

| System | Emulator | Starts | Sound | Full speed | Notes |
|---|---|---|---|---|---|
| NES | FCEUmm | | | | |
| NES | Nestopia | | | | |
| SNES | Snes9x 2005 | | | | |
| SNES | Snes9x 2010 | | | | |
| SNES | Supafaust | | | | |
| Game Boy / Color | Gambatte | | | | |
| GBA | gpSP | | | | |
| GBA | VBA Next | | | | |
| Mega Drive | Genesis Plus GX | | | | |
| Mega Drive | PicoDrive | | | | |
| Master System / Game Gear | Genesis Plus GX | | | | |

## In game
- [ ] Select + Start opens the quick menu; save a state, load it back, and the thumbnail is right.
- [ ] Settings → Controls → Quick menu shortcut: L + R + Start and L + R + Select each open the
      menu (and the launch toast names the chosen combo); the choice survives a restart. The game
      underneath isn't paused by the Start/Select of the combo, and Start alone still pauses it.
- [ ] Battery saves survive quitting and relaunching.
- [ ] Exit to the menu, then Resume puts you back where you were.
- [ ] Touching the rear touchpad does nothing, in games and in the menus.
- [ ] Double-tapping the left side rewinds, the right side fast-forwards; Cross, the same double tap
      or a tap on the label in the corner stops it, and the game doesn't get that press of Cross.
      Sound is silent meanwhile and comes back clean. A tap in the top-right corner still opens the menu.
- [ ] Rewind speed and Fast-forward speed (quick menu → Speed, and Settings → Fast-forward & rewind)
      apply to the next rewind or fast-forward, and the label in the corner shows the speed.
- [ ] Settings → Fast-forward & rewind → Double-tap shortcuts and Rewind history switch them off for
      every system. The quick menu has only the speeds.
- [ ] PS TV: the quick menu has Fast-forward, which leaves Cross to the game, and Rewind, which shows
      how far back you can go.
- [ ] Games run at full speed with Rewind history on: compare `fps=` in log.txt with it off, and
      note the `rewind:` lines (save time, history) per emulator.
- [ ] Display options (scaling, sharp pixels) change the picture.

## Menus
- [ ] Start opens Settings, and Start again goes back.
- [ ] Changing Theme and Accent re-colours everything, including the quick menu.
- [ ] Touch scrolling and tapping work on every screen; a dragged list stays where you leave it.
- [ ] Games named in Chinese, Japanese, Korean, Cyrillic or Greek show their names, not boxes, and
      L / R in a game list steps through them by first character.
- [ ] Leaving with the PS button and coming back doesn't hang; other apps still open after closing EmuStation.

If anything fails, keep `ux0:data/EmuStation/log.txt` and open an issue.
