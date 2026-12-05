-- Turns the entity around an axis at a steady rate (the Phase 3 "Spin"
-- component, now as a script). Properties: axis [x, y, z], degreesPerSecond.

local Spinner = {}

function Spinner:onUpdate(dt)
    local axis = self.props.axis or Vec3.new(0, 1, 0)
    self.entity:rotateAround(axis, (self.props.degreesPerSecond or 45) * dt)
end

return Spinner
