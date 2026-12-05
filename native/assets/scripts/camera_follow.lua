-- Third-person camera: stays behind and above a target and looks at it.
-- Q / E swing it around the target.
--
-- Properties: target (entity name), distance, height, turnSpeed (degrees/s),
--             smoothing (0..1: how much of the remaining way to move each step)

local Follow = {}

function Follow:onStart()
    self.target = scene.find(self.props.target or "Player")
    self.distance = self.props.distance or 7
    self.height = self.props.height or 3.5
    self.turnSpeed = self.props.turnSpeed or 90
    self.smoothing = self.props.smoothing or 0.15
    self.yaw = self.props.yaw or 0
    if not self.target then log.warn("camera_follow: no entity named", self.props.target or "Player") end
end

function Follow:onUpdate(dt)
    if not (self.target and self.target:valid()) then return end
    if input.down("Q") then self.yaw = self.yaw - self.turnSpeed * dt end
    if input.down("E") then self.yaw = self.yaw + self.turnSpeed * dt end

    local r = math.rad(self.yaw)
    local offset = Vec3.new(math.sin(r) * self.distance, self.height, math.cos(r) * self.distance)
    local goal = self.target:worldPosition() + offset

    -- Move a fixed fraction of the remaining way each step: quick when far,
    -- gentle when close. Fixed steps make this the same at any frame rate.
    self.entity.position = self.entity.position:lerp(goal, self.smoothing)
    self.entity:lookAt(self.target:worldPosition() + Vec3.new(0, 1, 0))
end

return Follow
