# Asynchronous bolt throws and separated drop piles

Release93 /`2026.12.03.1` was installed and published on3 December2026. It targets two existing owner reports: bolts sometimes do not appear after a throw, and a large inventory drop visibly forms a rectangular grid. This document distinguishes implemented code from in-game acceptance.

## Bolt dispatch and authoritative completion

`CBolt::Throw` returned immediately when its hidden missile child was absent, before `CMissile::Throw` could send the owner's request. Child creation and delivery are asynchronous. `CGrenade` already bypassed that legacy child guard for a network Actor; `CBolt` did not.

The network Actor path now dispatches to `CMissile` before inspecting the local child. The server uses its existing pending-request/child-arrival path, validates the request as before, and performs the release. Bolt-specific completion hooks set the actual thrown child's initiator, finite lifetime and stock limited-bolt pickup rule. The limited-stock inventory bolt is consumed once after actual release, under its owner's script context. Unlimited mode retains the inventory item; the next request creates its own child. Single-player and NPC dispatch retain the original branch. The previously uninitialized `m_thrown` flag now starts false.

`check-native-bolt-throw.py` compiles the actual production dispatch/arm/completion methods with engine and Lua boundaries mocked. It exercises missing and late children, finite TTL, initiator, limited/unlimited stock, two actors' script contexts, repeated completion, invalid owner/child, missing hook and the legacy branch. These are native boundary tests, not a rendered throw observed in game.

## Drop placement

The old reservation routine deliberately scanned16 rows and13 columns at fixed0.24m spacing. It placed all reservations at the same height and clipped the item's radius to0.7m. This explains the grid in source; it is not an inference from a screenshot.

Reservations now choose among96 irregularly rotated candidates in a compact area in front of the actor. A candidate is lifted above overlapping previously reserved bounds, and a low nearby candidate is preferred. This permits piles instead of a single-height carpet while keeping same-frame reservations separate before the spatial index updates. Existing caller checks against static geometry and nearby world items, plus final native shell correction, remain active. Inventory removal and the accepted ownership-rejection path are unchanged; original item IDs are not recreated.

The envelope uses the actual visual radius plus the distance from its center to the object's origin. This matters because a rifle's origin and visual center need not coincide. The same envelope is used for nearby existing items, and the old0.7m clip is removed. Invalid/missing bounds return a failed reservation and use the existing native correction fallback. Reservations remain bounded to512 items and2.5m of lift, and reset after a quiet half-second.

`check-native-item-drop.py` exercises the actual layout and envelope helper:128 small items, six large-radius items,80 items under a caller-supplied ceiling predicate, already occupied/blocked positions, orientation, offset centers, invalid bounds, per-inventory isolation and clock rollover. It checks three-dimensional separation of reserved envelopes. It does not model every level mesh, the complete ODE solver or every visual collision shape.

## Validation and initial failed checks

Native source is `658f556a923736fb00f046e776a71be4913685eb`. The code under `src` is identical to commit146baa0a7; later changes correct fixture extraction and compiler-warning names.

[Foundation47147476339](https://github.com/Gostn1ght/hueta/actions/runs/47147476339) passed all four jobs, including the new actual-method tests on Linux and Windows. [Full47147484757](https://github.com/Gostn1ght/hueta/actions/runs/47147484757) passed the complete DX11 and DX8 builds, resource checks and shader checks. Runtime/archive hashes, source identity, client/server executable equality, PDB GUID/age and the archive key were checked against the accepted artifacts.

Earlier runs failed because the new envelope helper fell inside the inventory-hands fixture's old source slice, an expanded test used misleading indentation under GCC, and Windows rejected names in the mocked class/global environment that hid one another. The hand-removal fixture now extracts its actual two methods, loops are explicitly scoped, and mock names are distinct. Failed runs are not counted as successful validation. Native tests/builds ran only on GitHub Actions.

## Remaining work

This changes dispatch for a late bolt child, not every cause of a missing render or projectile jitter. Grenade smoothing, dropped items penetrating floors, transparent barrels, equipment-dependent corpse mass and general contact jitter remain open unless separately verified.

Inspection showed that the legacy client inventory follower already disables collision/dynamics before its first physics snapshot. An additional early character-collision filter was therefore not added based on the unconfirmed hypothesis. The engine's traced-geometry movement path also should not be assumed to provide static-floor CCD without examining its actual implementation.

Game acceptance requires mixed100+ item drops indoors and on slopes, retrieval of all original IDs, a burst of bolts with delayed child creation, limited and unlimited stock, and owner/observer visibility. No gameplay or GPU process was launched by the agent.

## Delivery status

The named server ZIP, client master-copy, standalone server and combined addon were updated. The client and server runtime roles were checked separately. Static PE imports/delay imports and packaged exports passed; no game binary was loaded for this inspection. The server ZIP contains92 files and has SHA256 `59c84293be7b03d1c738759446a41f692ab6c3ad089b79b37ddba5a5d4c37760`.

Signed manifest SHA256 is `80aec411935907a84b5de42e4a460bd90b2433d45dba970c3e80e5efc9fc6142`. All changes from80–85,87,88,90,91 and92 were reconstructed and checked. Immutable payloads were published before the signed pointer. The owned distribution service was restarted with its existing identity. Existing92 graphics and protected resources are retained.

The complete real P2P92→93 update passed without preseeded93 files:16.84MiB crossed the network in164.3seconds. Repeat, a separate complete signed file-mirror install, appdata sentinels and the actual master-copy updater also passed. The fixture folder named85 is a historical path; its installed starting version was92. The launcher GUI and gameplay were not launched.469 existing personal checkbox lines in Obsidian were preserved; gameplay tasks remain open for the owner's test.

Reviewed packaging work is `J:/LostZone_Work/_work/release_20261203_000093_reviewed`; native artifact evidence is in `validation_20261203_bundle93`. The first private packaging attempt without the `_reviewed` suffix stopped because its base directory name incorrectly referred to a nonexistent93 folder. It changed no installed files or public pointer. A fresh private directory and mandatory source-directory, role and base-release checks corrected that failure. The failed private folder is retained as history and must not be used as the release source.

Portable receipts are in `LostZone_Obsidian/Evidence/Релизы/000093`. Cleanup of old J ZIPs remains blocked by the earlier automatic execution review; this batch deleted no files or game data.
