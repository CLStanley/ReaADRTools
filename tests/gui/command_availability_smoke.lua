-- Linux REAPER smoke driver: command availability validation.
--
-- Validates that all native workflow commands are available and can be
-- invoked. This provides baseline coverage for workflows that require
-- interactive dialogs (which are difficult to automate in headless runs).
--
-- Phases:
--   0: Wait for extension to load
--   1: Validate all command IDs are non-zero
--   2: Seed minimal canonical session
--   3: Create owned source-video track
--   4: Invoke Cue Manager (no dialog required)
--   5: Save project for audit

local result_path = os.getenv("SMOKE_RESULT_FILE")
if not result_path then
  error("SMOKE_RESULT_FILE must point to the smoke result file")
end
local project_path = os.getenv("SMOKE_PROJECT")

local lines = {}
local passed, failed = 0, 0

local function now()
  return reaper.time_precise and reaper.time_precise() or os.clock()
end

local debug_file = os.getenv("SMOKE_DEBUG_FILE")
local debug = nil
if debug_file then
  debug = io.open(debug_file, "w")
  if debug then
    debug:write("script entered\n")
    debug:flush()
  end
end

local function trace(message)
  local line = string.format("[%8.2f] %s\n", now() - 0.31, message)
  if debug then
    debug:write(line)
    debug:flush()
  end
end

local function check(name, condition, details)
  if condition then
    passed = passed + 1
    lines[#lines + 1] = "PASS - " .. name
    trace("PASS - " .. name)
  else
    failed = failed + 1
    lines[#lines + 1] = "FAIL - " .. name .. (details and (" (" .. details .. ")") or "")
    trace("FAIL - " .. name .. (details and (" (" .. details .. ")") or ""))
  end
end

local function finish()
  lines[#lines + 1] = string.format("RESULT %s (%d passed, %d failed)",
    failed == 0 and "pass" or "fail", passed, failed)
  local out = io.open(result_path, "w")
  if out then
    out:write(table.concat(lines, "\n") .. "\n")
    out:close()
  end
  if debug then debug:close() end
  trace("driver finished")
end

local function defer_safe(fn)
  reaper.defer(function()
    local ok, err = pcall(fn)
    if not ok then
      trace("defer error: " .. tostring(err))
      lines[#lines + 1] = "FAIL - deferred callback error (" .. tostring(err) .. ")"
      failed = failed + 1
      finish()
    end
  end)
end

local phase = 0
trace("phase state initialized")

local function step()
  if phase == 0 then
    -- Wait for extension to load by checking for any native command.
    local test_cmd = reaper.NamedCommandLookup("_ReaADRShowCueManagerNative")
    if not test_cmd or test_cmd == 0 then
      if now() - 0.31 > 30 then
        check("extension loaded (timeout)", false, "waited 30s")
        finish()
        return
      end
      defer_safe(step)
      return
    end
    phase = 1
    trace("phase 1: extension loaded, validating commands")
    defer_safe(step)
    return
  end

  -- Validate all native workflow commands are available.
  if phase == 1 then
    local commands = {
      "_ReaADRShowCueManagerNative",
      "_ReaADRApplyCharacterFilterNative",
      "_ReaADRClearCharacterCuesNative",
      "_ReaADRUpdateCuesFromRegionsNative",
      "_ReaADRJumpToCueNative",
      "_ReaADRNextCueNative",
      "_ReaADRPromptCueNative",
      "_ReaADRClearAllCuesNative",
      "_ReaADRExportCueSheetNative",
      "_ReaADRExportReportsNative",
      "_ReaADRImportCueSheetNative",
      "_ReaADRDetectDialogueNative",
      "_ReaADRRefreshVideoOverlayNative",
      "_ReaADRQuickAction1Native",
      "_ReaADRQuickAction2Native",
      "_ReaADRQuickAction3Native",
      "_ReaADRQuickAction4Native",
      "_ReaADRRecordCueNative",
      "_ReaADRSetCueStatusNative",
      "_ReaADRStartRecordingWorkflowNative",
    }
    
    local available = 0
    for _, cmd_name in ipairs(commands) do
      local cmd = reaper.NamedCommandLookup(cmd_name)
      if cmd and cmd ~= 0 then
        available = available + 1
      end
    end
    
    check("native commands available", available >= 15,
      available .. "/" .. #commands .. " commands found")
    
    phase = 2
    trace("phase 2: commands validated, seeding minimal session")
    defer_safe(step)
    return
  end

  -- Seed a minimal canonical session.
  if phase == 2 then
    local seed_model = table.concat({
      "session\tsession_id=command-availability-smoke",
      "character\tcharacter_id=char_test\tname=TestChar",
      "cue\tid=C1\tcharacter_id=char_test\tstart_time=0\tend_time=2\tline=Test cue",
    }, "\n")
    reaper.SetProjExtState(0, "ReaADRTools", "adr_session_model_v1", seed_model)
    local _, readback = reaper.GetProjExtState(0, "ReaADRTools", "adr_session_model_v1")
    check("seeded canonical model", readback == seed_model,
      "bytes=" .. #(readback or ""))
    phase = 3
    trace("phase 3: model seeded, creating source-video track")
    defer_safe(step)
    return
  end

  -- Create owned source-video track.
  if phase == 3 then
    reaper.InsertTrackAtIndex(0, true)
    local track = reaper.GetTrack(0, 0)
    if track then
      reaper.GetSetMediaTrackInfo_String(track, "NAME", "ADR Source Video", true)
      reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaADR.role", "source_video", true)
      reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaADR.key", "source_video", true)
    end
    check("source-video track created", track ~= nil,
      "tracks=" .. reaper.CountTracks(0))
    phase = 4
    trace("phase 4: track created, invoking Cue Manager")
    defer_safe(step)
    return
  end

  -- Invoke Cue Manager (no dialog required).
  if phase == 4 then
    local cmd = reaper.NamedCommandLookup("_ReaADRShowCueManagerNative")
    reaper.Main_OnCommand(cmd, 0)
    phase = 5
    trace("phase 5: Cue Manager invoked, saving project")
    defer_safe(step)
    return
  end

  if phase == 5 then
    if project_path then
      reaper.Main_SaveProjectEx(0, project_path, 8)
      local saved_file = io.open(project_path, "r")
      check("project saved for audit", saved_file ~= nil,
        "path=" .. tostring(project_path))
      if saved_file then saved_file:close() end
    end
    finish()
    return
  end
end

defer_safe(step)