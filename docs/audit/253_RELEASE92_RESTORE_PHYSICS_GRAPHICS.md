# Release92: restore, session cleanup, props, companions and GAMMA assets

Release `2026.12.02.3 /000092` was published on2 December and its resumed delivery checks completed on3 December2026. Resource source is `f1d9a2debae07028b64065e4c3fcf9439f9e3bcf`; native source is `954f75c21221a2ab1316c9503fe8ea86e428307d`. Native source and resource source are intentionally separate: their intervening changes are script-only. No game or server gameplay process was launched for validation.

## Accepted code and evidence

- [Full native CI46944670235](https://github.com/Gostn1ght/hueta/actions/runs/46944670235): DX11 and DX8 succeeded; archive decryption key, executable hashes and PDB GUID/age checked against the private CI artifacts.
- [Foundation46944662792](https://github.com/Gostn1ght/hueta/actions/runs/46944662792): all four jobs passed on the same native source.
- [Resources46951169132](https://github.com/Gostn1ght/hueta/actions/runs/46951169132): passed on `f1d9a2deb`.

The private CI tag had two draft releases. The older empty draft was not evidence of missing build output. Actual native assets were obtained from immutable release ID466761488 and checked against native954/run46944670235. No substitute local native build was made.

## Restore and disconnected sessions

The survival claim now calls the native slot API with its required third boolean. Equipment placement exceptions cannot abort ownership restoration of already transferred original items. Placement retries are bounded, after which retained items stay in the rucksack. An empty reservation does not look up a previous corpse. The native binding also supplies a compatible two-argument overload for existing GAMMA scripts.

Strict native-like Lua tests cover the actual slot signature, asynchronous placement, throwing placement, empty reservations and conservation of original item IDs. These boundary tests do not establish that every observed restore timeout has the same cause. In the observed log26 transfers to the new body succeeded before a timeout with `expected_items=0`; that complete in-game failure remains subject to acceptance.

Disconnected clients are immediately excluded from active login/player queries. Lease release runs later on the main thread, after pending actor work, and waits while actor restoration or final save/rollback remains. Replacement live sessions and destination ownership are protected. Native tests cover ownerless disconnect, dirty save/rollback, repeated callbacks, replacement connection, handoff and host exclusion. No accounts, snapshots or inventories were reset.

## Campfire prompt and physical props

The network campfire prompt uses the actual nearby fire, distance and current state instead of the unrelated single-player tutorial-active flag. Lua tests cover100 updates with the SP flag inactive, fire-state changes, leaving range and unchanged bolt/SP behavior.

Props send an initial snapshot without the previous30-second delay. Sleeping props also send a baseline, and a new ready client/actor view invalidates the appropriate sent-state cache. Player pushes measure contact against the element's world AABB surface rather than its center, respecting fixed elements and existing mass/velocity limits. Native whole-loop tests exercise large boxes, sleeping baselines, new views and existing corpse/projectile paths. No new wall raycast or equipment-dependent corpse mass is claimed.

Fragments are marked persistently when created, including PhysicObject and PhysicsSkeletonObject paths. Pure client fragments exclude character collision, and fragment contact damage is suppressed on authority/client; intact props retain collision. Tests cover persistent/idempotent tagging, the two class paths and intact-object behavior. These changes do not establish fixes for all dropped-item floor penetration, mass-drop grid placement or general rigid-body jitter.

## Companions

Recruitment transfers the existing online NPC between squads instead of cloning and releasing it. The original ID, inventory and icon are retained, with a name-checked portrait cache and CSE fallback. Failed group transfers roll back; offline NPCs are refused. Tests cover original identity/inventory, split, portrait reuse, name mismatch, rollback and ownership scope. In-game commands, backpack access and two-player admission remain acceptance scenarios.

## Graphics restoration and limits

The GAMMA preset loader now reads `netcoop/graphics_gamma.ltx` through the protected `$game_config$` filesystem. The old literal `client/configs` path did not exist in the portable layout. Preset marker2 permits migration from marker1; missing configuration does not falsely mark success. Display resolution, window mode, vsync and texture LOD are not changed by the preset. The native fixture checks migration, repeat, missing config, write failure, dedicated mode and protected display settings.

The package restores160 visual files:63 mutant OGF meshes mirrored into the server and97 DDS textures from missing nested/loose GAMMA layers. Archive CRC/hash checks, DDS headers, OGF chunk bounds and all63 ordered skeleton names/parents were verified. Four BC7 DDS maps were converted to uncompressed RGBA8 with decoded pixels of every mip level checked for equality. The public graphics manifest includes hashes and credits without private source paths.

This is a partial restoration of the owner's larger addon request. Existing375 shader paths were present;374 matched the prepared source, while one retained an existing type fix. Competing shader packs were not blindly stacked. Headgear/Outfits/SWM body, alternative ReShade packs and external4K packs without found compatible sources remain open. Two named local addon folders contained no actual texture payload; folder presence was not treated as restoration.

The official reference list was pinned to [GAMMA ab0f743af42a3b3b0b0ee853b3676f5189f7f0d0](https://github.com/Grokitach/Stalker_GAMMA/blob/ab0f743af42a3b3b0b0ee853b3676f5189f7f0d0/G.A.M.M.A/modpack_data/modlist.txt). The selected local payload and protected runtime were examined separately; the reference list alone is not proof of installed functionality.

## Delivery checks

Signed manifest SHA256:
`9d19ac85efcd9752f9830856a1ad067a1a39a2c6a3fd97234c33bfa9d27a55e9`.

The named server ZIP, standalone server, combined server addon and client master-copy were installed before switching the public signed pointer. The server ZIP contains91 files, hash `32cb3f137edc599803a7c210bb1ea8df411deaba7aa1f5485a982d0e51773cc6`. Client/server roles are checked separately; addon copying excludes the client's runtime-layout. Payloads were published before `latest.json`, and the owned distribution service was restarted with its existing identity.

Signature/chunk reconstruction checks cover all differences from80,81,82,83,84,85,87,88,90 and91. Pack ranges, protected archive extraction, package PE imports/delay imports and actual exported symbols passed. These are static/package checks, not a game launch.

The first full P2P probe on2 December was interrupted at10.6% and is not recorded as PASS. On3 December a complete install from the signed local file mirror passed, followed by a repeat and preserved appdata sentinel. A separate real P2P resume passed with only the492439926-byte graphics archive preseeded from the authenticated local payload; approximately17.39MiB remained for network transfer. The repeated P2P install passed. This does not claim that all487MiB traversed the public relay. The relay was observed throttling near120KiB/s in this environment.

Private receipts and helpers are retained under `J:/LostZone_Work/_work/release_20261202_000092`; portable receipts and preserved owner screenshots are in the Obsidian vault. Existing468 personal checkbox lines were preserved exactly. Native sources and packaged resources are frozen to the commits above; this audit does not change those payloads.

## Cleanup and remaining acceptance

Automatic execution review rejected deletion of six obsolete public ZIPs from candidate81–83 with `blocked by policy`, without a more detailed reason. No deletion was retried or completed and no space saving is claimed. Current92, rollback91/88, source helpers, publish packs reused by current manifests, keys and game data remain intact. Junctions to original GAMMA assets were excluded from the cleanup inventory.

Owner acceptance still includes three death/reconnect cycles, kick/quit and Master restart, original UID conservation, remote movement visibility, A/B companion ownership and icons, campfire prompts, large/sleeping boxes, fragments, both renderers and graphical memory use. Remaining gameplay and addon tasks stay open. CI, delivery and the vault integrity check are not game PASS.
