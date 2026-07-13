# Box3D Broadside Escalation Design

## Objective

Make the Pharaon demo a sustained naval physics fight: the player's Monte Cristo
can keep firing, larger mixed enemy groups stay active, and every damaging
cannon strike visibly removes timber from enemy hulls. Box3D remains the only
authoritative rigid-body simulation. Geometry Collections supply render geometry
and stable leaf identities but never run Chaos physics.

This design narrows and supersedes the runtime-fragment portions of
`2026-07-13-cannon-fodder-destruction-design.md`. It retains exact Geometry
Collection leaves instead of requiring a new editor-baked static-mesh catalog.

## Gameplay Rules

### Player Ammunition

- `UPharaonResourceComponent` gains an explicit infinite-ammunition setting.
- The setting defaults to false so enemies, the helicopter, tests, and reusable
  resource components keep finite magazines.
- `APharaonGameMode::BeginMission` enables it only on the mission's player ship.
- Infinite ammunition makes every positive `TryConsumeAmmo` request succeed
  without changing the displayed magazine count.
- Reload timers, gun count, projectile spawning, and broadside cadence remain
  unchanged. Unlimited ammunition removes downtime, not firing discipline.

### Enemy Pressure

- Skiff waves contain 5, 7, and 9 boats for waves 1, 2, and 3. The formula is
  `3 + 2 * WaveNumber` so later custom waves continue scaling predictably.
- A mission maintains two large `APharaonEnemyShip` vessels independently of the
  skiff wave array.
- Existing map-placed enemy ships are adopted first. The director spawns only the
  missing count, preventing duplicate setup in authored maps.
- Large enemies spawn on deterministic opposite bearings around the player and
  receive broadside approach waypoints plus the player as `TargetActor`.
- Large enemies retain finite ammunition and their existing reload timing.
- Skiff-wave completion remains based on skiffs. The large ships provide sustained
  pressure and high-value fracture targets without blocking every intermission.

## Fracture Ownership

### Intact Hull

The enemy's render-only `UGeometryCollectionComponent` stays attached to the
Box3D ship body. Its collision and Chaos simulation remain disabled. The normal
static hull mesh is hidden only after the Geometry Collection and fragment system
both initialize successfully; otherwise the static mesh remains the fallback.

### Impact Selection

Every damaging direct cannonball hit attempts a release. Candidate leaves must:

- be renderable Geometry Collection leaves;
- remain unreleased;
- overlap the configured physical size range;
- fit the per-hit visible-area budget; and
- lie nearest the actual contact point, with transform index as a deterministic
  tie-break.

Small, medium, and large hits request 2, 3, and 4 leaves respectively. Selection
may return fewer leaves when geometry or pool capacity is exhausted.

### Atomic Activation

For every selected leaf:

1. Reserve a bounded fragment slot. Inactive slots own no rigid body.
2. Spawn the slot's fragment actor and configure its Box3D box proxy from half
   the leaf's measured world bounds before `FinishSpawning`,
   clamped to safe minimum and maximum extents.
3. Position the Box3D body at the leaf centroid and align the leaf-only render
   component so it exactly overlaps the source geometry.
4. Enable the body and apply its initial velocity and angular velocity.
5. Confirm activation succeeded.
6. Only then collapse the corresponding source leaf and dirty the source render
   state.

Failure at any earlier step keeps the source leaf visible. A hit must never hide
the whole hull or create a hole without a matching active fragment.

## Box3D Fragment Motion

The fragment's initial velocity combines:

- the enemy ship's current linear velocity;
- a bounded fraction of the cannonball velocity;
- an outward component derived from the impact point to leaf centroid; and
- a smaller vertical lift proportional to damage tier.

The Box3D body then receives an impulse at the impact-facing side of its proxy.
This produces physical spin from the off-center force instead of relying only on
an arbitrary animation. A small deterministic angular-velocity bias prevents
perfectly symmetrical launches. Large leaves use lower velocity scaling than
small leaves so beams read as heavy timber.

The exact fragment replaces the current duplicate heavy-debris spawn at the same
centroid. The existing splinter pool and Niagara wood impact remain as secondary
detail around the physical leaf.

## Water And Lifecycle

- Each fragment samples the same Water Body surface as the ships.
- Fresh wood floats with drag and angular damping.
- After first immersion, fixed-step waterlogging reduces displaced volume after
  a short delay. Stable slot identity supplies deterministic duration variation.
- A fragment is reclaimed after it remains below the cleanup depth or reaches a
  maximum fixed-step lifetime.
- Reclaim destroys the fragment actor and frees its logical slot. It never
  restores the already removed source leaf. Recreating the actor on the next
  activation is intentional: Box3D shape geometry is immutable after component
  body creation in the current plugin, while impacts are infrequent and bounded.
- Logical pool size remains bounded per enemy. With two large ships this creates
  a known maximum live body count and avoids unbounded combat debris.

## Component Boundaries

- `APharaonGameMode`: player ammo policy, mixed-enemy population, deterministic
  placement, and enemy registration.
- `UPharaonResourceComponent`: finite versus infinite consumption semantics only.
- `APharaonEnemyShip`: impact candidate selection and atomic source-leaf removal.
- `UPharaonHullFragmentPoolComponent`: slot reservation, leaf-sized Box3D proxy,
  launch state, waterlogging, and reclamation.
- `APharaonShipPawn`: shared cannon hit, breach, flooding, and splinter behavior;
  no enemy-specific fracture policy moves into the base class.

No native Box3D library changes are required. All UE/Box3D conversions continue
through `Box3DMath.h`, stored handles are validated, and all activation/reclaim
operations occur outside `b3World_Step` through the existing post-step hit path.

## Failure Handling

- Missing Geometry Collection: keep the static hull and use existing generic
  Box3D debris; combat and damage continue.
- Pool initialization failure: keep the static hull visible.
- Pool exhaustion or invalid leaf: keep that source leaf visible and emit one
  bounded diagnostic.
- Failed large-enemy spawn: continue with adopted/spawned enemies and report the
  actual count.
- A destroyed or sinking enemy is excluded when maintaining the active large-
  enemy population; replacements are not spawned during an active mission.

## Verification

### Automation

- Infinite ammo succeeds without decrementing; finite ammo retains current rules.
- `BeginMission` enables infinite ammo on the player only.
- Wave scaling produces 5, 7, and 9 skiffs.
- The director adopts existing large enemies and spawns only enough to reach two.
- Candidate selection enforces count, size, area, and stable ordering.
- Proxy extents follow leaf bounds within configured clamps.
- Failed activation leaves the source-release state unchanged.
- Successful activation inherits ship/projectile motion and creates a live Box3D
  fragment.
- Repeated impacts never exceed pool capacity.
- Waterlogging is monotonic and submerged/lifetime reclamation returns slots.
- The complete `Box3D.*` suite remains green.

### Live PIE

- The HUD magazine remains available through repeated broadsides.
- Waves visibly contain 5, 7, and 9 skiffs and two large ships are present.
- Repeated bow, beam, and stern hits remove localized pieces without hiding the
  remaining enemy hull.
- Matching pieces fly away, collide, splash, float, waterlog, and sink under
  Box3D.
- A 60-second fight stays responsive and logs no Box3D errors, stale handles,
  failed activation loops, or Geometry Collection render failures.

## Delivery Order

1. Add resource and mission-director tests, then implement player-only infinite
   ammo and mixed enemy counts.
2. Add pure proxy/launch tests and fragment-pool lifecycle tests.
3. Refactor fragment activation to leaf-sized Box3D bodies and bounded recycling.
4. Refactor enemy hit release to tier counts, atomic visibility, and no duplicate
   heavy fragment at exact-leaf centroids.
5. Build, run every Box3D automation test, deploy with Unreal closed, and verify
   the real PIE viewport with cannon impacts.
