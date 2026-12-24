-- The fire test map: five bottles in the pocket.
stage("start", function()
	wait(0.5)
	for i = 1, 5 do give("weapon_molotov") end
	give("weapon_tommy")
	text("Molotov: hold the attack button to light it, let go to throw")
end)
