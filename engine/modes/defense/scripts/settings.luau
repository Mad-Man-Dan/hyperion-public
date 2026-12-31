-- what the Game Mode tab says under each setting, and what a setting works out to on the map
-- the lobby has chosen. mod.json's settings name these.
--
-- effect(v, values) is the sentence under the control; read(v, map) is what the map read gives
-- for the choice, before it is taken; shown(values) greys a setting another has made
-- meaningless; preview(values, map) gives the shapes drawn over the map beside the settings.
-- They run in the set-up, not in a game, so they read the map and nothing else. A sentence is
-- a key of lang/<language>.json, or {text = key, values = {...}}, so it shows in the player's
-- language.

LS = LS or {}

local S = "mode/defense/setting/"

function LsEffectDifficulty(v, values)
  return { text = S .. "difficulty/effect/" .. v,
    values = { "mode/defense/ai/" .. LS.levelOf(v).ai } }
end

function LsEffectPerimeter(v, values)
  return S .. "perimeter/effect/" .. ((v == "tight" or v == "wide") and v or "standard")
end

-- what the read gives on the map the lobby has: the radius in tiles and how many gates. It is
-- the same measurement the generator makes for the game (LS.ringFor, LS.gatesOn), so the tab
-- and the game agree.
function LsReadPerimeter(v, map)
  if map == nil or map.starts == nil or #map.starts < 2 then return "" end
  local home = map.starts[1]
  local far, fd = map.starts[2], -1
  for i = 2, #map.starts do
    local s = map.starts[i]
    local dx, dy = s.x - home.x, s.y - home.y
    local d = dx * dx + dy * dy
    if d > fd then far, fd = s, d end
  end
  local r = LS.ringFor(map, home, far, v)
  local gates = LS.gatesOn(map, r, far)
  local air = #gates == 1 and gates[1].air
  return { text = S .. "perimeter/read/" .. (air and "air" or (#gates == 1 and "one" or "many")),
    values = { r.tiles, #gates } }
end

function LsEffectAlliesPerimeter(v, values)
  return S .. "allies_perimeter/effect/" .. (v == "each" and "each" or "shared")
end

-- with one player there is nothing to share
function LsShownAlliesPerimeter(values)
  return (values.players or 1) > 1
end

function LsEffectPush(v, values)
  return S .. "push/effect/" .. (v and "on" or "off")
end

-- the wave a run starts at is for trying a wave without playing up to it, so the tab never
-- shows it: it is set from the command line (--mode-settings start_wave=12) or by a tool
function LsShownStartWave(values)
  return false
end

-- Elites is one dial over two things, which the text has to say plainly or a player will read
-- it as a count. Nothing about which elites ride is a choice any more: every one is rolled.
function LsEffectElites(v, values)
  local pct = math.floor(tonumber(v) or 100)
  if pct <= 0 then return S .. "elites/effect/none" end
  if pct == 100 then return S .. "elites/effect/base" end
  return { text = S .. "elites/effect/" .. (pct < 100 and "fewer" or (pct < 150 and "more" or "most")),
    values = { pct } }
end

function LsEffectUniqueGroups(v, values)
  local pct = math.floor(tonumber(v) or 0)
  if pct <= 0 then return S .. "unique_groups/effect/none" end
  return { text = S .. "unique_groups/effect/" .. (pct < 60 and "some" or "most"), values = { pct } }
end

-- ---------------------------------------------------------------------------------------------
-- the picture beside the settings: the perimeter as this map and these settings give it, so a
-- player sees which ground is theirs, and whether the allies hold one line together or one
-- each, without starting a game. Lengths are map pixels, 32 to a tile.
--
-- It is drawn and nothing else: the simulation never reads it, it is in no record, and a game
-- plays the same whatever this gives back. It is still worked out by the call the game itself
-- uses, LS.ringsFor, so the picture is the ground and not an impression of it.

-- the line, the band just outside it where a unit is warned, and the base the waves come from
local EDGE_COLOUR, BAND_COLOUR, FOE_COLOUR = 0xffd166, 0xffb347, 0xe0453a

function LsPreview(values, map)
  if map == nil or map.starts == nil or #map.starts < 2 then return {} end

  -- the enemy base is the start farthest from the first, which is how the run picks it when no
  -- slot is marked as the mode's own. The set-up knows no seating, so this is the usual case
  -- and not a promise: a game whose enemy sits elsewhere draws its perimeter elsewhere.
  local home = map.starts[1]
  local foe, fd = nil, -1
  for i = 2, #map.starts do
    local st = map.starts[i]
    local dx, dy = st.x - home.x, st.y - home.y
    local d = dx * dx + dy * dy
    if d > fd then foe, fd = st, d end
  end
  if foe == nil then return {} end

  -- the count leaves out the seat this mode claims for its own enemy, so it is the players
  -- holding a line and the homes are that many, taken in the map's own order of starts. A game
  -- seating no computer at all is the one case it runs over: the run would give the farthest
  -- person's start to the enemy, and the picture draws a ring there as well.
  local want = math.max(1, values.players or 1)
  local homes = {}
  for i = 1, #map.starts do
    local st = map.starts[i]
    if st ~= foe and #homes < want then homes[#homes + 1] = st end
  end

  local shared = (values.allies_perimeter or "shared") == "shared" or #homes == 1
  local rings = LS.ringsFor(map, homes, foe, values.perimeter or "standard", shared)

  local out = {}
  for i = 1, #rings do
    local r = rings[i]
    -- the band first, so the edge is drawn over it
    out[#out + 1] = { shape = "ring", x = r.x, y = r.y,
      r = (r.tiles + LS.BAND_TILES) * 32,
      colour = BAND_COLOUR, edge = 0.4, width = 24, dash = 96 }
    out[#out + 1] = { shape = "ring", x = r.x, y = r.y, r = r.tiles * 32,
      colour = EDGE_COLOUR, edge = 0.95, width = 48 }
  end

  -- where the waves come from
  out[#out + 1] = { shape = "circle", x = foe.x, y = foe.y, r = 5 * 32,
    colour = FOE_COLOUR, fill = 0.3, edge = 0.9, width = 32 }
  return out
end

