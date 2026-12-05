-- Arena shooter: the player.
--   WASD     move (relative to the camera)        mouse   aim
--   left mouse button (or Space)  shoot           Shift   move faster
-- Other scripts talk to the player with send():
--   player:send("takeDamage", 10)   enemies       player:send("heal", 25)   health packs
--
-- Properties: health, speed, fireRate (shots per second), bulletSpeed, damage,
--             camera (entity name)

local Player = {}

local AIM_HEIGHT = 0.9 -- aim at the ground plane at chest height, where enemies are

function Player:onStart()
    self.maxHealth = self.props.health or 100
    self.health = self.maxHealth
    self.speed = self.props.speed or 6
    self.fireDelay = 1 / (self.props.fireRate or 7)
    self.bulletSpeed = self.props.bulletSpeed or 24
    self.damage = self.props.damage or 1
    self.camera = scene.find(self.props.camera or "Main Camera")
    self.model = self.entity:child("Model")
    self.cooldown = 0
    self.invulnerable = 0 -- seconds of mercy after a hit
    self.flash = 0
    self.dead = false
    self.aim = Vec3.new(0, 0, -1)
end

-- ---------------------------------------------------------------- called by other scripts

function Player:takeDamage(amount)
    if self.dead or self.invulnerable > 0 then return false end
    self.health = math.max(0, self.health - amount)
    self.invulnerable = 0.5
    self.flash = 0.2
    if self.health == 0 then self:die() end
    return true
end

function Player:heal(amount)
    if self.dead or self.health >= self.maxHealth then return false end -- the pack stays for later
    self.health = math.min(self.maxHealth, self.health + amount)
    return true
end

function Player:die()
    self.dead = true
    if self.model then self.model.visible = false end
    local p = self.entity:worldPosition()
    for _ = 1, 14 do self:debris(p + Vec3.new(0, 0.8, 0), Vec3.new(0.25, 0.5, 1.0)) end
    events.publish("playerDied", {})
end

-- ---------------------------------------------------------------- helpers

function Player:debris(position, color)
    local v = Vec3.new(math.random() * 8 - 4, math.random() * 6 + 2, math.random() * 8 - 4)
    scene.spawn{
        name = "Debris",
        transform = { position = position, scale = Vec3.new(0.18, 0.18, 0.18) },
        meshRenderer = { mesh = "builtin:cube", material = { baseColor = color } },
        collider = { halfExtents = Vec3.new(0.5, 0.5, 0.5) },
        rigidBody = { velocity = v },
        script = { script = "scripts/shooter/debris.lua", properties = { life = 1.2 } },
    }
end

-- Where the mouse points on the plane y = AIM_HEIGHT, or nil.
function Player:aimPoint()
    local origin, dir = input.mouseRay()
    if not origin or dir.y > -0.01 then return nil end -- no mouse, or looking at the sky
    -- origin + dir * t lies on the plane where its y equals AIM_HEIGHT:
    local t = (AIM_HEIGHT - origin.y) / dir.y
    return origin + dir * t
end

function Player:cameraAxes()
    local forward = Vec3.new(0, 0, -1)
    if self.camera and self.camera:valid() then
        local f = self.camera:forward()
        local flat = Vec3.new(f.x, 0, f.z)
        if flat:length() > 0.01 then forward = flat:normalized() end
    end
    return forward, Vec3.new(-forward.z, 0, forward.x)
end

function Player:shoot()
    local origin = self.entity:worldPosition() + Vec3.new(0, AIM_HEIGHT - 0.8, 0) + self.aim * 0.8
    scene.spawn{
        name = "Bullet",
        transform = { position = origin, scale = Vec3.new(0.22, 0.22, 0.22) },
        meshRenderer = { mesh = "builtin:sphere", material = { baseColor = Vec3.new(1.0, 0.9, 0.35), specular = 0.8 } },
        collider = { shape = "sphere", radius = 0.5, isTrigger = true },
        rigidBody = { velocity = self.aim * self.bulletSpeed, gravityScale = 0 },
        script = { script = "scripts/shooter/bullet.lua",
                   properties = { damage = self.damage, owner = self.entity:name(), life = 1.5 } },
    }
end

-- ---------------------------------------------------------------- every step

function Player:onUpdate(dt)
    self.cooldown = math.max(0, self.cooldown - dt)
    self.invulnerable = math.max(0, self.invulnerable - dt)
    self.flash = math.max(0, self.flash - dt)

    local v = self.entity.velocity
    if self.dead then
        self.entity.velocity = Vec3.new(0, v.y, 0)
        self:drawHud()
        return
    end

    -- Move.
    local forward, right = self:cameraAxes()
    local move = Vec3.new(0, 0, 0)
    if input.down("W") then move = move + forward end
    if input.down("S") then move = move - forward end
    if input.down("D") then move = move + right end
    if input.down("A") then move = move - right end
    if move:length() > 0 then move = move:normalized() end
    local speed = self.speed * (input.down("LeftShift") and 1.5 or 1)
    self.entity.velocity = Vec3.new(move.x * speed, v.y, move.z * speed)

    -- Aim at the mouse (or keep the last direction if it's off the view).
    local target = self:aimPoint()
    if target then
        local flat = target - self.entity:worldPosition()
        flat = Vec3.new(flat.x, 0, flat.z)
        if flat:length() > 0.2 then self.aim = flat:normalized() end
    end
    if self.model then self.model:lookAt(self.model:worldPosition() + self.aim) end

    -- Shoot.
    if (input.mouseDown(0) or input.down("Space")) and self.cooldown == 0 then
        self:shoot()
        self.cooldown = self.fireDelay
    end

    if self.model then
        self.model.color = self.flash > 0 and Vec3.new(1, 0.25, 0.25) or Vec3.new(0.25, 0.5, 1.0)
    end
    if self.entity:worldPosition().y < -10 then self.entity.position = Vec3.new(0, 2, 0) end
    self:drawHud()
end

-- ---------------------------------------------------------------- HUD

function Player:drawHud()
    local h = hud.height()
    -- Health bar, bottom left: a dark frame, then the fill.
    local x, y, w, bh = 24, h - 52, 260, 22
    hud.rect(x - 3, y - 3, w + 6, bh + 6, 0, 0, 0, 0.55)
    local fraction = self.health / self.maxHealth
    hud.rect(x, y, w * fraction, bh, 1 - fraction * 0.8, 0.25 + fraction * 0.6, 0.25, 1)
    hud.text(x, y - 26, "HEALTH " .. math.floor(self.health), 20)

    -- Crosshair at the mouse.
    local mx, my = input.mousePosition()
    if mx and not self.dead then
        hud.rect(mx - 9, my - 1, 6, 2, 1, 1, 1, 0.9)
        hud.rect(mx + 3, my - 1, 6, 2, 1, 1, 1, 0.9)
        hud.rect(mx - 1, my - 9, 2, 6, 1, 1, 1, 0.9)
        hud.rect(mx - 1, my + 3, 2, 6, 1, 1, 1, 0.9)
    end
    -- A red wash when hurt.
    if self.flash > 0 then hud.rect(0, 0, hud.width(), h, 1, 0, 0, self.flash * 1.2) end
end

return Player
