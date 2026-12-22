-- The graveyard ambush of they4, the way the map does it with its multi_manager "grave_mnger", and one thing a
-- multi_manager can't do: the night goes quiet only when every zombie is dead.
-- To try it, copy this file to HungerRedux/maps/they4/script.lua.

stage("start", function()
	remove("grave_mnger")		-- this script does its work
end)

on("grave_mnger", function()		-- the trigger still fires the name
	start("graveyard")
end)

stage("graveyard", function()
	fire("byskull")
	fire("outof_grave3")
	fire("outof_grave4")
	wait(3)
	fire("outof_grave2")
	wait(2)
	fire("bodyeater_spawn")
	wait(1)
	fire("outof_grave1")

	for i, zombie in ipairs { "vent_zombie", "vent_zombie2", "vent_zombie3", "vent_zombie4" } do
		wait_dead(zombie)
	end
	text("The dead are quiet again.")
end)
