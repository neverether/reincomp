# Bunker artwork and data checks

The offline review package includes **Bunker-assets.html** for visual inspection and **Bunker-asset-audit.csv** for the file list. Search the register by label, game ID, source path or hash. Click a result to inspect its source and open its corresponding screen where available. Arrow keys step through the current results. Press Escape to close the detail.

## Gems and Pass points

The original mockup drew a substitute gem. It now uses the two sprites from the local game bundles. Free and paid balances share the purple diamond. Their text labels distinguish the balances. Mission Pass points have their own artwork.

| Use | Size | Source |
| --- | ---: | --- |
| [Gem details](subtabs.html#items/gems) | 102 × 102 | `ui/gem/gem/gem_standard.assetbundle` |
| [Small gem balance](subtabs.html#launchers/overview) | 23 × 28 | `ui/gem/gem/gem_icon.assetbundle` |
| [Pass reward](subtabs.html#missions/pass-daily) | 102 × 102 | `ui/mission_point/mission_point/mission_point_standard.assetbundle` |
| Small Pass reward | 29 × 26 | `ui/mission_point/mission_point/mission_point_icon.assetbundle` |

The five mismatched inventory associations were corrected by ID. Will and Hope are important items. The original memoirs with those names remain available in Records.

| Item | Item ID | Previous illustration | Correct sprite |
| --- | ---: | --- | --- |
| Gold Automata Medal | 5 | `consumable110151` | `consumable110004` |
| Silver Automata Medal | 6 | `consumable110150` | `consumable110005` |
| Shard (Automata Crossover) | 8003 | `consumable118154` | `consumable118003` |
| Will | 100001 | `memory452` | `important100001` |
| Hope | 100002 | `memory453` | `important100002` |

## Reward types

The Bunker [Content helper](https://github.com/veritr1x/bunker/blob/62412f252e021d461661383cb7b4b385d1780fb6/android/app/src/main/python/android_content.py#L487) labels type 13 as paid gems. Its reward list also treats type 5 as a memoir. [Gift constants](https://github.com/veritr1x/bunker/blob/62412f252e021d461661383cb7b4b385d1780fb6/android/app/src/main/python/android_gift.py#L22), [the Archive schedule](https://github.com/veritr1x/bunker/blob/62412f252e021d461661383cb7b4b385d1780fb6/android/app/src/main/python/archive/schedule.py#L219) and the local master tables identify type 4 as parts, 5 as materials, 6 as consumables, 11 as paid gems, 12 as free gems and 13 as important items. The preview uses those IDs. This discrepancy still needs a production code review.

The first-clear lists use 470 rows grouped by event, possession type and item ID across the 110 selectable events. They contain 368 materials, 86 free-gem rows, 12 consumables and four important items. All 51 mission reward examples were checked against the mission data. Each of 580 featured characters and equipment entries was checked against its name, actor artwork and ID.

| Event ID | Actual important item | Item ID |
| ---: | --- | ---: |
| [502](subtabs.html#archive/event?ref=r2033) | Remnants: Soulful Lad | 220011 |
| [537](subtabs.html#archive/event?ref=r2018) | Badge: P5R | 310005 |
| [317](subtabs.html#archive/event?ref=r2082) | Badge: SINoALICE | 310006 |
| [400045](subtabs.html#archive/event?ref=r2197) | Badge: April Fool's Day 2023 | 310008 |

## What was verified

| Catalog | Verified files | How |
| --- | ---: | --- |
| Game sprites | 3,114 | Checked the local game paths, source bundle digests, extracted sprite and banner manifests, variants, dimensions, successful decoding and displayed file hashes. Includes 693 original PNGs, 1,580 optimized images and 841 scaled previews. |
| Archive artwork | 3,030 | Re-extracted the sources and matched them to the staged originals. Compared the compressed images to the originals. |
| Movie previews | 184 | Identified the source movies for 180 poster frames and four sample excerpts. |
| Audio | 49 | Matched decoded audio to staged originals and checked the packaged samples. Includes 37 spoken samples and 12 music samples. |
| Viewer | 6 | Checked three model files against the source actor sets and their three rendered previews. |
| Total | 6,383 | Matched every packaged file to its expected SHA-256. All 6,185 distinct image previews in the register decoded in Chrome. |

The 6,389 rows in the register include six text-only records. File counts include different sizes and repeated artwork. The register links 6,354 rows to an example screen or Archive destination. The remaining 35 rows are additional chapter or daily summon banner variants without a matching run in this Archive.

The first digest in the CSV describes the local game source. For an actor it combines the sorted input bundle digests. For a model preview it describes the model file. The second digest is available for the original extracted sprite. The last digest covers the bytes included in the standalone study. The three values can differ after extraction, scaling or compression. Normalized color and alpha comparisons checked the derived artwork against the matching originals. A file match alone cannot determine whether an illustration was used for the right item.

## Story and calendar coverage

The study corrected 61 story associations. Story Jump uses chapter imagery. The 286 books use 262 matching chapter, character or event images, 12 character portraits, 11 season covers, and a section symbol for one entry. Season covers open the broader season gallery. Reports and Lost Archives were checked against their album titles and grouping.

The Content timeline has 974 intervals. Of these, 856 have matched artwork, including 325 summon visuals, 190 event images and 341 shop currencies. Some runs show the currency or shard associated with the exchange. The other 118 intervals use text or interface symbols. All 936 shop, event and summon intervals have Archive destinations. The 38 Arena seasons have no equivalent Archive record.

The Archive schedule is broader. Out of 1,257 runs, 142 events, 411 summons and 365 shops have artwork or an associated item. Other entries keep their titles, dates and available details. Shared artwork can lead to a short list of matching runs or records. Phoenix Lance and Type-3 Fists link to their featured summons because the story index has no separate entries for them.

## Text-only records

The current local data has no corresponding sprite for these six records. Each retains its text, with a book symbol and an explicit availability label.

| Record | Artwork key |
| --- | --- |
| [Forbidden Scrapsteel Drill](subtabs.html#archive/record?ref=r1065) | `wp002014` |
| [Shiny Broadsword](subtabs.html#archive/record?ref=r1287) | `wp003508` |
| [Tormented Flogger](subtabs.html#archive/record?ref=r1374) | `wp004112` |
| [War's Chronicle V](subtabs.html#archive/record?ref=r1426) | `wp004110` |
| [Woeful Dragonscale](subtabs.html#archive/record?ref=r1434) | `wp001016` |
| [Debris: Fleetfoot Chunk](subtabs.html#archive/debris-entry?ref=r1857) | `thought103017` |

## Limits

The audit covers the files included in this private prototype. It does not claim a complete inventory of the installed game. The dashboard player, balances and progress are examples. Some navigation covers represent an entire collection. The dashboard, controls, animated rings, background light, charts and interface icons are custom UI work. No AI imagery was used. The original media belong to the respective rights holders.
