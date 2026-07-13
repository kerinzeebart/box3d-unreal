# Modular Enemy Hull Armor Design

## Objective

Make every confirmed cannonball hit on a large enemy ship produce readable,
localized wooden damage without depending on Geometry Collection rendering.
Each enemy carries a 24-panel mock hull armor layer. Attached panels follow the
Box3D ship as render-only components; detached panels become individual Box3D
bodies that fly from the impact, float, waterlog, sink, and expire.

This design supersedes the enemy Geometry Collection fracture presentation in
`2026-07-13-box3d-broadside-escalation-design.md`. It does not change cannonball
damage, flooding, enemy health, scoring, or the Box3D ownership of ship motion.

## Player-Facing Rules

- Every large enemy visibly carries 24 broad wooden armor panels.
- The layout contains eight port panels, eight starboard panels, four bow
  panels, and four stern panels.
- Each face has an upper and lower belt. Upper panels have one durability point;
  lower panels have two durability points.
- A light or medium hit deals one panel damage. A heavy tier-three hit deals two
  panel damage.
- An upper panel therefore detaches on its first hit. A lower panel visibly
  loosens on its first light or medium hit and detaches on its second. A heavy
  hit detaches either kind immediately.
- Damage tiers affect one, two, or three nearby panels respectively. Candidate
  panels are chosen nearest the actual impact, then by stable panel index.
- A non-detaching hit still produces immediate feedback: the panel moves a few
  centimeters outward, gains a small deterministic tilt, and emits the existing
  wood-impact effect.
- Once a panel detaches, the gap remains for the enemy's lifetime. The original
  hull behind the armor always remains visible, so damage never makes the whole
  enemy disappear.

## Visual Layout

Panel definitions are generated deterministically from the enemy hull extents:

- Port and starboard each use four longitudinal columns by two vertical rows.
- Bow and stern each use two transverse columns by two vertical rows.
- Narrow gaps between panels make every loss legible at combat distance.
- Side panels are aligned lengthwise; end panels are rotated across the beam.
- Lower panels sit around the waterline armor belt. Upper panels cover the
  visible topside without blocking cannon meshes or deck gameplay.

The preferred visual is
`/Game/PharaonAssets/Meshes/Props/SM_Pirate_Board_00`. It is a soft, optional
content dependency resolved at `BeginPlay`. Tests and projects without the pack
use `/Engine/BasicShapes/Cube.Cube`, scaled to the same authored panel bounds.
Panel physics dimensions come from the deterministic layout, not imported mesh
bounds, so content substitution cannot change simulation behavior.

## Architecture

### `UPharaonHullArmorComponent`

A new enemy-owned component is the sole owner of armor layout, durability,
attached visuals, detached actors, and fragment lifecycle. Its public surface is
small:

- initialize the 24-panel layout against an owning `APharaonEnemyShip`;
- apply an impact with world point, normal, damage tier, projectile velocity,
  and ship velocity;
- report attached, damaged, detached, and active-fragment counts; and
- expose pure layout, selection, and durability helpers for automation.

The component subscribes to the Box3D world's post-step delegate only for
waterlogging and cleanup state. Cannon hit callbacks already run after the
Box3D step, so body creation never occurs while `b3World_Step` is in flight.

### `APharaonEnemyShip`

`BeginPlay` initializes modular armor. `OnHullHitProcessed` forwards every
confirmed cannonball impact to the armor component after the shared hull damage
and flooding path has completed. Non-cannon damage keeps existing gameplay but
does not consume armor panels.

The previous Geometry Collection mount and exact-leaf release path remains
available behind a default-off compatibility setting for authored experiments.
The production enemy path keeps `HullMesh` visible and uses modular armor.

### Box3D Fragment Representation

Attached armor uses collision-disabled `UStaticMeshComponent`s parented to the
ship's Box3D body. No attached panel creates a second rigid body.

Detachment is atomic:

1. Read the attached component's world transform.
2. Spawn an `ABox3DBodyActor` deferred at that transform.
3. Configure a dynamic body and one `UBox3DBoxShapeComponent` from the panel's
   authored half extents before `FinishSpawning`.
4. Add a render-only static mesh component using the same visual and scale.
5. Add and configure `UBox3DBuoyancyComponent`.
6. Finish spawning and verify the body handle.
7. Apply inherited velocity, cannon impulse, and deterministic angular velocity.
8. Only after successful activation hide the attached panel and mark it detached.

If spawning or body creation fails, the attached panel remains visible and its
durability is restored. A visual gap can never exist without a corresponding
physical fragment.

## Fragment Motion And Water

Initial linear velocity combines the ship velocity, a bounded contribution from
the projectile velocity, an outward impulse from the hit face, and a smaller
upward lift. An off-center impulse creates physical rotation, with a small stable
angular bias to avoid identical launches.

Detached panels use wood density, a two-by-two buoyancy sample grid, the same
Water Body surface mode and cartoon-water amplitude correction as existing hull
fragments, strong linear water drag, and angular damping. Their displaced-volume
scale remains full for a short delay, then decreases deterministically until the
panel founders. A fragment is destroyed after 40 seconds or once it falls 700 cm
below the sampled water surface.

There are at most 24 detached panel bodies per enemy and 48 across the normal
two-enemy mission. Destroyed fragments are not respawned because their source
panel remains permanently missing.

## Effects

- Every panel hit invokes the existing wood-impact Niagara/splinter hook at the
  contact point.
- Detachment reuses the existing cannon breach splash where the impact is near
  the waterline.
- Effects remain cosmetic and never create collision or apply damage.
- Missing effect assets do not block panel damage or Box3D detachment.

## Failure Handling

- Missing Pharaon board mesh: use the engine cube visual.
- Missing Niagara asset: continue with physical detachment and existing audio.
- Invalid owner or unavailable Box3D world: leave armor attached and log once.
- Fragment activation failure: restore durability and keep the panel visible.
- No intact panels: retain normal hull damage and effects without spawning
  generic replacement boards.
- Compatibility Geometry Collection failure: ignore it because the modular
  armor and static hull remain authoritative for presentation.

## Verification

### Automation

- Layout generation returns exactly 24 stable definitions: 8 port, 8
  starboard, 4 bow, and 4 stern, split evenly between upper and lower belts.
- Nearest-panel selection is deterministic, ignores detached panels, and obeys
  the tier count of one, two, or three.
- Upper panels detach after one damage; lower panels loosen after one light hit,
  detach after two, and detach immediately from a heavy hit.
- Repeated hits cannot detach or spawn the same panel twice.
- Failed activation leaves durability and attached visibility unchanged.
- A successful activation creates a valid Box3D body with the authored panel
  extents, inherited ship/projectile motion, and buoyancy.
- Waterlogging decreases buoyancy monotonically and cleanup destroys expired or
  deeply submerged fragments.
- The complete `Box3D.*` automation suite passes before every commit.

### Live PIE

- Both large enemies spawn with all 24 boards visibly surrounding the hull.
- Test shots at port, starboard, bow, stern, upper, and lower belts affect the
  nearest boards.
- Every upper hit and every heavy hit produces an obvious flying board.
- A lower light hit visibly loosens its board; the next hit releases it.
- Detached boards tumble, splash, ride the cartoon waves without yaw jitter,
  waterlog, and eventually sink.
- Enemy base hulls remain visible after repeated impacts and sinking.
- A 60-second fight produces no Box3D errors, stale handles, repeated activation
  failures, or unbounded actor growth.

## Delivery Order

1. Add pure layout, selection, and durability tests.
2. Implement attached panel generation with the soft board mesh and cube
   fallback.
3. Add transactional Box3D detachment, launch motion, buoyancy, waterlogging,
   and cleanup tests and implementation.
4. Route direct enemy cannon hits through modular armor and disable the Geometry
   Collection path by default.
5. Build, run every `Box3D.*` test, deploy with Unreal closed, and complete the
   live PIE matrix before handing the project back for playtesting.
