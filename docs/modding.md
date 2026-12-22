# Modding

The original Gangland had no mod support. Reborn reads every file through a layered virtual file system, so a mod can replace or add any game file. The installation is never modified, and deleting a mod's folder removes it completely.

The MODS screen in the main menu lists the mods: switch them on or off, change their order, choose their options.

## Folder layout

```
Reborn/mods/
└── BetterNights/              one folder per mod (the folder name is the mod's id)
    ├── mod.ini                optional description
    ├── data/...               files with the same virtual paths as the game's files
    ├── scenarios/*.ini        extra scenarios for the menu
    └── scripts/*.lua          scripts that run in every game (see "Mod scripts")
```

```ini
[Mod]
Name        = Better Nights
Author      = you
Version     = 1.0
Description = Brighter street lamps in every district.
Priority    = 0      ; mods with higher priority are mounted later and win conflicts
Enabled     = 1      ; 0 keeps the folder but ignores it (until switched on in the MODS screen)
Name_de        = ...  ; German name and description (optional)
Description_de = ...

[Option.StartWeather]          ; a choice in the MODS screen; the scripts read it with modoption("StartWeather")
Label     = Weather at the start
Label_de  = Wetter zu Beginn
Values    = auto, clear, fog, rain, snow
Values_de = Automatisch, Klar, Nebel, Regen, Schnee
Default   = auto
```

The player's choices in the MODS screen (on / off, order, options) are written to `Reborn/mods/enabled.ini`;
your mod.ini is never changed. Switching a mod on or off and moving it take effect after a restart (its files are
mounted at start-up); options take effect in the next game. mod.ini may be saved as UTF-8.

## Lookup order

For every file the engine asks for, the first layer that has it wins:

1. mods, highest `Priority` first (ties: folder name, reverse alphabetical)
2. loose files of the installation (`Data/streams/...`, `Custom/...`)
3. the archives `Data/<name>.lfm` (`models.lfm` serves `data/models/...`)

Paths are case-insensitive and accept `/` or `\`. The log says which layer served a file when something cannot be found.

## What you can change

| Change | File in your mod |
|---|---|
| start time, music, district of a level | `data/maps/conquest/little_italy/con1/little_italy.ini` |
| colours of day and night | `data/text/tileengine/daylight.ini` (`[Daylight1]`: hour = R G B) |
| street furniture of a district | `data/maps/tileobjects/streetaccessories_italy.ini` |
| a building's footprint, floors, roof | `data/maps/tileobjects/buildings.ini`, `topgenerator/*.ini` |
| a model | `data/models/.../name.mmo` |
| a texture | `data/game_textures/.../name.dds` |
| a car's speed and steering | `data/text/vehicleproperties/<car>.ini` |
| a weapon's damage, range, accuracy, magazine, sound | `data/text/weaponproperties/<weapon>.ini` |
| a character's hit points, speed, sight, accuracy, armour | `data/text/characterproperties/<type>.ini` |
| which weapon a character carries, attack timing | `data/characters/.../character.ini` (`weaponfire`, `attackframes`) |
| a new car | a new `vehicleproperties/<car>.ini` + its model (it appears in the gallery automatically) |
| a character's animations | `data/characters/.../character.ini` and `.vta` files |
| menu artwork | `data/user_interface/...png` |
| the font and size of a kind of text | `data/user_interface/fonts.ini` (the original's file, e.g. `[TelephoneView] InfoLine = 17 Impact`) |
| a translation / your own language | `data/locale/settings.ini` (`[Startup] Locale = mine`) and `data/locale/mine.lcl` (category, English, translation; blank line between) |
| where a HUD element sits | `data/reborn/hud_layout.ini`: `[CapoPortrait]` `Anchor = TopLeft`, `X`, `Y`, `W`, `H` in the original's pixels at 1600 x 1200 (box names: `src/hud/hud_layout.cpp`; the talk dialog is `[NpcDialog]`, the store manager's `[DealDialog]`) |
| a script (from milestone 5) | `data/.../name.lua` (plain Lua overrides the shipped `.luac`) |
| a test map or mini game | `scenarios/my_scenario.ini` |
| Reborn's balance rules (with Balance = Reborn): stun times, the stun lock, gun damage | `data/text/reborn/balance.ini` (`[Stun] Immunity, Spray, Fist, Poison` in seconds, `[Damage] Guns` and `Shotguns` factors; see `src/game/world/balance.h`) |

## Example: Little Italy at night

`mods/LateNight/data/maps/conquest/little_italy/con1/little_italy.ini`: copy the original and change

```ini
[Environment]
StartHour = 22
```

## Example: a scenario

`mods/LateNight/scenarios/late_night.ini`:

```ini
[Scenario]
Name  = Late night in Little Italy
Type  = movement
Level = data/maps/conquest/little_italy/con1/little_italy.ini
Hour  = 23

[Units]
Player     = HERO
Civilians  = 20
Traffic    = 4
```

The menu shows the mod's name as the scenario's source.

## Scenario reference

| Section | Keys | Used by |
|---|---|---|
| `[Scenario]` | Name, Description, Name_de, Description_de (shown on a German copy), Order, Type, Level, Hour, TimeSpeed, Camera, Music, FogOfWar (0: the whole city is visible) | all |
| `[Gallery]` | Characters, Vehicles, Position, Spacing, PerRow, CycleSeconds | gallery |
| `[Units]` | Player (NONE: no gang), PlayerWeapons, PlayerStart, PlayerFacing, PlayerCar, Enemy1… (`type, x, z, facing, weapon, family` - family 1, 2 … : rival families fight each other too), Civilians, CivilianTypes, TalkChance (W.2d, 0-1: the chance that a civilian's look for someone to talk to - every 30-45 s while he walks - finds a partner within 6 m; default 0.10, the original's 0.02), Traffic, TrafficTypes, Seed | movement, shootout |
| `[City]` | OpenBuildings (ids from `--list-buildings`) | movement, shootout |
| `[Combat]` | DamageScale | movement, shootout |
| `[Cinematic]` | Letterbox, CameraN, CaptionN, OrderN, SlowMotion, EndTime | shootout |
| `[Features]` | Family, Economy, Recruiting, Phone, Dynasty (0/1): which of the original's systems run (a mission can switch them later with `reborn.setfeature`; saved games remember them) | movement, shootout, mission |
| `[Family]` | Name, Money (default 1000), Ammo (default 100,25,0,40,0,0), BossMode (ALL / NOBOSS), Owns (building ids of businesses the family owns from the start, e.g. a safehouse) | movement, mission |
| `[Dynasty]` | WifeEngagement, ChildrenGrowUp (0/1; default: the map ini's `[Logic]`, on), Beauties (how many; default 7.4 % of Civilians, at least 1) | movement, mission, conquest |
| `[Mission]` | Script (Lua file, relative to the scenario or a virtual path) | mission |
| `[Conquest]` | MapSetup, BossGraph, World (the original chapter's scripts), AIFamilies, Boss, Portrait, StartJob | conquest |
| `[Sandbox]` | the SANDBOX's rules for a conquest game (the keys and their ranges: `src/game/campaign/sandbox.cpp`): start (arrival, boss, takedown), money, men, mentype, bullets, medikits, businesses, car; rivalmoney, rivalmen, rivalsallied; income, menprice, weaponprice (per cent); goalfamilies, goalbusinesses, goaldistrict, goalcity, goalmoney, goaldays, timelimit (minutes). The city's side of the rules are plain keys: `[Units]` Police (0 none, 1, 2 two patrols a station), Chief (0: no Chief of Police), Civilians; fogofwar (default, off, all); `[Scenario]` FogOfWar (0 off, 1 on, 2 off and every rival with his plans on the maps), Weather (clear, rain, snow, fog, changing) | conquest |
| `[Test]` | Script (autopilot for automated runs). Automated runs only: PlayerDamageTaken (scales the damage your men take), HurtLeader = seconds, damage (the gang's first man), HurtType = seconds, type, damage[, family] (e.g. the boss), Dynasty = 1 (the capo engages a beauty, marries and has a child by himself), StealCar = 1 (take the nearest traffic car), Reorder = seconds (the gang gets a move order 8 m to the side as by the mouse - their answers, speech 32), ReportFamilies = seconds (log who is left of each family), AddXp = seconds, xp (each of your men gets it three times), ReportXp = seconds (log everybody's experience and level), Campaign = 1 (a `Chapter = N` test counts for the profile's campaign), BuyWeapon = seconds, WEAPON[, ...] (the shop's rules for every man), OpenShop = seconds (your arms dealer's shop), Crouch = seconds (the gang crouches), Secondary = seconds (the gang takes its secondary attack, F4), Bomb = seconds[, x, z] (the gang's first Bomber blows up the business there - without x, z the nearest one that is not yours), Bribe = seconds (the gang's businessman or lawyer bribes the nearest civilian), Office = seconds (they sit in the office of your safehouse; with none, the nearest free one becomes yours), Extort = seconds[, ...] (the gang's first man asks the nearest store manager to pay; refused, the gang fights his muscle), AttackCivilian = seconds, PoliceChase = seconds, x, z (the family's wanted level 999, the gang walks to the nearest cop, holds its fire and runs to x, z once a cop goes after one of them: the cops give up the chase), StationAlarm = seconds (W.1b: the family's wanted level 20, your first man walks into the nearest police station, then its nearest cop: the cop attacks him and alerts his station; best with --no-autopilot), Crowd = seconds (W.2b: the clock to 20 h and 12 game hours in 3 minutes; the crowd's target and count every 30 s), Panic = seconds (W.2c: your first man's shot into the air scares the civilians within 20 m; who was near, in his area, ran and stayed, and 15 s later how many still panic), Talk = seconds (W.2d: for 90 s every civilian's look for a partner searches - TalkChance 1; each talk's start, the two standing face to face and its end, then a summary; the camera looks at a talking pair, best with --no-autopilot), CrateChance = 0-1 (the chance that a dead man leaves a crate; normal difficulty 0.2) | mission, conquest, movement |

The comments at the top of `src/modes/tactical/tactical_mode.h` and `src/modes/shootout_mode.cpp` describe every key, and `scenarios/09_restaurant_shootout.ini` is a complete example.

## Mission scripts

`Type = mission` runs everything of the movement mode plus a Lua 5.0 script. The script runs as a coroutine: waiting never freezes the game. `scenarios/10_collection_day.ini` with `scenarios/missions/collection_day.lua` is a complete example, written for Reborn (story, names and texts are Reborn's own).

A mission is a list of **stages**, so that it can be saved at any time. `setup` runs once when the stage begins (spawning, dialogs, new objectives), `run` waits until the stage is done. Anything that must survive saving and loading goes into the `state` table; a loaded game continues with `run` of the saved stage.

```lua
stage("meet", {
    setup = function()
        music(levelsetting("Startup", "SplashMusic"))   -- the level's splash is already the loading screen
        local x, z = entrance(24)                            -- in front of building 24's door
        state.boss = spawn("NPCBOSS", "ally", x + 1, z, 90, "", "Don Carlo")
        setobjective("meet", "Find Don Carlo")
        setmarker(x, z)
    end,
    run = function()
        waituntil(function() return distance(players()[1], state.boss) < 5 end)
        completeobjective("meet")
    end,
})

stage("talk", {
    autosave = true,                                         -- saves after the setup
    setup = function()
        dialog("Don Carlo", "So you are the new one. Sit down.", "data/user_interface/telephoneview/vincenzo.png")
        win("Done.")
    end,
})

always(function()                                            -- runs for the whole mission, also after loading
    while true do
        if state.boss and not isalive(state.boss) then lose("Don Carlo is dead.") end
        wait(0.5)
    end
end)

play()
```

Saving is refused while a `setup`, a splash screen or a dialog runs. `state` may hold numbers, strings, booleans and tables of them.

| Function | What it does |
|---|---|
| `stage(name, { setup, run, autosave })` | adds a stage (see above); `play()` runs the stages in order |
| `always(fn)` | a coroutine for the whole mission (watchdogs), restarted after loading |
| `state` | table that is saved with the game |
| `currentstage()` | name of the running stage (`"finished"` at the end) |
| `autosave()` | saves the game after this frame |
| `wait(s)` / `sleep(s)` | waits `s` seconds of mission time (stops while a splash screen or dialog is open) |
| `waituntil(fn [, step])` | waits until `fn()` returns true |
| `parallel(fn)` | runs `fn` as another coroutine next to the mission (watchdogs, side stories) |
| `splashscreen(image, text [, music, headline])` | the original's splash screen (picture, orange headline, story, START); continues when closed. The level's own `[Startup]` splash is shown by the loading screen |
| `dialog(speaker, text [, portrait])` | the original talk dialog; shows the speaker's live portrait when a man of that name (or character type, e.g. "VINCENZO") is in the city, else the `portrait` picture; continues when closed |
| `onscreenmessage(text [, seconds])` | message in the middle of the screen |
| `setobjective(id, text)`, `completeobjective(id)`, `failobjective(id)` | objective list at the top left |
| `settimer(s)`, `timeleft()` | countdown at the top (`settimer(0)` hides it) |
| `setmarker(x, z)`, `setmarker()` | pulsing target marker (distance shown next to the newest objective) |
| `camera(x, z [, yaw, pitch, distance])` | moves the camera |
| `music(path)`, `sound(path)` | music stream / sound effect |
| `spawn(type, team, x, z [, facing, weapon, name])` | new unit, returns its id; team = player, enemy, ally, civilian |
| `players()` | ids of the living player units |
| `isalive(id)`, `getposition(id)`, `distance(a, b)`, `distanceto(id, x, z)`, `anyalive(ids)` | unit queries |
| `moveto(id, x, z [, run])`, `attack(id, target)`, `joingang(id)` | unit orders |
| `hire()` | one man waiting in one of your businesses joins the gang, paid from the family's money (as the HIRE button); false if none can be hired |
| `killcount()`, `countnear(x, z, radius, team)` | enemies killed; units near a point (team or `any`) |
| `openbuilding(id)`, `entrance(id)` | open a building's interior; the point in front of its door |
| `levelsetting(section, key)` | a value from the original level ini |
| `family.addmoney(amount)`, `family.getmoney()` | the player family's money (needs `[Features] Family = 1`) |
| `family.setboss(id)` | makes the unit the family's boss (an NPC boss such as Vincenzo) |
| `building.buildingtoworld(id, x, y)` | the original's building coordinates: metres from the back left corner of the whole business, y towards the door |
| `charactercmd.inoffice(id, building)` | the unit works in the building's office: sits on the office chair (the cost map's work spot) behind the desk playing `IN_OFFICE`; nobody pushes him and the others walk around his chair until a move order stands him up |
| `charactercmd.setdirection(id, dir)`, `charactercmd.setposition(id, x, z)` | `"NORTH"` (−Z), `"SOUTH"`, `"EAST"`, `"WEST"`; place a unit exactly |
| `family.setname([player,] name)` | a family's name in the panels; players are numbers: 0 is you, 1.. are rival families |
| `buildingcmd.buildingbuy(building [, player])` | the family owns the business (free, like the original's map setups; needs `[Features] Economy = 1`) |
| `buildingcmd.startextortion(building, player, share)`, `buildingcmd.stopextortion(building)` | the family takes `share` % of the takings |
| `building.getowner(b)`, `building.getextortioner(b)` | the player number, or nil |
| `building.getrevenue(b)`, `building.getname(b)`, `building.getbusinesskind(b)`, `building.canbeowned(b)` | money made in the last 10 minutes; "Restaurant / Speak-easy"; `RESTAURANT`, `ARMSDEALER`, `FACTORY`, `SAFEHOUSE` …; can it be taken over |
| `building.findbusinesses(kind, x, z [, radius])` | front building ids of that kind (`ANY` for all), nearest first |
| `building.getstoremanager(b)`, `building.getcounter(b)` | the store manager's unit id; where a customer stands at his counter |
| `family.getownedbuildings([player])`, `family.getextortedbuildings([player])` | lists of building ids |
| `reborn.setfeature(name [, on])`, `reborn.feature(name)` | switch one of the systems on or off during the mission (e.g. `"phone"` once you are the boss) |
| `reborn.showbusiness(building [, dialog])` | opens the business panel (and the store manager's dialog) - tutorials and tests |
| `family.addammo([player,] pool, amount)`, `family.getammo(pool)` | the family's ammunition stocks: 0 bullets, 3 medikits, 4 explosives, 5 chemicals (`[Features] Recruiting = 1`: reloading uses them up) |
| `building.gettablerecruits(b)` | unit ids of the men for hire at the business's tables |
| `reborn.showhire(id)` | opens the "hire" dialog of a man for hire - tutorials and tests |
| `win(text)`, `lose(text)` | ends the mission |
| `missiontime()`, `testrun()`, `log(text)`, `localize(text)` | helpers |
| `translate(english, german)` | the German of one of the script's texts (dialogs, objectives, messages, win/lose): shown on a German copy of the game. Write the file in Latin-1. |

If the whole gang dies the mission is lost even when the script does not check for it.

## Original chapters (Type = conquest)

A conquest scenario runs the original game's own chapter scripts instead of a Reborn mission script.
`scenarios/11_little_italy_original.ini` plays chapter 1:

```ini
[Scenario]
Type = conquest
Level = data/maps/conquest/little_italy/con1/little_italy.ini

[Units]
Player = NONE                ; the map setup places your family

[Conquest]
MapSetup = data/maps/conquest/little_italy/con1/_mapsetup.lua    ; places the families (runs once)
World = data/maps/conquest/little_italy/con1/world.lua           ; the chapter's rules (runs all game)
BossGraph = data/maps/conquest/little_italy/con1/_bossgraph.ini  ; the boss's chain of jobs
AIFamilies = 1
Boss = Vincenzo
Portrait = data/user_interface/telephoneview/vincenzo.png
; StartJob = Mission3_3      ; optional: start the chain at this job
```

While you work for a boss there are no phone calls (the original: text 0x68931c). When he
wants to talk to you (text 0x694db0) he is marked: walk your capo up to him and his dialog opens - a job
offer has **I'M ON IT!** and **LATER**. While a job runs, walk back to him to report. Once you are the boss yourself
his jobs end, and the telephone at the top works with one of your leaders in your safehouse ("in office"). The job's short text is shown at the top left
and its targets are marked in the world.

`_bossgraph.ini` lists the jobs: `Script` (the job), `GuardScript` (returns true when the job can be played now),
`Description`, `ExtraArguments` (handed to the script) and `EdgeNN = ( Target = ..., Weight = ..., Locked = ... )`,
the next jobs chosen by weight. A mod can override the graph, or any of the scripts, with its own file.

The scripts use the original engine's Lua API (`mm`, `fw`, `mission`, `family`, `character`, `charactercmd`,
`building`, `buildingcmd`, `util`, `map`, `world`, `sound`, `ui`), which Reborn implements in
`src/script/original_api.cpp`. A function that is not implemented yet logs
`original API: <name> is not implemented yet` once and returns nothing.

Saving works like in every mode (F6, the menu, and the scripts' own `fw.autosave` points). A saved game keeps the
families, the world-state tags (`fw.definewstag`), contracts and markers; the job that was running starts again from
Vincenzo's offer when the game is loaded. The scripts guard one-time rewards and splash screens with world-state tags,
so they are not given twice (one exception in chapter 1: the $20000 at the start of the first T-Gun job).

## Wife and children ([Features] Dynasty = 1)

Beauties walk the streets (the original's text 0x689e50 in three looks). With your capo selected:

* **right click a beauty** - he walks to her and she names her price ($3000 - $15900): pay it and she is your fiancee.
* **right click a priest** (in a church) with your fiancee beside him - the wedding: text 0x68a240.
* **right click your wife** - only once you are the boss (boss mode NOBOSS) and own a safehouse: they go home, and after
  50 s of "do not disturb" a child is born. 100 s later, in the safehouse, it grows up into a leader of your gang.

The rules and numbers are the original's; `src/game/families/dynasty.h` lists them with their places in gangland.exe.
Saved games keep the wife, the children and a running "do not disturb".

## Campaign

The campaign chapters are the game's own Conquest maps (`data/maps/singleplayer.ini`). A chapter is played straight from those files: its level ini names the original scripts that run it (`[Logic] Setup`, `WorldScript`, `BossGraph`), and its people, cars and rival families come from the same file. A scenario with `[Scenario] Chapter = N` (or a level ini path) starts from chapter N and overrides only what it sets. A chapter unlocks when the one before it is completed by the player's profile.

## Mod scripts (milestone T.7)

Every `scripts/*.lua` of an enabled mod starts from the top when a game begins - a campaign chapter, skirmish,
a scenario - and stops when it ends. Each script has its own Lua 5.0 state (`string`, `table`, `math`,
`coroutine`; no `io` / `os`). The top of the script, every event handler and every bound key run as coroutines,
so each of them may `wait`:

| Call | What it does |
|---|---|
| `wait(seconds)` | lets the game go on for that many game seconds (the pause stops them) |
| `on(event, function)` | `"gamestart"`; `"second"` (n); `"keypressed"` (key name); `"mankilled"` (type, team: 0 yours 1 enemy 2 ally 3 civilian, 1 if your men killed him); `"buildingtaken"` (name, new owner family: 0 yours -1 nobody, previous owner) - also when a chapter's script hands out buildings |
| `bindkey(key, function)` | the key (SDL's names: `"F7"`, `"Insert"`, `"k"`) is the mod's in the game from then on |
| `gametime()` | seconds since this game began |
| `modoption(name)` | the player's choice for `[Option.<name>]` (nil if the mod has none) |
| `log(text)` | a line in reborn.log |
| `ui.message(text)` | the game's message line |
| `family.getmoney()`, `family.addmoney(n)` | your family's money |
| `gang.healall()` | your men back to full health; returns how many |
| `gang.setgodmode(on)`, `gang.setinfiniteammo(on)` | your men take no damage; they reload without using up the family's ammunition (until switched off or the game ends) |
| `gang.spawn(type)` | a man of that character type (`"GUNMAN"`, `"HOODLUM"` ...) joins your gang next to your leader; his id or nil |
| `gang.spawncar(type)` | a car of that type (`data/text/vehicleproperties/<type>.ini`) parked next to your leader |
| `world.setweather(kind)`, `world.getweather()` | `"clear"`, `"fog"`, `"rain"`, `"snow"`, or `"auto"` for the day's own weather |
| `world.settime(hour)`, `world.gettime()` | the clock |
| `ui.panel{...}`, `ui.button{...}`, `ui.label{...}` | a widget of the mod's own interface (see below); returns its id |
| `ui.set(id, {...})` | changes the fields given |
| `ui.show(id)`, `ui.hide(id)` | a hidden panel hides everything on it |
| `ui.remove(id)` | the widget and everything on it go |

### The mod's own interface

The game adds no button for mods. A mod that wants an interface draws it itself with widgets; a mod may have none
(a mod that changes the weather, or adds a weapon). The widgets are made once and stay until they are removed or the
game ends; the game draws them over the running game every frame, so a script changes them only when something
changes (`ui.set`). A **panel** is a box that holds other widgets, a **button** is a box that lights up under the
mouse, a **label** is text (with a background if it has a `color`). Panels and buttons keep the clicks on them from
the world; a label lets them through unless it has an `onclick`.

| Field | |
|---|---|
| `x`, `y`, `w`, `h` | position and size in the interface's units: the game's 1024 x 768 canvas, scaled to the window (default size 100 x 24) |
| `anchor` | `"topleft"` (the default), `"top"`, `"topright"`, `"left"`, `"centre"`, `"right"`, `"bottomleft"`, `"bottom"`, `"bottomright"`: the point of the screen and of the widget that `x`, `y` measure from. The screen is the visible one: on a wide window the canvas has more room left and right, and an anchored widget stays at its edge (`anchor = "bottomright", x = -10, y = -40` is 10 units in from the right and 40 up from the bottom) |
| `parent` | a panel's id: the widget is placed in the panel (the anchor then names the panel's points) and is hidden with it. The panel must be made first |
| `visible` | `false` hides it (`ui.show` / `ui.hide` do the same) |
| `text`, `align`, `fontsize`, `textcolor` | one line, centred in the height and shrunk to the width if it is too long; `align` is `"left"`, `"centre"` or `"right"` (buttons: centre, the others: left); the size in canvas units (15) |
| `color`, `hovercolor`, `border`, `borderwidth`, `radius` | the background, the background under the mouse (buttons, and widgets with an `onclick`), the frame's colour and thickness, the corners' radius |
| `image` | a picture over the background, stretched to the widget: a virtual path, so a mod ships its own under its `data/` folder (`image = "data/mods/mymod/icon.png"`) |
| `onclick` | a function, run as a coroutine like a bound key's (it may `wait`); it gets the widget's id. `onclick = false` removes it |

Colours are `"#rrggbb"`, `"#rrggbbaa"` or `{r, g, b, a}` from 0 to 1; `false` draws none. Without them a panel and a
button are dark glass with a blue frame, and the text is light. Text is shown as it is (not translated). Widgets made
later are drawn over those made earlier.

```lua
-- a button at the left edge that opens a panel with one switch
local panel = ui.panel{ x = 80, y = 380, w = 200, h = 60, visible = false }
local open = false
ui.button{ x = 4, y = 400, w = 70, h = 22, text = "MY MOD", onclick = function()
    open = not open
    if open then ui.show(panel) else ui.hide(panel) end
end }
local god = false
local row = ui.button{ parent = panel, x = 8, y = 8, w = 184, h = 24, text = "God mode: OFF" }
ui.set(row, { onclick = function()
    god = not god
    gang.setgodmode(god)
    ui.set(row, { text = god and "God mode: ON" or "God mode: OFF" })
end })
```

A script that does not load (a syntax error) is found at start-up; a script that stops with an error is logged.
Both show the mod as ERROR in the MODS screen with Lua's message, and the game goes on. `mods/toolbox` is an example
(it ships switched off): god mode, infinite ammunition and money, the weather, the clock and healing, on keys and in
a panel of its own behind a TOOLBOX button at the left edge; its options choose what is on at the start and whether
the button is shown.

```lua
-- from mods/toolbox/scripts/toolbox.lua
bindkey("F7", function() setgod(not god) ui.message("Toolbox: god mode " .. onoff(god)) end)
on("second", function()
    topup()       -- the money back to 1,000,000
    showclock()   -- ui.set on the clock's label
end)
```

## For engine developers

* `core/mod_manager` discovers and mounts mods, and `core/vfs` holds the layers.
* `script/mod_scripts` runs the mods' scripts; a game mode reports their events with `GameMode::TakeModEvents`
  and does what they ask with the `GameMode::Mod...` functions (`modes/tactical` has them all).
* Code never opens game files directly. It always goes through `GetVfs()` or `IniFile::Load`, so everything stays overridable.
* New gameplay is a new game mode (`src/modes/`) configured from scenario ini sections, so mods can use it through scenarios.

## Whole gangs in a scenario (milestone 9.6)

    [Units]
    ; GangN = family, men, x, z, radius, types (| between them), march to x, z (optional)
    Gang1 = 1, 55, 64, 36, 12, HENCHMAN|GUNMAN|HOODLUM|BOUNCER, 140, 85

The men stand around (x, z) within `radius` metres, the types in turn; with a target they walk there and fight
whoever of another family they meet. See scenarios/14_crowded_city.ini.
