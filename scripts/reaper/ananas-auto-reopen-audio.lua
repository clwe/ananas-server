-- Reopens REAPER's audio device when the time authority (a USB audio device)
-- has been plugged in again. REAPER loses the device when it's unplugged, and
-- doesn't take it back by itself. macOS only.
--
-- Run it once to switch it on, again to switch it off. To start it with
-- REAPER, put this line in Scripts/__startup.lua, in REAPER's resource folder:
--   dofile("/path/to/ananas-auto-reopen-audio.lua")
--
-- It only does something if the device was plugged in anew while the audio is
-- down: audio that was closed on purpose stays closed, and so does another
-- device. While the audio is running, no commands are run, as starting a
-- process can interrupt it.

local USB_DEVICE = "Teensy Ananas"
-- Says what it does in REAPER's console.
local VERBOSE = false

local CHECK_INTERVAL = 1.0   -- seconds
local SETTLE_TIME = 2.0      -- after plugging in, until macOS lists it as an audio device
local RETRY_INTERVAL = 3.0
local MAX_ATTEMPTS = 5
local STALL_TIME = 1.5       -- playing, but the position doesn't move

local known_session          -- of the device as last used; nil if it wasn't there
local new_session            -- plugged in anew
local open_time              -- when to (re)open the audio device
local attempts = 0
local next_check = 0
local last_position, last_move_time
local was_up = false

local function log(text)
  if VERBOSE then reaper.ShowConsoleMsg("[reopen audio] " .. text .. "\n") end
end

-- A number that macOS gives a USB device each time it's plugged in; nil if
-- it's not connected.
local function get_session()
  local command = '/usr/sbin/ioreg -r -c IOUSBHostDevice -n "' .. USB_DEVICE .. '" -d 1 -l -w0'
  local result = reaper.ExecProcess(command, 1000)
  return result and result:match('"sessionID" = (%d+)')
end

-- The output device that's open; nil if none is.
local function get_device()
  local is_open, name = reaper.GetAudioDeviceInfo("IDENT_OUT", "")
  if is_open and name ~= "" then return name end
end

-- Playing without getting anywhere: REAPER may not have noticed that the
-- device is gone.
local function is_stalled(now)
  if reaper.GetPlayState() & 1 == 0 then
    last_position = nil
    return false
  end
  local position = reaper.GetPlayPosition()
  if position ~= last_position then
    last_position, last_move_time = position, now
    return false
  end
  return now - last_move_time > STALL_TIME
end

local function reopen()
  attempts = attempts + 1
  log("reopening the audio device, attempt " .. attempts)
  reaper.Audio_Quit()
  reaper.Audio_Init()
  last_position = nil
end

local function check(now)
  local stalled = is_stalled(now)
  local device = get_device()
  -- Another device is none of our business.
  if device and not device:find(USB_DEVICE, 1, true) then return end

  if device and reaper.Audio_IsRunning() ~= 0 and not stalled then
    if not was_up then log("audio is running") end
    -- Also if it came back by itself, or by hand.
    if new_session then known_session = new_session end
    was_up, new_session, open_time, attempts = true, nil, nil, 0
    return
  end

  if was_up then log("audio is down") end
  was_up = false

  local session = get_session()
  if not session then
    -- Whatever comes next is new.
    known_session, new_session, open_time, attempts = nil, nil, nil, 0
    return
  end

  if session ~= known_session and session ~= new_session then
    log(USB_DEVICE .. " is connected")
    new_session, open_time, attempts = session, now + SETTLE_TIME, 0
  end

  if new_session and open_time and now >= open_time and attempts < MAX_ATTEMPTS then
    reopen()
    open_time = now + RETRY_INTERVAL
    if attempts == MAX_ATTEMPTS then
      log("giving up, until it's plugged in again")
      known_session, new_session, open_time = session, nil, nil
    end
  end
end

local function loop()
  local now = reaper.time_precise()
  if now >= next_check then
    next_check = now + CHECK_INTERVAL
    check(now)
  end
  reaper.defer(loop)
end

-- Audio that's down at the start may be so on purpose.
known_session = get_session()

-- Shows in the action list whether it's on; running it again ends it. (Older
-- versions of REAPER ask.)
if reaper.set_action_options then
  reaper.set_action_options(1 | 4)
  reaper.atexit(function() reaper.set_action_options(8) end)
end

log("on")
loop()
