-- Throwaway spike (loop-counted / loop-from-in-point slice).
-- Measures the audible seam of a host-driven loop on a plain OBS Media Source,
-- and confirms whether NATIVE looping fires media_ended per loop.
-- Does NOT touch spectra. Load in OBS: Tools -> Scripts -> +, pick this file.
--
-- Usage:
--   1. Add a Media Source to a scene, point it at an audio (or video) file.
--   2. Load this script, pick that source in the dropdown, set the in-point (ms).
--   3. Press one of the test buttons and listen at the loop boundary.
--   4. Read the log written next to this script: spike_loop_seam.log
--
-- Test modes:
--   A restart+seek : on media_ended -> media_restart + media_set_time(in_point)
--   B seek+resume  : on media_ended -> media_set_time(in_point) + play_pause(false)
--   NATIVE looping : looping=true, just log every media_ended (expect: none per loop)

obs = obslua

local LOG = script_path() .. "spike_loop_seam.log"

local g = {
  source_name = "",
  in_point = 0,
  mode = nil,          -- "A", "B", or "NATIVE"
  connected = false,
  t_end_ns = nil,      -- os_gettime_ns at last media_ended
  loops = 0,
  awaiting_resume = false,
}

local function now_ns()
  if obs.os_gettime_ns then return obs.os_gettime_ns() end
  return math.floor(os.clock() * 1e9)
end

local function logline(msg)
  local line = "[" .. os.date("%H:%M:%S") .. "] " .. msg
  print(line)
  local f = io.open(LOG, "a")
  if f then f:write(line .. "\n"); f:close() end
end

local function get_source()
  if g.source_name == "" then return nil end
  return obs.obs_get_source_by_name(g.source_name) -- caller releases
end

local function set_looping(source, value)
  local settings = obs.obs_source_get_settings(source)
  obs.obs_data_set_bool(settings, "looping", value)
  -- keep the last frame instead of a black flash when we drive the loop ourselves
  obs.obs_data_set_bool(settings, "clear_on_media_end", false)
  obs.obs_data_set_bool(settings, "restart_on_activate", false)
  obs.obs_source_update(source, settings)
  obs.obs_data_release(settings)
end

function on_media_ended(cd)
  g.loops = g.loops + 1
  if g.mode == "NATIVE" then
    logline("NATIVE: media_ended FIRED (loop #" .. g.loops .. ") -- native looping DID give a per-loop hook")
    return
  end
  g.t_end_ns = now_ns()
  g.awaiting_resume = true
  local source = get_source()
  if not source then return end
  if g.mode == "A" then
    obs.obs_source_media_restart(source)
    obs.obs_source_media_set_time(source, g.in_point)
  elseif g.mode == "B" then
    obs.obs_source_media_set_time(source, g.in_point)
    obs.obs_source_media_play_pause(source, false)
  end
  obs.obs_source_release(source)
  logline("media_ended (loop #" .. g.loops .. ") -> mode " .. tostring(g.mode) .. " restart/seek issued")
end

function poll_resume()
  if not g.awaiting_resume or g.t_end_ns == nil then return end
  local source = get_source()
  if not source then return end
  local state = obs.obs_source_media_get_state(source)
  local t = obs.obs_source_media_get_time(source)
  obs.obs_source_release(source)
  if state == obs.OBS_MEDIA_STATE_PLAYING and t >= g.in_point and t < g.in_point + 2000 then
    local seam_ms = (now_ns() - g.t_end_ns) / 1e6
    g.awaiting_resume = false
    logline(string.format("RESUMED at t=%dms  ->  seam ~= %.1f ms (poll granularity ~5ms)", t, seam_ms))
  end
end

local function connect_signal(source)
  if g.connected then return end
  local sh = obs.obs_source_get_signal_handler(source)
  obs.signal_handler_connect(sh, "media_ended", on_media_ended)
  g.connected = true
end

local function disconnect_signal(source)
  if not g.connected then return end
  local sh = obs.obs_source_get_signal_handler(source)
  obs.signal_handler_disconnect(sh, "media_ended", on_media_ended)
  g.connected = false
end

local function start(mode)
  local source = get_source()
  if not source then
    logline("no source selected named '" .. tostring(g.source_name) .. "'")
    return
  end
  g.mode = mode
  g.loops = 0
  g.awaiting_resume = false
  set_looping(source, mode == "NATIVE")
  connect_signal(source)
  obs.obs_source_media_restart(source)
  if mode ~= "NATIVE" and g.in_point > 0 then
    obs.obs_source_media_set_time(source, g.in_point)
  end
  obs.obs_source_release(source)
  logline("=== START mode " .. mode .. " on '" .. g.source_name .. "' in_point=" .. g.in_point .. "ms ===")
end

local function stop_all()
  local source = get_source()
  if source then
    disconnect_signal(source)
    obs.obs_source_media_stop(source)
    obs.obs_source_release(source)
  end
  g.mode = nil
  g.awaiting_resume = false
  logline("=== STOP (total loops observed: " .. g.loops .. ") ===")
end

-- ---- OBS script hooks ----

function start_a(props, prop) start("A"); return true end
function start_b(props, prop) start("B"); return true end
function start_native(props, prop) start("NATIVE"); return true end
function stop_cb(props, prop) stop_all(); return true end

function script_properties()
  local props = obs.obs_properties_create()
  local p = obs.obs_properties_add_list(props, "source_name", "Media Source",
    obs.OBS_COMBO_TYPE_EDITABLE, obs.OBS_COMBO_FORMAT_STRING)
  local sources = obs.obs_enum_sources()
  if sources ~= nil then
    for _, src in ipairs(sources) do
      local sid = obs.obs_source_get_unversioned_id(src)
      if sid == "ffmpeg_source" then
        local name = obs.obs_source_get_name(src)
        obs.obs_property_list_add_string(p, name, name)
      end
    end
    obs.source_list_release(sources)
  end
  obs.obs_properties_add_int(props, "in_point", "In-point (ms)", 0, 3600000, 10)
  obs.obs_properties_add_button(props, "start_a", "Start A: restart+seek", start_a)
  obs.obs_properties_add_button(props, "start_b", "Start B: seek+resume", start_b)
  obs.obs_properties_add_button(props, "start_native", "Start NATIVE looping (expect no per-loop media_ended)", start_native)
  obs.obs_properties_add_button(props, "stop", "Stop", stop_cb)
  return props
end

function script_update(settings)
  g.source_name = obs.obs_data_get_string(settings, "source_name")
  g.in_point = obs.obs_data_get_int(settings, "in_point")
end

function script_description()
  return "Spike: measure the loop seam on a plain Media Source and confirm native-looping " ..
         "media_ended behavior. Writes spike_loop_seam.log next to the script. Does not touch spectra."
end

function script_load(settings)
  obs.timer_add(poll_resume, 5)
  logline("spike loaded; log at " .. LOG)
end

function script_unload()
  obs.timer_remove(poll_resume)
  local source = get_source()
  if source then
    disconnect_signal(source)
    obs.obs_source_release(source)
  end
end
