# PDA, companion inventory, campfires and short anomaly blowouts

Date: 2026-12-02. Current delivery is91; see252_RELEASE91_REPAIR.md. This report retains the earlier implementation checkpoint. Player report B09 is preserved in the Obsidian intake; eight additional physics tasks remain open. No local game/native/GPU execution was performed.

## Changes and causes

- PDA: the scrolling tab strip measured five static buttons while Network was a sixth dynamic button. Six static 91 px buttons now occupy 546 px inside 550 px. Network has a persistent two-row section selector; its old popup is removed. The duplicate caption is hidden on network clients. Photos, gallery, voice, taskboard and contacts retain their implementations.
- Companion inventory: both dialogue actions are routed to the owning player. A native inventory-use request on the controlling client closes TalkMenu before StartCarBody and avoids re-running the NPC use callback. Server ownership and transfer authorization remain authoritative. Portraits use a validated owner-only roster channel.
- Campfire hands: the legacy hide-weapon event reached only the server client. Local controlled inventory now applies balanced hide/restore locally. The fire request runs at the gesture contact point after the active item and detector are hidden, and revalidates the fire, range and original matches. Cold spawn, repeated false state and distant particles/light now reconcile the underlying zone state.
- Anomaly responsiveness: authority uses the nearest living network player for fast-mode distance; visual grass still uses the local viewer.
- Short blowout damage: the 100 ms Electra configuration can be traversed by one dedicated frame. CCustomZone::BlowoutState reset both interval endpoints before derived classes processed the terminal interval. Authority now processes a pending hit before the reset, including an event at the final endpoint. Existing AffectObjects contact, precache and once-per-frame guards remain. Power values and vanilla arming times are unchanged.

## Verification

Application source: 8e7c2bbb81461b234d77845f078530edd1b81140. The earlier failed owner-interface build was corrected to CInventoryOwner::cast_game_object(); it was never deployed. New timing fixture compiles the actual base, Electra, radiation and hairs state methods against boundary doubles. It exercises 25/100/250 ms ticks, start/middle/end events, once-per-frame suppression, one-shot zones, destroyed contacts, precache, client and SP behavior. This is not a full ODE session or gameplay acceptance.

Native full run: 46847649889 (pending at this checkpoint). Corrected Foundation: 46848305494, all four jobs passed. Resource run: 46843728657 / cd0bda1d42f6ffe88314f93ec4ea8d96664883ca, passed; overlay bytes are unchanged through the native source. Foundation workflow fixes after the native source change only CI shell guards; application code is identical.

The first timing fixture lacked a renderer boundary method and failed compilation; the method was supplied. A subsequent Linux command block contained cmd-only guards; those were removed from that block while preserving the following Windows job. Failed/cancelled runs are not acceptance evidence.

## Delivery and remaining work

Release 2026.12.02.1 /000090 waits for the full native pair, corrected Foundation, authenticated archive/PDB/key checks, static PE dependency review and signed cumulative payload checks. At this checkpoint, installed/signed public version is still 2026.11.30.1 /000088. Candidate89 was not installed or published; its cooking late-receipt fix is included in90.

Open: actual player Electra damage and strength, the missing exact technician message, projectile appearance, floor penetration, drop layout, unstable heaps, barrel collision, box pushes, fragment launch damage and equipment-dependent corpse mass. NetcoopDropLayout currently contains a literal 16x13 grid, which explains the observed layout. Fixed client replicas do not establish the true server body mass. Do not mark the physics reports closed from these changes.
