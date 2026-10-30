-- =====================================================================================================
--  Collection Day - the autopilot for automated runs (--shot): plays the mission next to it
-- =====================================================================================================

local function walkto(x, z, run)
    for _, id in ipairs(players()) do moveto(id, x, z, run) end
end

local function fight(targets)
    for _, t in ipairs(targets or {}) do
        if isalive(t) then
            for _, id in ipairs(players()) do attack(id, t) end
            return true
        end
    end
    return false
end

local last
while true do
    local s = currentstage()
    if s ~= last then
        log("autopilot: stage " .. tostring(s) .. " at " .. math.floor(missiontime()) .. " s")
        last = s
    end
    if s == "meet" and state.sal then
        local x, z = getposition(state.sal)
        if x then walkto(x, z - 2, true) end
        wait(2)
    elseif s == "collect" and state.doorX then
        walkto(state.doorX, state.doorZ, true)
        wait(2)
    elseif s == "ambush" then
        if not fight(state.crew) then wait(0.5) end
        wait(1)
    elseif s == "finished" then
        log("autopilot: done, kills " .. killcount())
        return
    else
        wait(0.5)
    end
end
