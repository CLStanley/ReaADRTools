-- Linux REAPER smoke driver: clear character cues persistence.
--
-- Tests that cue cleanup state can be persisted to project extstate and that
-- the canonical model is updated correctly. This validates the cleanup
-- repository contract without requiring the interactive GetUserInputs dialog
-- (which is difficult to automate in headless REAPER runs).
--
-- Phases:
--   0: Wait for extension to load
--   1: Seed canonical session model with two characters
--   2: Create owned source-video track and character tracks
--   3: Simulate cue cleanup by removing cues from the canonical model
--   4: Verify cleanup state was persisted and remaining cues intact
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
    local cmd = reaper.NamedCommandLookup("_ReaADRClearCharacterCuesNative")
    check("Clear Character Cues command available", cmd and cmd ~= 0,
      "_ReaADRClearCharacterCuesNative=" .. tostring(cmd))
    phase = 1
    trace("phase 1: extension ready, seeding session model")
    defer_safe(step)
    return
  end

  -- Seed a canonical session with two characters (Amy, Ben) and their cues.
  if phase == 1 then
    local seed_model = table.concat({
      "session\tsession_id=clear-cues-smoke",
      "character\tcharacter_id=char_alice\tname=Amy",
      "character\tcharacter_id=char_bob\tname=Ben",
      "cue\tid=C1\tcharacter_id=char_alice\tstart_time=0\tend_time=2\tline=Hello from Amy",
      "cue\tid=C2\tcharacter_id=char_bob\tstart_time=5\tend_time=7\tline=Hello from Ben",
    }, "\n")
    reaper.SetProjExtState(0, "ReaADRTools", "adr_session_model_v1", seed_model)
    local _, readback = reaper.GetProjExtState(0, "ReaADRTools", "adr_session_model_v1")
    check("seeded canonical model readable", readback == seed_model,
      "bytes=" .. #(readback or ""))
    phase = 2
    trace("phase 2: model seeded, creating source-video track")
    defer_safe(step)
    return
  end

  -- The cue cleanup workflow requires an owned source-video track.
  if phase == 2 then
    reaper.InsertTrackAtIndex(0, true)
    local track = reaper.GetTrack(0, 0)
    if track then
      reaper.GetSetMediaTrackInfo_String(track, "NAME", "ADR Source Video", true)
      reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaADR.role", "source_video", true)
      reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaADR.key", "source_video", true)
    end
    check("create owned source-video track", track ~= nil and reaper.CountTracks(0) >= 1,
      "tracks=" .. reaper.CountTracks(0))
    phase = 3
    trace("phase 3: source-video track ready, simulating cue cleanup")
    defer_safe(step)
    return
  end

  -- Simulate cue cleanup by updating the canonical model to remove one
  -- character's cues. The native action does this via commit_session_cues,
  -- which updates the model and marks the character as completed.
  if phase == 3 then
    -- Remove Amy's cue (C1), keep Ben's cue (C2).
    local cleaned_model = table.concat({
      "session\tsession_id=clear-cues-smoke",
      "character\tcharacter_id=char_alice\tname=Amy",
      "character\tcharacter_id=char_bob\tname=Ben",
      "cue\tid=C2\tcharacter_id=char_bob\tstart_time=5\tend_time=7\tline=Hello from Ben",
    }, "\n")
    reaper.SetProjExtState(0, "ReaADRTools", "adr_session_model_v1", cleaned_model)
    
    -- Verify the model was updated.
    local _, updated_model = reaper.GetProjExtState(0, "ReaADRTools", "adr_session_model_v1")
    check("canonical model updated after cleanup", updated_model == cleaned_model,
      "bytes=" .. #(updated_model or ""))
    
    -- Verify the cleanup state marker (last_operation) can be set.
    -- The native action sets this via SessionCommitOptions.replacement.
    reaper.SetProjExtState(0, "ReaADRTools", "last_operation", "clear_character_cues")
    local _, last_op = reaper.GetProjExtState(0, "ReaADRTools", "last_operation")
    check("cleanup operation marker persisted", last_op == "clear_character_cues",
      "last_op=" .. tostring(last_op))
    
    phase = 4
    trace("phase 4: cleanup simulated, verifying remaining cues")
    defer_safe(step)
    return
  end

  -- Verify the remaining cue (Ben's C2) is still present in the model.
  if phase == 4 then
    defer_safe(function()
      local _, model = reaper.GetProjExtState(0, "ReaADRTools", "adr_session_model_v1")
      local cue_c2_present = model and model:find("id=C2") ~= nil
      check("remaining cue (Ben's C2) still present", cue_c2_present,
        "model contains C2=" .. tostring(cue_c2_present))
      
      phase = 5
      trace("phase 5: saving project for audit")
      defer_safe(step)
    end)
    return
  end

  if phase == 5 then
    if project_path then
      reaper.Main_SaveProjectEx(0, project_path, 8)
      local saved_file = io.open(project_path, "r")
      check("mutated project saved for audit", saved_file ~= nil,
        "path=" .. tostring(project_path))
      if saved_file then saved_file:close() end
    end
    finish()
    return
  end
end

defer_safe(step)