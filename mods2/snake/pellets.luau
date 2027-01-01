-- The pellets: three hang in the air, each away from the others and from the tail, and a new one comes when one is taken.
local V = vector.create
local magnitude = vector.magnitude

local COUNT = 3
local TAKE = 3           -- metres: this near takes one
local NEAR, FAR = 30, 70 -- a new one, from the quad
local APART = 15         -- from the others, and from where the last was taken
local HOME = 12          -- from the take-off
local OFF_TAIL = 8       -- from the tail as it lies then
local R = 1.2 / 1.35     -- from its middle to its corners; its points are 1.2 m up and down
local PIXEL = 10 / 814   -- and never smaller in the picture than this, for each metre it is away

local gem = assets.model("assets/gem.glb")
local halo = assets.picture("assets/halo.png")
local HIGH = 2.7         -- of the model, for corners 1 m out
local ROOM = 1.2         -- a place is looked for with so much round it, and as the goggles take the model it is
local FITS = ROOM * HIGH / (0.5 * math.sqrt(2 * 2 + 2 * 2 + HIGH * HIGH))   -- so high then
local FACET = 0.5        -- how light the model is between its edges (tools/mods2/make_snake.py)

local pellets = {}
local up = {}            -- { pos, born }
local shown = {}         -- shown[1] is always the nearest: it has the bright colour,
local marks = {}         -- and marks[1] the arrow. A mark is what is flown to and is not seen: the first of them is always
                         -- the first target there is
local halos
local taken_at
local look_at, tries = 0, 0

function pellets.start()
    up, shown, marks, taken_at, look_at, tries = {}, {}, {}, nil, 0, 0
    halos = scene.many(halo, COUNT, { faces_you = true })
    for i = 1, COUNT do
        shown[i] = scene.add(gem, { place = { at = V(0, 0, 20) }, alpha = 0 })
        marks[i] = scene.add(gem, { place = { at = V(0, 0, 20) }, alpha = 0 })
    end
end

local function flat(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2) end

-- The goggles know the field, the play area, the ground and where was flown: they are asked for a place, and it is
-- looked at here. One that will not do is given back, and they are asked for another.
local function look_for_one(tail)
    local round_ = tries >= 12                         -- not found ahead: to any side, and at other distances
    local near, far = NEAR, FAR
    if round_ and rng.unit() < 0.5 then near, far = 12, 45 elseif round_ and rng.unit() < 0.5 then near, far = 50, 120 end
    -- With none up and nowhere clear of the tail, on it: it moves on.
    local any = #up == 0 and tries >= 30
    local thing = scene.add(gem, {
        place = { ahead = { near, far }, spread = if round_ and not field.bounded then 180 else 70, clear_of_home = HOME, clear_of_me = if any then 2 * TAKE else APART },
        alpha = 0, size = FITS,
    })
    local pos = if thing.up then thing.middle else nil
    thing:remove()
    if not pos then return nil, true end               -- there is no place, now
    for _, p in up do if flat(p.pos, pos) < APART then return nil end end
    if flat(pos, drone.pos) < (if any then 2 * TAKE else 0) then return nil end
    if not any and ((taken_at and flat(taken_at, pos) < APART) or tail.near(pos, OFF_TAIL)) then return nil end
    return pos
end

local function off_step(a, b, p)
    local d = b - a
    local l = vector.dot(d, d)
    return magnitude(a + d * (if l > 1e-9 then math.clamp(vector.dot(p - a, d) / l, 0, 1) else 0) - p)
end

-- A picture on, flown from a to drone.pos: how many were taken.
function pellets.fly(a)
    local taken = 0
    for i = #up, 1, -1 do
        if off_step(a, drone.pos, up[i].pos) <= TAKE then
            taken_at = up[i].pos
            table.remove(up, i)
            taken += 1
        end
    end
    return taken
end

function pellets.put_up(tail)
    if #up >= COUNT or field.far or time.now < look_at then return end
    for _ = 1, 2 do                                    -- (each is a question to the goggles)
        local pos, none = look_for_one(tail)
        if pos then
            table.insert(up, { pos = pos, born = time.now })
            tries = 0
            return
        end
        tries += 1
        if none or (#up > 0 and tries >= 40) then
            look_at = time.now + (if field.no_room then 2 else 0.5)
            if #up > 0 then tries = 0 end
            return
        end
    end
end

function pellets.draw()
    local eye, theme = drone.pos, hud.colors
    table.sort(up, function(a, b) return magnitude(a.pos - eye) < magnitude(b.pos - eye) end)
    for i = 1, COUNT do
        local p, g, mark = up[i], shown[i], marks[i]
        if p then
            local d = magnitude(p.pos - eye)
            local grow = math.clamp((time.now - p.born) / 0.25, 0.05, 1)       -- popping up
            local r = math.max(R, PIXEL * d) * grow
            g.pos, g.size = p.pos, HIGH * r
            g.facing = math.deg(time.now * 1.4) + 120 * i
            local colour = if i == 1 then theme.next else theme.next + (theme.after - theme.next) * 0.4
            g.alpha, g.tint = 1, (colour + (theme.text - colour) * 0.15) / FACET   -- (its edges come out near white)
            mark.pos, mark.target = p.pos, true
            local behind = p.pos + (p.pos - eye) / math.max(d, 0.1) * 1.4      -- (its light is behind it)
            halos:put(i, behind, nil, 2 * 2.6 * r)
            halos:paint(i, colour, if i == 1 then 0.55 else 0.4)
        else
            g.alpha, mark.target = 0, false
            halos:hide(i)
        end
    end
end

function pellets.count() return #up end

return pellets
