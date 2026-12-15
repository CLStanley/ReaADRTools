# C++ Migration Plan

ReaADR Tools is migrating from a Lua application hosted by a thin extension to
one native C++ REAPER extension. The migration is incremental so existing
projects remain usable throughout the work.

## Non-negotiable invariants

- `adr_session_model_v1` remains the only workflow source of truth during the
  migration. Native and Lua features must not introduce parallel cue stores.
- Existing project blobs remain readable. A model-format change requires an
  explicit version and migration path; it must not silently reinterpret v1.
- A feature has one writer. Until a feature is cut over, Lua owns its writes;
  after cutover, C++ owns them. Both layers may read v1 during the transition.
- Batch REAPER mutations remain one undoable operation and keep UI refresh
  suppression balanced on success and failure.
- Generated-object ownership checks remain at least as strict as the current
  Lua checks. Migration must not widen deletion boundaries.

## Target architecture

```text
Native REAPER extension
  Command host and menu
  Native manager UI
  Application services
    Import, cue editing, recording, reports, overlays
  REAPER adapters
    Project transactions, tracks, regions, items, FX, extstate
  C++ domain core
    ADR Session Model, validation, timecode, import mapping
```

The domain core must not include REAPER SDK headers. This keeps model and
workflow rules deterministic and unit-testable. REAPER pointers and API calls
belong in adapters at the extension boundary.

## Migration stages

### Stage 0: model compatibility foundation (complete)

- Parse and serialize `adr_session_model_v1` in a standalone C++ module.
- Preserve unknown record types for forward compatibility.
- Add native tests using Lua-compatible golden blobs.
- Compile the model module into the shipping extension.
- Expose `ReaADR_ValidateSessionModel` as a temporary compatibility API.

Exit condition: C++ can safely inspect the canonical model without REAPER and
without changing its representation.

### Stage 1: native host and project repository (implemented)

- Wrap `GetProjExtState`/`SetProjExtState` behind a project repository.
- Register native REAPER command IDs and a command hook instead of registering
  new ReaScripts.
- Add native transaction and UI-refresh RAII scopes.
- Migrate a low-risk read-only action (session validation) end to end.

Exit condition: at least one public action executes entirely in C++ against the
same project model.

Implementation status: the repository, nested-safe RAII scopes, native command
hook, and `Validate Session Model (Native Preview)` action are implemented and
covered by host-independent tests. An in-REAPER smoke test is still required
before removing or redirecting any Lua validation entry point.

### Stage 2: domain and import services (started)

- Port status normalization, timecode, CSV/TSV parsing, column mapping, stable
  IDs, model construction, cue replacement, and snapshots.
- Move XLSX import behind the same C++ import service.
- Add fixture parity tests against current Lua behavior before switching each
  writer.

Exit condition: import and model mutation no longer require Lua.

Implementation status: status/timecode/stable-ID utilities, CSV/TSV text
inspection, column aliases and mapping, row validation, metadata retention, and
complete cue-derived session construction are implemented in the native domain
core. Cue replacement now preserves the existing session envelope while
rebuilding cue-derived collections, and the model-only commit service performs
snapshot/save/revision/rollback sequencing. Native `SessionSaved` and `SyncFull`
publication now writes the same bounded project event history used by Lua. XLSX
content, native file selection, mapping controls, and preview are routed through
the same transactional renderer; explicit key-to-column mappings remain
available when inference is insufficient.
The native Import tab also previews detected delimiters, headers, row counts,
and a sample row before committing.

### Stage 3: REAPER rendering and recording workflows (started)

- Port track/region/item/overlay rendering behind typed REAPER adapters.
- Port character filtering, navigation, record-arm capture/restore, recording,
  generated-cue cleanup, and explicit region-to-model synchronization.
- Preserve the model-first render direction and transaction boundaries.

Exit condition: project synchronization and recording workflows run natively.

Implementation status: deterministic character-lane assignment and native
track, region, ruler-lane, and cue-audio render planning are implemented
without REAPER dependencies. Typed adapters can inspect those artifacts and
apply one complete dependency-ordered plan inside the native transaction and
UI-refresh scopes. Track matching preserves the existing
`ReaADR.role`/`ReaADR.key` contract. Stale region and cue-audio removal requires
exact ownership evidence, media-source changes are revalidated immediately
before mutation, and recording tracks/items are never automatically removed.
Native cue-WAV generation now creates the same mono 48 kHz/16-bit three-beep
asset as Lua and publishes it through an atomic file replacement. A native
session-render application service coordinates WAV validation, model commit,
render planning, artifact application, project Undo, and post-Undo model
snapshot restoration. Successful commits publish Lua-compatible persistent
events without treating an observational logging failure as a failed render.
Native character-filter state, lane-aware planning, and typed mute/region-
visibility adapters now preserve active recording-pass filters after a full
render. Filter mutations revalidate track metadata and exact model-derived
region identity before writing, and participate in the same outer rollback.
Explicit region-to-model timing synchronization is also native: the domain
operation accepts only exact model-derived region names, rejects ambiguous
ownership, preserves missing cues, and feeds changed timing back through the
complete model/render transaction. This rebuilds derived region records and
cue audio together while unchanged projects remain revision- and Undo-free.
Native cue navigation now derives one validated timeline catalog from the
canonical model, preserving Lua-compatible ordering, lookup, epsilon, and
wraparound rules. Its application service chooses play or edit-cursor position,
atomically synchronizes the manager/overlay selection keys, and moves the
cursor without changing the session revision or creating an Undo point.
Native record-arm planning and its stateful REAPER manager now preserve the
complete pre-recording arm snapshot across repeated loop-target isolation.
Every track handle is revalidated before use; deleted tracks are skipped during
restore, isolation failures compensate earlier writes, and transient restore
failures retain only the entries that still need retrying. Each batch joins the
native transaction and UI-refresh scopes.
Native recording setup now resolves a selected canonical cue through the shared
overlap-lane algorithm, computes its bounded preroll window, and selects only an
owned `character` track. Exact lane ownership is preferred, the established
lane fallback remains compatibility-only, duplicate matches fail closed, and
the REAPER adapter revalidates role/key metadata immediately before returning
the target handle to the transport executor.
The native recording transport state machine now owns the deterministic
preroll, punch-in, cue-end stop, loop restart, user-stop/abort cleanup, and loop
preference transitions. It emits ordered host intents rather than calling
REAPER, so the executor can apply actions only after revalidating the setup and
can retain the last committed state if an action fails.
The native recording transport executor now applies the immediate stop,
loop-range, cursor, record-arm, and play/record intents according to their
declared ordering. It preserves the user's original loop range across passes
and compensates loop/arm changes when a take cannot start. Model-first
cue/status updates and preference writes are returned as explicit pending work
rather than being performed at the asynchronous REAPER boundary.
The native recording application coordinator now consumes that pending work.
It persists the Lua-compatible preroll preference, synchronizes the paired cue
selection, commits `Recorded` status through a focused snapshot/revision
operation, and publishes `CueUpdated`. Overlay failure restores exact selection
state or the canonical model snapshot and retains the failed action for an
idempotent retry without duplicate revisions or events.
Native overlay refresh planning and its REAPER adapter now locate only the
exact owned `source_video` track and recognize the established renamed-FX or
generated-code marker. They refuse duplicate ownership, preserve unrelated
user FX, update owned effects in place, remove only exact generated effects,
revalidate plans immediately before mutation, and compensate failed create or
update attempts inside the native transaction boundary.
Native overlay settings now read and write every Lua-compatible project key,
with typed defaults and compensation for partial writes. Native EEL generation
uses canonical model cues, shared overlap-lane filtering, deterministic
region/item/active selection precedence, and the existing generated-code
ownership marker while preserving the current text, timing, metadata, and
visual-cue behavior.
The native overlay application coordinator now composes those inputs and
forwards one immutable refresh request to the transactional FX adapter,
including explicit disabled and retryable failure outcomes.
The native Manager Preferences state contract now models the established
Manager's overlay presets, quick-action slots, layout/tooltips/navigation
toggles, and Cue Manager docking preference. Its validated updates are kept
in the domain core so the eventual graphical Manager can bind to one
deterministic state model while Lua compatibility remains available.
That state now has a project-extstate repository using the exact `ui.*` keys
for layout, hover preview, tooltips, navigation wrapping, and Cue Manager
auto-docking. Saves stage UI flags before overlay values and roll back partial
writes, preserving the single-project-settings transaction boundary.
The repository also accepts a separate global-state adapter for the four
`quick_action_*` slots, preserving Lua's global (rather than project-local)
quick-action behavior.
Saving non-default quick-action slots now fails explicitly when no global
state adapter is provided, preventing native callers from silently losing
those settings.
The REAPER boundary now supplies that adapter from `GetExtState` and
`SetExtState`, while project settings continue through `GetProjExtState` and
`SetProjExtState`.
The native `ManagerViewModel` now composes this preference state with the
canonical session name, revision, and filtered Cue Manager rows in one render
payload, giving a future graphical view a consistent snapshot per frame.
That snapshot now carries the normalized active tab, so invalid launch-tab
state safely falls back to Import without leaving the view and persistence
layers out of sync.
The REAPER-layer `ManagerViewApplicationService` now assembles that snapshot
from one canonical session read, revision read, and Preferences repository
load, providing a single consistency boundary for native window rendering.
The native Cue Manager preview is now routed through that service as well, so
its text fallback exercises the same consolidated read path as the graphical
replacement.
The Lua Cue Manager visual reference is organized into a header/dock region,
an action bar, a sortable cue table, selected-cue detail state, navigation
controls, and a footer/status line. The first native shell maps the header,
filter area, table, detail area, and close/footer controls; native selection
and navigation are being added without routing unsupported edits back through
Lua.
The native Cue Manager command now opens the SWELL-based C++ Manager shell,
which exposes the seven established Manager tabs and a native content surface;
remaining compatibility work is concentrated in dialogue detection, marker/
region cue generation, recording controls, and in-REAPER smoke validation.
Cue Manager view loading now restores Lua-compatible `manager_selected_cue_key`
from project extstate when no explicit selection is supplied, keeping native
and compatibility windows focused on the same cue.
Cue Manager row reads and edits now prefer the canonical `cue_type` field,
with compatibility fallback for older `type` fixtures, preventing native UI
edits from diverging from Lua's persisted model schema.
Native Manager navigation now exposes the established module order—Import,
Cue Management, Session Tools, Reports, Video Overlays, Preferences, and
Help—with
safe launch-tab normalization for invalid or stale requests.
The native layout contract now captures the established 1040x880 Manager
window size, minimum bounds, and floating default as the SWELL shell baseline.
Native Manager geometry persistence now uses the same project keys as Lua
(`ui.window.manager.width`, `height`, `dock`, `x`, and `y`), with minimum-size
clamping and restoration gated by the remember-layout preference.
The same navigation contract publishes all 16 tab actions and their
user-facing hints, allowing native controls to route through existing C++
services while the compatibility scripts remain available.
The catalog also marks currently native command routes separately from
actions still delegated to Lua, making incremental UI cutover explicit.
The Preferences contract also publishes the 30 established overlay and UI
controls with stable keys, labels, tab ownership, and control types for the
native renderer.
Overlay settings also expose deterministic preset detection so the native
Preferences view can select the matching Actor, Engineer, Studio, or Minimal
profile and distinguish custom combinations.
The update API now edits every catalogued overlay field directly, normalizing
colors and metadata lists and rejecting invalid or negative preroll values so
native controls can commit changes without Lua-side validation.
Quick-action updates now use the canonical eight-choice list from the Manager
and reject unsupported values before they reach global extstate.
The Cue Manager UI contract now likewise publishes its eight table columns
and nine action-bar commands, including editability and the Lua help/tool-tip
copy used by the visual workflow.
Character filter choices are now derived natively from unique canonical cue
characters in deterministic order for the graphical dropdown.
The native contract also publishes the exact five status and eight cue-type
choices used by Lua's inline dropdown editors.
Cue Manager view filtering now also supports stable ascending/descending sorts
for the Lua table's headers, including numeric timing comparisons.
Cue Manager rows now carry the Notes column explicitly, with a compatibility
fallback from legacy `direction` fields so the native table does not drop
visual dialogue direction text.
Dialogue rows now prefer the canonical imported `line` field, falling back to
legacy `dialogue` values, and native edits update whichever canonical field is
present.
Notes are now editable through the native Cue Manager edit contract and are
stored under the canonical `notes` field.
An explicit `notes_set` flag allows intentional clearing of Notes without
confusing an omitted field with an empty value.
Native timing edits now use the shared timecode parser and session frame rate,
matching Lua's invalid-input rejection while preserving legacy values.
They also enforce a strictly positive cue duration before any model mutation.
That invariant is evaluated on parsed numeric, MM:SS, and SMPTE timecode
values rather than relying on string comparison.
Accepted non-numeric timing edits are canonicalized to numeric seconds before
being written, matching Lua's `update_cached_cue` representation.
The edit contract also supports unique Cue ID renames and rejects collisions,
matching the Lua inline ID editor without creating duplicate canonical keys.
It also supports inline character-name edits while preserving the existing cue
ID and generated-artifact ownership relationships.
The graphical editor now hydrates all fields from the selected canonical row,
exposes Cue ID and character editing, and submits status with the other fields
as one operation. The native Cue Manager application service now validates that
operation in the domain core, then commits the edited cue set through the full
session renderer. Model records, regions, ruler lanes, cue audio, active
character filters, video overlays, revision, and events therefore share one
Undo-backed boundary and roll back together on failure. Renamed cues remain selected
through their new canonical key, and an explicit edit flag distinguishes
clearing dialogue from an omitted compatibility field.
Native New/Add/Remove controls now use the same boundary. Add defaults mirror
the transitional Cue Manager (current transport position, two-second duration,
`ADR`, `Dialogue`, and `Not Recorded`); removal preserves zero-padding when all
remaining IDs are numeric and otherwise applies Lua-compatible plain numeric
renumbering. The post-mutation Manager/overlay selection is written inside the
render transaction before overlay generation and is compensated if rendering
fails. Full rendering removes stale owned regions and cue audio after a delete
without treating user recording tracks as disposable.
The Manager's Refresh Session action is now native as well. It reloads the
canonical cue model and invokes the same full renderer used by edits, so a
repair rebuilds generated tracks, regions, cue audio, filters, overlays,
revision, and events atomically.
Update Cues From Regions is now native too. Its ownership-scoped timing matcher
adopts only exact ReaADR-generated regions, reports missing regions, and sends
changed timing through the same full renderer with snapshot, Undo, overlay, and
event handling.
Clear Character Cues is now exposed through the native cleanup application
service. It accepts the same comma-separated character selection, removes only
owned generated cues, regions, cue audio, and cue tracks, preserves recording
tracks and takes, and protects the operation with a project transaction and
model snapshot.
Search, character, and status filters now live in the native Cue Manager action
bar instead of a separate launch prompt. The native Jump control uses the
shared navigation service and clears stale filters when needed so its target is
both visible and selected.
Sortable headers are validated against the native contract; unknown sort keys
fall back safely to the established start-time ordering.
Those catalogs are presentation constraints only; canonical cue edits retain
legacy custom status/type values so existing sessions remain writable during
the transition.
The extension now exposes a native refresh action that binds current REAPER
selection, frame rate, project state, and FX APIs to that coordinator. The
legacy Lua action remains registered for compatibility while broader command
and UI cutover proceeds.
The temporary reduced native Preferences prompt has been removed; until the
full graphical Manager is cut over, Preferences continues to use the complete
Lua compatibility window rather than exposing a misleading partial native UI.
Native Next Cue, Previous Cue, and prompt-backed Jump To Cue actions now bind
the existing navigation service to REAPER transport/cursor APIs and paired
selection persistence.
Native generated-cue cleanup now has a proof-of-ownership domain plan and
transactional REAPER adapter. It removes only exact selected-character cue
regions, cue-audio items, and `cue_character` tracks; stale plans fail closed
and user/dialogue media remains untouched. The public cleanup command and
model-persistence coordinator now coordinates inspection, project mutation,
snapshot recovery, and canonical cue persistence in one native transaction;
the native Manager command is now wired, with in-REAPER smoke testing remaining.
Clear Character Cues records Lua-compatible `character_completed.*` flags
with the cue removal. Rebuilds read those project flags and exclude completed
characters from generated tracks, regions, cue audio, and the video overlay.
Existing canonical cue records remain available in migrated projects when a
completion flag is already present. REAPER's project Undo callbacks capture
the canonical model, session ID index, and completion flags for Undo and Redo.
The project file continues to store them through project extstate.
Native character-filter application now also coordinates canonical filter
state, lane-aware planning, transactional REAPER mutation, and persistence;
the native Character Filter command is now wired to the REAPER action/menu
surface, while the existing Lua filter window remains a compatibility UI.
The Cue Manager table, character lane picker, region visibility plan, and
session renderer use the project overlay preroll for overlap lane assignment.
The open Cue Manager reloads filtered rows when that setting changes, even
when the canonical session revision stays the same. Refresh Session uses the
same preroll when rebuilding canonical lane records and generated artifacts.
The native Preferences command opens the graphical settings window directly
from the top-level ReaADR Tools menu or the Action List. The window exposes
quick-action assignments, Manager UI toggles, overlay settings, and other
workflow sections through the native controller.
The native Manager Preferences tab also surfaces all four persisted quick-action
assignments and the Lua-compatible UI toggle states.
Those four quick-action assignments are now editable through native dropdowns
and saved transactionally using the same persisted keys as Lua.
The five Lua Manager UI toggles—remembered layout, hover preview, tooltips,
navigation wrapping, and Cue Manager auto-docking—are now editable through
native checkboxes and saved transactionally as well.
The native Help tab now also supports topic search across the same Import, Cues,
Overlay, Reports, and Preferences guidance categories.
The native Cues tab header now reports the active session name, total cue count,
and distinct visible character count like the Lua Manager header.
The native Overlay tab now exposes the Lua-compatible Actor, Engineer, Studio,
and Minimal profile controls through the persisted preference repository and an
Undo-owned transaction.
Its primary enabled, cue-ID, character, dialogue, and status element toggles
also now persist through the same native settings and transaction boundary.
The remaining Lua-compatible overlay visibility and text-background toggles are
also exposed natively and persist through that same boundary.
Native Overlay text-color selection now also matches the Lua White/Yellow
choices and persists transactionally.
Metadata field lists and preroll timing can now be edited and saved from the
native Overlay tab with Lua-compatible normalization and validation.
Native Overlay and Preferences edits immediately reload the persisted view
state so checkbox, text, and quick-action controls stay synchronized after a
save.
Delimited cue content can now also flow through a native import application
service, which keeps parsing/mapping deterministic and commits the replacement
through the existing transactional session renderer; file selection remains at
the host/UI boundary. The native Manager Reports tab now exports the canonical
cue model to CSV (using a native output-path prompt) and provides a session
summary with character and status counts.
It also provides a native Timing Report CSV with cue start/end, duration, and
status data.
Session metadata can also be exported natively as a Field/Value CSV from the
canonical session envelope.
The current native report path uses an explicit output-path prompt because this
SDK build does not provide a write-file chooser API.
These domain operations and adapters are test-covered but are not yet all
public writers; the full native filter/manager UI, deferred recording frame/UI
wiring, other overlay UI, and in-REAPER smoke tests remain. Lua source and
packaging payloads have now been removed;
the native extension is the only installed runtime.

The native SWELL Cue Manager now displays the eight Lua table columns in a
report-style list view, including SMPTE timing at the project frame rate, line,
and notes. Header clicks route through the existing domain sorting rules and
preserve selection by cue key without writing session state. Full-row selection,
keyboard selection, and double-click navigation are connected to the editor.
Controller regression tests cover sorting direction and selection retention;
in-REAPER visual/interaction smoke testing remains required. This is an
incremental table parity improvement, not completion of the full UI cutover.

Native Cue Manager Previous/Next now use the displayed sorted/filtered rows,
matching the Lua footer's clamped endpoints rather than choosing a cue relative
to the play cursor. The domain core chooses the adjacent row; the REAPER service
resolves canonical timing and saves paired manager/overlay selection before
moving the cursor. Filters remain active, and failed selection persistence
leaves the cursor and selected row intact with an error shown by the window.
Regression coverage includes sorted order, playback independence, filtered and
empty lists, endpoint clamping, and persistence failure. In-REAPER interaction
validation remains outstanding.

Native Refresh Session now inspects exact owned region timing before mutation
and offers Lua's overwrite review when moved regions differ from the canonical
model. Declining creates no Undo block, snapshot, revision, or event; inspection
and ownership ambiguity errors stop the refresh. Confirmed refresh still uses
the complete transactional renderer. The Cue Manager action bar now exposes
Refresh Session and Update Cues From Regions and reloads its table after either
action. Regression tests cover cancellation, inspection failure, confirmed
canonical timing restoration, and skipping review when no timing drift exists.
In-REAPER dialog and action-bar smoke tests remain required.

The native Cue Manager Columns button now opens a width-control dialog for all
eight table columns. Initial/reset widths match the Lua ImGui Manager exactly;
minus/plus controls adjust by 24 pixels within its 44..900 bounds. Controls read
the table's current widths, including manual header resizing, and apply changes
immediately. Widths remain local to the open window, with no model or extstate
writes. Native tests cover defaults, increments, and boundary clamping. The
native presentation uses a child dialog rather than Lua's inline expandable
panel; in-REAPER visual/interaction verification remains outstanding.

Native Cue Manager mouse/keyboard row selection now validates the selected key
against the canonical model, saves paired manager/overlay selection, and invokes
the native overlay refresh adapter before changing the editor selection. Failed
selection writes stop before overlay refresh; failed overlay refresh restores
the previous paired keys. The table restores its prior highlight and displays
the error, allowing another selection attempt. Row selection never moves the
cursor or revises the session model. Regression tests cover success, both
failure paths, retry, repeated selection, invalid indices, and stale rows.
In-REAPER selection/highlight/overlay smoke testing remains outstanding.

Native Previous/Next/Jump navigation now uses the same paired-selection and
overlay-refresh boundary as mouse/keyboard row selection. Both the Manager and
standalone native actions refresh owned overlay FX before moving the cursor;
failed refresh restores the prior selection and prevents cursor movement.
Manager Jump retains its filters and selected row on failure, clearing filters
only after success. Tests cover refresh ordering, persistence and overlay
failures, selection compensation, and retry without session revisions.
In-REAPER navigation/overlay smoke testing remains outstanding.

Native Cue Manager Add/Edit now parse typed SMPTE at the current REAPER project
frame rate, matching Lua even when the imported session's stored rate differs.
The host reads the rate on each submission and passes a validated optional
input rate into the domain operation; callers without a host rate retain the
session-rate fallback. Converted cue timing still flows through the complete
transactional renderer, without changing the session's timecode metadata.
Tests cover differing rates, add/edit consistency, invalid rates, current-rate
reads across submissions, and synchronized region/audio output. In-REAPER
frame-rate-change interaction testing remains outstanding.

Native Cue Manager Add/Apply Edit now read every cue field using the control's
reported text length instead of fixed stack buffers. This removes the previous
511-byte dialogue/notes truncation and the smaller ID/character limits imposed
by the native read path. Tests exercise long UTF-8 text, empty reads, and
multi-kilobyte dialogue/notes through canonical save, render, and rollback.
The native dialogue/notes controls are still single-line editors; multiline
editing presentation and in-REAPER long-text verification remain outstanding.

The stable native Manager command now owns the public Open Manager Action List
entry and the first item in the ReaADR Tools menu. Startup unregisters stale Lua
Open Manager registrations from both historical install locations without
deleting or modifying the Lua launcher, which remains a parity reference. The
four transitional quick-action scripts remain registered independently until
their native command cutover is complete. Native Manager launch behavior still
requires an in-REAPER smoke test on each supported platform.

### Stage 4: native UI and Lua removal

- Replace manager, cue editor, preferences, filter, overlay, and report windows
  with one native manager UI.
- UI parity target: the native replacement must follow the established ReaADR
  Tools Manager design from the Lua application, including its Preferences,
  Video Overlay, filter, help, quick-action, refresh, and error/retry surfaces.
  “Cue Manager” specifically means the visual cue-management window launched
  by Open Cue Manager: its cue list, selection, editing, status/type controls,
  timing/region workflows, and visible synchronization behavior—not a text
  summary or a generic status prompt.
- Reach feature parity for every existing UI control, persisted preference,
  keyboard/menu action, refresh path, and error/retry dialog before removing
  its compatibility implementation. A read-only summary or reduced input
  dialog is a preview and does not satisfy this exit condition.
- Convert the five public actions and configurable quick actions to native
  commands.
- Stop packaging `scripts/*.lua`, unregister legacy ReaScripts, and remove the
  temporary native APIs that existed only for Lua interoperability.

Compatibility rule: Lua UI remains installed and registered for any feature
whose native replacement has not passed parity tests and an in-REAPER smoke
test. Removing compatibility code before that point is a breaking change.

Exit condition: the installed payload contains the native extension and assets,
with no runtime Lua dependency.

## Cutover checklist for each feature

1. Identify every model field and REAPER object the feature reads or writes.
2. Add C++ unit tests and, where practical, Lua/C++ parity fixtures.
3. Implement the domain operation before the UI command.
4. Wrap all project changes in the native transaction scope.
5. Verify model, tracks, regions, items, and overlay remain synchronized.
6. Switch the single writer to C++ and remove the superseded Lua entry point
   only after the native path passes in-REAPER smoke testing.

## Current implementation

The initial target-architecture modules now include:

- `extension/reaadr_core/session_model.*`: v1 field escaping, metadata encoding,
  parsing, canonical serialization, and preservation of unknown records.
- `extension/reaadr_core/model_repository.*`: canonical session-model loading
  and saving through a narrow project-state port.
- `extension/reaadr_core/domain_utils.*`: Lua-compatible status normalization,
  deterministic IDs, and non-drop-frame timecode parsing/formatting.
- `extension/reaadr_core/cue_import.*`: CSV/TSV inspection, column mapping,
  cue validation, and retention of unmapped studio metadata.
- `extension/reaadr_core/session_builder.*`: construction of scripts,
  characters, cues, lane tracks, regions, and import identity from cue rows.
- `extension/reaadr_core/session_mutation.*`: cue replacement that retains
  session identity, metadata, history, runtime state, and unknown records.
- `extension/reaadr_core/session_commit.*`: model-only snapshot, persistence,
  monotonic revision, and rollback orchestration.
- `extension/reaadr_core/lane_assignment.*`: deterministic overlap-lane
  allocation shared by model construction and rendering.
- `extension/reaadr_core/render_plan.*`: host-independent track and region
  mutation planning with conservative ownership boundaries.
- `extension/reaadr_core/cue_wav.*`: deterministic, Lua-compatible cue-beep
  synthesis and atomic WAV publication.
- `extension/reaadr_core/event_log.*`: monotonic event IDs, Lua-compatible
  event-line encoding, and bounded project history shared across both runtimes.
- `extension/reaadr_core/character_filter.*`: compatible project filter state,
  character/lane selection rules, and ownership-scoped mutation planning.
- `extension/reaadr_core/region_timing_sync.*`: exact-ownership import of
  deliberate generated-region timing edits into canonical cue records.
- `extension/reaadr_core/cue_navigation.*`: canonical cue ordering, lookup,
  wraparound selection, and paired manager/overlay selection persistence.
- `extension/reaadr_core/record_arm.*`: complete single-target arm-isolation
  planning over a preserved original snapshot.
- `extension/reaadr_core/recording_setup.*`: selected-cue timing, overlap-lane,
  preroll-window, and owned recording-track resolution.
- `extension/reaadr_core/recording_transport.*`: deterministic preroll,
  punch-in, looping, stop, cleanup, and preference transitions expressed as
  ordered host intents.
- `extension/reaadr_core/cue_status.*`: focused canonical status mutation and
  idempotent snapshot/revision commit with rollback.
- `extension/reaadr_core/recording_preferences.*`: compatibility persistence
  for the per-project Lua recording-preroll setting.
- `extension/reaadr_core/overlay_settings.*`: typed persistence for the complete
  Lua-compatible per-project overlay preference set.
- `extension/reaadr_core/overlay_eel.*`: deterministic Video Processor source
  generation from canonical cues, native selection state, and shared
  character/lane filtering.
- `extension/reaadr_core/overlay_refresh.*`: exact source-track/FX ownership and
  create/update/remove planning for generated video overlays.
- `extension/reaadr_core/cue_cleanup.*`: exact selected-character ownership
  planning for generated regions, cue audio, and cue-character tracks.
- `extension/reaadr_core/cue_manager_model.*`: deterministic native UI row
  projection of canonical cues, including display fields, selection state, and
  validated canonical row edits.
- `extension/reaadr_reaper/project_state.*`: dynamically sized REAPER project
  extstate access.
- `extension/reaadr_reaper/project_transaction.*`: nested-safe undo and UI
  refresh RAII scopes with conservative failure rollback.
- `extension/reaadr_reaper/track_region_adapter.*`: testable project inspection
  and transactional application of native render plans.
- `extension/reaadr_reaper/render_artifact_adapter.*`: ruler-lane and cue-audio
  inspection/application plus the single-transaction complete-render
  coordinator.
- `extension/reaadr_reaper/session_render_service.*`: application-level
  coordination of canonical model commits and visible project rendering, with
  snapshot recovery after failed REAPER transactions and success-event
  publication, including the explicit region-timing update workflow.
- `extension/reaadr_reaper/character_filter_adapter.*`: verified track mute and
  generated-region visibility inspection/application under native Undo.
- `extension/reaadr_reaper/cue_navigation_service.*`: play/edit-position-aware
  cursor navigation backed only by the canonical session model.
- `extension/reaadr_reaper/record_arm_adapter.*`: revalidated track-arm capture,
  isolation, compensation, idempotent restoration, and targeted retry.
- `extension/reaadr_reaper/recording_setup_adapter.*`: narrow track inspection
  and final ownership revalidation before recording handoff.
- `extension/reaadr_reaper/recording_transport_executor.*`: ordered REAPER loop,
  cursor, record-arm, and transport execution with failed-start compensation
  and deferred model/status application actions.
- `extension/reaadr_reaper/recording_application_service.*`: retryable
  selection, preference, canonical Recorded-status, overlay-refresh, and
  CueUpdated-event coordination with model/view rollback.
- `extension/reaadr_reaper/overlay_refresh_adapter.*`: revalidated generated-FX
  inspection and transactional create/update/remove application with user-FX
  preservation and failed-mutation compensation.
- `extension/reaadr_reaper/overlay_application_service.*`: native composition
  of persisted settings, canonical model, selection/filter state, and EEL
  generation before the transactional refresh callback.
- `extension/reaadr_reaper/cue_cleanup_adapter.*`: transactional, stale-plan-
  checked deletion of generated cue artifacts while preserving user objects.
- `extension/reaadr_reaper/cue_cleanup_application_service.*`: native
  inspection, snapshot, project mutation, and canonical-model cleanup boundary.
- `extension/reaadr_reaper/character_filter_application_service.*`: native
  filter-state persistence and transactional planner/adapter coordination.

`make -C extension test` runs these modules without the REAPER SDK; normal
extension builds compile the same sources into the plugin.
