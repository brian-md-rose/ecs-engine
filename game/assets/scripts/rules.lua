-- Tangle Run's rules: what happens when the player eats, is caught or clears the level.
-- C++ detects the event (see game/include/luarules.hpp for the Game functions and the events).

local Rules = {}

local function CheckLevelCleared()
	if Game.PelletsLeft() == 0 then
		Game.ClearLevel()
	end
end

function Rules:OnCreate()
	Events.Subscribe("PelletEaten", function()
		Game.AddScore(Game.PelletPoints)
		CheckLevelCleared()
	end)

	Events.Subscribe("PowerPelletEaten", function()
		Game.AddScore(Game.PowerPelletPoints)
		CheckLevelCleared()
		Game.FrightenEnemies()
	end)

	-- A fruit is a bonus: it is not a pellet, so it does not count towards clearing the level.
	Events.Subscribe("FruitEaten", function()
		Game.AddScore(Game.FruitPoints)
	end)

	-- Each enemy eaten in one fright is worth more than the last.
	Events.Subscribe("EnemyEaten", function(enemy)
		Game.AddScore(Game.NextEnemyPoints())
		Game.SendEnemyHome(enemy)
	end)

	Events.Subscribe("PlayerCaught", function()
		Game.LoseLife()
	end)
end

return Rules
