# Boat Physics and Water VFX Architecture

## Sources reviewed

- Epic Inside Unreal: Prototyping Sailing Mechanics
  - https://www.youtube.com/watch?v=6ilTf94qXwc
- Ghislain Girardot, Advanced Boat Simulation Parts 1-4
  - https://www.youtube.com/watch?v=hbrBCOxeLqw
  - https://www.youtube.com/watch?v=buboAqQfj1k
  - https://www.youtube.com/watch?v=aNLzUoGWMhc
  - https://www.youtube.com/watch?v=29hrqTWC2R0
- Local subtitle transcripts supplied by the project owner.

## Ownership rule

Box3D remains authoritative for anything that can affect gameplay, replication,
or future simulation state:

- fixed-step hull pose and velocity;
- force, torque, recoil, collision impulse, and damage;
- multi-point buoyancy and drag;
- local analytic wave height and normal;
- immersion depth and depth change at hull sample points;
- cannonball water crossings and debris flotation.

Niagara remains presentation-only:

- bow spray, side splash sheets, droplets, and mist;
- wake ribbons and churn;
- persistent/diffusing foam render targets;
- cannonball splash particles and foam stamps;
- optional local visual ripple propagation.

Do not copy Part 1's GPU-to-CPU Niagara buoyancy readback. It solves the inverse
problem from this project and would weaken determinism. Export the existing
Box3D water-contact state to Niagara instead.

## Recommended bridge

Add one showcase-safe water VFX component to `APharaonShipPawn`. At render rate,
it should publish a bounded array derived from the existing buoyancy grid:

- world position;
- local water surface Z and normal;
- signed immersion depth;
- immersion-depth delta since the previous fixed step;
- point velocity, split into planar and vertical components;
- hull forward/right vectors and speed;
- most recent collision impulse and age.

Feed those values to a Niagara system through user parameters or a Niagara Data
Channel. Do not create a second wave evaluator in Niagara: the values must come
from `UBox3DBuoyancyComponent`, which already matches gameplay.

Splash spawn weight should increase with:

`max(depth, 0) * max(depthDelta, 0) * planarSpeedIntoSurface`

This follows Part 3's useful depth/velocity logic while retaining Box3D as the
source of truth. Niagara owns randomization, mesh/ribbon selection, lifetime,
color, and size.

## Staged effects

1. **Hull spray:** one Niagara system per visible ship, fed by 12-24 perimeter
   samples. Spawn only where a point is near the surface and entering water.
2. **Wake:** use stern sample positions and planar Box3D velocity. Keep it local
   and cosmetic; do not push wake motion back into floating bodies.
3. **Foam:** one player-following, texel-snapped Grid2D or scene-capture buffer.
   Rate-limit capture/update and stamp both ships, cannon splashes, and debris.
4. **Ripples:** add a small local render-target propagation system only after
   hull spray and foam are stable. The Gerstner surface remains authoritative.

## Boat cap / deck mask

Part 4's robust solution is a ship cap mesh written to Custom Depth, with the
water material rejecting pixels where cap depth is in front of water depth. The
current `WaterExclusionMask` is a visible, collision-free plankwood deck insert
because the showcase ship mesh has an open interior and the active
`WaterBodyCustom` material has no cap-mask hook. A future material pass should:

1. keep the ship-local cap geometry;
2. enable Custom Depth on the cap;
3. add the CustomDepth-vs-PixelDepth rejection to the cartoon water parent;
4. hide the cap from the main pass only after the original ship has a real deck
   surface beneath it.

## Performance constraints

- Never run gameplay buoyancy or damage from Blueprint Tick or Niagara readback.
- Keep arrays bounded and reuse one Niagara component per ship.
- Cull or reduce samples for distant/enemy ships.
- Use one local foam buffer, snapped to texels as the capture follows the player.
- Limit render-target update frequency independently of Box3D's fixed step.
- Treat propagated waves as visual unless their state is added to the analytic
  CPU surface and covered by deterministic tests.
