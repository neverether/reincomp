# Changelog

What changed, newest first, by date and area. A release's heading comes
above the dated sections it holds.

## 0.6.6 (2026-12-10)

- Windows and Linux include Bunker 1.16.4 (with 1.16.3 and 1.16.2). BATTLE MODS has a fourth row, Story Battles, off at first; with it on, No death, One hit and Zero cooldown work in quests and story battles as they do in the Arena (Bunker issue 26). A controller's Start no longer opens an empty menu over a 2D story (a weapon story's picture book), where the game has no menu. Pod Programs > Content with Choose opens the medal exchanges of the chosen summons only; with 14 of 463 chosen the shop listed nearly every summon's shard exchange. None of the three has been tried in a running game yet.
- Offline builder (issue 24): each release gains `reincomp-builder-<version>.zip`, which builds the Windows EXE or the Linux download without the web builder's site and without a network. It holds what the site serves for Windows and Linux (the browser kit, the precompiled Windows runtime, the notice pack) and the Linux runtime, with a small program for Windows and Linux that checks every file against the release, serves them on 127.0.0.1 only and lets a browser on the same computer do the build; `--apk` and `--master` build without a window in Edge, Chrome or Chromium. The Linux TAR it makes carries the runtime beside `Play.sh`, so the first start downloads nothing. Tested with the 0.6.5 files: the EXE is byte for byte the released one, and the Linux download installed its runtime with the network refused. The Android and iOS builds stay on the web builder.
- Linux: changing the language in Pod Programs, or any other change made there while the game runs, sends the game back to its title screen at once, as on Windows (issue 22). The Linux player lacked the part that watches for the change, so the game went back only at its next call to the server and the old language seemed to stay until a restart. In the 0.6.6 runtime the game showed "Returning to title screen" within seconds of the change, with no call to the server in between.
- Linux: the title screen is drawn after the game returns to it (issue 23: a black screen with the title music playing, taking no taps, until the game was restarted). On its way back the game loads a transition scene, starts its services again and then unloads that scene; the last step of that start jumps straight into a phone SDK the desktop players leave out, and on Linux the jump ran the SDK's own code, which failed and ended the return before the unload, so the title loaded behind the transition scene's black camera. The jump is now answered as the absent SDK, as on Windows. Reproduced on the 0.6.5 runtime (two scenes left loaded, `dark_restart` over the title); with the jump answered that way in a debugger the same runtime drew the title and signed in again. In the 0.6.6 runtime the title was drawn after the return, took the tap and the game signed in again.
- Linux: starting from Steam no longer leaves a crash report for `file` each time (issue 21). Python's `platform.architecture()` ran `file` on the runtime's interpreter whenever the bundle converter started, Steam's overlay library is preloaded into it, and its exit handler broke `file`'s sandbox. The runtime's Python now answers without running it, and the runtime build fails if anything does.

## 0.6.5 (2026-12-08)

- Windows and Linux include Bunker 1.16.1 (with 1.16.0 and 1.15.4): Pod Programs > Language offers Italiano, Bunker's first shipped translation, for the game's text and Pod Programs; a starting game no longer shows a "Refresh" dialog reading "unknown" after a change in Pod Programs. Bunker's Japanese IPA, iOS movie and phone launcher changes do not change the desktop players.
- Linux: above 30 FPS every update is drawn, as on Windows (issue 18, 25 FPS on a Steam Deck at 144). With Pod Programs > Display at 60 or 144 the game ran two or four updates for each frame it drew, so it showed about 30 frames a second at any setting while paying for every update. The Linux player now keeps the game's render interval at one, as the Windows player does; 30 FPS and the game's own rate are unchanged.
- Linux: the player costs less CPU. The game code is translated again with direct calls between its functions and cheaper access to its per-thread state, and the bridge to Unity takes shorter paths for the calls menus and lists make most.
- Linux: when the game hits a fatal C++ error, its message ("terminating with ... exception of type ...") now reaches the player log before the game closes. The game writes it to stderr with fputc, which the Linux player lacked, so it stopped with "unimplemented Android import fputc" and the message was lost; fwrite and fflush to stdout and stderr are added with it.
- Linux: the Windows player's story and menu adaptations now apply on Linux too. The Special Gift Roulette's video plays its reward as on Windows, the Guerrilla timetable shows its Force Unlock button state, a story that crosses its collision zone during the balloon fade between two states still triggers, and the game no longer runs a queued step on an object its scene already unloaded (the picture book, the tap prompt, the vertical tabs, world map notifications, random and HUD animations, a battle's start sequence, map markers, waypoint movement, the organisation list and actor colliders). Both players install them from the same code.
- Linux: Bunker's game-code fixes now apply on Linux as on Windows; fixes the crash after a summon confirmation. The confirmation's warning text could outgrow the game's text buffer, which grew by doubling without checking the text fitted, and overwrite the objects beside it; Unity later crashed freeing unused assets. The Linux lift now applies the same checked patches as the Windows build (the text buffer grows to fit, remaining days capped at 999, the world map's gimmick capacity, the widescreen story camera, the Hidden Stories season list starting at the top), and the build stops if any original instruction differs.
- Windows: the game starts from a folder whose name has square brackets, such as "NieR Re[in]carnation". The window opened and stayed on its first screen, because the game's own files were looked for under an escaped name (%5B and %5D). Not yet run on Windows.
- Windows: Escape leaves an Anecdote's sheet and the game's other web pages again (issue 23). A page took the keyboard when it opened or was clicked, so Escape, the game's Back, never reached the game until the window lost and regained focus. Escape in a page now hands the keyboard back to the game, which takes it as Back. The sheet's own back arrow is unchanged: as in the original page, it opens Notices, and it does nothing while a reward window or the card's animation is showing.
- Linux: the Bunker pane and the game's own pages are now in the game's window, as on Windows, instead of a window of their own kept over it. They move, hide and stack with the game whatever the window manager (and should under XWayland and gamescope, where a second window over the game is not shown); the pane and a page take the keyboard when they show or are clicked, so a page's text boxes can be typed into; Escape in a page hands the keyboard back to the game as its Back, and a click on the game beside a page hands it back too.
- Windows and Linux: Pod Programs > Display has Renderer: GPU or Software (slow, for troubleshooting). Software draws the game with Mesa's llvmpipe on the CPU, for a graphics driver that crashes the game or leaves it black: about 10–25 FPS at 540p on a desktop CPU (25–29 FPS on a Ryzen 7 7800X3D in a field, 10 FPS at 1080p), less on a laptop, and FSR and DLSS are unavailable. It keeps the chosen resolution and frame rate. If the game crashes on the GPU before it starts drawing, the next start uses Software, and the message and the Display page say so and how to go back. `game.log` names the renderer of each start. The Windows release grows by about 23 MB (62 MB installed) for Mesa 26.3.1's two DLLs.
- Known issue on Linux: with Renderer: Software, the game can close when the world map is left quickly after switching chapters. It has not been seen with the GPU renderer.
- Known issue on Linux: closing the game while it waits for a new player's name does not end it; the save is kept. Closing during play is not affected.

## 0.6.4 (2026-12-05)

- Windows and Linux include Bunker 1.15.3: Pod Programs' Content decides every summon on the Summons screen (463 with All, not just the 155 home banners) and names each one apart; event login bonuses give the stamps of the days a faster Original calendar skips; Deck Builder's All maxed deck writes as it is shown, with the same win rate and Force on the card and in the write summary.
- Windows: sharper AMD FSR and NVIDIA DLSS. Both were given the camera jitter with the wrong sign, so each frame's detail landed in the wrong place: the picture was soft, and at Performance and Ultra Performance it smeared like watercolour and broke edges and lettering into blocks. On an RTX 4090 at 1920x1080 the fine detail's match with native rendering went from 0.08 to 0.83 for DLSS Quality and from 0.14 to 0.75 for FSR 3.1 Quality, with no ghosting while the camera moves.
- Windows: DLSS uses NVIDIA's transformer model (preset K) at every quality, DLAA included, and the Display page's Sharpening applies to DLSS as it does to FSR (20% by default, 0 for none).
- Linux: menus and the Summons screen no longer slow to a slideshow after 4-star summons. Unity cleared the whole unused capacity of the lists it reuses one call at a time, and after a 4-star costume reveal one list stayed large and was refilled every frame: about 183,000 slow calls a frame until the game restarted. The Linux player now fills large lists as the Windows player does. On the test machine the Summons screen stays at 44-51 ms a frame through 14 ten-draws, where 0.6.3 went from 67 to 177 ms after three.
- Build: release builds compile DlssBridge.dll when MSVC is on the PATH, and stop when the bridge changed since the previous release and cannot be compiled.
- Known issue on Linux: closing the game while it waits for a new player's name does not end it; the save is kept. Closing during play is not affected.

## 0.6.3 (2026-12-05)

- Windows and Linux include Bunker 1.15.1: a new player chooses the voice language (English or Japanese) before the name, on the game's own settings screen cut down to that choice. It applies at once, is asked once per device, and players who are not new never see it.
- Windows: AMD FSR on Radeon GPUs. With FSR 3, FSR 4 or DLSS chosen, the game crashed at start on a Radeon RX 6600 and an RX 7800 XT. The game's Vulkan device now turns on the features AMD's FidelityFX uses when the GPU has them (subgroup size control among them), which is the likely cause; it is not yet confirmed on a Radeon. FSR 4 is offered to Radeon RX 7000 and 9000 series GPUs only, and older Radeons get FSR 3.1.
- Windows: NVIDIA DLSS only on NVIDIA GPUs. Pod Programs > Display offers it only when an NVIDIA GPU is installed, and with DLSS chosen on another GPU the game plays without an upscaler instead of switching to FSR.
- Windows: if an upscaler crashed the game while starting, the next start plays without it; choosing another upscaler, or updating, tries again. fsr31.log names the upscaler asked for, the GPU and each step, so a report shows where it stopped.
- Build: release/desktop.py build --native compiles the Windows EXE with native tools instead of the browser builder's WebAssembly ones, byte for byte the same EXE in about half the time. 0.6.3 was built this way. The browser build stays the default.
- Known issue on Linux: closing the game while it waits for a new player's name does not end it; the save is kept. Closing during play is not affected.

## 0.6.2 (2026-12-04)

- Windows and Linux include Bunker 1.15.0. Pod Programs' Content section chooses summons, Record events, Variation events and Bonus quests by family or one by one, with each banner's lineup, quests and rewards behind its i, and a saved player can be deleted from its page after a backup.
- Every Pod Programs link into the Archive opens it on desktop: the Content section's costume and weapon portraits as well as the timeline's summons and events. The build stops if a link is left unrewritten.

## 0.6.1 (2026-12-03)

- Windows and Linux include Bunker 1.14.1: a Lost Archive the game offers in the Cage can be claimed again, Pod Programs' Grant all missing and Upgrade all weapons leave Dark Memory weapons out unless their new box is ticked, and granted rows are marked in the theme's colours.
- The game starts at the saved BGM, sound effect and voice volumes. They were applied before Unity's audio mixer took changes, so every start played at the standard levels while Settings showed the saved ones.
- Windows: field characters no longer run fast for about a second after a load, a dialogue, alt-tab or the idle frame rate. The physics step now follows faster frames at once.
- Windows: the launcher opens no terminal window beside the game. Started from a terminal, it writes there and no longer waits for Enter after a failure.
- Pod Programs on Windows and Linux no longer adds an untranslated Archive link to its menu; the launcher and the in-game Bunker open the Archive, and the Content tab's timeline still links to it.
- The release is built by `release/desktop.py` from this repository instead of hand-copied scripts, and every kit's launcher is checked to be a windowed program.

## 0.6.0 (2026-12-03)

- Windows and Linux include Bunker 1.14.0. A controller now plays the game directly on both: LB and RB choose a character or a menu tab, X, Y, RT and LT use skills, the D-pad switches Auto and double speed, R3 aims, and Menu opens the battle menu, the game's menu or the field's menu. Once the cursor ring has faded, A presses a dialog's OK, answers Yes where the field asks or uses the mark in front of you, and B and Escape close an item's pop-up. Keyboard keys cover the same actions (Q, E, 1 to 4, T, M, F, G, Enter). Pod Programs gains a Controller page with a guide and the settings. Linux now reads Xbox and PlayStation controllers itself; it has no DualSense touchpad support.
- Windows offers AMD FSR 4 and NVIDIA DLSS beside FSR 3.1 on Bunker's Display page. FSR comes from AMD's FSR SDK 2.4.0 Vulkan runtime: FSR 4.1.2 on Radeon RX 6000 cards and newer, FSR 3.1.6 elsewhere. DLSS 310.9.16 runs on GeForce RTX cards through a small MSVC-built bridge to NVIDIA's NGX library. A choice the GPU cannot run falls back to FSR 3.1, and `fsr31.log` names the upscaler in use. DLSS and the FSR 3.1 fallback were tested on an RTX 4090; FSR 4 itself has not been run on a Radeon card yet.

## 0.5.5 (2026-12-01)

- Windows and Linux now include Bunker 1.13.0. Pod Programs adds the Mission Editor, story character and costume selection, and desktop portraits for Deck Builder and the character chooser.
- Clearing main-story quests now advances the Anecdote panel and other missions that count story clears.

## 0.5.4 (2026-12-01)

- Linux field movement now runs at the same speed at 30 and 120 fps, including on the Cage stairs.
- The Windows player can replace its running executable during a self-update. If another copy still holds the file open, closing it lets the update be retried.
- Summon banners settle into place at higher frame rates so the Summon buttons respond after a swipe. The field path controller also skips an unused diagnostic string.

## 0.5.3 (2026-12-01)

- Windows starts the game while it indexes the imported library. On a mechanical drive, the first-launch cache check dropped from 32 minutes to a median of 53 milliseconds. Existing private files keep their contents, and matching new downloads share storage with the import.
- Windows reuses recent Octo file lookups, preloads frequently used login assets during the splash screen on hard drives, and builds the story scene index once during loading.
- Windows and Linux include Bunker 1.12.31. Photo spots now appear in the Photo App after a visit. This update also includes the campaign quest-skip and Arena opponent force fixes from Bunker 1.12.30.

## 0.5.2 (2026-11-30)

- On Windows, **When idle** now paces complete frames at up to 30 fps. Input restores the selected frame rate immediately, and story battles keep that rate throughout the fight.
- Fixed a Windows crash that could close the game during a scene change, including on the way to Mama’s Room after quest 21. The player now passes Unity exceptions back to the game so its own handlers can run.
- The native Linux player includes the updated shared runtime and the 0.5.2 launcher.

## 0.5.1 (2026-11-30)

- Built on Bunker 1.12.29, which now carries the server and Pod Programs changes that 0.5.0 applied on top of Bunker: the game-rule fixes, the Pod Programs fixes and the Archive, save and menu speed work. Windows and Linux behave as in 0.5.0; the Linux server gains the changes that only the Windows server had.
- Hard enemies: an installation that had the multiplier on before 0.5.0 is also rebuilt by Pod Programs itself if the launcher's own update did not run.
- The Windows player, its game code and the Linux game library are those of 0.5.0.

## 0.5.0 (2026-11-29)

- Hard enemies keeps the original enemy stats in main-story fights where the game supplies your party, including Dimos's battle in Arc 1, Chapter 3-1. Existing installations with the multiplier enabled update on launch.
- Event achievements now check the selected difficulty. City of Discontent and A Distant Peak also check the event and, where required, the quest number. Existing saves recheck unpaid progress while keeping rewards already collected.
- Export Logs now includes the previous run, so restarting after a crash retains the failed session's logs.
- Event login cards on Windows and Linux save each stamp with its gift. Signing in again on the same game day no longer pays the same event reward again, including after a calendar rewind.
- The Windows updater retries when the previous player executable is briefly locked and reports persistent access failures with recovery instructions.
- On Windows, the player handles picturebook and battle animations that finish after their actors unload. This addresses crashes during story transitions and when leaving a battle. The local server also keeps the post-battle field checkpoint and reports a save failure if a quest clear cannot be written.
- The Windows Archive opens Records, Schedule and model lists with fewer repeated file and database reads. Weapon stories, artwork and viewer links still follow the installed resources. Pod Programs also refreshes costume, weapon and memoir ownership after edits.
- The game refreshes the Friends list after an offline recommendation is accepted. The enhancement preview uses the projected level when displaying EXP, and the 3D Viewer includes the missing photo-overlay branches.
- The Windows and Linux bundle converters prepare common Unity field names ahead of time. The Linux launcher skips unnecessary display queries and can start the player when the X display probe stops responding.

## 0.4.0 (2026-11-29)

- Native Linux now has the **Bunker** in the game. Press Ctrl+B, Xbox View or PlayStation Options to open it over the game, as on Windows: Pod Programs, the Archive, and Options with **Stop Lunar Tear**, **Export logs**, themes, server ports and save import and export. Press it again or select **Back to the game** to return. A controller moves a cursor in the Bunker while it is open.
- The game's own pages, such as **Notices**, now open on native Linux.
- The Linux runtime carries its own window and web engine, so the launcher window needs no GTK, WebKit or Python packages from the system. It needs glibc 2.38 or newer (Ubuntu 24.04, Debian 13, Fedora 40); on older systems the game still starts from a terminal, without the Bunker window. The runtime download grows from 260 MB to 360 MB.
- Bunker **Display** on native Linux sets the window mode, resolution, frame rate and texture detail, also while the game runs. With no saved settings the game now starts in a 1600 × 900 window at 144 fps, as on Windows. Idle frame rate and the shadow, reflection and bloom switches are not available on Linux yet.
- **Update and restart** updates a native Linux install in place when it was built with Bunker 1.12.28 or later: the new runtime is checked against the release before anything changes, and the save, resources and settings stay. Earlier Linux installs update by building again in the web builder.
- The Content Patcher works on native Linux installs built with Bunker 1.12.28 or later, which keep the original master data.
- Windows and Linux now run the same launcher. The Windows and Linux players carry Bunker 1.12.28, and the web builder builds Bunker 1.12.28 for every platform.
- The native Linux game library was rebuilt for this release and tested under emulation with software graphics through the title screen, menus, Notices and the Bunker. If a Linux build misbehaves in play, report it with **Export logs**.

## 0.3.15 (2026-11-26)

- The Windows and Linux players now carry Bunker 1.12.27, which brings **Daily Quests** back to Subquests in the first weeks of an Original calendar loop. The web builder builds Bunker 1.12.27 for every platform.

## 0.3.14 (2026-11-26)

- Fixed **Stop Lunar Tear**, updates and Pod Programs changes leaving a frozen game window. The game sometimes does not finish closing; the launcher now ends it after 10 seconds and carries on.
- When Windows closes a game that stopped responding, the launcher now says so and points to **Export logs** instead of an empty game.log.
- Fixed "The Windows player is missing its packaged Global master data" when returning to the launcher before the game resources were imported.
- The Windows and Linux players now carry Bunker 1.12.26. The web builder builds Bunker 1.12.26 for every platform.

## 0.3.13 (2026-11-26)

- The Windows and Linux players now carry Bunker 1.12.24. The web builder builds Bunker 1.12.24 for every platform.

## 0.3.12 (2026-11-26)

- Fixed the first launch of EXEs built with the web builder since 0.3.10. The installation stopped while preparing the APK assets and nothing was installed. If you updated to 0.3.10 or 0.3.11, build a new EXE and run it in the same folder. Saves in `.bunker-player/data` are kept.
- When the Windows player cannot start, it now shows the reason in a window. It also clears folders left by an interrupted installation.
- When the Windows player starts the game directly and needs to check its game files for cache sharing, a small window shows the progress.

## 0.3.11 (2026-11-26)

- Windows opens Subquests faster by narrowing each quest's schedule lookup and deferring artwork for offscreen rows. On a 131-tab save, the longest frame on first opening fell from 5.27 to 1.65 seconds. All 131 events kept their original positions.

## 0.3.10 (2026-11-25)

- Fixed a Windows slowdown that persisted after visiting Subquests. All historical events remain selectable, and offscreen rows pause their artwork and badge updates. In a 131-tab save, repeated visits settled near 9 ms per frame. Opening the full catalog can still take about four seconds.
- Fixed a Windows quest-confirmation crash when a skill icon finished loading after the dialog closed. Also fixed a late roulette button update after leaving the field.
- Windows saves checkpoint preferences when the player exits. The launcher shows progress while checking shared game files and remembers completed checks across launches.

## 0.3.9 (2026-11-25)

- Windows reuses verified game resources from the imported library through hardlinks on the same volume. This covers fresh installs and existing Octo caches. Other volumes continue to use the local Bunker server.
- Rebuilt the Windows runtime with the filesystem code in the compiler kit and restored byte-for-byte builds of the Windows host objects.

## 0.3.8 (2026-11-25)

- Native Linux now opens the shared Bunker launcher for resource setup and plays story movies in the game.
- Windows and native Linux now remember custom server ports. The default Linux asset port is 8080 again.
- The desktop movement stick now starts in the lower-left corner. On Windows, picturebook timelines can finish when their director unloads.

## 0.3.7 (2026-11-24)

- Fixed the “Failed to connect” dialog when leaving an Anecdote mission panel on Windows. The back arrow now opens Notices. Closing Notices returns you to Special Missions.

## 0.3.6 (2026-11-24)

- Fixed a Windows crash when closing Mama's menu after the first Loadout tutorial. Closing the menu now returns to the field after saving the deck.

## 0.3.5 (2026-11-23)

- Build a native x86-64 Linux player in Bunker’s web builder. Choose **Linux** and select the original Global 3.7.1 ARM64 APK and `20240404193219.bin.e`. Both inputs stay on your device.
- Extract the downloaded TAR and run `./Play.sh`. The first launch verifies the versioned Linux runtime, prepares the game data and starts the bundled Bunker 1.12.23 server. Supply a resource dump or point the launcher at an existing imported library with `--assets`.
- Native Linux testing covered 2D and 3D movement and story battles. The Windows portable launcher and its update feed also report 0.3.5.

## 0.3.1 (2026-11-23)

- In the portable Windows player, open **Ctrl+B → Update and restart** and confirm once. The launcher closes the game, waits for Lunar Tear to finish saving, then verifies and installs the update. The same action works when only Lunar Tear is running.
- Cancelling leaves the session open. If the game cannot close, the launcher shows the error and lets you retry. Automatic updates wait until the launcher is idle.
- The updater builds in the launcher's existing WebView2 window. A separate Microsoft Edge browser installation is no longer required.
- To install this release from 0.3.0, use **Update and restart** with Lunar Tear stopped. Updates started during play are supported from 0.3.1 onward.

## 0.3.0 (2026-11-23)

- Hold Left Shift to walk or press Tab to toggle walking. Arrow keys also move the character. L3 toggles walking on a controller. R or Xbox X / PlayStation Square activates field auto-run when available. Mouse Back works alongside Esc.
- FSR uses native resolution for the Summons banner and other menu UI. The Windows renderer reduces OpenGL-to-Vulkan copying and handles startup and window resizing.
- Bunker’s **Support → Export logs** saves a diagnostic ZIP during play or setup. The Windows frame log records RAM, managed heap and per-adapter GPU memory alongside frame timings every five seconds, including when FSR is off.
- Windows builds include Bunker 1.12.23. Experimental native Linux player development is available in the source tree.

## 0.2.8 (2026-11-23)

- Verified keyboard movement in a 3D field after deployment and relaunch, and in a 2D storybook under GE-Proton. The repository includes the movement checker and steps to repeat both tests.
- Windows builds now include Bunker 1.12.22.

## 0.2.7 (2026-11-23)

- Fixed mouse pointer visibility and Ctrl+B input in borderless fullscreen. The game keeps the desktop resolution and restores its previous window size when you switch back to windowed mode.
- Added **Exclusive fullscreen** to **Display → Window mode**. It uses the selected display resolution and restores the desktop mode when you switch away or open Bunker.
- Display dropdowns follow the Bunker theme. In dark mode, unselected options use cream text on a dark background.

## 0.2.6 (2026-11-23)

- **Check for updates** now checks reincomp releases. **About** shows the Windows player version and the bundled Bunker version separately. The updater verifies the rebuilt player against the checksum in the tagged reincomp release.
- The right stick and DualSense touchpad move a visible cursor that fades when idle. Press the touchpad, Cross or Xbox A to tap at the cursor. Moving the mouse returns control to the system pointer.
- Bunker's Windows display settings include borderless fullscreen and restore the previous window size when returning to windowed mode.
- Windows builds include Bunker 1.12.21.

## 0.2.5 (2026-11-23)

- Fixed a loading stall at 40% when Windows temporarily locks Bunker's catalog. The asset converter now keeps running if Pod Programs fails to start. A Windows test with an empty converter cache reached 100% and resumed the saved story scene.
- Reduced the time to convert the first 800 prologue bundles from 2.57 to 2.03 seconds by preserving the original data in text-only bundles.
- Fixed a Proton startup failure when Unity took an address range needed by the game runtime. The portable EXE can stay selected as the Steam shortcut after deployment.
- Restored sound in cutscenes that have an audio track. Movie playback respects the launcher's mute setting.
- Kept picturebook story text inside the illustrated area on ultrawide screens.

To build the fixed Windows player with your own game files, follow the [portable build instructions](https://github.com/veritr1x/reincomp/blob/v0.2.5/BUILDING.md#build-the-portable-exe). The release downloads are the standalone launcher and the Windows recompiler toolchain.

## 0.2.4 (2026-11-23)

- Chapter 1 weapon memories now play their opening movie and continue into dialogue and movement. The story also advances when a video decoder is unavailable.
- The Windows launcher shows native setup controls when WebView2 is unavailable. First-run asset preparation works on older Wine versions.
- During play, **Ctrl+B → Options → Stop Lunar Tear** closes the game and server, then returns to the launcher. You can import a Bunker backup ZIP or an emulator's `game.db` and deploy again.
- Windows builds use Bunker 1.12.19.

## 0.2.3 (2026-11-22)

- Deck Builder now displays character portraits and equipment images in the Windows player.
- The Archive has a visible Close button in narrow and wide windows. Use it to return to the launcher.
- Windows builds now use Bunker 1.12.18.

## 0.2.2 (2026-11-22)

- The Windows game opens at its saved window size and fits the game view on the first frame. Deploy also handles installation folders with spaces.
- WASD moves the character in 2D and 3D scenes. The right stick moves the cursor, and Xbox A or PlayStation Cross taps at its position. Space, Xbox Y, or PlayStation Triangle activates Skip when the scene offers it.
- Ctrl+B, Xbox View (Select/Back), and PlayStation Options open the Bunker launcher. Press again to return to the game. Pod Programs keeps its Close button visible across desktop window sizes.
- Automatic Windows updates now finish when Edge hands the build to a child process. The updater also closes its private browser processes after the build.

## 0.2.1 (2026-11-21)

- The portable Windows player can update and restart from Bunker’s launcher.
  Enable automatic installation in Options, or use **Check for updates**.
  The updater reuses the installed APK and master data, verifies the rebuilt
  EXE, and keeps the existing saves, resources and settings.
- Fixed taps and clicks after resizing the game window. The embedded Unity
  player now recognizes its parent window’s focus and keeps each tap in the
  resized window’s coordinate system.
- Added space above **Close** in the game files dialog.

## 0.2.0 (2026-11-21)

- Fixed a Windows summon freeze between the second and third rewards of a ten-pull.

- Build the portable Windows player from the original Global APK and April
  2024 master data with `python build/portable.py`. The build regenerates the
  adapter tables from the APK and Unity 2019.4.29f1 player and symbols.
- Bunker's Windows launcher offers the four Android resource choices. Copy
  the extracted folder, use it in place, pick a 7z or ZIP, or paste an archive
  link. The launcher verifies the complete Android revision before Deploy.
- The Windows implementation includes Bunker's in-game pages, display
  settings, FSR 3.1, touch gestures, keyboard movement and controller input.

## 0.1.1 (2026-11-18)

Ctrl+B in the game opens the Bunker (Pod Programs) in a pane over the game.
The build downloads what serves its pages along with the rest, so a folder
built from your APK has it without further steps. It needs the Microsoft Edge
WebView2 Runtime, which Windows 11 has. Little of the Bunker is tested on a
PC yet.

## 2026-11-18 (after 0.1.0)

### The Bunker in the game
- New: Ctrl+B in the game window opens the Bunker's pages (Pod Programs) in
  a pane over the game, and closes it again; the pages' own Close closes it
  too. The game keeps running underneath. The pane is WebView2
  (`host/bunker_view.cpp`), loaded through `WebView2Loader.dll`; without the
  WebView2 Runtime, Ctrl+B does nothing and the game log says why.
- New: with a `pods/` folder beside it, the launcher starts the server with
  its control endpoint and Bunker's Pod Programs beside it, and tells the
  game where the pages are (`data/bunker-view.json`). The game does not wait
  for them.
- New: `build/make_pods.py` makes that folder: Python 3.12, the packages
  Pod Programs needs, Bunker's pages at the pinned release, and
  `WebView2Loader.dll`, with their license texts. `make_release.py` takes
  it with `--pods`.
- Checked in the game at the title screen: the pane opens and closes with
  Ctrl+B from the game and from inside the pane, the Pod Programs home page
  shows, and a backup made through the pages was written. Not checked:
  clicking through the pages in the pane, the pages' Close, and a save edit
  while playing.

- The build downloads that folder too, as the pods zip of the 0.1.1 release
  pinned in `release.lock.json`; `--pods` takes your own instead. The zip was
  checked against the released 1.12.13 server: its pages are served, and Deck
  Builder refuses a save nobody has played with a message.
- The pinned server is Bunker 1.12.13, whose Deck Builder no longer restarts
  the server over and over on a save nobody has played yet.

## 0.1.0 (2026-11-18)

The first release. It holds the launcher, `reincomp.exe`, and the recompiler's
toolchain for Windows (the lifter, its semantics and the instrumenter), and
nothing made from the game: the game executable is built on your PC from your
own APK with `python build/from_apk.py`. See README.md for what you need and
BUILDING.md for the steps. Windows x86-64 only; the game plays with sound at
about 35 to 45 fps, and can freeze during a loading pause.

## 2026-11-18

### Build from your own APK
- The build needs only the APK and clang: `python build/from_apk.py --apk
  <APK> --clang <clang.exe> --out <folder>`. It downloads the toolchain, the
  launcher and the files that ship beside the game from this project's
  release, and the server from Bunker's, each checked against a pinned hash
  (`release.lock.json`, `bunker.lock.json`). `--no-download` turns that off.
- New on the 0.1.0 release: the deps zip, with ANGLE, the Firebase and gRPC
  DLLs and the license texts of everything in them (gRPC and what it links,
  the MinGW-w64 and GCC runtimes, Firebase's third-party notices).
- New: `third_party/angle/` holds the three patches ANGLE is built with, the
  pins of its sources and the build's configuration.
- New: `python build/from_apk.py` goes from the game APK to a folder to play
  from, in one command. It recompiles the game's two libraries on your PC,
  builds the executable and assembles the folder.
- New: the pack of recompiled code is regenerated, not obtained. `game/` holds
  what describes the game without holding any of its code: where each
  recompiled function starts (about 608,000 addresses), three headers and the
  code patches. `recompiler/lift_all.py` lifts a whole library from them.
- New: the recompiler runs natively on Windows. No Linux or WSL is needed.
  `recompiler/windows/build_toolchain.py` builds the lifter (AArch64 only),
  its semantics and the instrumenter with LLVM 18 and MSVC.
- A pack is now only objects. The trace table is written from the address
  lists at build time, and the Remill, zlib and ANGLE headers are in
  `third_party/`.
- `build.py --compile-only` compiles the host layer with no pack.
- The toolchain builds with a Visual Studio newer than LLVM 18 (2022's current
  compiler tools), which otherwise refuse clang 18 in their headers.
- The pinned Remill revision is the one the working build was lifted with
  (3fd14f3, plus the indexed-fmul patch).

### Game
- In-app purchases: the four code patches the phone build applies to the
  purchase flow are applied before the code is recompiled
  (`game/patches.json`). Not tried in the shop yet.

### Launcher
- New: the first start imports the resource dump and the master data when
  they are next to `reincomp.exe`, with progress. It uses Bunker's own import
  (`bunker-server import`).
- New: `-export-save` and `-import-save` back up and restore the save, in
  Bunker's backup format: a save moves between a phone and the PC either way.
- The pinned server is Bunker 1.12.12, so a released server now works without
  `--unpinned-server`. 1.12.11 was the first with the import and save
  commands, but refused a save made by another version; 1.12.12 snapshots the
  save and updates it.

### CI
- New: every push compiles the host layer, builds the launcher and parses the
  Python tools. A tagged release builds the Windows toolchain and the launcher
  and attaches them.

### Sound
- New: the game has sound. Unity's audio (FMOD) plays through a native version
  of its Android audio device class, to the Windows sound device, at 44.1 kHz
  stereo. With no playback device the game runs on silently.
- The launcher plays sound by default; `-nosound` turns it off, as before.
- The JNI layer supports direct byte buffers, and threads the host starts can
  attach to the Java VM.
- An OpenSL ES provider (engine, output mix, buffer-queue players) is included
  for builds of the game that choose that output; this game does not use it.
- Added the libc and Android pieces the audio code asks for: `setpriority`,
  `strerror_r`, `__system_property_get` and Unity's phone-call listener.

### Recompiler
- New: `recompiler/tools/find_code_pointers.py` lists code reached only through
  pointers or indirect branches, and `find_resume_points.py` lists where
  execution resumes after an instruction the runtime emulates. Both write seeds
  for `lift_new_traces.py`.

### Build
- New: `build/add_traces.py` adds newly lifted functions to a pack, and
  `build/remove_traces.py` takes them out again.
- `build.py` rebuilds a file when its compiler command changes, not only when
  an included file does. Before, switching packs could leave stale objects.

## 2026-11-17

### Repository
- First commit of re[in]comp as its own repository: the recompiler, the
  runtime, the Windows host layer, the build and the launcher.

- The license names this project's own copyright holder. The first commit carried
  Lunar Tear's line by mistake; no Lunar Tear code is in this repository.

### Build
- New: `python build/build.py --pack <pack> --out <folder>` builds the game
  executable in one command. It compiles the host layer, links it with a pack
  of recompiled game objects and post-processes the result. Later builds
  recompile only the files that changed.
- New: `build/make_pack.py` collects a pack from an existing build, and
  `build/make_release.py` assembles the folder players unzip.

### Launcher
- New: `reincomp.exe` prepares the player's game APK on first start, starts
  the Lunar Tear server, starts the game, and stops the server when the game
  closes.
- The prepared APK is the same bytes on every machine, and the game accepts it.

### Game
- The game runs against a local Lunar Tear server, at up to 4K, with keyboard
  input.
- Known: about 40 fps in gameplay, long loading screens, a fixed 1280×720
  window.
