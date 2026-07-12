# Cannon-Fodder Destruction and Water VFX Design

## Objective

Turn the Pharaon combat demo into a fast, readable naval destruction showcase
without creating a second gameplay simulation. Box3D owns every persistent body,
collision, impulse, buoyancy, waterlogging transition, and sink. Chaos Geometry
Collections provide the intact enemy hull and removable source geometry. Niagara
provides short-lived presentation: muzzle fire, smoke, micro-splinters, spray,
foam, and bubbles.

The defining visual contract is one removed hull leaf to one matching moving hull
fragment. A cannon hit must never make geometry disappear without placing its
corresponding fragment into the world.

## Ownership Boundaries

### Box3D

- Drives ships, cannonballs, detached fittings, hull fragments, cargo, and debris.
- Applies cannon impulse and deterministic scatter on the fixed-step clock.
- Samples the authoritative water surface for buoyancy and water entry.
- Advances water absorption and the float-to-sink transition.
- Determines when fragment bodies are reclaimed by their pools.

### Chaos Geometry Collection

- Renders the intact, pre-fractured enemy hull.
- Supplies eligible leaf transforms, geometry bounds, and stable leaf identities.
- Does not simulate. Released leaves are hidden only after a matching Box3D
  fragment has been activated successfully.

### Niagara

- Renders muzzle flash, cannon smoke, sparks, tiny splinters, impact dust, water
  spray, foam accents, and sinking bubbles.
- Consumes Box3D event positions, normals, velocities, tiers, and water state.
- Never creates collision, damage, buoyancy, or authoritative fragment motion.

## Hull Fragment Pipeline

### Authored Fragment Catalog

Eligible Geometry Collection leaves are represented by a catalog containing:

- stable GC transform index;
- component-space transform and centroid;
- visual bounds and volume proxy;
- matching static-mesh fragment asset;
- Box3D collision half extents;
- material class: wood, metal, or non-releasable;
- eligibility flags for exterior/interior and minimum/maximum size.

The preferred production path is an editor bake that exports eligible hull leaves
to static meshes and writes their metadata into an asset. Runtime extraction is a
fallback only because it complicates pooling, loading, and repeatable tests.

### Runtime Release

On a qualifying hit:

1. Build candidates from eligible, not-yet-released leaves.
2. Reject leaves outside the configured size range or visual-area budget.
3. Score remaining leaves by impact distance, shot-facing alignment, and exposed
   surface suitability.
4. Select 1, 2, or 3 leaves for small, medium, or large direct hits. A single hit
   may not remove more than the configured hull-area budget.
5. Reserve the corresponding pooled Box3D fragment actors.
6. Activate each fragment at the leaf world transform with ship velocity, a
   bounded fraction of projectile velocity, and an outward impulse.
7. Hide each source leaf only after its matching fragment activates.
8. Emit the cosmetic impact event for Niagara.

If no matching fragment can activate, the GC leaf remains visible. Generic heavy
debris may supplement the burst but never substitutes for the removed geometry.

## Fragment Physics and Waterlogging

Every persistent wreckage actor uses the same deterministic lifecycle:

1. **Airborne:** normal Box3D gravity and collision; no water drag.
2. **Freshly afloat:** buoyancy from the authoritative water query, strong angular
   damping, and enough positive buoyancy for readable surface settling.
3. **Waterlogging:** absorption advances on the Box3D fixed-step clock after first
   immersion. Effective buoyancy falls along a configurable material curve.
4. **Foundering:** once effective buoyancy drops below weight, the object sinks
   while underwater drag prevents unstable acceleration.
5. **Reclaim:** after it remains below the cleanup depth or exceeds its maximum
   deterministic lifetime, the object is parked and returned to its pool.

Wood fragments receive a varied but seeded absorption duration within a narrow
range so the wreck field does not sink simultaneously. Metal begins in Foundering.
Sails receive low mass, high drag, and a shorter surface lifetime. Masts and beams
absorb slowly. The variation is derived from stable fragment identity, never
wall-clock time or unseeded randomness.

## Combat Cadence

- Direct cannon hits release actual hull fragments on every damaging strike while
  eligible geometry remains.
- Physical fragments are capped by pools and recycled oldest-first only after the
  one-to-one source-leaf contract is satisfied.
- Niagara micro-debris supplies density without increasing body count.
- Broadside muzzle effects are staggered with trained cannon firing.
- Large hits combine hull fragments, generic deck cargo, smoke, wood dust, sparks,
  water spray when applicable, hull recoil, damage feedback, and salvage.
- Existing damage, flooding, and ammunition rules remain authoritative.

## Niagara Selection and Adaptation

Duplicate selected Sample Pack systems into a Pharaon-owned VFX folder before
editing them. Do not modify marketplace/sample originals.

- `NS_MuzzleFlash`: retain flash, sparks, and smoke; remove bullet-shell output and
  scale it to naval cannon dimensions.
- `NS_Impact_Wood`: retain micro-splinters, wood dust, flash, and optional decal;
  remove large simulated rubble that would conflict with Box3D fragments.
- `NS_SmokePuffLight`: provide lingering cannon smoke with bounded lifetime.
- `NS_Bubble_Burst`: adapt into a cheap sinking-fragment bubble burst.
- Existing Cartoon Water splash/ripple assets remain candidates for surface entry.
- `NS_Explosion_Small` is not adopted wholesale because its landscape, decal,
  camera, collision, and component-renderer dependencies are excessive here.

Frequently spawned effects use Niagara component pooling and auto-release. Systems
use fixed or programmable bounds, the existing gameplay-burst Effect Type, and
distance/quality scalability. World space is the default so particles do not remain
attached to moving cannon or fragment actors after emission.

## Event Bridge

Extend the current cosmetic hooks rather than adding Blueprint Tick logic:

- cannon fired: muzzle transform, ship velocity, gun index;
- hull breached: point, normal, tier, projectile velocity, below-waterline flag;
- fragment released: fragment transform, material, launch velocity;
- water entered: point, velocity, approximate displaced size;
- waterlogging state changed: point, fragment size, foundering start;
- ship water contact: bounded buoyancy sample array for bow spray and wake.

One showcase VFX component per ship translates these events and bounded water
samples into Niagara user parameters. The component is presentation-only.

## Failure Handling

- Missing showcase assets fall back without warnings to existing meshes/effects.
- A failed fragment activation leaves the GC source leaf intact.
- Pool exhaustion cannot hide additional source leaves.
- Invalid GC indices and stale Box3D handles are rejected and logged once.
- Niagara compilation errors disable only the affected cosmetic system.
- MCP does not mutate Gerstner generator arrays. Water tuning uses safe scalar
  properties or authored assets, followed by a saved-editor restart if required.

## Verification

### Automation

- Candidate filtering excludes oversized, undersized, hidden, and ineligible leaves.
- Tier budgets select the expected maximum fragment count and visible-area total.
- A source leaf is not marked released when fragment activation fails.
- One successful release maps to one active Box3D fragment with the expected mesh ID.
- Waterlogging decreases effective buoyancy monotonically on the fixed-step clock.
- Wood floats before foundering, metal sinks immediately, and seeded timings replay.
- Pool active counts and body counts remain bounded during repeated broadsides.
- Existing damage, flooding, sail, deck-part, debris, and determinism tests remain green.

### Live PIE

- Capture before/after evidence for repeated hits on bow, midships, and stern.
- No hit makes an enemy hull section disappear without a visible matching fragment.
- Fragments collide, splash, settle on the rendered water, then sink at varied times.
- Muzzle flash, smoke, wood impact, spray, and bubbles appear at correct transforms.
- A sustained 60-second broadside encounter remains responsive and bounded.
- Output log contains no new `LogBox3D`, Niagara compile, stale-handle, or pool errors.

## Delivery Sequence

1. Add failing tests for fragment selection and activation atomicity.
2. Add the fragment catalog/runtime pool and replace surrogate-only release.
3. Add failing tests and implementation for common deterministic waterlogging.
4. Apply waterlogging to hull fragments, pooled debris, masts, sails, wheel, and cargo.
5. Duplicate and adapt the approved Niagara systems; bind existing and new events.
6. Add hull spray, water-entry splash, foam accents, and sinking bubbles.
7. Build, run the complete suite, deploy with the editor closed, and verify in PIE.

