-- A short-lived bit that flies off when something is hit or destroyed:
-- spins, shrinks and disappears. Pure decoration ("juice").
-- Properties: life (seconds)

local Debris = {}

function Debris:onStart()
    self.life = self.props.life or 1
    self.total = self.life
    self.size = self.entity.scale
    self.spin = Vec3.new(math.random() - 0.5, math.random() - 0.5, math.random() - 0.5)
end

function Debris:onUpdate(dt)
    self.life = self.life - dt
    if self.life <= 0 then
        self.entity:destroy()
        return
    end
    self.entity:rotateAround(self.spin, 600 * dt)
    self.entity.scale = self.size * (self.life / self.total)
end

return Debris
