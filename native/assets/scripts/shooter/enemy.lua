-- An enemy: walks straight at the player (physics slides it around walls and
-- other enemies), hurts the player while touching, flashes when shot, and
-- bursts into debris when its health runs out.
-- Properties: health, speed, damage, score, color [r, g, b]

local Enemy = {}

function Enemy:onStart()
    self.health = self.props.health or 3
    self.color = self.props.color or self.entity.color
    self.target = scene.find("Player")
    self.flash = 0
    self.attackCooldown = 0
    self.touching = nil
end

-- Called by bullets: bullet's other:send("takeDamage", n).
function Enemy:takeDamage(amount)
    if self.dead then return false end
    self.health = self.health - amount
    self.flash = 0.08
    if self.health <= 0 then self:die() end
    return true
end

function Enemy:die()
    self.dead = true
    events.publish("enemyKilled", { score = self.props.score or 100 })
    local p = self.entity:worldPosition()
    local s = self.entity.scale.x
    for _ = 1, 8 do
        scene.spawn{
            name = "Debris",
            transform = { position = p + Vec3.new(0, 0.3, 0), scale = Vec3.new(0.2 * s, 0.2 * s, 0.2 * s) },
            meshRenderer = { mesh = "builtin:cube", material = { baseColor = self.color } },
            collider = { halfExtents = Vec3.new(0.5, 0.5, 0.5) },
            rigidBody = { velocity = Vec3.new(math.random() * 8 - 4, math.random() * 5 + 2, math.random() * 8 - 4) },
            script = { script = "scripts/shooter/debris.lua", properties = { life = 1.0 } },
        }
    end
    self.entity:destroy()
end

function Enemy:onCollisionEnter(other)
    if other:name() == "Player" then self.touching = other end
end

function Enemy:onCollisionExit(other)
    if self.touching and other == self.touching then self.touching = nil end
end

function Enemy:onUpdate(dt)
    self.flash = math.max(0, self.flash - dt)
    self.attackCooldown = math.max(0, self.attackCooldown - dt)
    self.entity.color = self.flash > 0 and Vec3.new(1, 1, 1) or self.color

    local v = self.entity.velocity
    if self.target and self.target:valid() then
        local to = self.target:worldPosition() - self.entity:worldPosition()
        to = Vec3.new(to.x, 0, to.z)
        if to:length() > 0.1 then
            local dir = to:normalized()
            local speed = self.props.speed or 2.5
            self.entity.velocity = Vec3.new(dir.x * speed, v.y, dir.z * speed)
        end
    end

    -- Bite while touching, at most every 0.8 s.
    if self.touching and self.attackCooldown == 0 then
        if self.touching:valid() then self.touching:send("takeDamage", self.props.damage or 10) end
        self.attackCooldown = 0.8
    end
end

return Enemy
