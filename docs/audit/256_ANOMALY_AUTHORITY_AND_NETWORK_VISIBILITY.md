# Network navigation and authoritative anomaly state

Owner report B13 repeats failed Network navigation and delayed/missing static/dynamic anomaly damage after release94. It also requests the Cordon bridge anomaly's original exit at the blocked tunnel toward Darkscape, explicitly not a map transition. Exact host/client build identity is unverified. Two original screenshots and requirement coverage are preserved in the Obsidian B13 intake. Work continued on5 December2026.

Application source54f0276d096a4743bd20c0727dde08416618bd4f changes seven application files. Subsequent b1f4163a1,841e940a0 and dff0253c9 change only fixtures; no additional application change or publication is implied.

## Confirmed code paths

`CUIDialogWnd` resets visibility to false after its `CUIWindow` constructor. The PDA shows the outer script dialog and Select shows the selected page, but neither showed the bare nested navigation dialog. The hub now explicitly shows navigation. The Lua fixture previously invented a visible default for a bare CUIScriptWnd; the corrected default and switch regression pass. Widget geometry alone did not detect this problem. The general CUIWindow Lua resize adapter now dispatches virtual width/height methods rather than explicitly bypassing derived implementations; this is separate from the existing typed button resize adapter.

`CCustomZone::UpdateCL` advanced fast-zone workloads while contact membership and activation callback decisions still came only from scheduled updates. `UpdateContacts` retains the original touch query, ignore policies, callbacks and awaking decision; the authority calls it before its fast workload with zero lifetime delta. Scheduled updates retain the original lifetime delta. Disabled zones, client/SP fast behaviour and original configured arming/blowout/accumulate times remain gated as before. This removes a specific scheduler-old contact path; it does not prove zero end-to-end network latency.

`CMosquitoBald::UpdateSecondaryHit` returned from the complete loop upon a non-physics/ignored object or an out-of-range power result. Those cases now continue to the next contact; null/destroyed objects and old contacts after script movement are excluded. A native regression executes the actual method with unsuitable, ignored and stale entries before a player, then tests frame/precache/destruction gates and the unchanged secondary power calculation.

`CActorCondition::UpdateCondition` refused a non-local body other than the current view entity. An authenticated server copy of a remote player is now allowed through that gate, with `ServerVictimScope` restoring the prior script actor after the call. Restore, god and dead guards remain. A fixture executes the actual admission prefix with condition integration as a boundary double: two separate players, observer client, SP/local, restoring, unknown and dead bodies. This verifies the code path, not a unique diagnosis of every reported damage failure. Native power, immunity and armour balance still require comparison and gameplay acceptance.

The proposed bind_anomaly_field actor-veto explanation was rejected: actual `_g.IsStalker` includes script_actor and actor. No bypass of that original filter was added.

## Evidence and remaining work

Actual Lua PDA regression and static zone synchronization checks passed locally. Native execution occurred only in GitHub Actions. Foundation47501815425 passed all four jobs on b1f4163a1. Expanded Foundation47502200272 tests the added secondary loop regression on841e940a0; its cpu-windows, entry-windows and clock-linux jobs passed at the latest checkpoint, clock-windows remained running. Full47502290925 on dff0253c9 passed checks and shaders and was compiling engine artifacts. A final full build/artifact/package/install/P2P result is not yet recorded.

Foundation47501534482 failed because the new fixture omitted the SZoneObjectInfo alias. Full47501818514 failed because the existing restore fixture did not declare the newly encountered victim scope/object accessor. These boundary declarations were corrected; neither failed run is acceptance evidence. Local native guards were not bypassed.

Private source diagnostics are in the parent workspace `_backups/owner_20261204_B13`. Protected deployed scripts were read with the existing private archive key, without printing it. A base all.spawn was read without starting the game. Its zone_teleport entry is on Zaton, and the identified esc_space_restrictor_to_* entries are transitions. These are not the requested bridge trigger. Original GAMMA addon script inspection is ongoing; the destination has not been invented or substituted. Existing SP sr_teleport uses shared db.actor and local set_actor_position; blindly enabling it for multiplayer would not establish per-player activation or owner prediction acknowledgement.

Remaining: identify the bridge trigger and original tunnel exit; complete static/dynamic zone off/on, movement, respawn and post-emission coverage; verify actual damage strength per original type/protection; finish exact CI, reviewed artifacts and delivery. Public and installed release94 remain unchanged. No game acceptance or personal checkbox was set. Vault validation passed with145 canonical tasks,31 original images, no duplicate IDs/broken links/orphans, and all472 prior personal checkbox lines retained plus the new open teleport item.
