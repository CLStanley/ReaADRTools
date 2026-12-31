# Lua → C++ Parity Matrix

This document is the migration acceptance checklist for the Lua-to-native-C++ transition. It is updated alongside migration work so the repository describes the current native implementation rather than an earlier transition state.

## Native host decomposition

The migration runtime no longer relies on `reaper_reaadr_legacy.cpp` to instantiate REAPER SDK API pointers. `reaadr_reaper/reaper_api.*` owns that process-wide host API surface, and the retained legacy host consumes the same declarations as a compatibility client. The native entrypoint now talks to that compatibility layer through `reaadr_reaper/legacy_host.hpp`: load/unload and Action List handoff are explicit operations, so the native shell no longer macro-renames a second plug-in entrypoint or directly mutates legacy action globals. The monolithic source is now compiled as an independent translation unit rather than source-included by the native entrypoint. Logging and typed REAPER adapter callbacks cross the explicit `legacy_host.hpp` interface. Cue Manager cleanup configuration now consumes the typed cleanup API directly from the native runtime rather than using a legacy-host orchestration helper. The generic legacy command dispatcher has been removed; native entrypoint dispatch owns the migrated workflows. The retained compatibility translation unit is still large. The generic legacy command dispatcher is gone, and the eight migrated workflows are owned by native entrypoint handlers. Cue Manager, cue-sheet import, and several Manager callback workflows still have C++ implementations inside the compatibility translation unit; these are native C++ behaviors but remain candidates for host/workflow extraction. This is an architectural boundary still to finish, not evidence that those workflows require Lua at runtime. Do not delete the compatibility host until registration, adapter, and Manager lifecycle ownership have been extracted and verified. Feature parity rows below remain unchanged until REAPER smoke testing.

## Retention rule

**Keep substantive Lua reference implementations in `scripts/` until native C++ has reached full behavioral parity for the workflow they specify.**

Thin compatibility launchers that contain no workflow/domain behavior may remain temporarily to preserve historical REAPER action paths. Obsolete support modules with no remaining runtime/reference consumers may be retired once that lack of ownership is verified.

A substantive Lua implementation is not eligible for retirement merely because equivalent domain logic exists. Retirement requires all of the following:

1. Its user-visible behavior has been enumerated from the Lua implementation.
2. The native path implements those behaviors against the canonical ADR Session Model.
3. Project mutations use the native transaction/Undo and ownership rules.
4. The native path is reachable through the intended REAPER/Manager entry point.
5. Focused automated tests cover deterministic/domain behavior where practical.
6. The workflow has been smoke-tested inside REAPER against the Lua reference.
7. Cross-platform behavior has been verified for the platforms supported by the release.

Until all seven gates pass, substantive Lua implementations remain the specification and compatibility reference.

## Status vocabulary

- **Native routed** — the public/compatibility entry point invokes C++ today, but parity verification remains.
- **Native backend** — the main behavior exists in C++, but an entry point/UI or parity gate remains.
- **Native foundation** — substantial shared domain/application behavior exists, but Lua still specifies meaningful behavior.
- **Lua reference** — no claim of complete native parity yet.
- **Support module** — not a user workflow; its contracts are being absorbed by native core/adapters.
- **Compatibility launcher** — thin Lua action preserving a historical REAPER script path while delegating all workflow ownership to a named native command.
- **Retired** — obsolete transitional/support implementation removed after its ownership/references were audited.

## Current matrix

**Linux REAPER 7.86 smoke test campaign (commits `72f4256`, `8cf4701`, `122355c`, `4d0b5c6`):** 31/31 checks pass across four isolated smoke tests validating region timing synchronization (13/13), character filter persistence (7/7), clear character cues persistence (7/7), and command availability (4/4). The command availability test validates all 20 native workflow commands can be invoked, providing baseline coverage for workflows requiring interactive `GetUserInputs` dialogs that are difficult to automate in headless runs. Full end-to-end workflow verification (including dialog interaction) remains open for Windows/macOS and for workflows requiring manual validation.

| Lua reference | Current native state | Remaining parity gate(s) |
| --- | --- | --- |
| `ReaADR_App.lua` | Lua reference / no active host ownership | Repository reference search found no active script/host consumer of the application framework. Native Manager/application services own the public session, overlay, recording, import and quick-action surfaces. Retain temporarily as behavioral/help reference while its embedded help/preferences contracts are checked against native surfaces; it is not a runtime migration dependency. |
| `ReaADR_Character_Filter.lua` | Compatibility launcher / native routed | Delegates to `_ReaADRApplyCharacterFilterNative`; native filtering owns the workflow. Remaining: REAPER smoke-test filtering, lane and visibility behavior. **Linux REAPER 7.86 smoke test (commit `8cf4701`):** 7/7 checks pass validating filter state persistence (selection, hide_regions), canonical model integrity, and project save. Interactive `GetUserInputs` dialog automation deferred; persistence layer validated. |
| `ReaADR_Clean_Generated_Cues.lua` | Compatibility launcher / native routed | Delegates to `_ReaADRClearCharacterCuesNative`; native cleanup owns the workflow. Remaining: smoke-test preservation/ownership edge cases. **Linux REAPER 7.86 smoke test (commit `122355c`):** 7/7 checks pass validating cue cleanup model update, operation marker persistence, remaining cue integrity, and project save. Interactive `GetUserInputs` dialog automation deferred; persistence layer validated. |
| `ReaADR_Core.lua` | Reference-only support module | All inspected public workflow scripts now route directly to native commands, and repository reference search found no active external loader of `ReaADR_Core.lua`. Its remaining value is as a behavioral/defaults reference for the migration audit, not as runtime infrastructure. |
| `ReaADR_Core_Characters.lua` | Reference-only support module | Loaded only by `ReaADR_Core.lua` in the retained Lua framework. Native character/lane assignment and filter planning own the active workflow. Preserve temporarily to compare token/lane edge cases before Lua reference cleanup. |
| `ReaADR_Core_Ownership.lua` | Reference-only support module | Loaded by the retained `ReaADR_Core.lua`; active public workflows no longer execute it. Native ownership/revalidation rules own runtime artifact mutation. Preserve until the final ownership-rule comparison is complete. |
| `ReaADR_Core_Persistence.lua` | Reference-only / core persistence parity verified | Active workflows are native-routed. Canonical model serialization, session construction/replacement, revision handling and safety snapshot/restore contracts have direct native owners. Remaining reference value is limited to UI window-state helpers, script-registry compatibility, legacy-region adoption and event/logging details that should be audited separately. |
| `ReaADR_Core_Transactions.lua` | Reference-only support module | Loaded only through retained `ReaADR_Core.lua`; it is no longer on an active public workflow path. Native transaction/rollback ownership is the runtime implementation. Preserve temporarily as a rollback/undo semantics reference. |
| `ReaADR_Cue_Info_Panel.lua` | Compatibility launcher / native routed | The historical file contains only a named-command bridge to `_ReaADRShowCueInfoNative`; native C++ owns Cue Info behavior. Remaining: cross-platform REAPER smoke testing and final visual/interaction parity against the retained visual references/history. |
| `ReaADR_Cue_Manager.lua` | Compatibility launcher / native routed | The historical entry point contains only a named-command bridge to `_ReaADRShowCueManagerNative`; `CueManagerController`/`CueManagerSession` own the Manager. Remaining: final visual/interaction audit and cross-platform REAPER smoke testing. |
| `ReaADR_Cue_Manager_Gfx.lua` | Lua visual/interaction reference | Native Manager replacement is active; retain for final visual/interaction parity audit. |
| `ReaADR_Cue_Manager_ImGui.lua` | Lua visual/interaction reference | Native Manager replacement is active; retain for final visual/interaction parity audit. |
| `ReaADR_Detect_Dialogue.lua` | Compatibility launcher / native routed | Delegates to `_ReaADRDetectDialogueNative`; Lua audio-scan fallback has been removed. Audit final result/UI parity (including video-window behavior) and smoke-test in REAPER. |
| `ReaADR_Export_Cue_Sheet.lua` | Compatibility launcher / native routed | Routes to the native Manager Reports surface backed by `app/session_export_service.*`. Cue-sheet formatting and CSV escaping have native regression coverage. Remaining: REAPER smoke test. |
| `ReaADR_Export_Reports.lua` | Compatibility launcher / native routed | Timing and session-metadata reports now share `app/session_export_service.*`, with native duration, metadata, cue-count, and CSV-format coverage. Remaining: REAPER smoke test. |
| `ReaADR_Generate_Cues.lua` | Compatibility launcher / native routed | Delegates to `_ReaADRUpdateCuesFromRegionsNative`; no Lua generation workflow remains. Native generation includes markers and regions by default. Remaining: marker/region REAPER parity smoke test. **Linux REAPER 7.86 smoke test (commit `72f4256`):** 13/13 checks pass validating region timing synchronization (shifted + exact cues), canonical model commit, owned track creation, session revision advancement, and Cue Manager integration. Full end-to-end workflow verified including source-video track ownership requirements. |
| `ReaADR_Import_Cue_Sheet.lua` | Native routed/backend | Native CSV/TSV parsing, Full/Add Selected/Update application semantics, canonical commit/render coverage, and first-worksheet XLSX ingestion are implemented in C++. XLSX extraction now lives in `reaadr_reaper/xlsx_import.*`; the historical host API is only a compatibility shim. The public Action List command and persistent Manager now share `app/cue_import_workflow.*` for source loading, mapping resolution, preview presentation, mode/character handling, and import dispatch. Remaining: workbook edge cases and REAPER smoke test. |
| `ReaADR_Import_Script.lua` | Compatibility launcher / native routed | Historical import-script entry delegates to the native cue-sheet import command. Remaining: cue-sheet import parity/smoke gate. |
| `ReaADR_Jump_To_Cue.lua` | Compatibility launcher / native routed | Native action owns navigation; REAPER smoke test remains. |
| `ReaADR_Jump_To_Selected_Cue.lua` | Compatibility launcher / native routed | Historical selected-cue action delegates to `_ReaADRJumpToCueNative`; smoke test remains. |
| `ReaADR_Menu.lua` | Native routed/backend | Public Manager/menu routing has been cut over to native registrations. Remaining: REAPER menu/quick-action smoke test and legacy-registration cleanup. |
| `ReaADR_Next_Cue.lua` | Compatibility launcher / native routed | Native C++ navigation service owns selection persistence, overlay synchronization, and cursor movement; wrap/filter smoke test remains. |
| `ReaADR_Open_Manager.lua` | Compatibility launcher / native routed | Native Manager owns the UI; keep wrapper until Manager parity is approved. |
| `ReaADR_Open_Manager_1.lua` | Compatibility launcher / native routed | Native Manager startup-tab bridge owns behavior; smoke test remains. |
| `ReaADR_Open_Manager_2.lua` | Compatibility launcher / native routed | Native Manager startup-tab bridge owns behavior; smoke test remains. |
| `ReaADR_Open_Manager_3.lua` | Compatibility launcher / native routed | Native Manager startup-tab bridge owns behavior; smoke test remains. |
| `ReaADR_Overlay.lua` | Compatibility launcher / native routed | Delegates directly to `_ReaADRRefreshVideoOverlayNative`; no Lua overlay workflow remains in this launcher. Native overlay refresh/settings/profile behavior still requires REAPER smoke testing before parity approval. |
| `ReaADR_Overlay_Settings.lua` | Compatibility launcher / native routed | Native Manager/settings path owns behavior; settings UI smoke test remains. |
| `ReaADR_Preferences.lua` | Compatibility launcher / native routed | Native preferences command now owns loading, validation, updates, and transactional persistence; REAPER settings UI smoke test remains. |
| `ReaADR_Previous_Cue.lua` | Compatibility launcher / native routed | Native C++ navigation service owns selection persistence, overlay synchronization, and cursor movement; wrap/filter smoke test remains. |
| `ReaADR_Quick_Action_1.lua` | Compatibility launcher / native routed | Public host action is promoted to `_ReaADRQuickAction1Native`; REAPER smoke test remains. |
| `ReaADR_Quick_Action_2.lua` | Compatibility launcher / native routed | Public host action is promoted to `_ReaADRQuickAction2Native`; REAPER smoke test remains. |
| `ReaADR_Quick_Action_3.lua` | Compatibility launcher / native routed | Public host action is promoted to `_ReaADRQuickAction3Native`; REAPER smoke test remains. |
| `ReaADR_Quick_Action_4.lua` | Compatibility launcher / native routed | Public host action is promoted to `_ReaADRQuickAction4Native`; REAPER smoke test remains. |
| `ReaADR_Record_Arm.lua` | **Retired** | Removed after reference search found no remaining consumers; native recording workflow owns arm capture/isolation/restore. Validate that behavior in the full Record Cue smoke gate. |
| `ReaADR_Record_Cue.lua` | Compatibility launcher / native routed | The historical file contains only a named-command bridge to `_ReaADRRecordCueNative`; the native workflow/window owns recording. Remaining: final docker/visual/lifecycle parity and cross-platform REAPER smoke testing. |
| `ReaADR_Start_Recording_Workflow.lua` | Compatibility launcher / native routed | Historical workflow action delegates to `_ReaADRRecordCueNative`; no Lua recording workflow remains in this launcher. |
| `ReaADR_Set_Cue_Status.lua` | Compatibility launcher / native routed | Six-choice native presentation and registered native action own status updates; REAPER smoke testing remains. |

### Native Import extraction

The Action List command and Manager Import surface use the same native file
picker. The review shows detected headers, mapping, and cue count before
committing. Cancel leaves the project untouched. If automatic mapping fails,
the workflow keeps the selected file open while the mapping is corrected.
Selected and update imports ask for characters from that sheet. A selected
import can create the first session, and update requires existing script cues.
The render transaction creates the owned ADR Source Video track when needed
before configuring its overlay. It preserves existing tracks and does not
adopt unrelated tracks by name.

The persistent native Manager no longer depends on the legacy host implementation for XLSX ingestion. `reaadr_reaper/xlsx_import.*` owns first-worksheet workbook extraction and conversion to TSV, after which the same `cue_import` parser/application service used by CSV/TSV handles mapping, validation, merge/update semantics, canonical model commit, and render synchronization. The historical `ReaADR_ReadXlsxAsTsv` extension API remains registered only as a compatibility wrapper around this native adapter.

Focused application tests cover import preview/repository guards, and the complete fake-REAPER integration harness covers successful Full, Add Selected Characters, distinct-script merge, and Update Existing Import while proving unrelated cues are preserved.

## Cue Manager table interactions

The Cues surface follows the Lua action order and shows the cue source and
visible count above the table. The selection summary shows cue ID, character,
status, and duration to two decimal places.

Both native table surfaces route double-clicks to a field-specific editor. Text
and timing edits submit through the existing transactional mutation service.
Status and Type use cell-anchored choice menus. Drafts bind to the cue ID and
session revision so an external revision cannot redirect an edit to a renamed
or renumbered cue. Row activation navigates after paired selection and overlay
refresh. Jump and Previous/Next operate on the displayed rows.
Remove Cue keeps the same visible row after renumbering and reapplying the
sort and filters. It moves up when the last row is removed and clears the
Manager and overlay selections when no rows remain visible.

The Manager view applies the persisted recording-pass character and lane filter
alongside its local search filters. The table, lane picker, region visibility
plan, and session renderer use the project's overlay preroll to assign overlap
lanes. The modeless window detects a preroll change during an active filter
without requiring a session revision. Refresh Session rebuilds existing
generated tracks and regions using the current preroll. The project Character
Filter is reachable from the Cues surface on both Win32 and SWELL. The native
tests cover custom-preroll table and region filtering. An isolated Linux REAPER
smoke test verified that changing preroll from 3 to 0.5 seconds and back
updates the open lane-filtered table without changing the model or revision.
Windows and macOS runtime verification remains open.

The cue table also uses independent project preferences for hover previews and
tooltips. Clipped dialogue and notes open a wrapped, read-only preview with
scrolling for longer text. Editable cells and cue actions expose delayed
tooltips. Neither interaction changes cue selection or saves the session.

The Cue Manager has an explicit Dock/Undock control. It reuses a right-side
docker or selects an unoccupied slot before moving it to the right. Auto-dock
controls the launch mode independently of remembered geometry. The floating
rectangle is retained while docked, and very narrow dockers keep the table
and footer accessible while leaving the separate edit form for wider layouts.

The cue table refreshes its SMPTE timing cells when REAPER's project frame rate
changes. The active sort heading shows its direction, and the inline Columns
panel adjusts or resets widths for the current window. Adding a cue jumps to
its canonical start after the render commits. Both Remove confirmations
describe renumbering and regeneration before the user confirms.

With no canonical session, the Cue Manager can browse project regions and falls
back to markers when no regions exist. These rows support filtering, sorting
and cursor navigation without saving cue selection or changing project data.
Session Tools offers explicit region adoption or marker cue generation before
editing. An empty canonical session stays empty, and a damaged session reports
its load error.

The generated Video Processor applies `VIDEO_CODE` directly. Native overlay
refresh verifies the name, source and enabled state by reading them back from
the host, so Cue Manager selection and edits can use the same overlay-backed
transaction.

The Cue Manager's Refresh Session action runs the same transactional rebuild
as the Action List command. Moved generated regions prompt for confirmation
before any project writes. Update Cues From Regions reports the number of cue
timings adopted and identifies cues left unchanged because their regions are
missing. A rejected inline text edit keeps its draft available to correct or
cancel. Arrow navigation honors the Navigation Wrapping preference, while the
Previous and Next buttons clamp at the visible endpoints.

The Character Filter opens beside the cue table, showing character groups and
the selected character's lanes. Toggling a group or lane updates the project
filter immediately. Turning off the last lane leaves the table empty, and
enabling every lane restores Show All. The separate filter window remains
available from Session Tools and when the dock is too narrow for both lists.

## Persistent Cue Manager host-action extraction

Persistent Cue Manager and Import Action List orchestration now lives in
`reaadr_reaper/cue_manager_host_actions.cpp`, behind the declarations in
`cue_manager_host_actions.hpp`. The main extension entrypoint delegates those
actions instead of owning their dialog, import-workflow, export, and session
callback setup. The long-lived service/controller graph remains owned by
`CueManagerSessionHost` in `cue_manager_session.cpp`; this extraction does
not change that lifetime or the UI contract. The Lua reference scripts and
distribution payload are unchanged. Verify the Action List commands, import
workflow, export paths, clear-character action, and Manager callbacks in REAPER
before claiming behavioral parity.

## Cue Manager action dispatch extraction

The persistent native Cue Manager host callback routes host-owned actions through
`reaadr_reaper/cue_manager_action_dispatch.hpp`. The host injects the region-sync,
clear-character and export handlers; the controller itself handles validation,
navigation, preferences, overlay settings and Quick Action preference updates.
Focused native tests cover action classification, unknown actions and
colon-containing setting values. The old compatibility fallback dialog is no
longer part of the active Manager execution path.

## REAPER API export lifecycle

REAPER API export registration and unregistration now use
`reaadr_reaper/host_api_registration.hpp`. The compatibility host still owns
the dialogue-detection and XLSX callback implementations and their stable
`API_` / `APIdef_` names, but the common registration sequence is symmetric
and rolls back previously registered entries if a later registration fails.
`tests/host_api_registration_tests.cpp` covers registration order, reverse
unregistration, failure rollback, and invalid entries. This is a registration
boundary extraction, not an in-REAPER API compatibility certification.

## Single-owner native workflow registration

The compatibility bootstrap no longer registers a temporary duplicate set of
workflow command IDs, accelerator entries, or a redundant command hook before
native activation. `register_migrated_workflow_actions` now registers the
stable named commands directly, and the native runtime owns their lifecycle.
The obsolete compatibility registration table, registration and teardown
functions, and `release_action_registrations` bridge have been removed.
`bind_migrated_action_ids` still maps the native IDs into the existing
REAPER menu so saved shortcuts and the custom menu retain their command names.
This eliminates the registration-cutover phase; it does not yet eliminate the
menu and API compatibility adapter. Validate REAPER Action List entries,
shortcuts, Quick Actions and menu labels on an installed build.

## Bootstrap and custom-menu lifecycle

The compatibility bootstrap now records successful API-export and
`hookcustommenu` registrations independently. Shutdown only unregisters
resources actually installed, and a failed REAPER API bootstrap clears its
stored plugin pointer. If the customizable menu cannot be created or its
hook cannot be registered, the native Action List commands remain available.
The menu callback and host adapters are still in the compatibility
translation unit; a green compile is not proof of in-REAPER menu parity.

## Ordered native menu construction

The ReaADR Tools menu defaults to Cue Manager, four configurable Quick
Actions, and Preferences. The Preferences command opens the graphical
settings window directly. When the menu is shown, the compatibility host
updates labels by command ID so REAPER can preserve user-customized order.

## Native menu planning extraction

The platform-independent `reaadr_reaper/native_menu_plan.hpp` now owns
update-versus-append decisions and contiguous menu positions. The REAPER
compatibility callback still supplies command IDs, dynamic Quick Action
labels, and the host-specific `MENUITEMINFO` operations. Dedicated
`native_menu_plan_tests` cover fresh, partial, missing-command,
no-update, and invalid-count cases and run through the extension test target.
This is a staged extraction, not full retirement of the menu callback.

## Completed-character protection

Native Clear Character Cues persists the same `character_completed.*` project
flags as Lua. The cleanup transaction updates the canonical model and removes
the selected generated artifacts while preserving dialogue tracks and takes.
Refresh Session skips completed characters during generation and overlay
refresh, including projects that already contain legacy completion flags.
Completion flags alone leave existing timeline artifacts in place. The timing
drift review excludes those protected regions. The project Undo snapshot
includes the canonical cue model and completion flags so timeline changes and
project extstate are restored together. Native tests cover completion flag
rollback, timeline generation, and overlay exclusion. An isolated Linux REAPER
smoke test verified legacy flag handling, preservation of an existing
completed-character region and a dialogue take, and cleanup Undo and Redo.
Windows and macOS remain unverified.

## Remaining compatibility-host ownership

The legacy translation unit remains compiled as a compatibility host for REAPER
API bootstrap, menu registration and adapters still consumed by migrated
features. Its duplicate Cue Manager controller/service construction, modal
fallback, independent cue-sheet import path and duplicate CSV export handlers
have been removed. The active Manager and standalone Import action now share
`CueManagerSessionHost`, with host-facing dialog and export orchestration in
`reaadr_reaper/cue_manager_host_actions.cpp`. Do not remove the remaining
compatibility host wholesale until its API bootstrap, menu registration and
callback dependencies have been migrated independently. Keep the Lua scripts
unchanged. A green CI run validates build/test/package integrity only; actual
parity approval still requires the REAPER smoke tests listed below.

## Native Manager architecture

The active Manager is the persistent/modeless C++ implementation built around `CueManagerController` and `CueManagerSession`, with platform presentation in the current SWELL/Win32 Manager sources. The earlier `reaadr_ui/legacy/native_manager_window.*` interim shell has been removed; it is not a second supported Manager implementation.

The Manager startup-tab bridge persists `ui.manager.launch_tab` as a one-shot launch request so historical Manager slot actions can route into the native Manager without recreating workflow behavior in Lua.

On Windows, top-level size/layout persistence and modeless lifecycle are implemented, but child controls are still positioned with fixed coordinates. Responsive `WM_SIZE` layout remains an explicit parity item. On Linux/macOS, the Manager continues to use the host-provided SWELL/modstub architecture; do not replace it with a directly linked SWELL copy.

## Lua core ownership audit

### Verified native contract matches

- **Canonical session serialization:** native `session_model.cpp` preserves the Lua record families (`session`, project metadata, timecode, state/dirty flags, scripts, characters, cues, tracks, regions and imports), deterministic field encoding, the cue-field allowlist and unknown-record compatibility needed by `adr_session_model_v1`.
- **Session construction/replacement:** native `session_builder.cpp` and `session_mutation.cpp` preserve manual-script fallback, stable character/track/region identities, cue-count bookkeeping, lane-derived cue/dialogue tracks, stale track/region replacement, retained script metadata, zero counts for removed scripts/characters and import-registry preservation.
- **Repository/revision/snapshot persistence:** native `SessionModelRepository` owns `adr_session_model_v1`, the compatibility session-ID index, monotonic revision bumping, safety snapshots and model-only restore. Restore advances from the greater of current/restored revision, matching the Lua anti-stale revision contract while additionally resynchronizing the session-ID index.
- **Overlay defaults:** native `OverlaySettings` mirrors the Lua `DEFAULT_OVERLAY_SETTINGS` booleans, text color, metadata field list, 3-second preroll and `include_preroll_each_loop = true`; the repository persists the same compatibility namespace/prefix.
- **Character/lane filtering:** native `character_filter_key`, `character_filter_target_key` and `assign_character_lanes` cover sanitized case-insensitive character tokens, per-lane keys, `Unassigned` fallback and preroll-aware overlap lane assignment used by the Lua core.
- **Transaction ownership:** native `ProjectTransaction` preserves the Lua outermost-owner rule for nested operations, failed-operation labeling and guarded undo rollback so a failed no-op cannot undo an unrelated user action.
- **Generated-artifact ownership:** native render planning validates role/key identity before treating generated tracks/cue-audio as owned artifacts, preserving the Lua core's fail-closed ownership intent while moving mutation decisions into typed plans/adapters.

These checks remove the corresponding contracts from the list of reasons to retain Lua at runtime. The Lua files remain useful only for final edge-case/reference comparison and can be deleted during the post-parity cleanup phase once that audit is complete.

The public Lua entry points inspected in this migration slice are compatibility launchers that invoke native named commands and do not load `ReaADR_Core.lua`. `ReaADR_Core.lua` still loads the Characters, Ownership, Persistence and Transactions modules internally, but that dependency graph is now isolated inside the retained Lua reference framework rather than the active host workflow graph. These files should remain until their edge-case contracts are compared against native code, but they no longer block removal of Lua runtime ownership.

## Lua application ownership audit

A repository reference audit found no active caller loading `ReaADR_App.lua`; its `App.modules`, Manager-launch framework and quick-action script table are therefore no longer part of the extension's runtime ownership graph. `ReaADR_App.lua` still embeds historical help text, overlay/preference defaults and presentation contracts, so it remains in `scripts/` as a migration reference until those contracts are checked against the native Manager. This separates **reference retention** from **runtime dependency**: finishing native ownership no longer requires preserving the Lua application framework as an executable layer.

## Host registration audit

Native workflow/action registration now owns Record Cue, Cue Info, Set Cue Status, Dialogue Detection and Quick Actions. The legacy host only *opportunistically* removes historical Lua registrations when REAPER exposes `AddRemoveReaScript`; extension startup and native workflow ownership no longer depend on that compatibility API. The persistent runtime binds the four public Quick Action slots directly to `_ReaADRQuickAction1Native` through `_ReaADRQuickAction4Native`. Historical Lua files remain compatibility launchers/reference only and are no longer transient runtime owners.

The stale compatibility registration for `Scripts/ReaADRTools/scripts/ReaADR_Monitor_Markers.lua` has been removed from the host action table. Repository history confirmed that script was intentionally inert (a placeholder for a future live-monitoring feature), so continuous marker monitoring is **not** a migration parity requirement. Any future live monitor is a post-migration feature.

`CountTakes` and `GetSet_LoopTimeRange2` are required by the native take-count and recording-loop services. Because the extension uses `REAPERAPI_MINIMAL`, native Make/MSVC build paths request those APIs before the host translation unit is preprocessed. Runtime smoke testing in REAPER is still required before parity approval.

## Runtime packaging boundary

The release-package validator rejects `.lua` files in the distributable payload, and CI independently asserts that the assembled Linux and Windows distributions contain no Lua files. The source-of-truth Lua references remain in the repository under `scripts/`; they are intentionally not copied into runtime packages. This verifies the packaging boundary (no Lua script payload), but does not by itself prove every historical workflow has native behavioral parity. REAPER smoke testing remains the final acceptance gate.

## Cross-platform CI state

Native CI covers:

- Linux native tests, serial/parallel native builds and Linux release-payload validation;
- Windows MSVC native extension build and native payload validation;
- macOS native tests plus a Cocoa-linked native extension build emitted as `reaper_reaadr.dylib` and verified as an installable macOS binary name.

These gates establish compile/link/test coverage; they do **not** replace the required in-REAPER behavioral smoke tests in the retirement rule.

## Record Cue parity checklist

The Lua `ReaADR_Record_Cue.lua` remains authoritative until all of these are verified natively:

- active cue resolution honors Manager selection, active character/lane filter, play/edit position, and next-cue fallback;
- exact owned character/lane recording track resolution with compatibility fallback;
- record-arm state capture, isolation, validation and restoration;
- preroll start and punch-in at cue start;
- immediate recording when preroll is disabled/not applicable;
- automatic stop at cue end;
- loop wait/restart behavior;
- loop-range capture/configuration/restoration;
- loop-recording overwrite warning;
- `include_preroll_each_loop` persistence;
- take-count progression;
- completed takes mark the canonical cue `Recorded` and refresh overlay;
- external transport stop behavior;
- Stop, Escape, close and error paths converge on safe cleanup;
- transport keyboard shortcut parity;
- SMPTE timecode/status/display parity;
- floating window size/position persistence parity;
- true REAPER docker-state persistence parity;
- Linux/macOS/Windows presentation support expected by the release.

## Migration discipline

Migration completeness and native parity come before cleanup/new feature work. Preserve the canonical `adr_session_model_v1`, ownership/deletion boundaries, transaction/Undo behavior, and the host-provided SWELL/modstub architecture while moving workflow ownership to C++.

When native behavior intentionally differs from Lua, document the difference here and in the relevant migration/design document before treating it as parity. Do not silently redefine parity by deleting a substantive reference implementation.

Update this matrix in the same migration slice whenever practical. The final documentation pass should verify and consolidate current facts, not reconstruct the C++ migration from commit history.
