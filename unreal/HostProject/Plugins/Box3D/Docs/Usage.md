# Box3D for Unreal — Usage Guide

How the plugin is put together and how to drive it from the editor. Everything
here is verified against the UE 5.8 macOS build.

- [Mental model](#mental-model)
- [Quick start](#quick-start)
- [The simulation world (subsystem + CVars)](#the-simulation-world)
- [Components reference](#components-reference)
- [Demo scenes](#demo-scenes)
- [Interacting during Simulate](#interacting-during-simulate)
- [Recording to a Level Sequence](#recording-to-a-level-sequence)
- [Coordinate conventions](#coordinate-conventions)
- [Blueprint / scripting surface](#blueprint--scripting-surface)

---

## Mental model

- Each game/PIE world gets **one Box3D world** owned by `UBox3DWorldSubsystem`.
  It steps on a **fixed 60 Hz timestep** (accumulator) inside the subsystem tick,
  polls Box3D's event arrays after each step, and pushes new poses to the
  components that own bodies. Rendered transforms are interpolated between the
  two most recent fixed-step poses.
- **You never call Box3D while it is stepping.** The step is synchronous inside
  the tick and API entry points assert `!IsStepping()`.
- A **`Box3DBodyComponent`** owns one rigid body and drives its actor's root
  transform. A **`Box3DShapeComponent`** (box / sphere / capsule) attached under
  a body defines collision. For thousands of bodies, use
  **`Box3DInstancedBodiesComponent`** (one instanced-mesh instance per body).
- The world only exists in **game / PIE / Simulate** worlds — there is no Box3D
  simulation in a plain editor (non-playing) world. Before you press Simulate,
  demo actors show a **visual-only preview** of their scene.

## Quick start

**Make any mesh actor simulate with Box3D (the authoring-parity path):**

1. Place an actor with a Static Mesh (e.g. drag `/Engine/BasicShapes/Cube` into
   the level) a few metres above a floor.
2. Select it → **Add Component** → **Box3D Body** (`Box3DBodyComponent`).
   You do **not** need to add a shape component.
3. Press **Simulate** (or Play).

What happens (confirmed via `LogBox3D`):

```
Box3D world created for <Level> (60 Hz, 4 substeps, workers=5, worlds alive=1)
StaticMeshActor_1.Box3DBody: promoting StaticMeshComponent0 to Movable mobility so Box3D can move it
StaticMeshActor_1.Box3DBody: auto-derived box shape (half extents X=50 Y=50 Z=50 cm, center X=0 Y=0 Z=0 cm) from mesh bounds of Cube
```

The actor falls under gravity and rests on the floor — Box3D is driving it. A box
collision hull is derived from the mesh's local bounds automatically; the actor's
mobility is promoted to *Movable* if needed.

> You still need something to land on. A static floor can be another mesh actor
> with a `Box3DBodyComponent` set to **Static**, or one of the demo actors (which
> provide their own ground slab).

## The simulation world

`UBox3DWorldSubsystem` (a `UTickableWorldSubsystem`) owns the `b3WorldId`, steps
it, and exposes native (C++) delegates:

| Delegate | When |
|---|---|
| `OnPostStep(subsystem, stepIndex)` | after every fixed step, events already dispatched |
| `OnSyncRender(alpha)` | once per rendered frame; `alpha ∈ [0,1)` interpolates prev→curr step poses |
| `OnContactEvents(subsystem, events)` | contact begin/end for the step (pointers valid only during the broadcast) |
| `OnSensorEvents(subsystem, events)` | sensor begin/end for the step |

Read-only accessors: `GetBox3DWorldId()`, `IsStepping()`, `GetStepCount()`,
`GetFixedTimeStep()`.

### Console variables

Set these **before world creation** (i.e. before pressing Play/Simulate); they
are read once when the world is created.

| CVar | Default | Meaning |
|---|---|---|
| `box3d.Hz` | `60` | Fixed simulation frequency (steps/sec), clamped to [15, 240]. |
| `box3d.SubSteps` | `4` | Solver sub-steps per fixed step, clamped to [1, 16]. |
| `box3d.Workers` | `0` | Worker threads; `0` = logical cores incl. hyperthreads / 2, clamped to [1, 8]. |
| `box3d.DebugDraw` | `false` | Draw joints, per-shape bounds, and contacts as one-frame debug lines. |
| `box3d.SmokeTest` | `false` | Spawn a falling sphere over a ground plane on world creation and log its settling height (sanity check). |

Gravity is taken from the UWorld's `GetGravityZ()`, converted into Box3D space.

## Components reference

### `UBox3DBodyComponent` (ClassGroup *Box3D*, BlueprintSpawnable)

Owns one rigid body. When it is the actor's root it drives itself; otherwise it
drives the **owner's root component**, so adding it to an existing mesh actor
moves the whole actor. External moves of the driven component (editor gizmo during
Simulate, `SetActorLocation` from script) are written back into Box3D: the body
is teleported, its velocities zeroed, and it is woken.

If there are no shape children and the driven component is a `UStaticMeshComponent`,
a **box shape is auto-derived from the mesh bounds**. Otherwise a dynamic body
with no shapes gets unit mass and no collision (a warning is logged).

| Property | Default | Notes |
|---|---|---|
| `BodyType` | `Dynamic` | `Static` / `Kinematic` / `Dynamic`. |
| `LinearDamping` | `0` | |
| `AngularDamping` | `0` | |
| `GravityScale` | `1.0` | |
| `bEnableSleep` | `true` | |
| `bIsBullet` | `false` | Continuous collision for fast projectiles. |
| `InitialLinearVelocity` | `0` | UE units (cm/s). |
| `InitialAngularVelocity` | `0` | rad/s, UE axes. |

### Shape components — `UBox3DBoxShapeComponent`, `UBox3DSphereShapeComponent`, `UBox3DCapsuleShapeComponent`

Attach under a body component to define collision. The shape's transform relative
to the body becomes its local offset in Box3D. Common properties (base
`UBox3DShapeComponent`):

| Property | Default | Notes |
|---|---|---|
| `Density` | `1000` | kg/m³ (water = 1000); mass is derived from density × volume. |
| `Friction` | `0.6` | |
| `Restitution` | `0.0` | Bounciness, [0, 1]. |
| `bContactEvents` | `false` | Emit begin/end contact events for this shape. |

Box shape adds `HalfExtent` (cm); sphere adds `Radius` (cm); capsule adds
`Radius` + `HalfHeight`.

> **v1 caveat:** an explicit shape child computes its offset relative to the
> **body component**, not the driven root. When a body component drives the
> owner's root, keep the body component at the root origin (identity relative
> transform) or shape offsets are biased. The **auto-shape** path uses the driven
> component and is unaffected.

### `UBox3DInstancedBodiesComponent` (extends `UInstancedStaticMeshComponent`)

High-body-count path: one instanced-mesh instance per dynamic body, batched
transform sync from move events. Instances are only appended (instance index ==
body index). No render interpolation — instances snap to the latest step pose.

```cpp
// BlueprintCallable. Size in cm: Sphere reads Size.X as radius; Box reads Size as half-extents.
int32 AddBox3DInstance(const FTransform& WorldTransform, EBox3DShapeKind ShapeKind,
                       FVector Size, float Density = 1000, float Friction = 0.6, float Restitution = 0.0);
```

### `ABox3DBodyActor`

Convenience actor = a `Box3DBodyComponent` root + a visual-only static mesh. Add
shape children for collision. The mesh is visual only (never collides, not
auto-sized to the shapes).

### Joints — `UBox3DRevoluteJointComponent`

A joint connects the Box3D body on its **owner** (body A) to the body on its
**`ConnectedActor`** (body B). Add the joint component to the actor you want
constrained, point `ConnectedActor` at the other actor (use a **Static** body to
pin to the world), and position/orient the joint component: its **origin is the
pivot** and its **local Z axis is the joint axis**.

| Property | Notes |
|---|---|
| `ConnectedActor` | The other actor; its `UBox3DBodyComponent` is body B. Required. |
| `bCollideConnected` | Whether the two connected bodies collide with each other. |

`UBox3DRevoluteJointComponent` is a **hinge**: the bodies rotate about the
component's local Z axis and are otherwise pinned. Optional swing limits:

| Property | Notes |
|---|---|
| `bEnableLimit` | Clamp the swing (e.g. a door that opens 0–90°). |
| `LowerAngle` / `UpperAngle` | Limits in **degrees**, UE convention, relative to the pose at play start. The component handles the UE↔Box3D handedness sign internally. |

Read the live hinge angle from Blueprint or C++:

| Function | Effect |
|---|---|
| `GetCurrentAngleDegrees()` | `BlueprintCallable`. Current hinge angle in degrees (UE convention, relative to the pose at play start); returns `0` until the joint has formed. |

Both bodies must exist before the joint forms, so — because component `BeginPlay`
order isn't guaranteed — the joint is created as soon as both bodies are valid
(in `BeginPlay`, retried after each step until it succeeds).

> **Making a door stop at the frame:** the door and its hinge anchor are
> joint-connected, and Box3D (by design) **disables collision between two bodies
> a joint connects** — so a door swings *through* its own hinge post even though
> the post is Static. That is why `bCollideConnected` defaults to `false`. To
> stop a door at an angle, use **`bEnableLimit` + Lower/Upper angle** (not
> collision). Set `bCollideConnected = true` only if you truly want the two
> connected bodies to collide (the hinge edge will fight the post).

> **Scope:** revolute is the first joint, now with angle limits. A drive **motor**
> and the other six Box3D joint types (distance, prismatic, spherical, weld,
> wheel, motor) are planned follow-ups on the same `UBox3DJointComponent` base —
> see [Limitations](Limitations.md#joints).

## Demo scenes

Four demos live in the `Box3DDemos` module (`ABox3DSampleActor` subclasses). Each
provides a ground slab and builds its bodies in `BuildScene()`. Place one via its
class (e.g. `/Script/Box3DDemos.Box3DBoxStackDemo`) and press Simulate.

| Demo actor | Tunable property | Range |
|---|---|---|
| `Box3DBoxStackDemo` | `BoxCount` | 1–80 |
| `Box3DFallingBoxesDemo` | `LayerCount` | 1–100 |
| `Box3DLargePyramidDemo` | `BaseCount` | 1–150 |
| `Box3DDominoesDemo` | `RingCount` | 1–40 |

Every demo also inherits from the `ABox3DSampleActor` base:

| Property | Default | Notes |
|---|---|---|
| `GroundHalfExtent` | `(10000, 10000, 100)` cm | Ground slab half extents; the slab's top surface sits at the actor's Z. |
| `bUseActorBodies` | `false` | Spawn one `ABox3DBodyActor` per body instead of instanced-mesh instances (see body modes below). |
| `bAutoRecordTake` | `false` | With `bUseActorBodies`, auto-add every body actor as a Take Recorder source and record across PIE (see [Recording](#recording-to-a-level-sequence)). |

Each demo has two body modes:

- **Instanced (default):** bodies are instanced-mesh instances — fast, scales to
  thousands. This is the benchmark path.
- **Actor mode (`bUseActorBodies = true`):** one `ABox3DBodyActor` per body.
  Slower, keep counts in the low hundreds. **Required for Take Recorder** (see
  below) because actor sources cannot see instanced-mesh instances.

Before Simulate, the demo renders a **visual-only preview** of its scene so you
can frame it in the viewport.

## Interacting during Simulate

While a PIE/Simulate session is running (registered by the editor module):

- **Shift + Left-Mouse** — shoot a bullet-enabled projectile sphere into the
  Box3D world along the camera ray.
- **Ctrl + Left-Mouse** — grab the dynamic body under the cursor with a kinematic
  "mouse" body + motor joint and drag it; release to let go.

(These mirror the upstream Box3D samples' mouse scheme. Programmatic equivalents:
`UBox3DWorldSubsystem::ShootProjectile / TryGrabBody / UpdateGrab / ReleaseGrab`.)

## Recording to a Level Sequence

Tier-1 Take Recorder capture, zero custom recorder code:

1. On the demo actor set **`bUseActorBodies = true`** (actor sources only — keep
   body counts in the low hundreds) and **`bAutoRecordTake = true`**.
2. Save the level.
3. Press Play/Simulate. `LogBox3D` prints `Take recording STARTED … (N body
   actor sources)`. Every body actor is added as a Take Recorder actor source and
   recording starts as PIE begins; it stops when PIE ends.
4. The finished take lands under `/Game/Cinematics/Takes/<date>/` (a master
   sequence plus one subsequence per actor) and scrubs in Sequencer.

Instanced-mode demos **cannot** be recorded this way. Offline `.b3rec` → Level
Sequence import (tiers 2–3) is not implemented — see Limitations.

## Coordinate conventions

All unit and handedness conversion lives in **one header**, `Box3DMath.h` — never
convert anywhere else.

- **UE:** centimeters, Z-up, left-handed, double precision.
- **Box3D (as used here):** meters, Z-up, right-handed, positions double / rest float.
- The mapping mirrors the **Y axis**: `b3 = (X·s, −Y·s, Z·s)` for points
  (`s = 0.01`), `(−X, Y, −Z)` for angular velocity, quaternion `(−qX, qY, −qZ, qW)`.

A handedness sign error is **silent** (a mirrored world still "works"), which is
why functional tests (precession direction, cross-product order) exist alongside
round-trip tests. If you add any API that moves coordinate data across the
boundary, route it through `Box3DMath.h`.

## Blueprint / scripting surface

Body / shape / instanced components are `BlueprintSpawnableComponent`; their
authoring properties are `EditAnywhere, BlueprintReadOnly` (settable in the
Details panel, read-only from graphs).

### Runtime physics (`BlueprintCallable`)

On **`UBox3DBodyComponent`** — all values in UE units (cm, cm/s, kg), safe to
call from graphs; no-ops on a body that hasn't been created yet:

| Function | Effect |
|---|---|
| `AddImpulse(Impulse, bWake)` | Impulse (kg·cm/s) at the center of mass. |
| `AddImpulseAtLocation(Impulse, Location, bWake)` | Impulse at a world point — off-center imparts spin. |
| `AddForce(Force, bWake)` | Force (kg·cm/s²) at the center, applied over the next step. |
| `AddTorque(Torque, bWake)` | Torque (kg·cm²/s², UE axes) about the center, over the next step. |
| `AddAngularImpulse(AngularImpulse, bWake)` | Angular impulse (kg·cm²/s, UE axes) about the center. |
| `SetLinearVelocity(V)` / `GetLinearVelocity()` | Linear velocity, cm/s. |
| `SetAngularVelocity(W)` / `GetAngularVelocity()` | Angular velocity, rad/s, UE axes. |
| `WakeBody()` / `PutBodyToSleep()` / `IsBodyAwake()` | Sleep control. |
| `GetBodyMass()` | Mass in kg (0 for static). |
| `OnBox3DContactBegin` / `OnBox3DContactEnd` *(events)* | Fire when a shape on this body starts/stops touching another body's shape; give `(OtherActor, OtherComponent)`. **Both** touching shapes must have `bContactEvents` enabled. `Other*` are null when the other body is a demo ground (C-API) or an instanced body. |

On **`UBox3DWorldSubsystem`** (reach it via *Get World Subsystem → Box3D World
Subsystem*), the **only `BlueprintCallable`** function is the ray cast:

| Function | Effect |
|---|---|
| `LineTraceSingle(Start, End, OutHit)` | Closest-hit ray cast; returns a `FBox3DHitResult` (`bBlockingHit`, `ImpactPoint`, `ImpactNormal`, `Distance`, `HitActor`, `HitComponent`). |

The Simulate-mode interaction entry points are **C++ only** (not exposed to
Blueprint). They are also bound to Shift/Ctrl+LMB by the editor module:

| Function | Effect |
|---|---|
| `ShootProjectile(Origin, Direction, ...)` | Spawn a bullet-enabled projectile sphere fired along `Direction`. Returns the spawned `ABox3DBodyActor`. |
| `TryGrabBody(RayOrigin, RayDirection)` | Grab the dynamic body under the ray with a kinematic mouse body + motor joint. |
| `UpdateGrab(RayOrigin, RayDirection)` | Move the current drag target. |
| `ReleaseGrab()` | Release the grabbed body. |
| `IsGrabbing()` | Whether a body is currently grabbed. |

Plus `AddBox3DInstance` (`BlueprintCallable`) on `UBox3DInstancedBodiesComponent`
for the high-count path.

### Still C++ only / not yet exposed

- **Sensor events** — native C++ delegate on the subsystem (`OnSensorEvents`);
  no Blueprint node yet. (Contact events *are* now in Blueprint — see the body
  component's `OnBox3DContactBegin` / `OnBox3DContactEnd` above.)
- **Joints** — authored via components, not graph nodes. The revolute joint's
  angle limits (`bEnableLimit`, `LowerAngle`, `UpperAngle`) are `BlueprintReadOnly`
  (set in the Details panel), and its live angle *is* readable from Blueprint via
  the `BlueprintCallable` `GetCurrentAngleDegrees` (see [Joints](#joints)). Other
  joint types and a drive motor are not yet exposed.

For anything unexposed, drop to C++ and call the Box3D C API via the handles from
`GetBox3DWorldId()` / `GetBodyId()`, verifying signatures against the headers in
`Source/Box3DLibrary/include/box3d/`.
