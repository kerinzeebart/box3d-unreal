# Box3D Broadside Escalation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Provide player-only unlimited ammunition, 5/7/9 skiff waves plus two large enemy ships, and reliable cannon-impact hull leaves that become bounded, leaf-sized Box3D fragments.

**Architecture:** `APharaonGameMode` owns combat population and player resource policy. `APharaonEnemyShip` owns deterministic Geometry Collection leaf selection and source visibility, while `UPharaonHullFragmentPoolComponent` owns a bounded set of logical slots whose leaf-sized Box3D actors are created on activation and destroyed on reclamation. Chaos remains render-only.

**Tech Stack:** Unreal Engine 5.8 C++, Box3D UE components, Water plugin queries, Geometry Collection render components, UE Automation Tests, UMCP live PIE.

## Global Constraints

- Box3D is the only authoritative rigid-body simulation; Geometry Collections never enable Chaos physics or collision.
- `Box3DLibrary` remains a private dependency of `Box3DRuntime` only.
- All Box3D handle use is validated and no mutation occurs during `b3World_Step`.
- Simulation-affecting timing and variation use fixed-step simulation time and stable indices, never wall-clock time or unseeded randomness.
- A source hull leaf is hidden only after its corresponding physical fragment activation succeeds.
- Existing map-placed large enemies are adopted before spawning replacements.
- Every task follows red-green-refactor and the complete `Box3D.*` suite passes before its commit.

---

## File Map

- `PharaonResourceComponent.h/.cpp`: finite/infinite ammunition semantics.
- `PharaonGameMode.h/.cpp`: wave-size formula, player ammo policy, and two-ship enemy fleet maintenance.
- `PharaonGameplayTest.cpp`: resource and director regressions.
- `PharaonHullFragmentPoolComponent.h/.cpp`: logical slots, proxy sizing, launch calculation, active actors, waterlogging, reclamation.
- `PharaonEnemyShip.h/.cpp`: tier-based direct-hit selection and atomic source-leaf removal.
- `PharaonEnemyShipTest.cpp`: pure proxy/launch tests, pool bounds/lifecycle, and hit-release behavior.

### Task 1: Player-Only Infinite Ammunition

**Files:**
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonResourceComponent.h`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonResourceComponent.cpp`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonGameMode.cpp`
- Test: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonGameplayTest.cpp`

**Interfaces:**
- Produces: `bool bInfiniteAmmo`, `bool IsAmmoInfinite() const`.
- `TryConsumeAmmo(int32)` remains the only consumption entry point.
- `APharaonGameMode::BeginMission(APharaonShipPawn*)` enables infinity only on `InShip->Resources`.

- [ ] **Step 1: Write failing resource and mission-policy tests**

Add `Box3D.Pharaon.InfiniteAmmoIsPlayerOnly`. Spawn a player ship and an enemy ship, set both magazines to 8, call `Director->BeginMission(Player)`, and assert:

```cpp
bOk &= TestTrue(TEXT("Mission player has infinite ammo"), Player->Resources->IsAmmoInfinite());
bOk &= TestFalse(TEXT("Enemy magazine stays finite"), Enemy->Resources->IsAmmoInfinite());
const int32 PlayerAmmo = Player->Resources->GetAmmo();
const int32 EnemyAmmo = Enemy->Resources->GetAmmo();
bOk &= TestTrue(TEXT("Player consumption succeeds"), Player->Resources->TryConsumeAmmo(3));
bOk &= TestEqual(TEXT("Player magazine does not decrement"), Player->Resources->GetAmmo(), PlayerAmmo);
bOk &= TestTrue(TEXT("Enemy consumption succeeds"), Enemy->Resources->TryConsumeAmmo(3));
bOk &= TestEqual(TEXT("Enemy magazine decrements"), Enemy->Resources->GetAmmo(), EnemyAmmo - 3);
```

- [ ] **Step 2: Build and run the focused test to verify RED**

Run the HostProject editor build, update `UnrealEditor.modules` to the newest dylibs if an editor caused suffixed outputs, then run:

```text
Automation RunTests Box3D.Pharaon.InfiniteAmmoIsPlayerOnly; Quit
```

Expected: compile failure because `IsAmmoInfinite` does not exist, or assertion failure before mission policy is implemented.

- [ ] **Step 3: Implement minimal infinite-ammo semantics**

Add to `UPharaonResourceComponent`:

```cpp
UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Ammo")
bool bInfiniteAmmo = false;

UFUNCTION(BlueprintCallable, Category = "Pharaon|Ammo")
bool IsAmmoInfinite() const { return bInfiniteAmmo; }
```

At the start of positive consumption in `TryConsumeAmmo`:

```cpp
if (bInfiniteAmmo)
{
    return true;
}
```

In `BeginMission`, after assigning `Ship`, set `Ship->Resources->bInfiniteAmmo = true` when resources exist. Do not mutate any other ship.

- [ ] **Step 4: Run focused test and existing cannon/resource groups**

Run `Box3D.Pharaon.InfiniteAmmoIsPlayerOnly`, `Box3D.Pharaon.BroadsideRecoilsAndConsumesAmmo`, and `Box3D.Pharaon.FuelDrainsAndRefuelsOnHelipad`. Expected: all pass; the broadside test remains finite because it does not begin a mission.

- [ ] **Step 5: Commit**

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonResourceComponent.h \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonResourceComponent.cpp \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonGameMode.cpp \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonGameplayTest.cpp
git commit -m "Give the mission player unlimited ammunition"
```

### Task 2: Mixed Enemy Population

**Files:**
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonGameMode.h`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonGameMode.cpp`
- Test: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonGameplayTest.cpp`

**Interfaces:**
- Produces: `static int32 GetWaveSize(int32 WaveNumber)` returning `3 + 2 * max(1, WaveNumber)`.
- Produces: `void EnsureLargeEnemyFleet()` and `int32 GetLargeEnemyCount() const`.
- New properties: `LargeEnemyTargetCount=2`, `LargeEnemySpawnRadius=8500`, `LargeEnemyBroadsideOffset=4500`, and `TSubclassOf<APharaonEnemyShip> EnemyShipClass`.

- [ ] **Step 1: Write failing wave and fleet tests**

Add `Box3D.Pharaon.MixedEnemyPopulation`. Assert pure wave counts `5`, `7`, `9`. In a transient world, spawn the player and one map-style enemy before the director, begin the mission, then assert exactly two `APharaonEnemyShip` actors exist, the original pointer is included, every enemy targets the player, and the two spawned/adopted vessels have finite ammo.

- [ ] **Step 2: Run focused test to verify RED**

Run `Automation RunTests Box3D.Pharaon.MixedEnemyPopulation; Quit`. Expected: compile failure for the missing API.

- [ ] **Step 3: Implement deterministic fleet maintenance**

`GetWaveSize` returns the formula. `SpawnWave` uses it instead of `2 + WaveNumber`.

`EnsureLargeEnemyFleet` iterates existing `APharaonEnemyShip` actors, adopts valid non-player instances, then spawns missing ships at angles `2*PI*i/TargetCount`. For each ship:

```cpp
Enemy->TargetActor = Ship;
Enemy->bHasWaypoint = true;
Enemy->WaypointWorld = ShipLoc + Tangent * SignedBroadsideOffset;
RegisterEnemyShip(Enemy);
```

Use deterministic bearings; do not use `FRand`. Call once from `BeginMission`. Do not replenish destroyed ships during the mission.

- [ ] **Step 4: Run focused and gameplay tests**

Run `Box3D.Pharaon.MixedEnemyPopulation`, `Box3D.Pharaon.LoseWhenHullBreached`, and enemy AI broadside tests. Expected: all pass and no extra large-enemy spawn occurs when the authored map already contains two.

- [ ] **Step 5: Commit**

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonGameMode.h \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonGameMode.cpp \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonGameplayTest.cpp
git commit -m "Escalate Pharaon enemy waves"
```

### Task 3: Leaf-Sized Fragment Physics And Lifecycle

**Files:**
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonHullFragmentPoolComponent.h`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonHullFragmentPoolComponent.cpp`
- Test: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp`

**Interfaces:**
- `FPharaonHullFragmentActivation` gains `ImpactPoint`, `ImpactNormal`, `Tier`, and `ShipVelocityCmS`.
- Produces pure helpers:
  - `static FVector ComputeProxyHalfExtent(FVector WorldSizeCm, FVector MinHalfExtentCm, FVector MaxHalfExtentCm)`.
  - `static FVector ComputeLaunchVelocity(const FPharaonHullFragmentActivation&)`.
  - `static bool ShouldReclaim(double ActivationTime, double SimTime, double Z, double SurfaceZ, float MaxLifetime, float CleanupDepth)`.
- Logical slots store active actor, buoyancy component, first-immersed time, activation time, and deterministic waterlogging duration.

- [ ] **Step 1: Write failing pure-helper tests**

Add `Box3D.Pharaon.HullFragmentPhysicsPolicy`. Verify a `120x40x20` leaf produces `60x20x10` half extents inside clamps; tiny and huge leaves clamp. Verify launch velocity contains ship velocity, points away from impact, and higher tiers add more vertical lift. Verify reclaim is false before lifetime/cleanup depth and true after either threshold.

- [ ] **Step 2: Run focused test to verify RED**

Run `Automation RunTests Box3D.Pharaon.HullFragmentPhysicsPolicy; Quit`. Expected: compile failure for missing helpers.

- [ ] **Step 3: Replace pre-created fixed bodies with bounded logical slots**

`InitializePool` stores the collection and sizes slot arrays but does not spawn bodies. On activation, find a free slot, spawn `ABox3DBodyActor` deferred, create a `UBox3DBoxShapeComponent` with computed half extents before `FinishSpawning`, attach a leaf-only render GC and buoyancy component, then finish spawning. If any prerequisite fails, destroy the partial actor and leave the slot free.

Do not add or resize shapes after body creation: `UBox3DBodyComponent::RemoveShape` does not destroy an individual native shape in the current plugin.

- [ ] **Step 4: Apply physical launch and bounded water lifecycle**

Set the body velocity using `ComputeLaunchVelocity`, then call `AddImpulseAtLocation` with a bounded tier impulse at a point offset toward the impact-facing proxy side. Set deterministic angular velocity from transform index. In post-step handling, update waterlogging and call `ShouldReclaim`; reclamation clears the buoyancy callback, destroys the actor, nulls the slot, and decrements active count.

- [ ] **Step 5: Add pool-bound and reclaim policy automation**

Test pool-capacity admission and reclaim decisions through deterministic public
helpers, and retain `HullFragmentActivationAtomic` as the failed-activation
integration test. Do not construct a synthetic Geometry Collection with private
engine APIs in commandlet tests; successful exact-leaf activation uses the real
pack and is verified in Task 5.

- [ ] **Step 6: Run fragment tests and commit**

Run all `Box3D.Pharaon.HullFragment*` tests and `Box3D.Pharaon.HullLeafSelection`. Expected: all pass.

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonHullFragmentPoolComponent.h \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonHullFragmentPoolComponent.cpp \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp
git commit -m "Size enemy fragments from hull leaves"
```

### Task 4: Atomic Cannon-Impact Hull Release

**Files:**
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonEnemyShip.h`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonEnemyShip.cpp`
- Test: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp`

**Interfaces:**
- Direct cannon hits request tier counts `2/3/4`.
- `ApplyFracturedHullGC` hides `HullMesh` only when both the render GC and logical fragment pool initialize.
- `ReleaseHullChunksNear` activates exact leaves atomically and does not spawn duplicate `HeavyDebris` for successfully released exact leaves.

- [ ] **Step 1: Write failing tier and visibility-policy tests**

Add a pure `GetDirectHitFragmentCount(int32 Tier)` assertion for `2/3/4`, retain the area-budget selector test, and extend the activation-atomic test to assert failed activation leaves release count and hidden-index state unchanged through a test-visible query.

- [ ] **Step 2: Run focused tests to verify RED**

Run the new direct-hit policy test and existing `SecondHitBlowsHullChunks`. Expected: new count assertions fail against current hard-coded `3` behavior.

- [ ] **Step 3: Implement hit activation data and atomic source update**

Pass impact point, impact normal, tier, ship velocity, projectile velocity, leaf size, and source transform to the pool. Append `HiddenChunks`, collapse the source transform, and increment release counters only after `ActivateFragment` returns true. Mark render state dirty once per successful batch.

- [ ] **Step 4: Remove duplicate exact-centroid heavy debris**

When at least one exact GC leaf activates, rely on that physical leaf plus the existing splinter/Niagara breach path. Use generic `HeavyDebris` only for the no-GC fallback. Keep flooding, damage, salvage, and mast fracture behavior unchanged.

- [ ] **Step 5: Run enemy fracture and cannon tests, then commit**

Run `Box3D.Pharaon.SecondHitBlowsHullChunks`, all `HullFragment*`, enemy sinking, and cannonball shatter tests. Expected: all pass.

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonEnemyShip.h \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonEnemyShip.cpp \
  unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp
git commit -m "Make cannon hits eject Box3D hull fragments"
```

### Task 5: Full Gate, Deployment, And Live Combat Proof

**Files:**
- No new source files expected.
- Deploy target: `/Users/bb/Documents/Unreal Projects/UMCP/Plugins/BOX3D-UMCP`

- [ ] **Step 1: Run static checks and full build**

Run `git diff --check`, verify only `Box3DRuntime.Build.cs` names `Box3DLibrary`, then build `HostProjectEditor Mac Development`.

- [ ] **Step 2: Run the complete automation suite**

Run `Automation RunTests Box3D; Quit` under `-nullrhi`. Require every discovered test to report `Result={Success}` and exit code `0`.

- [ ] **Step 3: Deploy with the editor closed**

Stop PIE, discard temporary map edits, close Unreal, run `./scripts/deploy_umcp.sh`, and relaunch UMCP with `-ModelContextProtocolStartServer`.

- [ ] **Step 4: Verify live gameplay**

Load `PharaonFloatTest`, start PIE, confirm two large enemies and the first five-skiff wave through runtime logs, fire repeated broadsides, and capture the actual PIE viewport using macOS screen capture. Confirm localized holes, visible matching flying leaves, remaining hull visibility, Box3D collision, water entry, floating, and later sinking.

- [ ] **Step 5: Inspect logs and leave a playable session**

Require no `LogBox3D: Error`, assertion, fatal error, repeated fragment activation failure, or GC render failure. Remove any temporary actors without saving and leave the clean map running in PIE.

- [ ] **Step 6: Final status**

Confirm `git status --short` is clean and report commits, test count, live observations, and any residual visual tuning risk.
