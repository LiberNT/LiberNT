-- PROJECT:     LiberNT API tests
-- LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
-- PURPOSE:     Stop OBS after it encodes the test frames.
-- COPYRIGHT:   Copyright 2026 LiberNT

local obs = obslua
local stopping = false

function script_tick()
    if stopping or not obs.obs_frontend_recording_active() then return end
    local output = obs.obs_frontend_get_recording_output()
    if not output then return end
    local frames = obs.obs_output_get_total_frames(output)
    obs.obs_output_release(output)
    if frames >= 20 then
        stopping = true
        obs.obs_frontend_recording_stop()
    end
end

function script_load()
    obs.obs_frontend_add_event_callback(function(event)
        if stopping and event == obs.OBS_FRONTEND_EVENT_RECORDING_STOPPED then
            local file = assert(io.open(script_path() .. "obs-result/finished.txt", "w"))
            file:write(obs.obs_frontend_get_last_recording(), "\n")
            file:close()
        end
    end)
end
