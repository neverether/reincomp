# Real-time battles in reincomp

**A direct-control prototype is feasible.** In a Windows test quest I could steer, switch the controlled actor, evade an incoming hit and start a second attack before the first made contact. These were scripted experiments across separate runs. Manual attack input, a timed dodge and independent AI still need implementation.

The goal is to steer one party member, attack on input, dodge an incoming hit and switch to a living ally. Allies and enemies should be able to start their own actions while the player moves or attacks. A useful test is whether you can hit one enemy while another is winding up, then dodge the second one.

Start with one repeatable PvE wave on Windows, at normal speed, behind an off-by-default switch. Keep the game's actors, animations, stats, quest setup and results. Replace the decision about **who can start an action and when**. Leave the Unity player and the battle simulation running.

## What ran in the test player

I used a private Windows build, a separate benchmark profile and a copy of an early playthrough checkpoint positioned at quest 19, scene 67. I added temporary main-thread probes with [the runtime's guest hooks](../runtime/runtime.h) and replayed right and left movement through the desktop keyboard-to-touch code. No production hooks or game files are included here.

The game assigned one free-run actor. Simulated directional input reached the battle's root mover. The battle completed all three waves, and the local server accepted three `FinishWave` calls with 790, 762 and 724 elapsed frames. The test stopped at scene teardown. It did not verify rewards or a later reload.

The baseline recorded 29 attack calculations, 66 contact callbacks and 29 final hits. For each skill I paired its `CalculateAttack` entry with the first `DoSkillAction` for that skill. The median gap was **34 battle updates, or 562 ms** on this run. The range was 17–53 updates (266–891 ms). Use simulation time for gameplay timing because rendering speed and load can vary.

| Battle update in the first wave | Observed event |
| --- | --- |
| 2 | The order manager chose a default action. |
| 5–7 | The game checked for a hit, calculated the attack and started playback. |
| 16 | The battle mover processed the replayed direction. |
| 40 | The timeline signaled contact, the last-hit handler ran and the game requested another actor. |
| 41–42 | A second actor started the order process. The running skill count reached two. |
| 76 | The first skill's state machine cleared its actor and skill. |

The running count reached three later in the fight. This shows that the game already overlaps some processing and recovery. Two actors landing simultaneous independent hits still need testing.

### Switching works in a live quest

In a second run I requested slot 1 → 2 on battle update 10 and slot 2 → 1 on update 192. Each time, the free-run flags changed, the game reported the requested actor as controlled and the camera received the target-change event. The mover ran after each swap. All three waves finished. The switches were scripted, with no new buttons installed.

The test read the current actor with `CalculatorActor.GetMinePartyFreeRunTargetActor` (`0x82c967a4`), found the other living actor by party hash and order with `GetPartyActorByOrder` (`0x82c97440`), then called `SwitchFreeRunTarget(current)`. Only during that call, a guest hook returned the requested actor from `SelectFreeRunTarget`. It checked the main thread's pending selection and the return address `0x82c96330`. Keep this override scoped to the synchronous call so automatic replacement on death can still use the original selector. A queued input should store an actor ID and a wave ID, never a borrowed Unity object pointer.

### Why a dodge needs a windup

On update 6 of the second run, `CalculatorActorStatusDefault.ApplyDamage` (`0x832478e4`) took 218 HP from the second ally. The HP callback reported 9,050, down from 9,268. Playback began on update 7. The contact and damage log arrived on update 40. A four-hit move later applied all four damage amounts on update 83, before playback on update 84. A visual sidestep at contact would be too late.

In the third run I changed one enemy hit on the controlled actor to an evade. The test intercepted `ActionConductorSkillBehaviourComputerAttack.set_IsEvaded` (`0x8386fe5c`) only when called from `CalculateSkillEvade`. The target came from `get_TargetParameterActor` and the attacker from `get_OwnParameterActor`. The damage application and HP change disappeared for that hit. The contact, completion and handoff still occurred. Later hits still dealt damage. This proves that a single hit can be avoided. The test did not include a dodge button or animation.

For the first version, have enemies announce a target and area **before** submitting a basic attack. Let the player move clear or dodge during that windup. Check range, target identity and the dodge interval when the windup ends. Use the native evade result once for a miss. Align the attack cue with this decision so players know when to dodge. Start with single-hit attacks. A later version could defer individual results in a multi-hit move until each contact, which also requires retiming death, status effects and combo bookkeeping.

### An extra action can stall a wave

In wave two of the third run I set `FieldBattle.FieldTurnBattleRequestNextActor` (`0x83e8125c`) once while an enemy attack was playing. The enemy started playback on update 937. The ally started on 950, before the enemy's contact on 970. The ally's contact followed on 988. The two attacks had different targets.

Both actions then requested successors. The game reported four running skill state machines at update 990. Later, two remained occupied and the game issued no new order after update 1360. The simulation was still ticking at 3095 when I stopped the test. No second wave result arrived. The trace establishes the stall, but does not isolate the exact wait condition.

In a fourth run I let one action start early and suppressed the next ordinary handoff request. The enemy began playback on update 499 and the ally on 512. At enemy contact on 532, the test changed the next-actor request to false. A subsequent request on 606 let normal ordering resume. This test also included a forced evade in wave one.

**All three waves finished and the test save advanced to scene 269.** The quest was still active with zero clears when the test ended. Rewards and full quest completion remain unverified. Attack order and damage varied between runs. The handoff change needs repeat testing under different attack sequences.

For a full mod, track which action owns each handoff. Discard a duplicate request only for the specific action whose successor has already started. A global “skip the next request” flag could swallow a counter or an unrelated character's completion. Never suppress the entire final-hit handler.

## Where control lives

These are translated guest addresses for the Global 3.7.1 ARM64 build. They are useful for tracing this build only. The method names come from the local IL2CPP metadata and code registration. A direct call in the executable establishes a connection between methods. It does not establish that every quest takes that branch.

| Responsibility | Entry | What matters for the mod |
| --- | --- | --- |
| Movement | `TransitionActorMoverBeginFreeRun.OnStateUpdate` (`0x832ca6fc`), `TurnBattleRootTransformMover.OnExecute` (`0x82c08de4`) | The mover reads the pan gesture and uses the camera axes. Preserve the existing movement bounds and animation checks. |
| Control handoff | `CalculatorActor.SwitchFreeRunTarget` (`0x82c962a0`), `SelectFreeRunTarget` (`0x82c96430`) | The argument to the first method is the **current** actor. It checks that actor's free-run flag and chooses a replacement from the party. Passing the desired new actor usually does nothing. |
| Battle update | `BattleOrderConductorAction.TurnbaseUpdate` (`0x82a5fc3c`) | Updates ongoing actions, retirement, completion, cooldowns and AI. Keep these running. |
| Action admission | `CheckRequestPlayNextActor` (`0x82a5f604`), `CalculatorOrder.PlayActorOrder` (`0x8324aafc`) | The first checks the request flag and obtains a free skill state machine. The second selects from interrupt, immediate and default queues. Decide whether an action is ready **before** consuming a slot or clearing the request. |
| Basic attack | `CalculatorOrder.LotteryDefaultSkill` (`0x8324ad6c`) | The stock path selects a normal attack from the actor's existing set. Reserve that choice once per accepted press. |
| Hit decision | `CalculatorSkill.IsSkillHit` (`0x82c8c88c`), `CalculateSkillEvade.Calculate` (`0x834f5e88`) | The game has separate skill-level avoidance and damage calculation paths. Check the attacker, target and hit index before changing either. |
| Contact and completion | `CalculatorActor.DoSkillAction` (`0x82c938e4`), `OnSkillActionLastHit` (`0x82c93c38`) | Contact consumes hit information. The final hit can trigger death, effects, cooldown changes and handoff. Both the timeline and `SkillHitFailSafe` can call the contact method. |

## First playable version

1. **Connect the controls.** Keep WASD or the left stick. Use Q/E or LB/RB to change both the HUD selection and the free-run actor. Keep T or R3 for target cycling and 1–4 for skills. Try J or X for attack and K or B for dodge, with the original skill and back actions remapped or restored when a menu opens. Consume each input once. Release held actions on focus loss, pause, wave change or a controller disconnect.
2. **Make a normal attack manual.** Remove automatic basic attacks for the controlled actor. Accept one buffered press, check reach and facing, and start the existing attack animation when that actor is ready. Keep the camera following the player. Limit the automatic approach in `PlayStepToSkillTarget` and the return to formation so distance matters. Respect hit reactions, incapacitation and death.
3. **Give each fighter its own clock.** Advance windup, active time and recovery on battle updates. Let agility influence recovery. Give allies and enemies their own ready times and targets. Run decision making in a stable order each tick. Reserve a free skill state machine only for a valid action. Keep the game's interrupt and special-skill rules until tested separately. Prevent the old default queue from firing a second attack or constantly trying to refill.
4. **Test overlapping actions.** Start with two different attackers and different targets. Then test both aiming at the same actor. If the stock code blocks the second attack or overwrites the first one's target or hit data, keep separate pending records for each action and resolve contacts one at a time on the simulation thread. Two animations can play at once even if their damage calculations run in order. Never advance the same skill twice.
5. **Preserve quest behavior.** Use the original damage, death, wave completion and result paths. Bunker's pinned `server/internal/service/battle.go` records `StartWave` and `FinishWave`. It passes battle details into mission tracking. Verify one completion per wave, mission progress, rewards and a reload. Explicitly handle turn-count buffs, counters, cooldowns and scripted losses before widening the scope beyond the test encounter.

The existing [desktop input](../build/native_player/desktop-input.h) and [HUD callback](../build/native_player/runtime-adapter.cpp) can collect intent. The [runtime host](../build/native_player/runtime-host.cpp) can install battle hooks using the pattern in [battle cleanup](../build/native_player/battle-cleanup.h). Keep rendering and input collection separate from simulation time. Recheck behavior at 30, 60 and 120 render FPS, during pause and after defeat. Keep the original path for unsupported encounters, including tutorials, Arena and Big Hunt. Decide which mode owns a wave before it starts.
