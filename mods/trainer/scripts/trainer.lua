-- The Trainer mod (an example of a mod script, see docs/modding.md "Mod scripts").

bindkey("F7", function()
    local amount = tonumber(modoption("Amount")) or 10000
    family.addmoney(amount)
    ui.message("Trainer: +$" .. amount)
end)

bindkey("F8", function()
    local healed = gang.healall()
    ui.message("Trainer: " .. healed .. " men healed")
end)

bindkey("Insert", function()
    if gang.spawn("GUNMAN") then ui.message("Trainer: a gunman joined your gang")
    else ui.message("Trainer: nobody to join (no leader of yours on the map)") end
end)

on("gamestart", function()
    log("trainer ready: F7 money, F8 heal, Insert a gunman")
end)
