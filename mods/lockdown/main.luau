-- Lockdown: security machines come up about you in waves, hold their place, take aim and fire.
-- Stand in the air and turn to face them: only the heading aims, and the gun fires by itself once
-- a machine is in the sight. One that takes aim is put off by a hit. Nothing is dodged and nothing
-- is flown at: a machine come too near, or left behind, goes and comes up elsewhere.
-- Or the pilot fires (Fire, on its page of the panel): with USER1, a shot at once and more for as long
-- as it is held. It is the trigger then, and does not put everything up anew.
-- Or the gun aims (Auto Aim): it turns by itself to a machine in the picture, and no hit counts double.
-- With no health left the run is over, and the next starts by itself.
local mode = {}

-- The machines. health: what a shot takes 1 of, and one into its middle 2; points: for downing
-- it; harm: what its shot takes of yours.
local MACHINES = {
    scout    = { health = 6,  points = 100,  harm = 8 },
    warden   = { health = 24, points = 300,  harm = 14 },
    overseer = { health = 60, points = 1000, harm = 20 },
}
local HEALTH = 100      -- yours, at the start of a run
local MEND = 15         -- a wave done gives so much back
local PAUSE = 3.5       -- seconds from one wave to the next
local AGAIN = 8         -- seconds after the run is over: the next starts by itself
-- The gun
local SHOTS = 20        -- so many, and then it reloads
local RELOAD = 1.5      -- which takes so long;
local IDLE = 0.9        -- by itself too, with nothing in the sight for so long
local LOCK = 0.12       -- a machine in the sight for so long, and it fires
local EVERY = 0.14      -- a shot

local state = "pause"   -- "pause": before a wave; "wave"; "over": no health left
local sentries, gun = nil, nil
local wave, score, downed, health = 0, 0, 0, HEALTH
local chain = 0         -- machines downed since the last hit taken
local over_at = 0
local before = 0        -- the best before this run; 0: none, or beaten already
local by_button = false -- the pilot fires
local auto_aim = false  -- the gun aims by itself

-- What a machine counts: twice from the third downed without a hit taken, up to five times.
local function times()
    return 1 + math.min(4, chain // 3)
end

-- Wave n: one machine more with each, up to 12. The heavy ones are among its last, one more
-- with every second wave; every fifth wave ends with an overseer, by itself.
local function squad(n)
    local count = math.min(12, 2 + n)
    local boss = n % 5 == 0
    local wardens = n // 2 + (if boss then 1 else 0)
    local list = table.create(count)
    for i = 1, count do
        local left = count - i + 1      -- to come, with this one
        list[i] = if boss and left == 1 then "overseer" elseif left <= wardens then "warden" else "scout"
    end
    return list
end

-- Wave n is sent: it comes after the pause. Later waves have more up at once, and their
-- machines rest less, take aim faster and sooner after each other.
local function send(n)
    sentries:send(squad(n), {
        after = PAUSE,
        at_once = if n < 2 then 2 elseif n < 4 then 3 else 4,
        rest = { 2.5, 5.5 },                        -- seconds before a machine takes aim, somewhere between,
        pace = math.max(0.55, 1 - 0.05 * n),        -- times this
        aim = math.max(1.8, 3.2 - 0.15 * n),        -- seconds from taking aim to its shot
        gap = math.max(1.2, 2.6 - 0.15 * n),        -- seconds from one taking aim to the next that may,
        aiming = if n < 6 then 1 else 2,            -- and so many at a time
        sides = if n > 2 then 0.3 else 0,           -- how often one comes up to the side and not ahead
    })
end

local function new_run()
    world.clear()
    state, wave, score, downed, chain, health = "pause", 0, 0, 0, 0, HEALTH
    before = best.value or 0
    -- The pilot's own arena: its posts are where they come up.
    local posts = nil
    if content.arenas then
        posts = {}
        for i, post in content.arenas.post do posts[i] = post.pos end
    end
    sentries = world.add("sentries", {
        posts = posts,
        health = { scout = MACHINES.scout.health, warden = MACHINES.warden.health, overseer = MACHINES.overseer.health },
    })
    gun = world.add("gun", { at = sentries, shots = SHOTS, reload = RELOAD, idle = IDLE, lock = LOCK, every = EVERY, health = HEALTH,
        fire = if by_button then "button" else "auto", aim = if auto_aim then "auto" else "nose" })
    send(1)
end

function mode.start()
    world.streaks(0)
    new_run()
end

function mode.update(dt)
    if state == "over" and time.now - over_at > AGAIN then new_run() end
end

-- The wave that was sent begins to come up.
function mode.wave(thing)
    state = "wave"
    wave += 1
    sound.play("wave")
    hud.flash(if wave % 5 == 0 then string.format("WAVE %d: OVERSEER", wave) else "WAVE " .. wave, "good")
end

-- A machine takes aim.
function mode.aim(thing, model)
    sound.play("aimed")
end

-- The gun fired, at a machine or at nothing.
function mode.shot(thing, hit)
    sound.play("shot")
end

-- A shot of the gun's hit a machine: into its middle it counts double.
function mode.hit(thing, machine, middle)
    sound.play("hit")
    sentries:harm(machine, if middle then 2 else 1)
end

-- A machine is downed.
function mode.down(thing, model)
    local got = MACHINES[model].points * times()
    score += got
    best.submit(score)
    if before > 0 and score > before then
        sound.play("best")
        before = 0
    else
        sound.play("down")
    end
    downed += 1
    chain += 1
    if model ~= "scout" or times() > 1 then hud.flash("+" .. got, "good") end
    if sentries.left > 0 then return end
    -- The wave is done: some health back, and the next is sent.
    state = "pause"
    health = math.min(HEALTH, health + MEND)
    gun.health = health
    send(wave + 1)
end

-- A machine's shot arrived.
function mode.struck(thing, model)
    health = math.max(0, health - MACHINES[model].harm)
    gun.health = health
    chain = 0
    sound.play(if health > 0 then "hurt" else "over")
    if health > 0 then return end
    state = "over"
    over_at = time.now
    sentries:halt()
    gun.stowed = true
    hud.flash("OVERRUN", "bad")
end

-- Fire and Auto Aim, on its page of the panel, and whether Betaflight has a USER1 at all.
function mode.settings_changed()
    by_button = settings.fire == 1
    auto_aim = settings.aim == 1
    button.claim(by_button)
    if gun and not gun.gone then
        gun.fire = if by_button then "button" else "auto"
        gun.aim = if auto_aim then "auto" else "nose"
    end
    if by_button and button.missing then
        hud.ready("LOCKDOWN", "NO USER1 IN BETAFLIGHT'S MODES: SET FIRE TO AUTO", "warn")
    elseif auto_aim then
        hud.ready("LOCKDOWN", if by_button then "TAKE OFF, KEEP THEM IN THE PICTURE, AND HOLD USER1 TO FIRE"
            else "TAKE OFF AND KEEP THEM IN THE PICTURE: IT AIMS AND FIRES BY ITSELF")
    elseif by_button then
        hud.ready("LOCKDOWN", "TAKE OFF, TURN TO FACE THEM, AND HOLD USER1 TO FIRE")
    else
        hud.ready("LOCKDOWN", "TAKE OFF, THEN TURN TO FACE THEM: IT FIRES BY ITSELF")
    end
end

function mode.show()
    hud.title(tostring(score))
    if state == "over" then
        hud.sub(string.format("OVERRUN IN WAVE %d   BEST %d   STARTS AGAIN BY ITSELF", wave, best.value or 0), "important")
    elseif state == "pause" then
        -- (with no machine up, the goggles' own line has the place: too far out, or no room)
        hud.sub(if wave > 0 then string.format("WAVE %d CLEARED", wave)
            elseif auto_aim then (if by_button then "KEEP THEM IN THE PICTURE, AND HOLD USER1 TO FIRE" else "KEEP THEM IN THE PICTURE")
            elseif by_button then "TURN TO FACE THEM, AND HOLD USER1 TO FIRE"
            else "STAND IN THE AIR AND TURN TO FACE THEM")
    else
        local sub = string.format("WAVE %d   %d LEFT", wave, sentries.left)
        if times() > 1 then sub ..= "   X" .. times() end
        hud.sub(sub, if sentries.count > 0 then "important" else nil)
    end
end

function mode.land()
    hud.title("SCORE " .. score)
    hud.sub(string.format("WAVE %d   %d DOWNED   BEST %d", wave, downed, best.value or 0))
end

return mode
