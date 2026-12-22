# Archive 3D coverage

## Viewer changes

See [Using the Archive](playing.md#archive) for the controls. The counts below
come from the same Global installation before and after the changes. Availability
depends on the installed bundles.

| Area | Checked result |
| --- | --- |
| Model pages | All 1,460 previous pages still open. Six additional looks and 103 objects bring the total to 1,569. |
| Materials | Fixed the 77 exports with missing materials and eight with incomplete colour maps. All 1,569 listed models exported with textured visible meshes. |
| Persona | Joker, Queen, Fox and Crow open on the character alone. Solo and paired previews use the second renderer group and the skill's visibility cues. |
| Environments | All 22 missing Character Viewer locations, 63 additional fields and 35 tower scenes rendered in the viewer. That brings the installed sets to 134, plus Studio and Plain. |
| Motions | The converter read 1,573 story files across 193 looks. This includes eight more files than the initial estimate. Three bundles had no clip. The viewer offers 316 motion choices across the object galleries. |
| Expressions | All 420 face, eye and mouth poses appear across 261 looks. The story and expression checks covered 8,901 and 3,616 file-to-model pairings respectively. |
| Equipment | All 284 playable costume models can preview weapons. The tested installation supplies 637 named weapons across six classes. The paired weapon is known for 280 costumes. |
| Summons | Both editions have 191 costumes with a known draw. The default player rules give 556 distinct draws on Global and 529 on JP, including tickets and variants. |
| Objects | 43 props and birds, including all 35 originally flagged, plus 60 shared scenery objects, including all 54 originally flagged. |

The six additional looks are `ch019001`, `ch050001`, `ma003001`, `pc004002`, `pc005001`
and `pc021001`. The viewer resolves their shared skeletons from the game files.
The gallery keeps actor and scenery IDs separate even when the asset names
match. Names for extra scenery and fields are descriptive when the game has
no display name. The viewer plays individual motions and poses. It does not
recreate full cutscenes, battle effects or character interactions.

### Equipment and motion sources

The equipment menu intersects catalog roots with installed models. It uses
the clip's animated weapon positions when available and falls back to each
hand's grip if a track is missing or fixed at the actor's feet. Paired fists
use both joint trees and a shared skin. The attachment checks covered every
listed weapon and costume across 638 combinations. Trying another weapon class
does not retarget the costume's original moves.

The motion controllers and battle timelines reference shared clips for
`ch019` from `ch004`, `ch049` from `ch020` and `ch050` from `ch027`.
The viewer follows those individual references, keeping the costume's own
skeleton, local overrides and personal skills. The 1,345 additional assignments
comprise 767 battle motions, 350 field motions and 228 expressions.

### Costume and summon data

The [offline generator](../build/native_player/archive_3d/catalogue/catalogue.py)
uses the pinned player's banner rules, eligible draw slots and costume IDs.
The weapon mapping comes from the player's `CostumeWeaponPairings` table,
based on @Keziah's costume link export. The archive includes numeric lookups
and banner keys. It reads names, art and dates from the installed edition.

The Global check matched 40,743 costume and draw combinations, including
optional Japanese campaigns. JP matched 39,181. Each edition also has 14 draws
without a separate schedule entry, including nine ticket summons. They have
their own detail pages. For example, Gayle's **Yuletide Hunter** appears in
six featured and eleven restricted draws, including step two of three paid
Yuletide banners. Shard exchange stock is shown separately.

These are potential drops with default rules and calendar replay off. A run
date alone cannot show when a costume entered the general pool. Ownership,
the selected calendar and custom rates can affect availability. This lookup
reads no player inventory. To verify the generated index when updating the
player pin, use a prepared Bunker server and the two original masters.

```sh
python build/native_player/archive_3d/catalogue/catalogue.py --check --server PATH_TO_SERVER --global-master PATH_TO_GLOBAL_MASTER --jp-master PATH_TO_JP_MASTER
```

Omit `--check` to regenerate the lookup after reviewing the source rules.

The [converter and viewer changes](../build/native_player/archive_3d/) and
[shared visual timeline](../build/native_player/timeline/) apply when staging
the pinned desktop player. The [mobile preparation step](portable-mods.md#building-the-mobile-players)
installs the same changes for Android and iOS. The model and motion caches
have independent versions. No manual index rebuild is needed.

## Original audit

The remaining sections record the findings **before these repairs**. They
also identify candidates for future work, including battle effects
and modular scenery.

This audit covers the Global 3.7.1 resource dump, master `20240404193219`, re[in]comp 1.7.0 and [Bunker 2.8.1](../bunker.lock.json). The counts come from the Archive shipped with the player. The documentation mockups have a smaller interactive sample.

## Persona previews

**Reproduced on all four characters.** Open a viewer below and stop the spin. On the default idle, Joker's wings obscure him, Queen intersects the motorcycle, and the other two Personas stand directly over Fox and Crow. In **Motion → Battle motions → Skill 9**, pause and drag the time slider. Both figures pose together. Switching back to idle restores the overlap.

| Character | Viewer route | Persona meshes | Skill 9 tracks on the Persona | Persona visible, seconds | Mask hidden, seconds |
| --- | --- | ---: | ---: | --- | --- |
| Joker | `/viewer/ch044001` | 3 | 42 | 0.200–4.000 | 0.233–4.000 |
| Queen | `/viewer/ch045001` | 2 | 13 | 0.567–4.000 | 0.600–3.967 |
| Fox | `/viewer/ch046001` | 9 | 81 | 0.200–4.000 | 0.233–4.000 |
| Crow | `/viewer/ch047001` | 7 | 54 | 0.233–3.000 | 0.233–3.000 |

Each costume contains both figures. Its actor prefab assigns the Persona renderers to `ActorAnimationRendererGroup` group 1. The skeleton has a `root/persona` branch. The GLB contains all 21 Persona meshes across the four costumes. The Archive plays bone transforms and leaves the meshes on. None of the four default idles drives the Persona bones.

The game's `timeline_runtime/battle/ch0XX_timeline/*specialskill01_playable.assetbundle` files supply the intervals above. `ActorControllerRendererGroupDitherTransparentTrack` fades the second group in and out. Fade-in takes 0.2 seconds for Joker, Fox and Crow and 0.3 for Queen. Fade-out takes 0.2 for all four. `ActorControllerVisibleMeshTrack` separately hides `geo_mask`, or `geo_kamen` for Crow.

**Recommended repair**

1. Preserve renderer membership from the prefab. In a local diagnostic, hiding only the group's meshes cleared all four overlaps. Hiding the bone alone misses the separate skinned mesh nodes. Avoid rebuilding the main character from group 0 alone, as the list can omit or repeat parts.
2. Default to the character for idle and rest. Apply the timeline intervals during Skill 9, including on pause, scrub, replay and switching motions. Offer a separate Persona view with a posed frame. Queen's **Win (start)** and **Win (loop)** also drive nine Persona tracks each. Verify their intended visibility separately. These six motions were the only ones with Persona bindings among the 176 choices tested.
3. Fit the camera and floor to visible meshes only. With visibility alone changed, Joker and Crow still look tiny. Check the initial fit, pose bounds, Reset, thumbnails and saved pictures. Keep the rule scoped to these four actors. Lars's Phantasmal Soldier (`ch013014`) groups two stones separately, and the five Cursed Gods (`mt024001`–`mt028001`) group a core.

## Locations

The Archive already offers **14** installed 3D sets, plus built-in backgrounds. The game's Character Viewer has 28 rows pointing to **23 distinct locations**. Only Throne Room (`fd002003`, called Palace in the Archive) overlaps. Adding the other 22 would bring the installed set list to **36**.

All 22 exported textured geometry. I previewed each in the Archive renderer using the Palace preset as a common baseline. These are initial placement checks. Each set still needs its own camera, lighting and floor test.

| Priority | Missing game locations and asset IDs |
| --- | --- |
| First six | Village Streets `fd003001`, Zashiki `fd003003`, Desolate Town `fd002008`, Mystic School `fd021002`, Training Grounds `fd007008`, Underground Passage `fd004003` |
| Further usable views | Mirror Swarm `fd007006`, Urban Metropolis `fd004001`, Battlefield `fd005002`, Research Facility `fd006002`, Stagnant City `fd007010`, Avowal Plaza `fd021001`, Underground Storeroom `fd002004`, Before the Lift `fd006001`, Dismal Wasteland `fd007003` |
| Lighting | Army Camp Day `fd005001` and Night `fd005005` look nearly identical under the test light. Palace at Night `fd030002` needs its night treatment. |
| Placement | Craggy Peak `fd001001` put the figure off the platform. Misty Forest `fd022001` and Forest Ruins `fd022002` lacked a floor underfoot. Starry Village `fd027002` faced a nearby wall. |

Join `m_character_viewer_field.AssetBackgroundId` to `m_asset_background` and `m_character_viewer_field_settings`. Use `CharacterViewerFieldAssetId` for the localized `character.viewer.field.title.NNN` and thumbnail. Deduplicate by background. The settings include the battle point, locale, post-processing and music. The Japanese master `20240405123139` has the same field mappings and settings. Only publish dates differ in the field rows.

### Beyond the game's viewer

| Under `3d/background/unique` | Folders | Textured export | In Archive | Additional exports |
| --- | ---: | ---: | ---: | ---: |
| `bg` | 7 | 7 | 7 | 0 |
| `fd` | 97 | 92 | 7 | 85 |
| `tw` | 35 | 35 | 0 | 35 |
| `eq` | 185 | 26 | 0 | 26 |
| **Total** | **324** | **160** | **14** | **146** |

The 22 named additions are part of the 85 field exports. That leaves 63 other fields and 35 tower scenes to curate. Tower `tw801001` showed a usable section in the test. All 26 successful `eq` exports reference common assets and have only 76–5,500 triangles. The `eq023001` sample showed a strip of scenery with no floor. Defer these until modular pieces can be assembled. The remaining 159 `eq` and five `fd` folders produced no textured environment with this converter.

## Figures, weapons and objects

The Archive opened **1,460** distinct model URLs. A successful page can still contain a figure with missing materials or an incorrect pose.

| Category | Actor folders | Open in viewer | Textured exports without a viewer page |
| --- | ---: | ---: | ---: |
| Costumes | 323 | 282 | 24 |
| Companions | 53 | 53 | 0 |
| Story cast | 264 | 258 | 1 |
| Enemies | 231 | 230 | 0 |
| Weapons | 640 | 637 | 2 |
| Props and effect actors | 67 | 0 | 35 |
| **Total** | **1,578** | **1,460** | **62** |

### Repairs and direct links

- **77 accessible models exported zero materials.** These are 76 enemies and `pe029002`. Every one references a material outside its own folder. Birthday Puppet (`mt002046`) appeared gray in a T-pose. Its prefab references materials from `mt002401`, `mt002029` and `common`. Resolve referenced materials alongside shared skeletons and textures. Also review eight partially textured exports, including Yudil's Divine Boor and the Cursed Gods. Some materials may intentionally lack a color map.
- **Six indexed looks have usable or traceable shared rigs.** Checkout Bot `pc004002` already converts with `pc004001`'s skeleton, but the availability check excludes it. For the rest, follow the prefab's actual skeleton reference across families. Fio `ch019001` and `pc005001` use `ch004001` and `ch005001` respectively. Her `ch050001` uses `ch027001`. Mama `ma003001` and `pc021001` use `ma001001`. Inspect the other three indexed failures separately. `pe000001` and `sp013001` have settings only, and `mt042001` uses effect geometry.
- **Weapons have a discovery gap.** Phoenix Lance `wp002001` and Type-3 Fists `wp004001` open directly but lack story entries. Add a model-only filter. Keep the 642 stories and their 640 distinct asset keys intact. Five story keys have no matching actor folder in this dump, namely `wp001016`, `wp002014`, `wp003508`, `wp004110` and `wp004112`. Verify mappings before substituting models. Of the two unnamed exports, review `wp002037` and exclude the visually empty 12-triangle `wp003071` pending identification.

### New material to curate

- **Character variants.** Of the 24 unlisted textured character exports, 17 match an available look's exported position buffers, UV buffers and images. Five more reuse the images with geometry differences. Review Fio `ch019050` and Yuzuki `ch021050` first. Fio's variant may help recover The Girl of Light. Verify the intended appearance against the prefab before linking it. None of the 24 establishes a new playable costume by itself.
- **Cage objects.** The 35 textured actor exports include 19 scarecrow forms (`oa001001`–`oa001019`), bells, doors, coffins, phones and two dark birds (`ef001001`, `ef001002`). The two birds match on the same geometry and image checks. So do `oa001021` and `oa001022`. Allow object browsing without adding them to the character roster.
- **Shared scenery.** Running the model converter separately on all 175 children of `3d/background/common` produced 54 textured exports. These include 35 `oa` entries, 18 `to` entries and `gm018001`. Examples include the spiral staircase `oa013001`, arch gates `oa047001` and `oa048001`, and the chest `oa108001`. Preserve the source path. The gate `oa007001` also converts from the actor tree. Several small pieces need closer framing.

## Motions and expressions

The viewer offers 3,487 distinct motion bundles across 475 models. All 3,487 converted for at least one listed actor. Of 2,337 other files in the general motion folders, **2,139** produced tracks on a test skeleton. One conversion samples the first clip in the file. A successful conversion can yield a single pose.

| Unlisted source | Converted | Recommended use |
| --- | ---: | --- |
| Story motions `anim_pb` | 1,565 of 1,583 | Start with 995 single-clip files with changing tracks across the story cast. Another 188 single-clip files give poses. The remaining 382 successful files contain multiple clips. |
| Facial `anim_fc` | 420 of 420 | Layer 389 fixed poses and 31 changing clips onto the body. These cover 30 families. The game's Expression menu distinguishes eyes and face. |
| Weapons | 84 | Test sockets and grip with the corresponding character before offering weapon actions. |
| Props and birds | 62 | Pair 38 prop and 24 bird motions with compatible models. |
| Other | 8 | Review three Mama clips, four `ch20` victory files including old versions, and one skill naming a missing `ch049002` look. |

The 198 remaining files include 158 without a same-family actor skeleton in this test, 35 without matching bone tracks and five without a clip. Shared rigs may recover some. In particular, 110 visible enemy variants borrow their skeleton and currently get no motion menu. Check bone compatibility separately from model availability.

For a first story-motion test, pair `pc004001` with `anim_pb_pc004_walk_01_lp`. It exported 94 tracks, 23 of which change over time. For photo controls, the game's `bt.characterViewer.*` strings already name eye states, expressions, field of view, depth of field, sepia and radial blur. The Archive could reuse those labels. Matching the original effects would require additional rendering work.

The 5,824 general files contain 6,518 Unity clip objects. Another 702 files in the motion tree contain 10,696 clip objects, including repeated controller slots. Avoid listing each object as a new action. For instance, `anim_pb_pc004_an_0301001_01_01_per_st_lp_en` stores its end, start and loop out of playback order. Select clips by name and phase.

## Other game assets

| Area | Evidence and next use |
| --- | --- |
| Battle sequences | 4,172 bundles under `timeline_runtime/battle` contain a PlayableDirector. Skill playback needs timing, equipment, visibility and effect tracks. Start with the Persona examples above. |
| Story sequences | Tower timelines include 282 director-bearing bundles. Other timeline groups cover fortunes, costume emblems and reports. Link these to story scenes where possible. |
| Effects | 645 effect bundles contain meshes and 5,660 effect prefabs contain particle systems. These need materials, emitters and timing to make useful previews. |
| Other objects | Inspect the phone coin toss, four mesh-bearing world-map ornaments and the shooting minigame's five mesh bundles. The `2d` tree also uses meshes in 357 readable bundles, including picturebook doors and scenery. Check their intended camera before treating them as freestanding models. |

## Verification and implementation points

The audit enumerated 200,801 asset-bundle paths, inspected Unity object types in the 103,026 bundles outside audio, voice and text, and read all 25,303 under `3d`. The only metadata read failures were 43 paths under `2d/background`. Japanese verification covered master data only.

- The local Archive test client checked all 1,583 candidate model URLs, including five story keys absent from the actor tree. A direct media URL can work even if the viewer page returns 404. Each successful viewer page linked the requested GLB and listed 14 installed sets.
- The Windows [Archive media helper](../build/native_player/archive_media.go) tested all actor, common-object and unique scene folders, and a representative skeleton per general motion file where available. The checks verified GLB geometry, material references and JSON tracks. They do not establish fidelity for every costume, pose or camera angle.
- Browser checks included switching backgrounds, rest and battle poses, scrubbing, Queen's victory loop, returning to idle, and the four Persona characters. The test viewer displayed local exports for the 62 unlisted textured actors, 54 textured common objects and 22 missing Character Viewer locations. The shipped catalogue and saves were unchanged.

The implementation lives in the Bunker revision pinned above, under `android/app/src/main/python/archive` and `overlays/server/mobile/unityasset`. For models, inspect `index.py`, `content.py`, `media.py`, `app.py` and `model.go`. For scenes, coordinate `Models.STAGES`, `portfolios.backgrounds`, `static/scenery.js` and `environment.go`. For motion and visibility, update the listing and media checks together with `animation.go` and `static/viewer.js`. Invalidate cached model and motion outputs when their contents change.
