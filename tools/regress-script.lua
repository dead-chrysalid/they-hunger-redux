-- Checks the script runtime. tools/regress.py script puts this into they22 and they21, plays, saves in the
-- middle of everything, loads, and changes the map. Every check() has to pass, every "expect:" has to be printed.

local function check(name, ok) print((ok and "PASS " or "FAIL ") .. name) end
local function near(a, b) return math.abs(a - b) < 0.05 end

precache("monster_zombie")
local shots, limit = 0, 5

stage("start", function()
	if map == "they21" then
		check("campaign reaches the next map", campaign.visited == 7)
		check("state belongs to one map", state.kept == nil)
		campaign.visited = 8
		return
	end

	-- waits do not drift: 20 of 0.13 s would lose 0.14 s to frames of 0.02 s
	local t = time()
	for i = 1, 20 do wait(0.13) end
	check("waits do not drift", near(time() - t, 2.6))

	-- one stage waits for another
	start("helper")
	check("start runs at once", running("helper"))
	check("wait_until", wait_until(function() return state.helped end, 5) == true)
	check("wait_until gives up", wait_until(function() return false end, 0.3) == false)

	-- the map fires a name, a script hears it
	t = time()
	fire("steam_brk1")
	check("wait_for hears a multi_manager", wait_for("steam1d", 5) and near(time() - t, 0.6))
	check("on() hears it too", state.steam == 1)
	check("wait_for gives up", wait_for("steam1d", 0.3) == false)

	-- a script fires a name, an entity of the map passes it on
	spawn { class = "trigger_relay", at = player, name = "lua_relay", target = "lua_answer", triggerstate = 1 }
	fire("lua_relay")
	check("an entity answers", state.answer == "on" and state.who:class() == "trigger_relay")

	-- monsters
	local x, y, z = pos(player)
	for i = 0, 1 do spawn { class = "monster_zombie", at = { x - 40 + i * 80, y - 200, z }, name = "crowd", spawnflags = 16 } end
	check("spawn", alive("crowd") == 2 and count("crowd") == 2)
	local one = find("crowd", 2)
	check("entity methods", one:class() == "monster_zombie" and one:name() == "crowd" and one:health() > 0)
	check("distance", distance(player, "crowd") > 100 and distance(player, "crowd") < 300)
	one:kill()
	check("kill", alive("crowd") == 1)
	kill("crowd")
	check("wait_dead", wait_dead("crowd", 2))
	remove("crowd")
	wait(0.1)
	check("remove", not exists("crowd") and one:exists() == false)
	go("second")
end)

stage("second", function()
	check("go ends the stage before", not running("start"))
	state.finished = true
end)

stage("helper", function()
	wait(0.2)
	state.helped = true
end)

on("steam1d", function() state.steam = (state.steam or 0) + 1 end)

on("lua_answer", function(who, how)
	state.who = who
	state.answer = how
end)

-- Saved and loaded while these four wait. Nothing may happen twice.
stage("ambush", function()
	check("first part finished", state.finished)
	campaign.visited = 7
	state.kept = "yes"
	local before = time()
	local number = random(1, 1000000)
	state.number = number
	state.runs = (state.runs or 0) + 1
	local x, y, z = pos(player)
	local zombie = spawn { class = "monster_zombie", at = { x, y - 200, z }, name = "ambush", spawnflags = 16 }
	state.zombie = zombie
	wait(0.5)
	state.runs = state.runs + 1
	start("condition")
	start("listener")
	wait(3)			-- here the game is saved
	check("a wait goes on after loading", near(time() - before, 3.5))
	check("nothing is spawned twice", alive("ambush") == 1)
	check("nothing is counted twice", state.runs == 2)
	check("random numbers stay", number == state.number)
	check("entities stay", zombie:alive() == 1 and state.zombie == zombie and zombie:name() == "ambush")
	fire("lua_heard")
	kill(zombie)
end)

stage("condition", function()
	local alone = wait_dead("ambush", 30)
	check("a condition goes on after loading", alone)
end)

stage("listener", function()
	local x = "text\nwith \"everything\" 1 2 3"
	state.text = x
	check("wait_for goes on after loading", wait_for("lua_heard", 30))
	check("text survives", state.text == x)
end)

-- more than the log holds: starts over
-- expect: "long" has done more than
stage("long", function()
	state.long = (state.long or 0) + 1
	for i = 1, 4100 do random(6) end
	wait(1)
	if state.long == 2 then check("a long stage starts over", true) end
end)

stage("back", function()
	check("state is there after coming back", state.kept == "yes" and state.runs == 2)
	check("campaign comes back", campaign.visited == 8)
	check("start runs once", state.steam == 1)
end)

-- expect: script.lua:LINE: unknown name "nosuch"
stage("bad name", function() nosuch() end)
-- expect: "counter" would be forgotten when the game is saved
stage("bad global", function() counter = 1 end)
-- expect: "bad local" changed "shots", a local at the top
stage("bad local", function() shots = math.min(shots + 1, limit) end)
-- expect: runs without end
stage("bad loop", function() while true do end end)
-- expect: there is no stage "nowhere"
stage("bad go", function() local where = "nowhere" go(where) end)
-- expect: too many start each other without a wait()
stage("circle", function() go("circle") end)
-- expect: nothing is called "nobody"
stage("bad fire", function() local who = "nobody" fire(who) fire("steam" .. "wrong") end)
-- expect: state.list can be a number, text, true, false or an entity, not a table
stage("bad state", function() state.list = {} end)
-- expect: kill() changes the game
stage("bad condition", function() wait_until(function() kill("x") end) end)
-- expect: on "misspelt": nothing in the map fires that name
on("misspelt", function() end)
-- expect: fire "misspelt too": nothing in the map has that name
stage("unused", function() fire("misspelt too") end)
