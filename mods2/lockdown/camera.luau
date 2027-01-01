-- Where the pilot looks, and what is where in the picture. Its measure here: lines of a picture 1080 high, from its middle,
-- x to the right and y down.
-- What lies on the picture (the gun, the sight, the arrows) is put up with in_view: its place is the camera's own, x to the
-- right, y ahead, z up, and it stays with the picture without lag.
local V, dot, cross, unit = vector.create, vector.dot, vector.cross, vector.normalize

local Camera = {}
Camera.lens, Camera.half_w, Camera.half_h = 780, 960, 540       -- lens: so many lines a radian takes in the middle
Camera.eye, Camera.ahead, Camera.right, Camera.up, Camera.level = V(0, 0, 0), V(0, 1, 0), V(1, 0, 0), V(0, 0, 1), 0

-- What the lens sees: the goggles have it, and it may be another in the next flight.
function Camera.measure()
    local function wide(a, b) return math.acos(math.clamp(dot(unit(a), unit(b)), -1, 1)) end
    local w = wide(view.at(0.48, 0.5, 1), view.at(0.52, 0.5, 1))
    local h = wide(view.at(0.5, 0.48, 1), view.at(0.5, 0.52, 1))
    if w < 1e-3 or h < 1e-3 then return end
    Camera.lens, Camera.half_w = 0.04 * 1080 / h, 540 * w / h
end

-- At the start of each picture.
function Camera.look()
    local ahead = drone.forward
    local right = unit(drone.right - ahead * dot(drone.right, ahead))
    local up = cross(right, ahead)
    Camera.eye, Camera.ahead, Camera.right, Camera.up = drone.pos, ahead, right, up
    -- Most of the way up from level to where the camera looks, radians: a quad that stands in the air sees it there.
    local tilt = math.atan2(-dot(drone.nose, up), dot(drone.nose, ahead))
    Camera.level = 0.6 * math.clamp(tilt, 0, math.rad(30))
end

-- For a thing with in_view: the place so many metres off, through a place of the picture.
function Camera.at(x, y, d)
    return view.at(math.clamp(0.5 + x / (2 * Camera.half_w), -1, 2), math.clamp(0.5 + y / (2 * Camera.half_h), -1, 2), d)
end
-- A way in the world as the camera has it, and a place of the camera's in the world.
function Camera.own(way) return V(dot(way, Camera.right), dot(way, Camera.ahead), dot(way, Camera.up)) end
function Camera.world(p) return Camera.eye + Camera.right * p.x + Camera.ahead * p.y + Camera.up * p.z end

-- Where a place in the world is in the picture; it may be outside of it. nil: behind the camera.
function Camera.find(at)
    local _, x, y = view.sees(at)
    if not x then return nil end
    return (2 * x - 1) * Camera.half_w, (2 * y - 1) * Camera.half_h
end

function Camera.sees(at, margin)
    local x, y = Camera.find(at)
    return x ~= nil and math.abs(x) <= Camera.half_w - margin and math.abs(y) <= Camera.half_h - margin
end

-- How a thing is turned that faces along f, with its upper side towards u: facing, pitch and roll, degrees.
function Camera.turned(f, u)
    local across = math.sqrt(f.x * f.x + f.y * f.y)
    local facing = if across > 1e-6 then math.atan2(f.x, f.y) else 0
    local r0 = V(math.cos(facing), -math.sin(facing), 0)
    return math.deg(facing), math.deg(math.atan2(f.z, across)), math.deg(math.atan2(dot(u, r0), dot(u, cross(r0, f))))
end

function Camera.turn(thing, f, u)
    thing.facing, thing.pitch, thing.roll = Camera.turned(f, u)
end

return Camera
