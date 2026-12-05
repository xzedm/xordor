-- A collectible: spins and bobs; when the collector walks into its trigger
-- collider it announces "coinCollected" and disappears.
--
-- Properties: value (points), collector (entity name, default "Player"),
--             spin (degrees per second)

local Coin = {}

function Coin:onStart()
    self.base = self.entity.position
    self.phase = self.base.x + self.base.z -- so neighbouring coins don't bob in step
end

function Coin:onUpdate(dt)
    self.entity:rotateAround(Vec3.new(0, 1, 0), (self.props.spin or 120) * dt)
    self.phase = self.phase + dt * 3
    self.entity.position = self.base + Vec3.new(0, math.sin(self.phase) * 0.15, 0)
end

function Coin:onTriggerEnter(other)
    if other:name() ~= (self.props.collector or "Player") then return end
    events.publish("coinCollected", { value = self.props.value or 1 })
    self.entity:destroy()
end

return Coin
