# Bunker UI study

Open the [C launcher on three screens](subtabs.html#compare/overview) for the latest version. The working study lives in [subtabs.html](subtabs.html), with one [application preview](index.html?layout=c) underneath it. Use the [sub-tab guide](SUBTABS.md) to jump straight to a specific state. The [Archive directory](ARCHIVE.md) lists every subgroup.

The self-contained review files include private, locally extracted game media. They are kept outside the repository. For a different machine, use the offline review package. Opening this source directory on its own requires the matching local Bunker inputs and the ignored `.local` data directory. It has no dependency on a live player or network service.

## Launcher alternatives

| Design | Main interaction | Try it |
| --- | --- | --- |
| C · Overview | The player portrait, balances, Story Jump, active content, mission count, Arena and two collection totals each open the relevant editor. **System** in the header keeps game files, Lunar Tear, backups and Archive available from the home screen. | [Overview](subtabs.html#compare/overview) · [Open panel](subtabs.html#compare/system) |
| C · Direct | Adds Files, Server and Save to the player portrait. The primary Archive button stays beside Pod Programs. | [Direct controls](subtabs.html#compare/shortcuts) · [Previous bar](subtabs.html#compare/bar) |
| A · Launcher | Keeps Deploy, Pod Programs and Archive together with four system readings. Choose game files replaces Deploy on first use. | [Compare devices](subtabs.html#compare/home) |
| B · Workbench | Places every program in reach on desktop. The Archive tab replaces the program list. | [Desktop](subtabs.html#launchers/workbench) |

C starts with the header version. In portrait, scroll the full-width story, content, progress and collection sections below the player controls. In landscape, the player, balances and controls move left. The right side shows the two featured entries, progress and collections. The setup, import and empty states use A’s simpler screen until a player is available.

Try the **A** and **C** controls, expand a phone, rotate it, then return to Compare. Rotation retains the active editor and selection. Each simulated device is independent. Android and iOS use their phone controls, while Windows and Linux keep the desktop keyboard and platform settings. Paper and Graphite change colors on all three screens. The motion control stops the drifting light, dial, satellites and other transitions. The operating system's reduced-motion preference takes priority.

This private prototype uses original game imagery, charts drawn from the local catalogs and ranking data, and example player data. No AI imagery was used. Deploy and import simulate states. Some actions end at a review or confirmation. A ranking selection does not run the simulator. The prototype cannot write to a real save, change the launcher's configuration, install updates or contact a server. The English browser previews do not emulate native input, all platform dialogs or every media clip.

## Scope of the source review

The baseline was captured with re[in]comp 0.7.2 at `2837ed7` and Bunker 1.17.2. The follow-up review checked re[in]comp 0.7.3 at `14a1584`, the [Bunker 1.17.3 pin](../../bunker.lock.json) at `62412f252e021d461661383cb7b4b385d1780fb6` and the sibling checkout at `494bfd9e`. The baseline includes the earlier desktop geometry. It remains a reference for the breakpoint changes.

The inventory covers 29 Pod templates, 27 Archive templates and two desktop HTML templates, including partials and platform variants. The launcher, program index with and without a save, Archive home and Display pages were rendered with fixtures. Checks covered setup, dialogs, import progress and the in-game state. The current native game client was not launched.

### Baseline measurements

English text, CSS pixels, ready state and a sample 4.7 MB save. The totals below include the existing navigation and footer. Windows Display used the GPU renderer with upscaling off.

| Viewport | Baseline Pod Programs height | Baseline Display height | Proposed program index and Display |
| --- | ---: | ---: | --- |
| 960 × 520 | 595 | 862 | Both fit |
| 960 × 599 | 607 | 862 | Both fit |
| 960 × 600 | 1,446 | 1,633 | Both fit |
| 1280 × 800 | 1,400 | 1,587 | Both fit |
| 1440 × 900 | 1,400 | 1,587 | Both fit |

Both desktop shells start at 960 × 520 before saved window geometry and work-area limits. The launcher's landscape container stops growing at 960 px. At 1440 × 900 its two columns were 924 px wide together and ended at y=385. At 960 × 520 the Options list needed 690 px in a 448 px scroll area.

The largest jump happens in Bunker's shared CSS. Up to 599 px in landscape the program index uses two columns and a side rail. At 600 px the index becomes a single list and the full navigation wraps above it. The mockups keep three program groups across landscape widths. Display uses the second column for frame rate and effects. Save stays in view even with quality and sharpening open.

## Desktop UI inventory

| Surface | Current behavior to preserve | Mockup treatment |
| --- | --- | --- |
| System and Play | Files absent, importing or ready. Lunar Tear waiting, standing by, starting or running. Save name and size. Archive index state. Deploy or Back to the game. | Six selectable snapshots cover first launch, import, ready, no save, in game and update. Short-lived service states are omitted. |
| Choose game files | Copy folder, use in place, archive, URL and progress. | Four source choices and a simulated import. |
| Options | Service stop/check, master import, backup import/export, logs, auto deploy, theme, updates, app settings, help and about. | Three groups across the page. Import/export stays unavailable during play. The sample update uses the portable installation variant. |
| Modify server | Local or remote machine, host, port range 8080–65535, derived game and account ports, save location, Check or Defaults. | Calculate both ports locally. Windows defaults to 38080 and Linux to 8080 in the web page. |
| Display | Window mode, resolution, conditional renderer and upscaler support, quality, sharpening, frame rate, idle behavior, textures and effects. | Windows illustrates a supported GPU and installed software renderer. Linux omits Windows-only effects and idle controls. Actual choices depend on installed libraries and GPU. |
| Controller | Xbox and PlayStation diagrams, desktop keys, guide, button table, cursor speed, dead zone, direct buttons, walk toggle, touchpad and ring fade. | Selected mappings and settings sit beside the original pad diagram. The Linux variant omits the DualSense touchpad setting. |
| Save data | Backup list, create, restore with typed confirmation and service restrictions. | Example restore form and in-memory backup list. |
| Native fallback and game entry | Win32 and GTK setup, native file dialogs, header button, Ctrl+B, mouse Back, gamepad and close paths. | Entry and return context reviewed in code. Native controls and game HUD stay untouched. |

### Pod Programs

The three columns reorganize all 17 existing links. The first seven available without a save are Display, Controller, Language, Mods, Save data, Content patcher and Summon rates. The other ten are visible but unavailable without a save.

| Column | Existing destinations | Deeper UI covered by source review |
| --- | --- | --- |
| System | Display, Controller, Language, Mods, Save data | Platform choices, language packs, presets, camera and character options, backup and restore |
| Progress | Content patcher, Summon rates, Players, Gift, Story Jump, Missions | Calendar, timeline, jump and next update, history, presets, roulette, player detail, grant quantity, chapter and mission actions |
| Inventory | Deck Builder, Items, Costumes, Weapons, Upgrades, Memoirs | Deck composition, equipment grants, filters, batch actions, upgrades and memoir sets |

### Workflows to try

- [Content](subtabs.html#patcher/content) opens with **Everything open**, **Custom banners** and **Follow calendar**. The catalog includes 155 summons and 110 events. In Custom, choose entries from Summons, Record, Variation and Bonus, then review the changes. An empty selection has a story-only review. The calendar shows 144 weeks with overlapping events, banners, shops and Arena periods.
- [Deck Builder](subtabs.html#decks/build-attack) starts with the build type and scope. Compare Attack and Defense, switch the pool and opponent, change filters, inspect an individual build, compare two lineups, inspect all three Subjugation phases and review the destination before writing. The samples include 64 ranks per Arena side, a 300,000-entry distribution per side and 89 distinct outfits. The previews illustrate the selected pool and opponent. They do not recalculate simulations.
- [Costumes](subtabs.html#costumes/ownership-all) includes all 258 grantable costumes. Browse the [compact grid](subtabs.html#costumes/ownership-compact), inspect level growth, check missing outfits and try the karma controls. The [collection browser](subtabs.html#costumes/actions-collection) covers 40 name families, 33 characters, 21 bonus groups and the four original grant groups. A family is a browsing filter. Bonus effects come from the underlying collection definitions.
- [Archive](subtabs.html#archive/home) offers seven hubs, [262 group shortcuts](subtabs.html#archive/groups) and 5,966 indexed entries. Open a book control from a program, then use Back to return to the same selection. On phones, the header book gathers all related entries. On desktop, links beside text reserve their own space and links on pictures use the picture area.
- [Gems](subtabs.html#items/gems) shows the shared free and paid gem sprite. The [asset notes](ASSETS.md) explain source verification, unavailable art and the reward-type discrepancy to resolve before production.

| Program | What to try |
| --- | --- |
| [Display](subtabs.html#display/gpu) | Choose a renderer and see only the quality settings it supports. |
| [Controller](subtabs.html#controller/basics) | Select a command to highlight its buttons on the controller. |
| [Language](subtabs.html#language/game-language) | Compare the active language, locale and pack source before switching. |
| [Mods](subtabs.html#mods/quests) | Try eight setting groups and the Story characters view. |
| [Save data](subtabs.html#backups/backups) | Create a backup or preview the typed confirmation for a restore. |
| [Content patcher](subtabs.html#patcher/content) | Choose an availability mode and inspect a week on the calendar. |
| [Summon rates](subtabs.html#gacha/summons) | Change the odds and check the live remainder or roulette total. |
| [Players](subtabs.html#users/identity) | Select a player, review currencies and jump to inventory tools. |
| [Gift](subtabs.html#gift/currency-gems-gold) | Choose a reward and recipient together, then review the Gift Box. |
| [Story Jump](subtabs.html#story/girl) | Compare the current chapter with a destination and check its rewards. |
| [Missions](subtabs.html#missions/daily) | Apply a change to visible results or review it for all categories. |
| [Deck Builder](subtabs.html#decks/build-attack) | Compare ranked decks and review which slots will be replaced. |
| [Items](subtabs.html#items/consumables) | Find an item by ID and distinguish adding an amount from setting it. |
| [Costumes](subtabs.html#costumes/ownership-all) | Filter by ownership, select several costumes or edit karma slots. |
| [Weapons](subtabs.html#weapons/ownership-all) | Filter the inventory and choose whether to include Dark Memory. |
| [Upgrades](subtabs.html#upgrades/characters-exalt) | Check the number of eligible entries before a bulk change. |
| [Memoirs](subtabs.html#memoirs/build-a-set-piece-1) | Switch pieces without losing the attributes set on earlier pieces. |

### Archive surfaces

| Existing destination | Detail surfaces in the source |
| --- | --- |
| Story | Main, Scenes, Side, Library, chapter scenes and reader |
| Characters | Character, companion, costume, voice, 3D viewer and motions |
| Records | Weapons, reports, archives, memoirs and debris |
| Movies | Grouped films and playback |
| Gallery | Categories, groups and image navigation |
| Music | Tracks, parts, places, seek, pause and loop |
| Schedule | Events, summons, shops and their detail pages |

## Implementation notes

- Keep C’s shortcut data read-only on the home screen. Resolve the active player before opening an editor. Preserve platform guards and use the existing authenticated navigation when opening the relevant program or Archive record.
- [The launcher shortcut list](../../launcher/resource_window.go#L801) omits Controller and Missions. Both work from the program index. Direct access needs an explicit route for each. The host currently opens Archive at its root. Passing a selected record would need a validated handoff that preserves the authenticated session.
- Keep Ctrl+B and gamepad ownership in the player. Retain update, backup, live-game and calendar restart checks. The host and the web views have distinct close paths.
- Review [the reward labels and possession IDs](ASSETS.md#reward-types) before adopting the content screen. All fixes in this study are isolated from the production packages.

### Source map

- [Desktop launcher markup](../../build/native_player/resource-setup.html), [styles](../../build/native_player/resource-setup.css), [renderer](../../build/native_player/resource_setup.py), [state and actions](../../launcher/resource_window.go)
- [Windows window](../../build/native_player/resource-window.cpp), [WebView2 host](../../host/bunker_view.cpp), [Linux window](../../build/linux_player/bunker_window/main.c), [WebKit host](../../build/linux_player/bunker_window/view.c)
- [Desktop services](../../build/native_player/desktop_services.py), [Display controls](../../build/native_player/desktop-display.html), [Display capabilities](../../build/native_player/desktop_display.py), [Linux controller selection](../../launcher/main.go#L879)
- Bunker at the pinned revision supplies [Pod templates](https://github.com/veritr1x/bunker/tree/62412f252e021d461661383cb7b4b385d1780fb6/overlays/python/web/templates), [shared styles](https://github.com/veritr1x/bunker/blob/62412f252e021d461661383cb7b4b385d1780fb6/overlays/python/web/static/css/automata.css), [Archive](https://github.com/veritr1x/bunker/tree/62412f252e021d461661383cb7b4b385d1780fb6/android/app/src/main/python/archive) and [English UI text](https://github.com/veritr1x/bunker/blob/62412f252e021d461661383cb7b4b385d1780fb6/translations/bunker/en.json).

The mark uses Bunker's [emblem geometry](https://github.com/veritr1x/bunker/blob/62412f252e021d461661383cb7b4b385d1780fb6/android/tools/bunker_icon.py). The controller diagrams use its [pad template](https://github.com/veritr1x/bunker/blob/62412f252e021d461661383cb7b4b385d1780fb6/overlays/python/web/templates/controller.html). Both are © 2026 veritr1x under the [MIT license](../../LICENSE). The design uses CSS and inline SVG with system fonts. It contains no AI-generated imagery or external asset requests.

### Verification

Chrome and Playwright verified 275 examples in the standalone viewer without external requests. The gallery contains 92 captures plus links to all 175 Pod examples and 92 Archive views. The checks included the following.

| Scope | Browser checks |
| --- | --- |
| Program pages | All 175 examples at 12 desktop sizes, from 640 × 360 through 2560 × 1080. Additional Android and iOS passes in portrait and landscape. |
| C launcher | Both new System controls across phone, tablet and desktop, six launcher states, rotation, scroll restoration, live-game restrictions, animation and reduced motion. |
| Content | All 265 choices at six sizes. Checked captions and the book controls next to awards. |
| Archive | All 92 views at six sizes and every one of the 262 shortcuts at desktop, portrait and landscape sizes. The 5,966 record references were resolved, rendered and matched to their states. |
| Cross-links | 51 mouse and keyboard checks. Return paths, focus, scroll position, image links, membership lists and ambiguous results were exercised separately. |
| Media | Sprite and media digests, image decoding, gallery navigation, story voices, audio, film excerpts and the three 3D samples. |

The baseline template harness rendered the 26 non-partial Pod templates and 23 non-partial Archive templates with empty data. Of the 27 sibling layout, player-page and pseudo-language tests, 26 passed. The Python environment skipped one Archive window test because it lacked Playwright. Equivalent visibility and click checks passed with Node Playwright at six viewport sizes for each of the three simulated hosts.

Native WebView2, WebKitGTK, real mobile devices, other fonts, translated strings, display cutouts and hardware input still need validation before release.
