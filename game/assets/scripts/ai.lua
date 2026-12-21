-- Tangle Run's enemy AI: which way an enemy turns at its next tile.
-- C++ asks with the EnemySteer event (see game/include/luarules.hpp for the view table and the Game functions);
-- the answer is Game.Turn(direction). Grid stepping and the tile map stay in C++.

local Dir = Game.Dir
local Tuning = Game.Tuning

-- Ties between equally good exits go to the earlier one here.
local TieBreak = { Dir.Right, Dir.Down, Dir.Left, Dir.Up }

local function Opposite(direction)
	if direction == Dir.None then return Dir.None end
	if direction % 2 == 1 then return direction + 1 end -- Up <-> Down, Left <-> Right
	return direction - 1
end

local function Sign(value)
	if value > 0 then return 1 end
	if value < 0 then return -1 end
	return 0
end

-- The ways out of a tile: never straight back, unless that is the only way.
local function OpenExits(col, row, heading, throughDoor)
	local back = Opposite(heading)
	local exits = {}
	local canGoBack = false
	for _, direction in ipairs(TieBreak) do
		if Game.CanEnter(col, row, direction, throughDoor) then
			if direction == back then
				canGoBack = true
			else
				exits[#exits + 1] = direction
			end
		end
	end
	if #exits == 0 and canGoBack then exits[1] = back end
	return exits
end

local function DistanceSquared(col, row, target)
	local across, down = col - target.col, row - target.row
	return across * across + down * down
end

-- The exit whose next tile is strictly nearest the target in a straight line.
local function SteerTowards(view, target)
	local best, bestDistance = Dir.None, 0
	for _, direction in ipairs(OpenExits(view.col, view.row, view.dir, view.throughDoor)) do
		local col, row = Game.Neighbour(view.col, view.row, direction)
		if col then
			local distance = DistanceSquared(col, row, target)
			if best == Dir.None or distance < bestDistance then
				best, bestDistance = direction, distance
			end
		end
	end
	return best
end

-- Steps from each tile to the target, found outwards from the target. Kept until the maze changes: an eaten enemy
-- asks every update on its way home.
local stepsCache, stepsStamp = {}, nil

local function StepsFrom(target, throughDoor, width, Key)
	local stamp = Game.MazeStamp()
	if stamp ~= stepsStamp then
		stepsCache, stepsStamp = {}, stamp
	end
	local cacheKey = Key(target.col, target.row) * 2 + (throughDoor and 1 or 0)
	local cached = stepsCache[cacheKey]
	if cached then return cached end

	local steps = { [Key(target.col, target.row)] = 0 }
	local queue = { { target.col, target.row } }
	local head = 1
	while head <= #queue do
		local col, row = queue[head][1], queue[head][2]
		head = head + 1
		for _, direction in ipairs(TieBreak) do
			if Game.CanEnter(col, row, direction, throughDoor) then
				local nextCol, nextRow = Game.Neighbour(col, row, direction)
				if nextCol and steps[Key(nextCol, nextRow)] == nil then
					steps[Key(nextCol, nextRow)] = steps[Key(col, row)] + 1
					queue[#queue + 1] = { nextCol, nextRow }
				end
			end
		end
	end
	stepsCache[cacheKey] = steps
	return steps
end

-- The exit on the shortest walk to the target; a straight pull if the target can't be reached.
local function SteerAlongPath(view, target)
	local width, height = Game.MazeSize()
	if target.col < 0 or target.row < 0 or target.col >= width or target.row >= height then
		return SteerTowards(view, target)
	end

	local function Key(col, row) return row * width + col end

	local steps = StepsFrom(target, view.throughDoor, width, Key)

	local best, bestSteps = Dir.None, 0
	for _, direction in ipairs(OpenExits(view.col, view.row, view.dir, view.throughDoor)) do
		local col, row = Game.Neighbour(view.col, view.row, direction)
		local count = col and steps[Key(col, row)]
		if count and (best == Dir.None or count < bestSteps) then
			best, bestSteps = direction, count
		end
	end
	if best ~= Dir.None then return best end
	return SteerTowards(view, target)
end

local function SteerRandomly(view)
	local exits = OpenExits(view.col, view.row, view.dir, view.throughDoor)
	if #exits == 0 then return Dir.None end
	return exits[view.roll % #exits + 1]
end

-- Where each personality patrols: the maze's corner on its side. Usually a wall, so the enemy circles the
-- block of walls nearest to it.
local function PatrolTarget(kind)
	local width, height = Game.MazeSize()
	local corner = Tuning.corners[kind + 1]
	local right, bottom = width - 1, height - 1
	if corner == "TopLeft" then return { col = 0, row = 0 } end
	if corner == "TopRight" then return { col = right, row = 0 } end
	if corner == "BottomLeft" then return { col = 0, row = bottom } end
	return { col = right, row = bottom }
end

local function OpenSides(col, row)
	local sides = 0
	for _, direction in ipairs(TieBreak) do
		if Game.CanEnter(col, row, direction, false) then sides = sides + 1 end
	end
	return sides
end

-- The first junction (three or more open sides) from a tile along a heading, at most `lookahead` tiles on. Stops
-- short of a wall, so it is always a tile the player can reach.
local function JunctionAhead(col, row, heading, lookahead)
	local step = 0
	while step < lookahead and Game.CanEnter(col, row, heading, false) do
		col, row = Game.Neighbour(col, row, heading)
		if OpenSides(col, row) >= 3 then break end
		step = step + 1
	end
	return { col = col, row = row }
end

-- The four chase rules, by personality (0 Grit, 1 Snare, 2 Clasp, 3 Wisp).
local ChaseTargets = {}

-- Grit, the bloodhound: the player's tile.
ChaseTargets[0] = function(view)
	return { col = view.player.col, row = view.player.row }
end

-- Snare, the trapper: the next junction on the player's way.
ChaseTargets[1] = function(view)
	return JunctionAhead(view.player.col, view.player.row, view.player.dir, Tuning.snareLookahead)
end

-- Clasp, the flanker: a few tiles past the player on the side away from Grit, along whichever axis Grit is
-- further off on (across, on a tie).
ChaseTargets[2] = function(view)
	local player, ally = view.player, view.ally
	local across, down = player.col - ally.col, player.row - ally.row
	if math.abs(across) >= math.abs(down) then
		return { col = player.col + Sign(across) * Tuning.claspReach, row = player.row }
	end
	return { col = player.col, row = player.row + Sign(down) * Tuning.claspReach }
end

-- Wisp, the stalker: the player's tile from afar; closer than that, the tile as far again directly away.
ChaseTargets[3] = function(view)
	local across, down = view.col - view.player.col, view.row - view.player.row
	if math.abs(across) + math.abs(down) > Tuning.wispComfort then
		return { col = view.player.col, row = view.player.row }
	end
	return { col = view.col + across, row = view.row + down }
end

local function ChaseTarget(view)
	local rule = ChaseTargets[view.kind] or ChaseTargets[0]
	return rule(view)
end

-- Returns the turn and the tile aimed at (none when wandering).
local function Decide(view)
	local goal = view.goal
	if goal == "wander" then return SteerRandomly(view) end

	local target = view.spawn
	if goal == "exit" then
		target = view.exit or view.spawn
	elseif goal == "home" then
		target = view.home or view.spawn
	elseif goal == "patrol" then
		target = PatrolTarget(view.kind)
	elseif goal == "chase" and view.player then
		target = ChaseTarget(view)
	end

	-- Going home is a walk through the maze, not a pull in a straight line: that got stuck below the house.
	if goal == "home" then return SteerAlongPath(view, target), target.col, target.row end
	return SteerTowards(view, target), target.col, target.row
end

local Ai = {}

function Ai:OnCreate()
	Events.Subscribe("EnemySteer", function(view)
		Game.Turn(Decide(view))
	end)
end

return Ai
