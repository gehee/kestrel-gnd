-- The structures of the levels MEDIUM and HARD: what stands in the field, and the lines there are to fly at each.
-- Places are metres from its middle: to its right, the way it faces, and up from the ground when nothing is lifted. All of
-- them are under 26 m, as the dive tower is. Their bodies are made by tools/mods2/make_freestyle-structures.py: an
-- opening that is moved here is moved there as well.
--
--   gates   the openings. at: its middle. out: the way through it. w, h or r: how wide and high, or its radius. hidden: it is
--           not drawn (over the top of something). side: which way is its right, where that is not plain
--   lines   steps: each is a list of gates, one of which is flown through. way: 1 as out says, -1 against it, 0 either way;
--           with same, 1 or -1 is as the first gate was flown, or against that. other: not the gate of the step before
--           within: seconds for all of it. hint: what the pilot reads near it. says: for each step
--   legs    what is under it down to the ground: columns { x, y, half its width, half its depth, wider for each metre down, how far out }
local V = vector.create
local UP, AHEAD, RIGHT = V(0, 0, 1), V(0, 1, 0), V(1, 0, 0)

local function mast_gates()
    local all = {}
    for i = 0, 7 do
        local a = math.rad(60 * i)
        table.insert(all, { at = V(9.5 * math.sin(a), 9.5 * math.cos(a), 22.3 - 2.25 * i), out = vector.normalize(V(math.cos(a), -math.sin(a), -0.24)), r = 3.4 })
    end
    return all
end
local function mast_steps()
    local all = {}
    for i = 1, 8 do table.insert(all, { gates = { i }, way = 1 }) end
    return all
end

return {
    chimney = {
        name = "CHIMNEY", model = "chimney", wide = 7.2, high = 26, round = 5.9, within_walls = 5.2,
        gates = {
            { at = V(0, 0, 26), out = UP, r = 5 },
            { at = V(0, 0, 16), out = UP, r = 5, hidden = true },
            { at = V(0, 5.6, 8), out = AHEAD, w = 7.4, h = 7.6 },
            { at = V(0, -5.6, 8), out = -AHEAD, w = 7.4, h = 7.6 },
        },
        lines = {
            { name = "CHIMNEY DIVE", points = 400, within = 8, hint = "DIVE IN AT THE TOP, OUT AT A WINDOW",
              steps = { { gates = { 1 }, way = -1 }, { gates = { 2 }, way = -1, says = "DOWN THE MIDDLE" }, { gates = { 3, 4 }, way = 1, says = "OUT AT A WINDOW" } } },
            { name = "UP THE CHIMNEY", points = 500, within = 8,
              steps = { { gates = { 3, 4 }, way = -1 }, { gates = { 2 }, way = 1, says = "UP, UP" }, { gates = { 1 }, way = 1, says = "OUT AT THE TOP" } } },
        },
        legs = { look = "concrete", round = 5.9, top = 3, tint = V(0.62, 0.62, 0.60) },
    },
    crane = {
        name = "CRANE", model = "crane", wide = 18, high = 26,
        gates = {
            { at = V(7, 0, 11), out = AHEAD, w = 11.8, h = 10 },
            { at = V(7, 0, 27), out = AHEAD, w = 26, h = 11.5, hidden = true },
            { at = V(-17, 0, 11), out = AHEAD, w = 15, h = 15, hidden = true },
        },
        lines = {
            { name = "CRANE LOOP", points = 350, within = 8, hint = "THROUGH THE FRAME, OVER THE ARM, THROUGH IT AGAIN",
              steps = { { gates = { 1 }, way = 0 }, { gates = { 2 }, way = -1, same = true, says = "UP AND OVER THE ARM" }, { gates = { 1 }, way = 1, same = true, says = "THROUGH THE FRAME AGAIN" } } },
            { name = "ROUND THE MAST", points = 250, within = 8,
              steps = { { gates = { 1 }, way = 0 }, { gates = { 3 }, way = -1, same = true }, { gates = { 1 }, way = 1, same = true } } },
        },
        legs = { look = "metal", top = 3, columns = { { -9.2, -1.2, 0.13, 0.13 }, { -6.8, -1.2, 0.13, 0.13 }, { -6.8, 1.2, 0.13, 0.13 }, { -9.2, 1.2, 0.13, 0.13 } }, across = true, tint = V(0.93, 0.66, 0.10) },
    },
    block = {
        name = "BLOCK", model = "block", wide = 14.2, high = 26,
        gates = {
            { at = V(0, 0, 26), out = UP, w = 8.2, h = 8.2 },
            { at = V(0, 0, 18.6), out = UP, w = 8.2, h = 8.2 },
            { at = V(0, 0, 11), out = UP, w = 8.2, h = 8.2 },
            { at = V(0, 10, 7), out = AHEAD, w = 8.4, h = 5.8 },
            { at = V(0, -10, 7), out = -AHEAD, w = 8.4, h = 5.8 },
            { at = V(10, 0, 7), out = RIGHT, w = 8.4, h = 5.8, dim = true },
            { at = V(-10, 0, 7), out = -RIGHT, w = 8.4, h = 5.8, dim = true },
            { at = V(0, 10, 14.5), out = AHEAD, w = 8.4, h = 5.8 },
            { at = V(0, -10, 14.5), out = AHEAD, w = 8.4, h = 5.8 },
        },
        lines = {
            { name = "SHAFT DROP", points = 450, within = 8, hint = "DROP DOWN THE SHAFT, OUT AT THE SIDE",
              steps = { { gates = { 1 }, way = -1 }, { gates = { 2 }, way = -1, says = "DOWN THE SHAFT" }, { gates = { 3 }, way = -1, says = "ONE MORE FLOOR" }, { gates = { 4, 5, 6, 7 }, way = 1, says = "OUT AT THE SIDE" } } },
            { name = "CUT THROUGH", points = 200, within = 4,
              steps = { { gates = { 8, 9 }, way = 0 }, { gates = { 8, 9 }, way = 1, same = true, other = true, says = "STRAIGHT ON" } } },
        },
        legs = { look = "concrete", top = 3.2, columns = {
            { -9.4, -9.4, 0.4, 0.4 }, { -9.4, 9.4, 0.4, 0.4 }, { 9.4, -9.4, 0.4, 0.4 }, { 9.4, 9.4, 0.4, 0.4 }, { -4.75, -9.4, 0.4, 0.4 }, { 4.75, -9.4, 0.4, 0.4 }, { -4.75, 9.4, 0.4, 0.4 }, { 4.75, 9.4, 0.4, 0.4 },
            { -9.4, -4.75, 0.4, 0.4 }, { -9.4, 4.75, 0.4, 0.4 }, { 9.4, -4.75, 0.4, 0.4 }, { 9.4, 4.75, 0.4, 0.4 } }, tint = V(0.62, 0.62, 0.60) },
    },
    bridge = {
        name = "BRIDGE", model = "bridge", wide = 22.5, high = 26, turned = true,
        gates = {
            { at = V(0, 0, 15.8), out = RIGHT, w = 8.6, h = 6.4 },
            { at = V(0, 0, 22.5), out = RIGHT, w = 7.6, h = 4.6 },
            { at = V(12, 0, 6.8), out = AHEAD, w = 19, h = 7.4, hidden = true },
            { at = V(12, 0, 19), out = AHEAD, w = 19, h = 12, hidden = true },
            { at = V(-12, 0, 6.8), out = AHEAD, w = 19, h = 7.4, hidden = true },
            { at = V(-12, 0, 19), out = AHEAD, w = 19, h = 12, hidden = true },
        },
        lines = {
            { name = "BOTH WINDOWS", points = 350, within = 8, hint = "THROUGH ONE WINDOW AND BACK THROUGH THE OTHER",
              steps = { { gates = { 1, 2 }, way = 0 }, { gates = { 1, 2 }, way = -1, same = true, other = true, says = "TURN BACK, THROUGH THE OTHER" } } },
            { name = "ROUND THE DECK", points = 300, within = 7,
              steps = { { gates = { 3 }, way = 0 }, { gates = { 4 }, way = -1, same = true, says = "UP AND OVER THE DECK" }, { gates = { 3 }, way = 1, same = true, says = "UNDER IT AGAIN" } } },
            { name = "ROUND THE DECK", points = 300, within = 7,
              steps = { { gates = { 5 }, way = 0 }, { gates = { 6 }, way = -1, same = true, says = "UP AND OVER THE DECK" }, { gates = { 5 }, way = 1, same = true, says = "UNDER IT AGAIN" } } },
        },
        legs = { look = "concrete", top = 3, columns = { { 0, -6.4, 1.2, 0.65, 0.085 }, { 0, 6.4, 1.2, 0.65, 0.085 } }, tint = V(0.80, 0.79, 0.75) },
    },
    mast = {
        name = "CORKSCREW", model = "mast", wide = 14, high = 26,
        gates = mast_gates(),
        lines = { { name = "CORKSCREW", points = 600, within = 25, hint = "DOWN THROUGH ALL EIGHT, FROM THE TOP", steps = mast_steps() } },
        legs = { look = "metal", top = 3, columns = { { -0.85, -0.85, 0.11, 0.11 }, { 0.85, -0.85, 0.11, 0.11 }, { 0.85, 0.85, 0.11, 0.11 }, { -0.85, 0.85, 0.11, 0.11 } }, across = true, tint = V(0.38, 0.43, 0.48) },
    },
}
