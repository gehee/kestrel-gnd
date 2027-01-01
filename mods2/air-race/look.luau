-- The pilot's picture, in pixels of one 1920 wide and 1080 high, whatever the goggles have; and small sums that
-- everything drawn here needs.
local V = vector.create
local look = {}

look.LENS = 866                -- how many of them a metre is, one metre off (worked out anew in every picture)

function look.mix(a, b, k) return a + (b - a) * k end

function look.frame()
    local between = math.acos(math.clamp(vector.dot(view.way(0.5, 0.5), view.way(0.55, 0.5)), -1, 1))
    if between > 1e-4 then look.LENS = 0.05 * 1920 / between end
end

-- Where a place is in the picture; nil: not where the lens sees. more: how far out of the picture is still said to be in it.
function look.at(p)
    local _, x, y = view.sees(p)
    if not x then return nil, nil end
    return x * 1920, y * 1080
end
function look.inside(x, y, more) return x ~= nil and x >= -more and y >= -more and x <= 1920 + more and y <= 1080 + more end

-- The place behind a pixel, d metres off.
function look.behind(x, y, d) return drone.pos + view.way(math.clamp(x / 1920, -1, 2), math.clamp(y / 1080, -1, 2)) * d end

-- Which way a line goes: facing and pitch, in degrees.
function look.way(d)
    local flat = math.sqrt(d.x * d.x + d.y * d.y)
    return math.deg(math.atan2(d.x, d.y)), math.deg(math.atan2(d.z, flat))
end

-- Facing, pitch and roll of a thing whose front looks at the pilot and which is upright in the picture.
function look.upright()
    local nose = -view.way(0.5, 0.5)
    local up = vector.normalize(view.way(0.5, 0.4) - view.way(0.5, 0.6))
    local facing, pitch = look.way(nose)
    return facing, pitch, math.deg(math.atan2(-vector.cross(nose, up).z, up.z))
end

-- The longest side of a model as it is in its file: what "size" is to be for the model as it was made.
function look.side(m) return math.max(m.length, m.width, m.height) end

-- A thing that is there only while something is to be shown: made when it is, taken away when not.
-- of: the model; so a slot can have another one from one picture to the next.
function look.put(slots, key, of, options)
    local had = slots[key]
    if had and had.of == of then return had.thing end
    if had then had.thing:remove() end
    local thing = scene.add(of, options)
    slots[key] = { of = of, thing = thing }
    return thing
end
function look.drop(slots, key)
    local had = slots[key]
    if had then
        had.thing:remove()
        slots[key] = nil
    end
end

return look
