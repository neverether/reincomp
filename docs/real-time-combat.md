# Real-time battles

The experimental mode is part of the regular player. Open **Bunker → Pod Programs → Mods → Battle**, check **Real-time battles** and save. To return to turn-based play, clear the box and save. A new wave reads the setting when it starts, so changing it during an attack lets the wave finish under the same rules.

The setting is off by default and independent of gameplay presets. It applies to normal main, sub, event, extra and side-story quest encounters. Tutorials, Arena PvP, Big Hunt and auto-repeat use their original battle rules.

## Controls

| Action | Mouse and keyboard | Xbox / PlayStation |
| --- | --- | --- |
| Move | WASD | Left stick |
| Attack once or keep attacking | Left-click or J, tap or hold | X / Square |
| Dodge | Right-click or K | B / Circle |
| Next enemy | T | Click right stick |
| Previous or next party member | Q / E | LB / RB or L1 / R1 |
| First weapon skill | 1 | D-pad left |
| Second weapon skill | 2 | Y / Triangle |
| Character skill (ultimate) | 3 | RT / R2 |
| Companion skills | 4 | LT / L2 |
| External techniques, when enabled | 5–8 or click the labeled button | Aim the ring with the right stick and press A / Cross |

[External battle packs](portable-campaigns.md#battle-actions) can add up to four technique buttons. On a phone, tap a button while moving. A technique sends timed inputs through the normal action system. A manual action interrupts it. A quest can also supply its own tactics or activate real-time controls just for that encounter. Disable the relevant pack or its option and apply changes to release the override.

The **YOU** tag, solid diamond and outlined portrait follow your character. The open diamond marks your **TARGET**. A defeated target is replaced automatically. Switches follow the order of the portraits and skip defeated allies. Your companions fight independently.

Left-click in the open arena to attack the selected enemy. The party bar, left-hand enemy panels and top controls still take ordinary clicks. A drag stays with the action or panel where it began.

On open battlefields, hold a direction to start walking and break into a run. Within 3.6 units of your target, movement switches to an eight-direction combat walk. You can circle the enemy with A and D, retreat with S, or change who you face with T. Move beyond 4.5 units to run freely again. The gap between those distances keeps the gait steady near the boundary.

Tap for a quick opener. Hold for a three-stage combo that loops back to the opener. Fighters with fewer moves reuse their last available variant. Every swing hurries to its first contact and then plays at its usual pace. A tap recovers quickly after the last hit. Release and steer to shorten recovery during a combo. You can queue one tap in the last 0.4 seconds of an attack.

Switching or dodging clears the queue. If you were holding attack, release it and press again to resume. Keep steering through a switch to start moving as soon as the incoming fighter is free. A teammate finishing a basic attack completes it at a faster rate. Skills keep their usual timing.

**INCOMING** means a strike is aimed at your fighter. **ATTACK** marks its source, even if you have another target selected. Wait for **DODGE** during the swing. Steer and dodge to step in that direction, or dodge without steering to backstep away from the selected enemy. At an edge the step shortens. If there is no room, the fighter can evade in place when the animation is available. Protection starts immediately even if a skill is still finishing and the fighter cannot move. **EVADED** confirms a miss.

Each enemy opens with a plain attack and then mixes in two other kinds. A **QUICK** attack plays a quarter faster, deals a quarter less damage to your fighter and lets the enemy act again sooner. A **HEAVY** attack plays a fifth slower, deals half again as much damage to your fighter and leaves the enemy resting longer. The enemy you have locked on to attacks a little more often than the others. In a quest with several waves, enemies rest less and strike sooner in the second wave, and again in the third.

Dodge just before contact for **PERFECT**. This adds 10% of a full charge to your active skills and opens a one-second counter window at normal speed. Press attack to counter. One dodge earns the bonus once, even if it avoids several hits. A perfect dodge of a heavy attack also fills a third of that enemy's stagger bar.

Switching fighters just as a strike is about to land is an **ASSIST**. The fighter who leaves takes no damage from that strike. The one who steps in gains the same 10% charge and a counter window. The window to do it opens 0.2 seconds before **DODGE** appears and lasts until the hit. An assist recharges in 1.2 seconds.

The second bar below the target tracks stagger. Focus all three stages on one enemy to fill it. Counters and skills also build stagger. **BREAK** delays the enemy's next basic attack and increases your fighter's damage against that enemy by 25% for 2.5 seconds at normal speed. Switch during the opening to queue a fast follow-up from the incoming character. Every fighter can answer one break this way, and the target's label counts the **CHAIN**. From the second answer on, each one keeps the opening going for another 0.7 seconds. Your companions also attack as soon as an enemy breaks. If another action blocks the switch attack, the opening can extend by up to three seconds. A manually queued skill can take the place of the follow-up.

The game's affinities and weapons shape the stagger. **WEAK** on the target means your fighter's affinity beats it: fire over wind, wind over water, water over fire, and light and dark over each other. Your hits then fill the bar half again as fast. **RESIST** means the reverse, and they fill it a quarter slower. A greatsword adds 30% stagger. A spear holds a break half a second longer. Fists recover from each attack sooner. A staff or a gun charges skills on every fourth hit of a run.

The counter at the right shows your run of hits. Every fifth hit adds 5% of a full charge to your active skills. The run ends when your fighter is hit or lands nothing for three seconds.

Your companions wait longer between attacks while you are attacking yourself, and return to their usual pace when you stop for 2.5 seconds.

A short sound plays when **DODGE** appears, on an assist and when an enemy breaks. A stronger blow pauses the picture longer, and a break pushes the camera hardest.

Your two weapon skills sweep the camera in opposite directions. The ultimate starts with a closer, lower shot and pulls back to show the impact. The camera eases out for incoming hits and dodges. Switching characters or ending the skill returns you to the arena view. Free camera keeps priority.

On Bunker for Android and iOS, drag on the left to steer. Tap or hold **Attack** on the right. Use **Dodge**, **Target** and **Switch** above the party bar.

## Implementation

[The scheduler](../host/real_time_battle.h) uses the battle clock and each fighter’s agility. At normal speed a dodge protects you for 0.7 seconds and recharges in 1.2 seconds. Enemy attacks against the controlled fighter use the animation's impact event to resolve each hit. Up to three actions can play together. An enemy's quick or heavy attack is its ordinary move with the timeline played faster or slower, and the dodge prompt follows that speed. The game shares target data during skill preparation, so only one action enters preparation at a time.

The controlled fighter's basic attacks use the game's own moves in order of hit count. Recovery targets 175 ms after a tap. Playback completes through the original animation so the engine can process all hits and release the action. On open fields the fighter stays at the end of the attack when the ground there is safe. The camera keeps its heading across nearby waves and yields to the normal victory view on the final wave.

The arena samples each fighter's position on the Unity thread. Only the selected fighter uses the new gait rules. The battle controller still blends walking, running and braking. A dodge uses the original front or back step with a floor-checked landing up to 2.1 units away. Basic attacks use a quick front step to close short gaps beyond weapon reach. The game's distance checks decide when a stationary strike is enough. Skill approaches, companion movement and knockback retain their original rules.

[The desktop adapter](../build/native_player/real-time-battle.h) resolves guest addresses for Global and Japanese 3.7.1 through [the selected profile](../game/guest.h). It checks the saved switch and encounter type before taking over the order queue. The [Unity HUD](../host/real_time_view.h) follows the actors and uses the wave counter’s font. The [arena adapter](../host/real_time_arena.h) releases the original movement lane on supported fields and retains floor and wall checks. The [camera](../host/real_time_camera.h) frames both subjects unless the free camera is active.

The desktop build includes Bunker's shared battle headers with desktop changes to the scheduler, controls, arena, scene, HUD and camera. When updating the pin, compare `host/real_time_*.h` with `android/app/src/main/cpp` in Bunker. The Linux suite checks the upstream versions of the files with desktop changes and compares the remaining headers directly. The Mods page and its battle choice come with the pinned Bunker. A fresh player build includes both combat modes.

## Verification

Run `build/linux_player/tests/run.sh /path/to/bunker` on Linux. On Windows, build `build/native_player/tests/real-time-battle.cpp` and `build/native_player/tests/desktop-input.cpp` with the same C++17 compiler used for the player. The latter links against `dinput8`, `dxguid` and `hid`.

For an in-game check, start an ordinary multi-wave quest with three party members. Move toward an arena edge, hold left-click, change target and switch twice. Right-click on **DODGE**. Trigger each skill from the party bar and again with 1, 2 and 3. Check that shots begin on playback, clear obstacles and ease back after a cast or switch. Pause, resume, save the opposite mode in Mods, and check the controls and camera in the next wave. Verify that the quest completes, rewards are recorded once and the save can be reopened.
