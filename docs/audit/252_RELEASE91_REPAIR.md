# Release91 repairs two observed regressions from90

2026-12-02: published and installed 2026.12.02.2 /000091. Native8e7c2bbb8 / full46847649889 is unchanged. Resource source0c06e1ce7 passed CI46888520179. Both defects were observed in the actual client log from the90 session.

CZoneCampfire has no bound __eq operator. Looking up the requested fire by comparing it against another nearby fire threw before the deferred hands action began. The adapter now uses rawequal on the binder's stored userdata. The Lua51 regression test uses userdata with a throwing equality operator, reproduces the former failure and verifies delayed contact and range revalidation.

arti_jamming committed its active-weapon cache before the asynchronous parts table arrived, then called pairs(nil). It now waits for an actual table, invalidates the stale cache and avoids persisting over an absent authoritative table. Tests cover a late reply, stale weapon data and missing saved parts. No parts are invented locally.

The local master-copy runtime-layout had been replaced with the exact server variant90. Its correct client variant was restored from signed reconstructed bytes. The external writer is unknown. A complete subsequent byte review found no other differences across200 client files,82 server files and the named server ZIP; therefore a blanket rollback was not justified by those bytes.

Delivery91 refreshed the client master-copy, standalone server, combined server addon and named server ZIP. Client/server roles were checked separately. ZIP/canonical whitelist, protected archive extraction, signatures, accumulated source-version reconstruction and static PE imports/exports passed. The signed pointer was published after its immutable payload, and the owned distribution process was restarted with the existing identity.

Real P2P checks passed from the previously completed90 installation and the interrupted84 installation. Repeat and actual master-copy updater completed with zero downloads. User-data sentinels remained intact. The launcher's GUI and gameplay were not run by the agent. Physics B09, the exact technician refusal and gameplay acceptance remain open.

Receipts: J:/LostZone_Work/_work/release_20261202_000091. Public manifest: dcf547384cf0a7e6d2a2a8996f6b212f558fb0ce728aa21c7021d4022a49c794. Named server ZIP SHA256: f770e62bfc8b0cfb9fe79ab2943393157def9ff480c80bec4bf4b032602aedeb.
