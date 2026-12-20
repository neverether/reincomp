# Real-time combat roster review

Global 3.7.1, Windows combat v5, 16 December 2026

## What was tested

The Quest 19 checks used the Windows player with scripted inputs and an isolated copy of the pre-battle save. Each party contained three level-one fighters with their preferred weapon types. The 35 rows cover 33 playable characters. Levania and Hina each have two rigs. 2B and 2P share a rig, giving 34 distinct rigs in total.

Each row records what the game logged across the runs for the listed costume. Movement means the native free-movement controller received a walk or run command for the controlled fighter. A dodge required the game to start the front or back step. A tap required manual attack selection, playback and a contact event against an enemy. The directions and speeds shown reflect the actions observed during the test.

| Character | Costumes checked | Live costume | Weapon | Walk or run | Dodge step | Tap hit |
| --- | ---: | --- | --- | --- | --- | --- |
| 2B | 4 | Praying Battler (24003) | 1H sword | Walk and run | Front | Pass |
| 9S | 2 | Isolated Scanner (25005) | 1H sword | Walk and run | Front and back | Pass |
| A2 | 2 | Vengeful Attacker (24004) | 2H sword | Walk and run | Front | Pass |
| Levania | 1 | Human Monster (10105) | Fists | Walk | Front | Pass |
| Levania | 12 | Dark Monster (10111) | Fists | Walk and run | Front and back | Pass |
| Argo | 13 | Apex Traveler (10104) | Spear | Walk and run | Front and back | Pass |
| Dimos | 14 | Departed Gunman (10102) | Gun | Walk and run | Front | Pass |
| Rion | 16 | Sickly Exile (10100) | Staff | Walk and run | Front and back | Pass |
| Gayle | 15 | Wounded Hunter (10101) | 1H sword | Walk and run | Front and back | Pass |
| Noelle | 18 | Hidden Weapon (10110) | Spear | Walk and run | Front | Pass |
| 063y | 14 | Stalwart Prisoner (10106) | 2H sword | Walk and run | Front | Pass |
| F66x | 12 | Distressed Captive (10107) | Staff | Walk and run | Front | Pass |
| Lars | 13 | Spiteful Soldier (10108) | 1H sword | Walk and run | Back | Pass |
| Griff | 16 | Harmonious Captain (10109) | Gun | Walk and run | Front | Pass |
| Akeha | 20 | Twilight Assassin (10103) | 2H sword | Run | Back | Pass |
| The World-Ender | 3 | Soulful Lad (23004) | Spear | Walk and run | Back | Pass |
| Emil | 2 | Puzzling Oddity (22004) | Staff | Walk and run | Front | Pass |
| Kainé | 2 | The Aerie Warrior (21001) | 1H sword | Walk and run | Front | Pass |
| Fio | 17 | The Girl of Light (10112) | Fists | Walk and run | Front | Pass |
| Hina | 6 | Dedicated Pupil (10113) | 1H sword | Walk and run | Front | Pass |
| Hina | 1 | Reborn Prodigy (44003) | 1H sword | Walk and run | Back | Pass |
| Yuzuki | 7 | Devoted Student (10114) | 1H sword | Walk and run | Front and back | Pass |
| Saryu | 12 | Avowed Witch (10115) | Staff | Walk and run | Back | Pass |
| Priyet | 8 | Verboten Werebeast (10116) | Fists | Walk and run | Front and back | Pass |
| Marie | 11 | Praying Songstress (10117) | 1H sword | Walk and run | Front and back | Pass |
| Yurie | 11 | Obsessed Ruler (10118) | Gun | Walk and run | Back | Pass |
| Sarafa | 9 | Chained Belle (10119) | Spear | Walk and run | Front | Pass |
| Yudil | 9 | Pilfering Boor (10120) | 2H sword | Walk | Front | Pass |
| Zero | 2 | Progenitor Sister (21002) | 1H sword | Walk and run | Front | Pass |
| Joker | 1 | Caged Rebel (35019) | 1H sword | Walk and run | Front | Pass |
| Queen | 1 | Virtuous Priestess (31020) | Fists | Walk and run | Front | Pass |
| Fox | 1 | Insightful Emperor (32018) | 1H sword | Walk and run | Front | Pass |
| Crow | 1 | Scheming Justice (34030) | 1H sword | Walk and run | Front and back | Pass |
| 10H | 3 | Sentinel Savior (10121) | 1H sword | Walk and run | Front and back | Pass |
| 2P | 1 | Mock Machine (34010) | 1H sword | Walk and run | Front and back | Pass |

## Attack timing

Across 44 successful tap attacks, the median time from the game selecting a manual basic attack to its first registered hit was 0.81 seconds. The range was 0.48 to 2.33 seconds. These times include approach, waits during playback and animation. They exclude time spent waiting for the game to accept input.

Crow took 2.11 seconds in wave one and 0.59 seconds in wave two with the same costume and weapon. The next timing check should separate approach, animation and time spent waiting for other actions before adjusting any individual character.

## Coverage and limitations

- The live checks covered one costume per character and rig in one quest. They did not play every costume, weapon pairing, held combo or skill cinematic.
- During some switches the newly selected fighter was still finishing an automatic attack. Movement was checked again with the party cycling before the first automated attack. A passing result does not guarantee that input takes effect immediately during an existing action.
- Fio and Hina's Reborn Prodigy costume lack separate walk, run and step bundles under their own rig names. Both registered movement and a native dodge in the quest.
- The Windows combat and desktop input tests and the Linux player suite passed. The combat simulation ran for 120,000 ticks. Camera tests exercised the two weapon skill shots and the character skill shot at 30, 60 and 120 FPS.

## Repeating the data check

Run the [read-only audit](../build/native_player/tests/check_combat_roster.py) from the repository root with a built Global player's data directory.

```powershell
python build/native_player/tests/check_combat_roster.py build-output/combat-v5/Windows/data
```

The audit checked all 280 catalog costumes, 637 weapons, 27,517 skill details and 7,561 bundle hashes. It followed the basic attack tables for preferred and other weapon types, checked both weapon skill slots and both character skill upgrades through level 15, and verified the referenced behaviour groups. It also checked model and animation data, shared timelines and costume-specific special timelines. These checks establish that the data and files exist. Playback timing and visual quality still require the player.

