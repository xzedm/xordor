-- A health pack: heals whoever accepts it (the player's heal() says no when
-- already at full health, so the pack stays), then comes back after a while.
-- Properties: amount, respawn (seconds)

local Pack = {}

function Pack:onStart()
    self.base = self.entity.position
    self.away = 0
end

function Pack:onUpdate(dt)
    if self.away > 0 then
        self.away = self.away - dt
        if self.away <= 0 then self.entity.visible = true end
        return
    end
    self.entity:rotateAround(Vec3.new(0, 1, 0), 90 * dt)
    self.entity.position = self.base + Vec3.new(0, math.sin(game.time() * 3) * 0.12, 0)
end

function Pack:onTriggerEnter(other)
    if self.away > 0 then return end
    if other:send("heal", self.props.amount or 25) then
        self.entity.visible = false
        self.away = self.props.respawn or 15
    end
end

return Pack
