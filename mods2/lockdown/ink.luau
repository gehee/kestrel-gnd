-- Line work: small flat shapes in a plane, x to the right and y down as in a picture, made into one shape of the world
-- that faces away from who looks at it. One "ink" is one assets.mesh, drawn anew only when it changes.
local V = vector.create

local Ink = {}
Ink.__index = Ink

-- unit: how many of the shape's own metres a figure given to it is.
function Ink.new(unit)
    local self = setmetatable({ unit = unit or 1, corners = {}, faces = {}, colors = {} }, Ink)
    self:quad(0, 0, 0.01, 0, 0.01, 0.01, 0, 0.01, V(1, 1, 1))      -- (a shape has something in it)
    self.mesh = assets.mesh(self.corners, self.faces, { colors = self.colors, unlit = true })
    return self
end

function Ink:clear()
    self.corners, self.faces, self.colors = {}, {}, {}
end

-- Its corners in turn round it. near: so much nearer to who looks.
function Ink:quad(x0, y0, x1, y1, x2, y2, x3, y3, color, near)
    local c, f, n, u = self.corners, self.faces, #self.corners, self.unit
    local y = -(near or 0) * u
    c[n + 1], c[n + 2], c[n + 3], c[n + 4] = V(x0 * u, y, -y0 * u), V(x1 * u, y, -y1 * u), V(x2 * u, y, -y2 * u), V(x3 * u, y, -y3 * u)
    local k = self.colors
    k[n + 1], k[n + 2], k[n + 3], k[n + 4] = color, color, color, color
    local m = #f
    f[m + 1], f[m + 2], f[m + 3], f[m + 4], f[m + 5], f[m + 6] = n + 1, n + 2, n + 3, n + 1, n + 3, n + 4
end

function Ink:rect(x, y, w, h, color, near)
    self:quad(x, y, x + w, y, x + w, y + h, x, y + h, color, near)
end

function Ink:stroke(x0, y0, x1, y1, wide, color, near)
    local dx, dy = x1 - x0, y1 - y0
    local l = math.max(1e-9, math.sqrt(dx * dx + dy * dy))
    local px, py = -dy / l * wide / 2, dx / l * wide / 2
    self:quad(x0 + px, y0 + py, x1 + px, y1 + py, x1 - px, y1 - py, x0 - px, y0 - py, color, near)
end

-- Part of a circle: degrees, clockwise from the right.
function Ink:arc(x, y, r, from, to, wide, color)
    local n = math.max(1, math.ceil(math.abs(to - from) / 9))
    local a, b = r - wide / 2, r + wide / 2
    local c0, s0 = math.cos(math.rad(from)), math.sin(math.rad(from))
    for i = 1, n do
        local q = math.rad(from + (to - from) * i / n)
        local c1, s1 = math.cos(q), math.sin(q)
        self:quad(x + a * c0, y + a * s0, x + b * c0, y + b * s0, x + b * c1, y + b * s1, x + a * c1, y + a * s1, color)
        c0, s0 = c1, s1
    end
end

-- Figures: strokes in a field 10 wide and 18 high, their corners cut off.
local FIGURES = {
    ["0"] = { { 3, 0, 7, 0, 10, 3, 10, 15, 7, 18, 3, 18, 0, 15, 0, 3, 3, 0 } },
    ["1"] = { { 2, 3.5, 6, 0, 6, 18 } },
    ["2"] = { { 0, 3, 3, 0, 7, 0, 10, 3, 10, 7, 0, 18, 10, 18 } },
    ["3"] = { { 0, 2.5, 2.5, 0, 7, 0, 10, 3, 10, 6, 7, 8.7, 10, 11.5, 10, 15, 7, 18, 2.5, 18, 0, 15.5 }, { 4, 8.7, 7, 8.7 } },
    ["4"] = { { 7.5, 18, 7.5, 0, 0, 12.5, 10, 12.5 } },
    ["5"] = { { 9.5, 0, 1, 0, 0.6, 8, 7, 7.5, 10, 10.5, 10, 15, 7, 18, 2.5, 18, 0, 15.5 } },
    ["6"] = { { 8.5, 0, 4, 0, 0, 5, 0, 15, 3, 18, 7, 18, 10, 15, 10, 10.8, 7, 8, 3, 8, 0, 10.5 } },
    ["7"] = { { 0, 0, 10, 0, 4, 18 } },
    ["8"] = { { 3, 0, 7, 0, 9.5, 2.5, 9.5, 6, 7, 8.5, 3, 8.5, 0.5, 6, 0.5, 2.5, 3, 0 }, { 3, 8.5, 0, 11.5, 0, 15, 3, 18, 7, 18, 10, 15, 10, 11.5, 7, 8.5 } },
    ["9"] = { { 1.5, 18, 6, 18, 10, 13, 10, 3, 7, 0, 3, 0, 0, 3, 0, 7.2, 3, 10, 7, 10, 10, 7.5 } },
    ["-"] = { { 1.5, 9.5, 8.5, 9.5 } },
}
-- Its middle at x, y; k: a line of the picture, in the plane's own measure.
function Ink:figures(text, x, y, k, color)
    local at = x - (#text * 14 - 4) / 2 * k
    for i = 1, #text do
        for _, line in FIGURES[string.sub(text, i, i)] do
            for q = 1, #line - 3, 2 do
                local x0, y0, x1, y1 = line[q], line[q + 1], line[q + 2], line[q + 3]
                local l = math.sqrt((x1 - x0) ^ 2 + (y1 - y0) ^ 2)
                local ex, ey = (x1 - x0) / l * 0.6, (y1 - y0) / l * 0.6     -- (a little over its ends: no gap at a bend)
                self:stroke(at + (x0 - ex) * k, y + (y0 - ey - 9) * k, at + (x1 + ex) * k, y + (y1 + ey - 9) * k, 2.6 * k, color)
            end
        end
        at += 14 * k
    end
end

function Ink:done()
    self.mesh:change(self.corners, self.faces, { colors = self.colors })
end

return Ink
