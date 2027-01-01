-- What Lockdown is drawn with: its models, the skin of its machines, and its soft lights.
local V = vector.create
local Camera = require("camera")

local Look = {}
Look.RED, Look.HOT, Look.ORANGE = V(1, 0.16, 0.06), V(1, 0.85, 0.70), V(1, 0.42, 0.10)
Look.JET, Look.BOLT = V(0.25, 0.60, 1), V(0.35, 0.80, 1)
Look.WHITE, Look.QUIET, Look.GROUND = V(0.95, 0.97, 1), V(0.35, 0.38, 0.42), V(0.07, 0.10, 0.14)

Look.model = {
    scout = assets.model("assets/scout.glb"),
    warden = assets.model("assets/warden.glb"),
    overseer = assets.model("assets/overseer.glb"),
}
Look.wreck = {                                      -- the same, falling apart
    scout = assets.model("assets/scout_down.glb"),
    warden = assets.model("assets/warden_down.glb"),
    overseer = assets.model("assets/overseer_down.glb"),
}
Look.gun = assets.model("assets/gun.glb")
Look.hurt = assets.model("assets/hurt.glb")
Look.glow = assets.model("assets/glow.glb")

-- Armour, lit from over the pilot's shoulder with a cold light from behind along its edges. eye: the way to the pilot; key: the
-- way to the light (Look.key: the same for all of a machine, so it is not worked out for every place of the picture);
-- hot: how much it glows from a hit. What is alight by itself has its place in the texture past 4.
local LIT = [[
    vec3 armour(vec3 n) {
        float d = dot(n, key), v = dot(n, eye), e = 1.0 - abs(v);
        float h = max(0.0, 0.6 * (d + v));
        h *= h; h *= h; h *= h;
        vec3 light = vec3(0.24) + vec3(0.95, 0.92, 0.86) * max(0.0, d) + vec3(0.19, 0.30, 0.44) * max(0.0, 0.62 * (n.y * eye.x - n.x * eye.y) - 0.78 * v);
        return base.rgb * light + vec3(0.35, 0.34, 0.31) * (h * h * h) + vec3(0.12, 0.19, 0.28) * (e * e * e);
    }
]]
Look.armour = assets.shader({
    pixel = LIT .. [[
        vec4 color(vec2 uv, vec3 normal, float time) {
            if (uv.x > 4.0) return base;
            return vec4(mix(armour(normal), vec3(1.0, 0.85, 0.70), hot), 1.0);
        }
    ]],
    values = { eye = V(0, 1, 0), key = V(0, 0, 1), hot = 0 },
})
-- The same while it comes: a front of light goes over it from one side to the other, and what is behind it is there.
-- from: where the front is, metres to the side of its middle; soft: how long its slope is.
Look.coming = assets.shader({
    pixel = LIT .. [[
        vec4 color(vec2 uv, vec3 normal, float time) {
            float x = (from + place.x) / soft;
            float light = 0.8 * clamp(x * 3.0, 0.0, 1.0) * clamp((1.6 - x) * 0.8, 0.0, 1.0);
            vec3 c = uv.x > 4.0 ? base.rgb : armour(normal);
            return vec4(mix(c, vec3(0.25, 0.60, 1.0), light), clamp(x, 0.0, 1.0));
        }
    ]],
    values = { eye = V(0, 1, 0), key = V(0, 0, 1), from = 0, soft = 1 },
    see_through = true,
})
function Look.key(eye)
    local r = vector.normalize(V(-eye.y, eye.x, 0))
    return 0.8 * vector.cross(eye, r) - 0.45 * r + 0.4 * eye
end

-- How large a thing has to be, for so many metres to one of its file.
function Look.size(model, metres)
    return metres * math.max(model.length, model.width, model.height)
end

function Look.ease(x)
    x = math.clamp(x, 0, 1)
    return x * x * (3 - 2 * x)
end

-- Soft lights, each with a number of its own.
local LIGHTS = 52
local lights
function Look.start()
    lights = scene.many(Look.glow, LIGHTS)
end
-- r: metres; nearer: so much towards the pilot, as large in the picture as it would be at its place.
function Look.light(i, at, r, color, alpha, nearer)
    if alpha <= 0.01 or r <= 0.005 then lights:hide(i) return end
    local to = Camera.eye - at
    local d = vector.magnitude(to)
    if d < 0.3 then lights:hide(i) return end
    local by = math.min(nearer or 0, 0.6 * d)
    to /= d
    local facing, pitch = Camera.turned(to, V(0, 0, 1))
    lights:put(i, at + to * by, facing, 2 * r * (1 - by / d), pitch, 0)
    lights:paint(i, color, math.min(1, alpha))
end
function Look.dark(i) lights:hide(i) end

return Look
