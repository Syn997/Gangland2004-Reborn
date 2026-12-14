-- The Toolbox mod: god mode, infinite ammunition and money, the weather and the clock (docs/modding.md "Mod scripts").
-- It shows what a mod can do: keys of its own, options from the MODS screen, and an interface it draws itself -
-- a small button at the left edge of the screen that opens a panel. (Lua 5.0: table.getn, math.mod.)

local start = modoption("Start") or "nothing"
local god = start == "god mode" or start == "all"
local ammo = start == "ammo" or start == "all"
local money = start == "money" or start == "all"
local kMoney = 1000000   -- "infinite": topped up to this every second

local kGold = "#ffc852"
local kOn, kOff = "#73e673", "#a6a199"

local function onoff(on) if on then return "ON" end return "OFF" end

-- ------------------------------------------------------------------------------------------ the interface
-- Made once; the functions below only change texts and colours (ui.set). The button sits at the left edge between
-- the stock icons and the men's panel; anchor "topleft" keeps it at the screen's edge on wide screens, too.

local panel, states = nil, {}

local function showstate(name, text, on)
    if states[name] then ui.set(states[name], { text = text, textcolor = on and kOn or kOff }) end
end

local function makeinterface(actions)
    local open = false
    local button = ui.button{ x = 4, y = 400, w = 66, h = 22, text = "TOOLBOX", fontsize = 14 }
    panel = ui.panel{ x = 76, y = 330, w = 270, h = 236, visible = false }
    ui.set(button, { onclick = function()   -- (set afterwards: the function needs the panel)
        open = not open
        if open then ui.show(panel) else ui.hide(panel) end
        ui.set(button, { textcolor = open and kGold or "#ebe6db" })
    end })

    -- the heading and a close button in the panel's top right corner
    ui.label{ parent = panel, x = 10, y = 6, w = 200, h = 22, text = "Toolbox", fontsize = 18, textcolor = kGold }
    ui.button{ parent = panel, anchor = "topright", x = -6, y = 6, w = 22, h = 20, text = "x",
               color = "#5a1a1480", hovercolor = "#b4322880", border = false,
               onclick = function()
                   open = false
                   ui.hide(panel)
                   ui.set(button, { textcolor = "#ebe6db" })
               end }

    -- one row per action: a button over the panel's width, its state at its right end (a label made after the
    -- button, so it is drawn over it; labels let the clicks through to the button)
    local y = 34
    for i = 1, table.getn(actions) do
        local a = actions[i]
        ui.button{ parent = panel, x = 8, y = y, w = 254, h = 24, text = a.label, align = "left", fontsize = 15,
                   color = "#ffffff10", border = false, onclick = a.click }
        if a.state then
            states[a.state] = ui.label{ parent = panel, anchor = "topright", x = -16, y = y, w = 80, h = 24,
                                        align = "right", fontsize = 15 }
        end
        y = y + 28
    end
end

-- ------------------------------------------------------------------------------------------ the actions

local function setgod(on)
    god = on
    gang.setgodmode(god)
    if god then gang.healall() end
    showstate("god", onoff(god), god)
    log("god mode " .. string.lower(onoff(god)))
end
local function setammo(on)
    ammo = on
    gang.setinfiniteammo(ammo)
    showstate("ammo", onoff(ammo), ammo)
end
local function topup()
    if money and family.getmoney() < kMoney then family.addmoney(kMoney - family.getmoney()) end
end
local function setmoney(on)
    money = on
    topup()
    showstate("money", onoff(money), money)
end

local kinds = { "clear", "fog", "rain", "snow", "auto" }
local function showweather()
    local now = world.getweather()
    showstate("weather", now, now ~= "auto")
end
local function nextweather()
    local now = world.getweather()
    local next = kinds[1]
    for i = 1, table.getn(kinds) do
        if kinds[i] == now then next = kinds[math.mod(i, table.getn(kinds)) + 1] end
    end
    world.setweather(next)
    showweather()
end

local function showclock()
    local hour = math.floor(world.gettime())
    local text = hour .. ":00"
    if hour < 10 then text = "0" .. text end
    showstate("clock", text, true)
end
local function shiftclock(hours)
    world.settime(math.mod(math.floor(world.gettime()) + hours + 24, 24))
    showclock()
end

local function heal()
    ui.message("Toolbox: " .. gang.healall() .. " men healed")
end

-- ------------------------------------------------------------------------------------------ setting it up

if modoption("Button") ~= "no" then   -- the interface is optional: the keys work without it
    makeinterface({
        { label = "God mode  (F7)", state = "god", click = function() setgod(not god) end },
        { label = "Infinite ammunition  (F8)", state = "ammo", click = function() setammo(not ammo) end },
        { label = "Infinite money  (Home)", state = "money", click = function() setmoney(not money) end },
        { label = "Weather  (F10)", state = "weather", click = nextweather },
        { label = "Clock +1 hour  (PageUp)", state = "clock", click = function() shiftclock(1) end },
        { label = "Clock -1 hour  (PageDown)", click = function() shiftclock(-1) end },
        { label = "Heal everybody", click = heal },
    })
end

setgod(god)
setammo(ammo)
setmoney(money)
showweather()
showclock()

bindkey("F7", function() setgod(not god) ui.message("Toolbox: god mode " .. onoff(god)) end)
bindkey("F8", function() setammo(not ammo) ui.message("Toolbox: infinite ammunition " .. onoff(ammo)) end)
bindkey("Home", function() setmoney(not money) ui.message("Toolbox: infinite money " .. onoff(money)) end)
bindkey("F10", function() nextweather() ui.message("Toolbox: weather " .. world.getweather()) end)
bindkey("PageDown", function() shiftclock(-1) ui.message("Toolbox: " .. math.floor(world.gettime()) .. ":00") end)
bindkey("PageUp", function() shiftclock(1) ui.message("Toolbox: " .. math.floor(world.gettime()) .. ":00") end)

-- every second: the money topped up, the clock's hour shown as the day goes on
on("second", function()
    topup()
    showclock()
end)

on("gamestart", function()
    log("toolbox ready: the TOOLBOX button, or F7 god mode, F8 ammunition, Home money, F10 weather, PageDown / PageUp clock")
end)
