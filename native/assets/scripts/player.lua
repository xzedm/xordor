-- Player controller: WASD to run (relative to the camera), Shift to sprint,
-- Space to jump. Needs a rigidBody and a collider on the same entity, and a
-- child named "Model" that is the visible body (it turns to face the way you
-- run; the entity itself stays unrotated so its box collider stays the same
-- size).
--
-- Properties (set per entity in the inspector):
--   speed      run speed in m/s
--   jumpSpeed  upward speed of a jump in m/s
--   camera     name of the camera entity whose view "forward" follows
--   spawn      where to respawn after falling off the world, [x, y, z]
--   coins      how many coins there are to collect (for the status line)

local Player = {}

function Player:onStart()
    self.speed = self.props.speed or 5
    self.jumpSpeed = self.props.jumpSpeed or 8
    self.camera = scene.find(self.props.camera or "Main Camera")
    self.model = self.entity:child("Model")
    self.collected = 0
    self.total = self.props.coins or 0

    -- Coins announce themselves with an event; the player keeps the score.
    -- Neither script knows the other exists.
    events.subscribe("coinCollected", function(data)
        self.collected = self.collected + data.value
        self:showScore()
    end)
    self:showScore()
end

function Player:showScore()
    local text = "Coins: " .. self.collected
    if self.total > 0 then text = text .. " / " .. self.total end
    if self.total > 0 and self.collected >= self.total then text = text .. "   All collected!" end
    game.status(text .. "     WASD run, Space jump, Shift sprint, Q / E turn the camera")
end

-- The camera's forward and right directions, flattened onto the ground, so
-- "W" means "away from the camera" whichever way it looks.
function Player:cameraAxes()
    local forward = Vec3.new(0, 0, -1)
    if self.camera and self.camera:valid() then
        local f = self.camera:forward()
        local flat = Vec3.new(f.x, 0, f.z)
        if flat:length() > 0.01 then forward = flat:normalized() end
    end
    local right = Vec3.new(-forward.z, 0, forward.x) -- forward turned 90 degrees clockwise
    return forward, right
end

function Player:onUpdate(dt)
    local forward, right = self:cameraAxes()
    local move = Vec3.new(0, 0, 0)
    if input.down("W") then move = move + forward end
    if input.down("S") then move = move - forward end
    if input.down("D") then move = move + right end
    if input.down("A") then move = move - right end
    if move:length() > 0 then move = move:normalized() end

    local speed = self.speed
    if input.down("LeftShift") then speed = speed * 1.8 end

    -- Set the sideways velocity directly (snappy controls), keep the vertical
    -- part from physics (gravity, landing).
    local v = self.entity.velocity
    v = Vec3.new(move.x * speed, v.y, move.z * speed)
    -- input.pressed is buffered: a tap is seen by exactly one fixed step.
    if input.pressed("Space") and self.entity:onGround() then
        v.y = self.jumpSpeed
    end
    self.entity.velocity = v

    if self.model and move:length() > 0 then
        self.model:lookAt(self.model:worldPosition() + move)
    end

    -- Fell off the world: back to the start.
    if self.entity:worldPosition().y < -15 then
        self.entity.position = self.props.spawn or Vec3.new(0, 2, 0)
        self.entity.velocity = Vec3.new(0, 0, 0)
        log.info("Respawned")
    end
end

return Player
