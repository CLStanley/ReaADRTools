-- Linux REAPER smoke driver: region timing synchronization.
--
-- Creates the owned ADR source-video track (the standalone timing action
-- requires it; only the import/Manager render creates it otherwise), seeds a
-- canonical ADR session model into project extstate, creates project regions
-- whose canonical names match two seeded cues (one with shifted timing, one
-- exact), then triggers the native Update Cues From Regions action
-- (_ReaADRUpdateCuesFromRegionsNative). The action adopts the region timings
-- into the canonical model and runs the commit/render transaction; its
-- summary dialog is dismissed by the external xdotool approver.
--
-- This script runs inside REAPER (passed as a command-line script file by
-- tests/gui/region_timing_sync_smoke.sh). It is driven by reaper.defer
-- phases so it tolerates extension load lag.
--
-- Required environment:
--   SMOKE_RESULT_FILE  path for the PASS/FAIL result report
--   SMOKE_PROJECT      path to save the mutated project for audit
--   SMOKE_DEBUG_FILE   optional phase trace for diagnostics
--
-- Command names use the underscore-prefixed form that REAPER's
-- NamedCommandLookup resolves for the extension's registered actions (the
-- same convention the compatibility Lua launchers use).
--
-- Canonical model records are tab-separated: "record\tkey=value\tkey=value".
-- Field values keep literal spaces (session_model.cpp encode_field).

local result_path = os.getenv("SMOKE_RESULT_FILE")
if not result_path then
  error("SMOKE_RESULT_FILE must point to the smoke result file")
end
local project_path = os.getenv("SMOKE_PROJECT")

local lines = {}
local passed, failed = 0, 0

local function check(name, ok, detail)
  if ok then passed = passed + 1 else failed = failed + 1 end
  lines[#lines + 1] = string.format("%s - %s%s",
    ok and "PASS" or "FAIL", name, detail and (" (" .. tostring(detail) .. ")") or "")
end

local function flush()
  local report = io.open(result_path, "w")
  if report then
    for _, line in ipairs(lines) do report:write(line, "\n") end
    report:write(string.format("RESULT %s (%d passed, %d failed)\n",
      failed == 0 and "pass" or "fail", passed, failed))
    report:close()
  end
end

-- now() is defined above trace() so trace captures it as an upvalue.
local function now()
  return reaper.time and reaper.time.perf and reaper.time.perf() or os.clock()
end

-- Phase trace for smoke diagnostics; named trace (not debug) so the global
-- debug library stays available.
local function trace(line)
  local path = os.getenv("SMOKE_DEBUG_FILE")
  if not path then return end
  local handle = io.open(path, "a")
  if handle then
    handle:write(string.format("[%8.2f] %s\n", now(), line))
    handle:close()
  end
end

local function get_extstate(key)
  local _, value = reaper.GetProjExtState(0, "ReaADRTools", key)
  return value or ""
end

local function set_extstate(key, value)
  reaper.SetProjExtState(0, "ReaADRTools", key, value)
end

local function lookup(name)
  return reaper.NamedCommandLookup(name) or 0
end

-- Deferred callbacks run outside the driver's synchronous xpcall, so wrap
-- every defer body: an error still reports a FAIL result with the traceback
-- instead of dying silently behind a REAPER script-error box. The first
-- error flushes once; later phases keep running but do not double-flush.
local flushed = false
local function defer_safe(fn)
  reaper.defer(function()
    local ok, err = xpcall(fn, function(message)
      return tostring(message) .. "\n" .. debug.traceback()
    end)
    if not ok then
      trace("defer error: " .. tostring(err))
      check("deferred phase completed", false, err)
      if not flushed then
        flushed = true
        flush()
      end
    end
  end)
end

-- Fresh-run marker: proves the script entered even if a later load-time
-- error prevents any phase trace.
do
  local path = os.getenv("SMOKE_DEBUG_FILE")
  local marker = path and io.open(path, "w")
  if marker then
    marker:write("script entered\n")
    marker:close()
  end
end

-- Parse the canonical model's cue records into id -> fields tables.
local function parse_cues(model)
  local cues = {}
  for record in model:gmatch("[^\n]+") do
    local record_type, rest = record:match("^([^\t]+)\t(.*)$")
    if record_type == "cue" then
      local fields = {}
      for token in rest:gmatch("[^\t]+") do
        local key, value = token:match("^([^=]+)=(.*)$")
        if key then fields[key] = value end
      end
      if fields.id then cues[#cues + 1] = fields end
    end
  end
  return cues
end

local function cue_by_id(cues, id)
  for _, cue in ipairs(cues) do
    if cue.id == id then return cue end
  end
end

-- Everything below is pcall-protected so a load-time error still reports a
-- FAIL result instead of dying silently behind a REAPER script-error box.
local ok_init, err_init = pcall(function()

local phase = 0
local started = now()
trace("phase state initialized")
local sync_command = 0

-- Canonical names produced by render_plan.cpp render_region_name for the
-- seeded cues: "[ReaADR]:id=<key> ADR Cue <id> - <character>".
local REGION_A = "[ReaADR]:id=A1 ADR Cue A1 - Amy"
local REGION_B = "[ReaADR]:id=B2 ADR Cue B2 - Ben"

-- Seeded model: A1 carries stale timing (region says 5-7), B2 matches its
-- region exactly (10-12) and must stay unchanged.
local SEEDED_MODEL = table.concat({
  "session\tsession_id=reaadr-smoke-session",
  "cue\tid=A1\tcharacter=Amy\tstart_time=0\tend_time=2\tline=Line one\tstatus=Not Recorded",
  "cue\tid=B2\tcharacter=Ben\tstart_time=10\tend_time=12\tline=Line two\tstatus=Not Recorded",
}, "\n")

local function step()
  if phase == 0 then
    -- The extension can finish loading after the first command-line scripts
    -- run, so wait (bounded) for the native action table.
    sync_command = lookup("_ReaADRUpdateCuesFromRegionsNative")
    if sync_command == 0 then
      if now() - started > 30 then
        check("extension workflow commands available", false, "timed out after 30s")
        flushed = true
        flush()
        return
      end
      defer_safe(step)
      return
    end
    check("extension workflow commands available", true,
      "_ReaADRUpdateCuesFromRegionsNative=" .. sync_command)
    check("Cue Manager command available",
      lookup("_ReaADRShowCueManagerNative") > 0)
    phase = 2
    trace("phase 2: extension ready, creating source-video track")
  end

  if phase == 2 then
    -- The standalone timing action does not create the owned source-video
    -- track (only the import/Manager render does, via
    -- create_source_video_track). Build it the same way the render plan
    -- names it: role/key extstate "source_video" plus the display name.
    -- InsertTrackAtIndex can return nil from the Lua bridge even on
    -- success; re-fetch the created track by index instead.
    reaper.InsertTrackAtIndex(0, true)
    local track = reaper.GetTrack(0, 0)
    if track then
      reaper.GetSetMediaTrackInfo_String(track, "NAME", "ADR Source Video", true)
      reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaADR.role", "source_video", true)
      reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaADR.key", "source_video", true)
    end
    check("create owned source-video track", track ~= nil and
      reaper.CountTracks(0) >= 1, "tracks=" .. reaper.CountTracks(0))
    phase = 3
    trace("phase 3: source-video track ready, seeding session model")
  end

  if phase == 3 then
    set_extstate("adr_session_model_v1", SEEDED_MODEL)
    local readback = get_extstate("adr_session_model_v1")
    check("seeded canonical model readable", readback == SEEDED_MODEL,
      "bytes=" .. #readback)
    phase = 4
  end

  if phase == 4 then
    -- A1 region sits at 5-7 (model says 0-2): timing must be adopted.
    -- B2 region matches the model exactly: no change expected.
    -- AddProjectMarker returns the 0-based index, or -1 on failure.
    local id_a = reaper.AddProjectMarker(0, 1, 5.0, 7.0, REGION_A, 0)
    local id_b = reaper.AddProjectMarker(0, 1, 10.0, 12.0, REGION_B, 0)
    check("create matching project regions",
      id_a and id_a >= 0 and id_b and id_b >= 0,
      "ids=" .. tostring(id_a) .. "," .. tostring(id_b))
    local _, num_markers, num_regions = reaper.CountProjectMarkers(0)
    trace("regions after creation: markers=" .. tostring(num_markers) ..
      " regions=" .. tostring(num_regions))
    -- Save the project before mutating it: the render resolves the cue-audio
    -- path and media placement from the project directory, and an unsaved
    -- fixture project may not satisfy the render plan's host expectations.
    if project_path then
      reaper.Main_SaveProjectEx(0, project_path, 8)
      local saved_file = io.open(project_path, "r")
      trace("pre-sync project saved=" .. tostring(saved_file ~= nil))
      if saved_file then saved_file:close() end
    end
    phase = 5
    trace("phase 5: triggering region timing sync (blocking on dialog)")
  end

  if phase == 5 then
    -- The action adopts timings, commits the canonical model, and renders
    -- owned artifacts. Its summary/error dialog blocks here until the
    -- xdotool approver dismisses it.
    reaper.Main_OnCommand(sync_command, 0)
    phase = 6
    trace("phase 6: sync returned, asserting canonical model")
  end

  if phase == 6 then
    -- One extra tick lets the host settle before reading project state.
    defer_safe(function()
      local model = get_extstate("adr_session_model_v1")
      -- Full post-sync dump (truncated) for failure diagnosis.
      trace("post-sync model: " .. model:sub(1, 900))
      local _, num_markers, num_regions = reaper.CountProjectMarkers(0)
      trace("regions after sync: markers=" .. tostring(num_markers) ..
        " regions=" .. tostring(num_regions))
      -- Cue-WAV location diagnostics: the commit writes it to the project's
      -- recording path (GetProjectPathEx), which REAPER defaults to a
      -- Media/ subdirectory of the project directory.
      local resource_home = os.getenv("XDG_CONFIG_HOME") or ""
      local candidates = {}
      if project_path then
        local dir = project_path:match("^(.*)/[^/]*$")
        candidates[#candidates + 1] = dir .. "/reaadr_cue.wav"
        candidates[#candidates + 1] = dir .. "/Media/reaadr_cue.wav"
      end
      if resource_home ~= "" then
        candidates[#candidates + 1] = resource_home .. "/REAPER/reaadr_cue.wav"
      end
      for _, candidate in ipairs(candidates) do
        local probe = io.open(candidate, "rb")
        if probe then
          local size = probe:seek("end") or -1
          probe:close()
          trace("cue wav candidate exists: " .. candidate .. " (" .. size .. " bytes)")
        else
          trace("cue wav candidate missing: " .. candidate)
        end
      end
      local cues = parse_cues(model)
      local cue_a = cue_by_id(cues, "A1")
      local cue_b = cue_by_id(cues, "B2")
      local revision = tonumber(get_extstate("session_revision")) or 0
      local tracks = reaper.CountTracks(0)

      check("canonical model still present after sync", model ~= "", "bytes=" .. #model)
      check("both cues survived the sync", cue_a ~= nil and cue_b ~= nil,
        "cues=" .. #cues)
      if cue_a then
        check("shifted cue adopted region timing",
          tonumber(cue_a.start_time) == 5 and tonumber(cue_a.end_time) == 7,
          "start=" .. tostring(cue_a.start_time) .. " end=" .. tostring(cue_a.end_time))
      else
        check("shifted cue adopted region timing", false, "A1 missing")
      end
      if cue_b then
        check("unchanged cue kept its timing",
          tonumber(cue_b.start_time) == 10 and tonumber(cue_b.end_time) == 12,
          "start=" .. tostring(cue_b.start_time) .. " end=" .. tostring(cue_b.end_time))
      else
        check("unchanged cue kept its timing", false, "B2 missing")
      end
      check("session revision advanced", revision >= 1, "revision=" .. revision)
      check("render created owned tracks", tracks >= 2,
        "tracks=" .. tracks .. " (source-video plus cue tracks)")

      phase = 7
      trace("phase 7: opening Cue Manager")
      defer_safe(step)
    end)
    return
  end

  if phase == 7 then
    -- Open the persistent native Cue Manager on top of the synced session.
    -- The smoke shell captures a screenshot afterwards for the visual audit.
    reaper.Main_OnCommand(lookup("_ReaADRShowCueManagerNative"), 0)
    defer_safe(function()
      -- Liveness check: the host and driver survived opening the Manager.
      -- Table contents are audited from the captured screenshot.
      check("Cue Manager open did not crash the host", true)
      if project_path then
        trace("saving project for audit")
        -- Main_SaveProjectEx options &8 adopts the new filename for the
        -- project; the API returns void, so verify the file exists.
        reaper.Main_SaveProjectEx(0, project_path, 8)
        local saved_file = io.open(project_path, "r")
        local saved = saved_file ~= nil
        if saved_file then saved_file:close() end
        trace("save result=" .. tostring(saved))
        check("mutated project saved for audit", saved,
          "path=" .. project_path)
      end
      flushed = true
      flush()
    end)
    return
  end
end

local ok, err = xpcall(step, function(message)
  return tostring(message) .. "\n" .. debug.traceback()
end)
if not ok then
  trace("driver error: " .. tostring(err))
  check("driver phase completed", false, err)
  if not flushed then
    flushed = true
    flush()
  end
end
trace("driver finished")

end) -- pcall guard for load-time errors

if not ok_init then
  trace("initialization error: " .. tostring(err_init))
  check("driver initialization", false, err_init)
  if not flushed then
    flushed = true
    flush()
  end
end
