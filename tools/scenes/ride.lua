-- The road to Rockwell: the opening ride. The map and its roads are made by tools/scenes/ride.py, the car by car.py.
include("ride_car")
include("ride_road")

precache("models/characters/enemies/hungercrab.mdl")
for _, file in ipairs { "ride/idle.wav", "ride/engine.wav", "ride/button.wav", "ride/road.wav", "ride/starter.wav", "ride/start.wav", "ride/key.wav", "ride/shift.wav", "ride/thump.wav",
	"ride/scratch1.wav", "ride/scratch2.wav", "ride/scratch3.wav", "ride/steps.wav", "ride/wipe.wav", "ride/strike.wav", "ride/splash.wav", "ride/sting.wav",
	"ride/static.wav", "thambs/radio1.wav", "thambs/radiomusic.wav", "headcrab/hc_attack1.wav", "headcrab/hc_alert1.wav", "headcrab/hc_alert2.wav",
	"headcrab/hc_idle3.wav", "weather/thunder_close1.wav", "weather/thunder_close2.wav", "weather/thunder_far1.wav", "weather/thunder_far3.wav",
	"debris/glass2.wav", "debris/zap4.wav", "debris/bustcrate1.wav", "models/ride/title.glb" } do precache(file) end
precache("sprites/lgtning.spr")

-- a dirt road at night in the rain: 30 miles an hour, 20 in bends
local CRUISE, BEND = 320, 190

-- the engine was made at 1500 turns a minute: that is a pitch of 100. For each gear: the pitch standing still, and at 500 units a second
local GEAR = { { 45, 470 }, { 31, 211 }, { 22, 122 } }

local function pull(n)
	motor("car", "ride/engine.wav", GEAR[n][1], GEAR[n][2], 0.8)
end

-- foot off, lever, foot down
local function gear(n, from)
	motor("car", "ride/engine.wav", GEAR[from][1] - 12, GEAR[from][2] * 0.8, 0.45)
	sound("ride/shift.wav", "lever", 0.4)
	wait(0.55)
	pull(n)
end
stage("second", function() gear(2, 1) end)
stage("third", function() gear(3, 2) end)
stage("down", function() gear(2, 3) end)

-- how a hand reaches for something, and what the rest of the driver does afterwards
local function act(sequence, rest)
	wait(anim("car", sequence))
	anim("car", rest)
end

stage("start", function()
	fade_out(0)
	-- part("car", "driver", 1)	-- the driver's arms and legs, hidden for now
	attach("key", "car", KEY)
	attach("lever", "car", LEVER)
	attach("radio", "car", RADIO)
	drive("car", "road", 0, 0, 0)
	seat("car", EYE, { side = 125, up = 50, down = 58 })
	wait(1.5)
	fade_in(5)
	wait(6)

	-- it does not start at once. It never does
	usable("key", true)
	wait_for("use_key")
	usable("key", false)
	start("cough")
	act("key_fail", "parked")
	wait(0.6)
	usable("key", true)
	wait_for("use_key")
	usable("key", false)
	start("cough")
	part("car", "gauges", 1)
	act("key_fail", "parked")
	part("car", "gauges", 0)
	wait(1)
	usable("key", true)
	wait_for("use_key")
	usable("key", false)
	start("catch")
	act("key_start", "parked")
	wait(2.2)

	usable("lever", true)
	wait_for("use_lever")
	usable("lever", false)
	start("clunk")
	act("shift", "drive")
	motor("radio", "ride/road.wav", 60, 118, 0.55)
	pull(1)
	drive("car", "road", 150, 45)
	start("road")
	start("rain")
	start("radio")
end)

stage("cough", function()
	wait(0.45)
	sound("ride/key.wav", "key", 0.9)
	wait(0.25)
	sound("ride/starter.wav", "car", 0.9)
	wait(0.1)
	shake(0.5, 1.1)
end)

-- out from under the roof of the station
stage("rain", function()
	wait_driven("car", 330)
	start("drops")
end)

stage("catch", function()
	wait(0.4)
	sound("ride/key.wav", "key", 0.9)
	wait(0.25)
	part("car", "gauges", 1)
	sound("ride/start.wav", "car", 0.9)
	shake(0.6, 0.9)
	wait(1.0)
	shake(1.1, 1.2)
	-- it runs: the loop comes in under the end of the start
	wait(2.3)
	motor("car", "ride/idle.wav", 100, 104, 0.8)
	wait(0.6)
	sound("ride/button.wav", "car", 0.7)
	part("car", "lamps", 1)
end)

stage("clunk", function()
	wait(1.0)
	sound("ride/shift.wav", "lever")
	shake(0.5, 0.4)
end)

-- drops on the windshield, but not in the tunnel
stage("drops", function()
	while true do
		local at = driven("car")
		part("car", "drops", at > AT.tunnel_in and at < AT.tunnel_out and 0 or random(1, 4))
		wait(0.24)
	end
end)

-- the radio plays by itself: BMRF, all night
stage("radio", function()
	wait(3)
	usable("radio", true)
	wait_for("use_radio", 10)
	usable("radio", false)
	start("tune")
	wait(1.2)
	part("car", "radio", 1)
	sound("ride/static.wav", "radio", 0.5)
	wait(1.6)
	silence("radio", "ride/static.wav")
	-- all that he has to say
	sound("thambs/radio1.wav", "radio", 0.9)
	wait(19.8)
	while driven("car") < AT.tunnel_in - 24 * CRUISE do
		sound("thambs/radiomusic.wav", "radio", 0.6)
		wait(23.6)
	end
	sound("thambs/radiomusic.wav", "radio", 0.6)
	wait_driven("car", AT.tunnel_in + 250)
	silence("radio", "thambs/radiomusic.wav")
	sound("ride/static.wav", "radio", 0.45)
	wait_driven("car", AT.tunnel_in + 1300)
	silence("radio", "ride/static.wav")
	part("car", "radio", 0)
	-- after the title it comes back, but nobody is there
	wait_driven("car", AT.houses - 200)
	part("car", "radio", 1)
	sound("ride/static.wav", "radio", 0.35)
	wait_driven("car", AT.storm + 400)
	silence("radio", "ride/static.wav")
	part("car", "radio", 0)
end)

stage("tune", function()
	anim("car", "radio")
	wait(1)
	sound("ride/button.wav", "radio", 0.8)
	wait(1.3)
	anim("car", "drive")
end)

stage("road", function()
	face("neighbour", "car", 50)
	wait_driven("car", 900)
	start("second")
	drive("car", "road", 250, 55)
	wait_driven("car", AT.road + 300)
	start("third")
	drive("car", "road", CRUISE, 40)
	wait_driven("car", 4700)
	lightning()
	wait(1.6)
	sound("weather/thunder_far1.wav", nil, 0.5)
	-- the bend that somebody missed
	state.bend = AT.bend1
	start("bend")
	wait_driven("car", AT.bend1 + 2600)
	lightning()
	wait(1.2)
	sound("weather/thunder_far3.wav", nil, 0.5)

	-- the tunnel: no rain, and the wipers rub
	wait_driven("car", AT.tunnel_in - 600)
	drive("car", "road", 280, 40)
	wait_driven("car", AT.tunnel_out - 400)
	drive("car", "road", CRUISE, 40)
	lightning()
	wait(1.4)
	sound("weather/thunder_far3.wav", nil, 0.6)
	wait_driven("car", AT.village - 300)
	start("down")
	drive("car", "road", 230, 45)
	wait_driven("car", AT.crab)
	go("crab")
end)

-- it comes from the left, off a roof
stage("crab", function()
	spawn { class = "cine_actor", name = "crab", at = { pos("car") }, model = "models/characters/enemies/hungercrab.mdl", sequencename = "jump" }
	attach("crab", "car", { 900, 330, 150 }, { 0, 200, 0 })
	sound("headcrab/hc_attack1.wav", "crab")
	glide("crab", { 57, 3, 47 }, 1.05, { 0, 190, 0 }, 120)
	wait(0.95)
	sound("ride/thump.wav", "crab")
	shake(5, 0.9)
	anim("car", "jolt")
	-- foot on the brake
	drive("car", "road", 45, 210)
	motor("car", "ride/engine.wav", 34, 160, 0.6)
	wait(0.1)
	anim("crab", "flinch")
	wait(0.7)
	sound("headcrab/hc_alert1.wav", "crab")
	anim("crab", "angry")
	glide("crab", { 55, 12, 47 }, 0.8, { 0, 185, 0 })
	wait(1.3)
	anim("car", "drive")
	-- closer, until it is against the glass
	anim("crab", "walk", { speed = 0.8 })
	glide("crab", { 40, 16, 48 }, 1.1, { 0, 180, 0 })
	wait(1.1)
	sound("ride/scratch1.wav", "crab")
	sound("headcrab/hc_idle3.wav", "crab")
	glide("crab", { 31, 16, 56 }, 0.8, { 48, 180, 0 })
	wait(0.8)
	anim("crab", "angry", { speed = 1.2 })
	sound("ride/scratch2.wav", "crab")
	wait(1.0)
	sound("headcrab/hc_attack1.wav", "crab")
	shake(2, 0.3)
	-- and now the other pedal: off with it
	motor("car", "ride/engine.wav", 52, 330, 0.9)
	drive("car", "road", 310, 95)
	wait(0.9)
	-- over the windshield and the roof
	anim("crab", "walk", { speed = 1.3 })
	sound("ride/scratch3.wav", "crab")
	glide("crab", { 19, 13, 71 }, 0.7, { 48, 180, 0 })
	wait(0.7)
	glide("crab", { 6, 10, 78 }, 0.4, { 8, 180, 0 })
	sound("ride/steps.wav", "crab")
	wait(0.4)
	glide("crab", { -44, -4, 78 }, 1.2, { 0, 180, 0 })
	wait(1.2)
	anim("crab", "jump")
	glide("crab", { -330, -30, 4 }, 0.8, { 0, 180, 0 }, 40)
	wait(0.8)
	attach("crab", nil)
	anim("crab", "idle1")
	go("title")
end)

stage("title", function()
	start("third")
	drive("car", "road", 290, 60)
	spawn { class = "cine_actor", name = "title", at = TITLE, model = "models/ride/title.glb", angles = "0 " .. TITLE_YAW .. " 0" }
	wait_driven("car", AT.title - 1250)
	sound("ride/sting.wav", nil, 1)
	wait_driven("car", AT.title + 300)
	remove("title")
	remove("crab")
	for i = 1, WATCHERS do face("watcher" .. i, "car", 45) end
	start("down")
	drive("car", "road", 235, 45)
	wait_driven("car", AT.houses + 1300)
	lightning()
	sound("weather/thunder_far3.wav", nil, 0.8)
	fire("storm")
	wait_driven("car", AT.houses + 2500)
	lightning()
	wait(0.8)
	sound("weather/thunder_close2.wav", nil, 0.7)
	wait_driven("car", AT.storm + 700)
	go("storm")
end)

stage("storm", function()
	start("thunder")
	-- the sign says bend: slowly, and faster only when it is behind him
	state.bend = AT.bend2
	start("bend")
	wait_driven("car", AT.strike - 3900)
	-- the first one hits a tree on the hill
	local x, y, z = TREE[1], TREE[2], TREE[3]
	lightning()
	bolt({ x - 160, y + 120, z + 2400 }, { x, y, z + 20 }, 150, 0.6)
	bolt({ x + 240, y - 120, z + 2300 }, { x, y, z + 20 }, 80, 0.45)
	sound("weather/thunder_close1.wav", nil, 1)
	shake(3, 1)
	-- the second one hits the mast of the dam: the lamp at the landing goes out, and its light in the window
	wait_driven("car", AT.strike - 1500)
	stop("thunder")
	lightning()
	bolt({ MAST[1] + 260, MAST[2] - 200, MAST[3] + 2300 }, MAST, 140, 0.6)
	sound("weather/thunder_close2.wav", nil, 1)
	shake(4, 1.2)
	wait(0.2)
	fire("landing_lamp")
	wait_driven("car", AT.strike)
	go("strike")
end)

-- off the gas before a bend, and on again behind it
stage("bend", function()
	local at = state.bend
	wait_driven("car", at - 500)
	start("down")
	drive("car", "road", BEND, 75)
	wait_driven("car", at + 650)
	drive("car", "road", 255, 30)
	wait_driven("car", at + 1600)
	start("third")
	drive("car", "road", CRUISE, 40)
end)

stage("thunder", function()
	for i = 1, 9 do
		wait(random(26, 48) / 10)
		if driven("car") > AT.strike - 1200 then return end
		lightning()
		wait(0.5)
		sound(i % 2 == 0 and "weather/thunder_close2.wav" or "weather/thunder_far1.wav", nil, 0.7)
	end
end)

stage("strike", function()
	stop("thunder")
	local x, y, z = pos("car")
	-- into the transformer beside the road, and from there into the car
	lightning()
	bolt({ BOXES[1] + 300, BOXES[2] - 260, BOXES[3] + 2300 }, BOXES, 190, 0.6)
	sound("ride/strike.wav", nil, 1)
	wait(0.12)
	bolt(BOXES, { x + 90, y, z + 62 }, 130, 0.45)
	bolt(BOXES, { x + 30, y, z + 74 }, 70, 0.35)
	fade_in(0.8, 235, 242, 255)
	sound("debris/zap4.wav", "radio", 1)
	shake(12, 2.4)
	part("car", "lamps", 0)
	part("car", "gauges", 0)
	part("car", "radio", 0)
	silence("radio", "ride/static.wav")
	drive("car", "off", 400, 0, 300)
	anim("car", "struck")
	motor("car", "ride/engine.wav", 90, 190, 0.8)
	wait(0.35)
	fade_in(0.5, 235, 242, 255)
	bolt(BOXES, { x + 260, y, z + 60 }, 100, 0.3)
	-- through the boards, down to the water
	wait_driven("car", 830)
	fire("rail")
	sound("debris/bustcrate1.wav", nil, 1)
	shake(14, 0.8)
	lightning()
	wait_driven("car", 1180)
	fade_out(0.5)
	wait(0.4)
	motor("car", nil)
	motor("radio", nil)
	sound("ride/splash.wav", nil, 1)
	wait(3.6)
	-- the river takes the car over the dam. Where it lies, episode one begins
	go_map("they2", "telespot1", "river_wake")
end)
