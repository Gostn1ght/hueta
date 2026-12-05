# Furniture authority and bounded packet ingress — 5 December 2026

Continues B14 furniture and the additional B15 report of an idle disconnect followed by restricted actions on reconnect. Public/installed release95 remains unchanged. No local game, server or native fixture was executed; no account, checkpoint or live process was reset.

## Connection report: evidence and limits

The available client log ends its session after15 seconds without an application packet; the corresponding server records peer application closure and completed character restores. These logs are not sufficient to identify every new owner attempt or a unique root cause. Existing AOI code retains a keepalive; idle snapshot suppression alone was not established. The15-second watchdog and restore/lease protection were preserved.

`7831e2110` bounds the actual `xrServer::netcoop_process_packets` drain. Previously an entire accumulated batch of script/store-backed commands could execute before snapshots, ACKs and simulation. The drain now yields after a complete packet when4ms or1024 processed commands are reached. Deferred records precede new receive-thread arrivals under the existing lock. Reliable actions retain FIFO order, while obsolete unreliable position updates remain coalesced. A single blocking command cannot be preempted by this change. This is a concrete starvation prevention, not a claim that all B15 disconnects are fixed.

The native fixture compiles the actual drain with clock/transport boundaries doubled: expensive burst, concurrent arrival ordering,1025 cheap actions, position coalescing and unsigned clock wrap. Pending-character firing/dialogue guards from earlier work remain separate from the ready-actor B15 symptom.

`9cca9210f` clears furniture replica IDs/state and old light/workshop dialogs when the local actor is replaced. Known furniture without fresh server state no longer reads stale local HF data.

## Placed doors

`8d0f3278c` admits `obj_phys_destroyable` alongside `obj_physic` in the client's door classifier and initialized stock `ph_door` checkpoint classifier. Actual placed-door configs inherit `P_DSTRBL`, which the previous client filter rejected. The server command also enforces authenticated furniture access. Stock registered logic, lock behavior, reach and cooldown remain in effect.

These doors use the generic physics-logic binder rather than an HF wrapper. A narrowly config-bound wrapper permits packing the original placed-door types, with world-object restrictions and create-before-release semantics. Physics STATE parsing covers corresponding CSE_ALifeObjectPhysic classes, including destroyable variants; lamp/invbox packets remain excluded. Lua tests cover class admission, unrelated objects, actor scope, distance, ownership, cooldown and failed packing. Physical movement and reload of existing placements still need game acceptance.

## Music furniture

`8d0f3278c` adds server-owned radio power/channel/volume/track state in `hf_obj_manager` and client audio/UI replicas. Shared furniture access, life, range and world-parent validation run before media dispatch. Repeating desired power does not restart playback. Original radio/piano UI remains, including server-routed pickup. A radiola's actual `placeable_radio.init` takes precedence over its decorative `prop` label. Client wrappers issue requests rather than mutate shared radio state.

The radio catalog contains all7 deployed channels and258 existing tracks. Stable section names, matched to the original UI's frequencies, avoid dependence on Lua table iteration order. The server advances tracks using Vorbis rate/Ogg duration metadata read from authenticated deployed archive blocks. No audio/key was copied into source. Private catalog provenance SHA256: `22d9b765d7751e5b7a7f0a58bb4c48bb1a9df6361ee2a6fe86c4f2688d01d969`. Original intermissions and emission/noise behavior remain open. Late join starts the selected track from its beginning: current Lua sound API has no seek. Exact playback phase synchronization is not claimed.

Piano UI/autoplay, instrument, transpose and volume feed the original closure's selected sound into a server request. Authority permits only original instrument-INI paths and at most64 notes per actor per second, then broadcasts positional sound. Current instrument requests fit the63-character native action limit. The client voice pool is bounded at64. `cc28c3226` explicitly stops voices for removed instruments; actor replacement also clears audio and old dialogs/autoplay. Radio stops on object removal, stale state or distance, without restarting on repeated state/volume messages. Actual sound/UI acceptance remains outstanding.

## Verification and candidate

Local Lua checks passed for furniture, displays, media, world rules, items, player-state and scope. Media filesystem, sound, UI and the original UI closure are test boundaries, not a real audio/render test.

[Foundation47536522509](https://github.com/Gostn1ght/hueta/actions/runs/47536522509) passed all four jobs on `9cca9210f2ce2be8109b9e4d0114a215c107db2e`. [Full47536526057](https://github.com/Gostn1ght/hueta/actions/runs/47536526057) passed checks/shaders/engine, including DX11/DX8. Downloaded runtime/symbol/DX8 CRC, hashes, source/run, file manifest, client/server DX11 equality, EXE/PDB identities and archive-key identity passed private review. DX11 SHA256 `c61e027fd880bfe981520294890087301eef2fb1185a9c7ddcc8ba39c94775d9`; DX8 `ae789349c082e83f2ef604a3c1b1771974ea1864dfe1806bc75e20e82e7d31fc`.

[Resources47558971006](https://github.com/Gostn1ght/hueta/actions/runs/47558971006) passed checks on final resource source `cc28c3226bb622c5a1edb4eed35adde0f31fd174`; native/shader jobs were intentionally skipped. Native `src` is unchanged since accepted9cca. Earlier resources-only47558732482 passed on8d0f; it does not replace the final source proof.

Separate [Master47510768253](https://github.com/Gostn1ght/hueta/actions/runs/47510768253) production GUI provenance is `080235b8d72d47e5aa5fdabe1ca93813c91908d7`, SHA256 `ffa83a038b058fd7fa39014cd6b704fef2e2396d25b3854ad3786f0f7f29e1dd`, with fixture code excluded and matching production PDB. Master sources are unchanged through final resource source. The fixture EXE is not a production substitute.

A private delta candidate is prepared on C under parent `_backups/candidate_20261205_B15_96`, with accepted native artifacts in sibling `native_20261205_B15`. Three protected patch archives,10 exact source entries, authentication/CRC/extraction comparison and the signed current95 baseline passed review. `reviewed-delta.json` explicitly says delta-only, installed=false, published=false, game_verified=false. It is not a complete standalone server ZIP or signed public release. Previous95 packs must be retained. No launcher, master-copy, standalone ZIP or distribution was changed.

## Open work and memory

The B15 kick/reconnect P0, death missing-original recovery, exact radio late-join phase/intermissions, TV/cassettes, other musical props and arbitrary same-UID RP placement remain open. Deployed decor TV definitions are commented out; a new movie set or rare-drop probability was not invented. Full map/menu addon adaptation is separate and remains open.

Obsidian records owners, limits and the next step in `Inbox/Сессии/2026-12-05_Очередь_пакетов_двери_и_музыка.md`. Ten active furniture/ceiling-light tasks moved open→in_progress, without game completion or readiness increases. E00 remains39, E04 remains30, overall36. All existing personal checkbox lines were preserved. Vault validation:362 notes,156 tasks,39 screenshots, no broken links, orphan notes or duplicate IDs. Next implementation is same-instance RP placement with original UID/state/contents preserved, followed by coordinated build-pair furniture/reconnect game acceptance.
