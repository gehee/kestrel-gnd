-- A gate's number over it: figures on a dark plate, upright in the picture however the quad leans.
local look = require("look")

local figure = {}
for i = 0, 9 do figure[i] = assets.picture(`assets/figure_{i}.png`) end
local plate = assets.picture("assets/plate.png")

local numbers = {}
numbers.__index = numbers

function numbers.new() return setmetatable({ card = {} }, numbers) end

-- The goggles have taken everything away: nothing of it is there any more.
function numbers:lost() self.of, self.card, self.back = nil, {}, nil end

function numbers:hide()
    for _, c in self.card do c:remove() end
    if self.back then self.back:remove() end
    self:lost()
end

-- Number n at pos, on a plate so many metres high.
function numbers:show(n, pos, high, colour, dark, alpha)
    if self.of ~= n then
        self:hide()
        self.of = n
        self.back = scene.add(plate, { place = { at = pos } })
        for i, c in string.split(tostring(n), "") do self.card[i] = scene.add(figure[tonumber(c)], { place = { at = pos } }) end
    end
    local ahead = vector.normalize(pos - drone.pos)
    local up = view.way(0.5, 0.4) - view.way(0.5, 0.6)
    up = vector.normalize(up - ahead * vector.dot(up, ahead))
    local right = vector.cross(ahead, up)
    local facing, pitch, roll = look.turned(-ahead, up)
    local function put(card, at, size, tint)
        card.pos, card.facing, card.pitch, card.roll = at, facing, pitch, roll
        card.size, card.tint, card.alpha = size, tint, alpha
    end
    put(self.back, pos, high, dark)
    local tall = 0.58 * high                               -- a figure: 0.6 of it wide, and room round it
    for i, card in self.card do
        put(card, pos - ahead * 0.05 + right * ((i - (#self.card + 1) / 2) * 0.78 * tall), 1.3 * tall, colour)
    end
end

return numbers
