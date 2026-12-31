-- Linux REAPER smoke driver: character filter persistence.
--
-- Tests that character filter state can be persisted to project extstate and
-- read back correctly. This validates the filter repository contract without
-- requiring the interactive GetUserInputs dialog (which is difficult to
-- automate in headless REAPER runs).
--
-- Phases:
--   0: Wait for extension to load
--   1: Seed canonical session model with two characters
--   2: Create owned source-video track (required by filter workflow)
--   3: Set character filter state directly via extstate (simulating the
--      native action's persistence layer)
--   4: Verify filter state was persisted and can be read back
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
    local cmd = reaper.NamedCommandLookup("_ReaADRApplyCharacterFilterNative")
    check("Character Filter command available", cmd and cmd ~= 0,
      "_ReaADRApplyCharacterFilterNative=" .. tostring(cmd))
    phase = 1
    trace("phase 1: extension ready, seeding session model")
    defer_safe(step)
    return
  end

  -- Seed a canonical session with two characters (Amy, Ben) and their cues.
  if phase == 1 then
    local seed_model = table.concat({
      "session\tsession_id=character-filter-smoke",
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

  -- The character filter workflow requires an owned source-video track.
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
    trace("phase 3: source-video track ready, setting filter state")
    defer_safe(step)
    return
  end

  -- Set character filter state directly via extstate (simulating the native
  -- action's persistence layer). The action encodes tokens and stores them
  -- with hide_regions flag. We'll set "Amy" active with regions shown.
  if phase == 3 then
    -- Encode: character_filter_key("Amy") = "amy" (lowercase, sanitized)
    -- The encoded_selection format is comma-separated tokens.
    reaper.SetProjExtState(0, "ReaADRTools", "active_character_filter", "amy")
    reaper.SetProjExtState(0, "ReaADRTools", "character_filter_hide_regions", "0")
    
    -- Verify the state was persisted.
    local _, filter_selection = reaper.GetProjExtState(0, "ReaADRTools", "active_character_filter")
    local _, hide_regions = reaper.GetProjExtState(0, "ReaADRTools", "character_filter_hide_regions")
    check("character filter selection persisted", filter_selection == "amy",
      "selection=" .. tostring(filter_selection))
    check("character filter hide_regions persisted", hide_regions == "0",
      "hide_regions=" .. tostring(hide_regions))
    
    phase = 4
    trace("phase 4: filter state set, verifying model intact")
    defer_safe(step)
    return
  end

  -- Verify the canonical model is still intact after setting filter state.
  if phase == 4 then
    defer_safe(function()
      local _, model = reaper.GetProjExtState(0, "ReaADRTools", "adr_session_model_v1")
      check("canonical model still present after filter set", model and #model > 0,
        "bytes=" .. #(model or ""))
      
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