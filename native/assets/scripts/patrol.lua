-- Moves back and forth between two points (the Phase 3 "Patrol" component,
-- now as a script). Give it a kinematic rigidBody and a collider and it shoves
-- whatever stands in its way.
-- Properties: from [x, y, z], to [x, y, z], speed (m/s)

local Patrol = {}

function Patrol:onStart()
    self.from = self.props.from or self.entity.position
    self.to = self.props.to or (self.from + Vec3.new(4, 0, 0))
    self.t = 0
    self.direction = 1
end

function Patrol:onUpdate(dt)
    local length = Vec3.distance(self.from, self.to)
    if length < 0.001 then return end
    self.t = self.t + self.direction * (self.props.speed or 2) * dt / length
    if self.t >= 1 then self.t, self.direction = 1, -1 end
    if self.t <= 0 then self.t, self.direction = 0, 1 end
    self.entity.position = Vec3.lerp(self.from, self.to, self.t)
end

return Patrol
