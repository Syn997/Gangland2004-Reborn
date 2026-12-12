-- The Weather Control mod (an example of a mod script with an option, see docs/modding.md "Mod scripts").

local kinds = { "clear", "fog", "rain", "snow", "auto" }

local start = modoption("StartWeather") or "auto"
world.setweather(start)

bindkey("F10", function()
    local now = world.getweather()
    local next = kinds[1]
    for i = 1, table.getn(kinds) do
        if kinds[i] == now then next = kinds[math.mod(i, table.getn(kinds)) + 1] end
    end
    world.setweather(next)
    ui.message("Weather: " .. next)
end)
