-- =====================================================================================================
--  Collection Day - a mission written for Gangland Reborn (scenarios/10_collection_day.ini)
-- =====================================================================================================
--  The example for the mission framework (docs/modding.md, "Mission scripts"): four stages, a watchdog,
--  a dialog with a live portrait, objectives, a marker, money and a fight. Story, names and texts are
--  Reborn's own; only the city is the original game's (loaded from your installation).
-- =====================================================================================================

-- the mission's German (shown on a German copy of the game; English is the text itself)
translate("Meet Sal on the corner", "Treffen Sie Sal an der Ecke")
translate("There you are. Rosa is three weeks behind with what she owes us. Walk over and remind " ..
          "her - nicely. She keeps the cash under the counter.",
          "Da bist du ja. Rosa ist mit dem, was sie uns schuldet, drei Wochen im Rückstand. Geh rüber und " ..
          "erinnere sie daran - freundlich. Sie hat das Geld unter dem Tresen.")
translate("Collect the money at Rosa's restaurant", "Treiben Sie das Geld in Rosas Restaurant ein")
translate("Rosa pays up: $3000", "Rosa zahlt: $3000")
translate("Company! The Calabrese crew heard about the money. Don't let them take it.",
          "Besuch! Die Calabrese-Bande hat von dem Geld gehört. Lass es dir nicht abnehmen.")
translate("Deal with the Calabrese crew", "Erledigen Sie die Calabrese-Bande")
translate("Collection day is over. The family keeps its money - and its name.",
          "Der Zahltag ist vorbei. Die Familie behält ihr Geld - und ihren Namen.")
translate("Your crew is dead.", "Ihre Leute sind tot.")

local RESTAURANT = 37                 -- the restaurant on the square (GanglandReborn --list-buildings)
local CREW = { { 64, 36 }, { 64, 39 }, { 65, 42 } }

-- ------------------------------------------------------------------------------------- 1. the corner
stage("meet", {
    setup = function()
        state.sal = spawn("HENCHMAN", "ally", 69, 33, 200, "", "Sal")
        setobjective("meet", "Meet Sal on the corner")
        setmarker(69, 33)
    end,
    run = function()
        waituntil(function() return distance(players()[1], state.sal) < 4 end, 0.25)
        completeobjective("meet")
    end,
})

-- ------------------------------------------------------------------------------------- 2. the money
stage("collect", {
    setup = function()
        dialog("Sal", "There you are. Rosa is three weeks behind with what she owes us. Walk over and remind " ..
                      "her - nicely. She keeps the cash under the counter.")
        local x, z = entrance(RESTAURANT)
        state.doorX, state.doorZ = x, z
        setobjective("collect", "Collect the money at Rosa's restaurant")
        setmarker(x, z)
    end,
    run = function()
        waituntil(function() return distanceto(players()[1], state.doorX, state.doorZ) < 4 end, 0.25)
        family.addmoney(3000)
        onscreenmessage("Rosa pays up: $3000", 4)
        completeobjective("collect")
    end,
})

-- ------------------------------------------------------------------------------------- 3. the crew
stage("ambush", {
    autosave = true,
    setup = function()
        setmarker()
        state.crew = {}
        for i, p in ipairs(CREW) do
            state.crew[i] = spawn(i == 1 and "HOODLUM_LEADER" or "HOODLUM", "enemy", p[1], p[2], 90,
                                  i == 1 and "TOMMYGUN" or "HANDGUN", "Calabrese")
        end
        dialog("Sal", "Company! The Calabrese crew heard about the money. Don't let them take it.")
        setobjective("crew", "Deal with the Calabrese crew")
    end,
    run = function()
        waituntil(function() return not anyalive(state.crew) end, 0.5)
        completeobjective("crew")
    end,
})

-- ------------------------------------------------------------------------------------- 4. the end
stage("done", {
    setup = function()
        win("Collection day is over. The family keeps its money - and its name.")
    end,
})

always(function()   -- the crew must live
    while true do
        if table.getn(players()) == 0 then lose("Your crew is dead.") end
        wait(0.5)
    end
end)

play()
