-- The game director: runs the waves, keeps the score, and decides when the
-- game is won or lost. It lives on an empty "Game" entity.
--
--   intro -> wave 1 (spawning, fighting) -> breather -> wave 2 ... -> won
--                                 \ player died: lost
--
-- It never touches enemies or the player directly: it spawns enemies and
-- listens for "enemyKilled" and "playerDied" events.
--
-- Properties: waves, a list like [{"grunt": 4}, {"grunt": 3, "runner": 3}]

local Director = {}

-- What each kind of enemy is: look, size and numbers.
local KINDS = {
    grunt  = { mesh = "builtin:cube",   size = 0.9, color = Vec3.new(0.85, 0.2, 0.2),  health = 3,  speed = 2.6, damage = 10, score = 100 },
    runner = { mesh = "builtin:sphere", size = 0.7, color = Vec3.new(1.0, 0.55, 0.1),  health = 1,  speed = 4.6, damage = 6,  score = 150 },
    tank   = { mesh = "builtin:cube",   size = 1.5, color = Vec3.new(0.55, 0.25, 0.8), health = 12, speed = 1.6, damage = 25, score = 500 },
}
local ORDER = { "grunt", "runner", "tank" } -- spawn order within a wave

function Director:onStart()
    self.waves = self.props.waves or { { grunt = 3 } }
    self.wave = 0
    self.score = 0
    self.alive = 0
    self.queue = {}
    self.state = "intro"
    self.timer = 2.5
    self.spawnTimer = 0
    self.spawnPoints = {}
    for i = 1, 8 do
        local p = scene.find("Spawn " .. i)
        if p then table.insert(self.spawnPoints, p) end
    end
    if #self.spawnPoints == 0 then log.warn("director: no entities named \"Spawn 1\", \"Spawn 2\"...") end

    events.subscribe("enemyKilled", function(data)
        self.alive = self.alive - 1
        self.score = self.score + (data.score or 0)
    end)
    events.subscribe("playerDied", function()
        if self.state ~= "won" then self.state, self.timer = "lost", 0 end
    end)
end

function Director:startWave()
    self.wave = self.wave + 1
    self.queue = {}
    for _, kind in ipairs(ORDER) do
        for _ = 1, (self.waves[self.wave][kind] or 0) do table.insert(self.queue, kind) end
    end
    self.state = "fighting"
    self.timer = 2 -- how long the "WAVE n" banner shows
    self.spawnTimer = 0.5
end

function Director:spawn(kindName)
    local kind = KINDS[kindName]
    local point = self.spawnPoints[math.random(#self.spawnPoints)]
    local p = point:worldPosition() + Vec3.new(math.random() - 0.5, 0, math.random() - 0.5)
    local s = kind.size
    scene.spawn{
        name = "Enemy",
        transform = { position = Vec3.new(p.x, s * 0.5 + 0.05, p.z), scale = Vec3.new(s, s, s) },
        meshRenderer = { mesh = kind.mesh, material = { baseColor = kind.color, specular = 0.4, shininess = 32 } },
        collider = { shape = "sphere", radius = 0.5 },
        rigidBody = {},
        script = { script = "scripts/shooter/enemy.lua",
                   properties = { health = kind.health, speed = kind.speed, damage = kind.damage,
                                  score = kind.score, color = kind.color } },
    }
    self.alive = self.alive + 1
end

function Director:onUpdate(dt)
    self.timer = math.max(0, self.timer - dt)
    if self.state == "intro" and self.timer == 0 then
        self:startWave()
    elseif self.state == "fighting" then
        self.spawnTimer = self.spawnTimer - dt
        if #self.queue > 0 and self.spawnTimer <= 0 and #self.spawnPoints > 0 then
            self:spawn(table.remove(self.queue, 1))
            self.spawnTimer = 0.6
        end
        if #self.queue == 0 and self.alive <= 0 then
            if self.wave >= #self.waves then
                self.state = "won"
            else
                self.state, self.timer = "breather", 3
            end
        end
    elseif self.state == "breather" and self.timer == 0 then
        self:startWave()
    elseif (self.state == "won" or self.state == "lost") and (input.pressed("R") or input.pressed("Enter")) then
        game.restart()
    end
    self:drawHud()
end

-- ---------------------------------------------------------------- HUD

local function centered(y, text, size, r, g, b, a)
    hud.text((hud.width() - hud.textWidth(text, size)) / 2, y, text, size, r, g, b, a)
end

function Director:drawHud()
    local w = hud.width()
    hud.text(24, 20, "WAVE " .. math.max(self.wave, 1) .. " / " .. #self.waves, 26)
    if self.state == "fighting" then
        hud.text(24, 52, "ENEMIES " .. (self.alive + #self.queue), 18, 1, 0.75, 0.6)
    end
    local scoreText = "SCORE " .. self.score
    hud.text(w - 24 - hud.textWidth(scoreText, 26), 20, scoreText, 26)

    if self.state == "intro" then
        centered(250, "SURVIVE " .. #self.waves .. " WAVES", 48, 1, 0.9, 0.4)
        centered(310, "WASD move   mouse aim   left click shoot", 22, 1, 1, 1, 0.9)
    elseif self.state == "fighting" and self.timer > 0 then
        centered(260, "WAVE " .. self.wave, 56, 1, 0.9, 0.4, math.min(1, self.timer))
    elseif self.state == "breather" then
        centered(260, "WAVE CLEARED", 48, 0.5, 1, 0.5)
    elseif self.state == "won" or self.state == "lost" then
        hud.rect(0, 220, w, 170, 0, 0, 0, 0.6)
        if self.state == "won" then
            centered(245, "YOU WIN", 64, 0.5, 1, 0.5)
        else
            centered(245, "GAME OVER", 64, 1, 0.35, 0.3)
        end
        centered(320, "SCORE " .. self.score .. "      press R to play again", 26)
    end
    game.status(string.upper(self.state) .. "  wave " .. self.wave .. "/" .. #self.waves .. "  score " .. self.score)
end

return Director
