-- How high the playground stands: the option HEIGHT, or what the pilot's button chose since. That is kept, and holds
-- until the option is changed.
local height = {}

local LEAST, MOST, STEP = 30, 60, 10           -- as in mod.json
local TOP, LID = 26, 22                        -- the stations' own heights are for a tower so high; with its fourth ring left out, for this

local function chosen()
    if saved.height and saved.menu == settings.height then return saved.height end
    return settings.height or LEAST
end

-- With the choice at h: so much higher than its own height each station stands. As much as there is room for under the
-- ceiling, all by the same. Not in a room.
local function lift(h)
    if field.indoor then return 0 end
    return math.clamp(h - TOP, 0, math.max(0, field.top - TOP))
end
function height.lift() return lift(chosen()) end

-- Is there room for the tower's fourth ring?
function height.tall() return field.top >= TOP end
height.lid = LID

-- The next choice that stands at another height here, after the last the first again. false: under this ceiling there is none.
function height.next()
    local h, now = chosen(), height.lift()
    for _ = 1, (MOST - LEAST) // STEP do
        h = if h + STEP > MOST then LEAST else h + STEP
        if math.abs(lift(h) - now) > 0.5 then
            saved.height, saved.menu = h, settings.height
            return true
        end
    end
    return false
end

-- The option was changed: the button's choice is over.
function height.menu()
    if saved.menu ~= settings.height then saved.height, saved.menu = nil, nil end
end

return height
