-- How the race went: a column for each of its gates, as high as the gate could give and filled by what it gave. It
-- stands in the picture, under the score, once a race is over and for as long as the summary is read after a landing.
local V = vector.create
local columns = {}

local PLACES, FULL = 12, 400                               -- gates; points that are a column's whole height
local READ = 15                                            -- seconds a landing's summary stays
local AWAY = 2                                             -- metres before the eye

-- Upright pieces of one colour each, so many of them: all are there, those not needed have no size.
local function pieces(n)
    local corners, colours, faces = {}, {}, {}
    for i = 0, n - 1 do
        for k = 1, 4 do corners[4 * i + k], colours[4 * i + k] = V(k % 2 * 0.001, AWAY, k // 3 * 0.001), vector.one end
        for _, k in { 1, 2, 3, 1, 3, 4 } do table.insert(faces, 4 * i + k) end
    end
    return { mesh = assets.mesh(corners, faces, { colors = colours, unlit = true }), corners = corners, colours = colours, faces = faces }
end
local ground, could, waiting, got = pieces(1), pieces(PLACES), pieces(PLACES), pieces(PLACES)
local ALPHA = { [ground] = 0.62, [could] = 0.3, [waiting] = 0.5, [got] = 1 }

local part = {}                                            -- { got, most } of each gate done with
local from, till = math.huge, -math.huge                   -- when they are in the picture
local things = {}

function columns.add(points, most) if #part < PLACES then table.insert(part, { points, most }) end end
function columns.clear()
    table.clear(part)
    from, till = math.huge, -math.huge
end
function columns.after(secs) from, till = time.now + secs, math.huge end
function columns.sum() from, till = time.now, time.now + READ end
function columns.lost() things = {} end

-- Piece i: its upper left corner, how wide and how high, in pixels of a picture 1920 wide.
local function piece(p, i, x, y, w, h, colour, away)
    for k, c in { { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } } do
        p.corners[4 * i + k] = view.at(c[1] / 1920, c[2] / 1080, away)
        p.colours[4 * i + k] = colour
    end
end

local function draw(colours)
    local wide, gap, high, foot = 30, 10, 78, 1080 * 0.335
    local x0 = 960 - (PLACES * (wide + gap) - gap) / 2
    piece(ground, 0, x0 - 18, foot - high - 14, PLACES * (wide + gap) - gap + 36, high + 28, colours.dark, AWAY * 1.02)
    for i = 0, PLACES - 1 do
        local x, p = x0 + i * (wide + gap), part[i + 1]
        if p then
            local full = high * p[2] / FULL
            local fill = math.max(3, if p[2] > 0 then full * p[1] / p[2] else 0)
            piece(could, i, x, foot - full, wide, full, colours.quiet, AWAY * 1.01)
            piece(waiting, i, x, foot, 0, 0, colours.quiet, AWAY * 1.01)
            piece(got, i, x, foot - fill, wide, fill, if p[1] == 0 then colours.warn elseif p[1] == p[2] then colours.next else colours.after, AWAY)
        else
            piece(could, i, x, foot, 0, 0, colours.quiet, AWAY * 1.01)
            piece(waiting, i, x, foot - 3, wide, 3, colours.quiet, AWAY * 1.01)
            piece(got, i, x, foot, 0, 0, colours.quiet, AWAY)
        end
    end
    for p in ALPHA do p.mesh:change(p.corners, p.faces, { colors = p.colours }) end
end

function columns.show(colours)
    if #part == 0 or time.now < from or time.now >= till then
        for p, t in things do t:remove() end
        things = {}
        return
    end
    if not things[ground] then
        draw(colours)
        for p, alpha in ALPHA do things[p] = scene.add(p.mesh, { place = { at = V(0, 0, 0) }, in_view = true, alpha = alpha }) end
    end
end

return columns
