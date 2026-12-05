-- A bullet: a small trigger sphere flying straight (gravityScale 0). It hurts
-- the first thing it touches that has a takeDamage function, then vanishes in
-- a few sparks. Walls stop it too.
-- Properties: damage, owner (name of who fired it: never hit them), life (s)

local Bullet = {}

-- Things a bullet flies through.
local IGNORE = { Bullet = true, Debris = true, ["Health Pack"] = true }

function Bullet:onStart()
    self.life = self.props.life or 1.5
end

function Bullet:onUpdate(dt)
    self.life = self.life - dt
    if self.life <= 0 then self.entity:destroy() end
end

function Bullet:onTriggerEnter(other)
    if self.spent then return end -- already hit something this step
    local name = other:name()
    if name == self.props.owner or IGNORE[name] then return end
    self.spent = true
    -- send() returns nil when the other has no takeDamage: a wall, a crate.
    other:send("takeDamage", self.props.damage or 1)
    local p = self.entity:worldPosition()
    for _ = 1, 3 do
        scene.spawn{
            name = "Debris",
            transform = { position = p, scale = Vec3.new(0.08, 0.08, 0.08) },
            meshRenderer = { mesh = "builtin:cube", material = { baseColor = Vec3.new(1, 0.85, 0.3) } },
            rigidBody = { velocity = Vec3.new(math.random() * 4 - 2, math.random() * 3 + 1, math.random() * 4 - 2) },
            script = { script = "scripts/shooter/debris.lua", properties = { life = 0.35 } },
        }
    end
    self.entity:destroy()
end

return Bullet
