# Enemy Hull Fragments and Waterlogging Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace disappearing enemy hull leaves with bounded, atomic Box3D-driven fragment releases and make wooden wreckage float before deterministically sinking.

**Architecture:** The enemy Geometry Collection remains render-only. Pure candidate-selection helpers filter leaves by bounds and visible-area budget; runtime hides a selected source leaf only after its physical counterpart activates. The existing debris pool gains a fixed-step waterlogging state so all pooled wreckage can transition from buoyant to foundering without adding a second physics system.

**Tech Stack:** Unreal Engine 5.8 C++, GeometryCollectionEngine, Box3DRuntime fixed-step hooks, UE Automation Tests, UMCP Unreal MCP.

## Global Constraints

- Box3D remains the only authoritative rigid-body simulation.
- Chaos Geometry Collections render source and fragment geometry but never simulate.
- Niagara remains presentation-only and is not part of this physical-fragment plan.
- Never hide a source leaf unless a matching physical fragment activation succeeds.
- All waterlogging time advances on `UBox3DWorldSubsystem::GetSimTimeSeconds()`.
- `Box3DLibrary` remains a private dependency of `Box3DRuntime` only.
- Every showcase asset reference remains a null-safe soft path.

---

### Task 1: Bounded Geometry Collection Leaf Selection

**Files:**
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonEnemyShip.h`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonEnemyShip.cpp`
- Test: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp`

**Interfaces:**
- Produces: `FPharaonHullLeafCandidate`, `APharaonEnemyShip::SelectHullLeafCandidates(...)`.
- Consumes: GC transform indices, centroids, local bounds, hidden-index set, impact point, count, and area budget.

- [ ] **Step 1: Write failing pure selection tests**

Add tests proving that hidden, invalid, tiny, and oversized leaves are excluded; nearest eligible leaves win; and selected projected area stays below the configured budget.

```cpp
TArray<FPharaonHullLeafCandidate> Candidates = {
    {0, FVector(10,0,0), FVector(50,20,10), true},
    {1, FVector(20,0,0), FVector(900,500,300), true},
    {2, FVector(30,0,0), FVector(40,15,8), true}
};
const TArray<int32> Selected = APharaonEnemyShip::SelectHullLeafCandidates(
    Candidates, FVector::ZeroVector, 3, 20000.0f);
TestEqual(TEXT("Oversized hull section rejected"), Selected, TArray<int32>({0, 2}));
```

- [ ] **Step 2: Run the focused test and confirm RED**

Run the editor commandlet with `Automation RunTests Box3D.Pharaon.HullLeafSelection; Quit` and confirm failure because the candidate API does not exist.

- [ ] **Step 3: Implement the pure selector**

Add a public testable value type and selector. Reject candidates whose extents are below `MinHullChunkExtentCm`, above `MaxHullChunkExtentCm`, or whose projected XY/XZ/YZ maximum area would exceed `MaxHullAreaPerHitCm2`. Stable-sort by squared distance and transform index.

- [ ] **Step 4: Replace nearest-six selection**

Build candidates from `TransformToGeometryIndex` and `BoundingBox` attributes. Direct hits request at most three eligible leaves; medium and small non-cannon triggers request at most two and one. Log index, bounds, and score for live diagnosis.

- [ ] **Step 5: Run focused tests and commit**

Expected: all enemy selection and existing enemy combat tests pass.

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonEnemyShip.h \
        unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonEnemyShip.cpp \
        unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp
git commit -m "Bound enemy hull fragment selection"
```

### Task 2: Atomic Matching Box3D Hull Fragment Pool

**Files:**
- Create: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonHullFragmentPoolComponent.h`
- Create: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonHullFragmentPoolComponent.cpp`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonEnemyShip.h`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonEnemyShip.cpp`
- Test: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp`

**Interfaces:**
- Produces: `bool ActivateFragment(const FPharaonHullFragmentActivation&)`, `int32 GetActiveFragmentCount() const`, `OnFragmentActivated`.
- Consumes: source GC asset, selected leaf transform index, source component transform, world bounds, ship/projectile velocity, and authoritative water settings.

- [ ] **Step 1: Write failing activation-atomicity test**

Test that a pool with zero available slots returns false and the caller does not add the leaf index to `HiddenChunks`; a pool with one slot returns true and produces one enabled `ABox3DBodyActor`.

- [ ] **Step 2: Run focused test and confirm RED**

Expected failure: fragment pool type and activation API are missing.

- [ ] **Step 3: Implement a bounded pre-spawned pool**

Pre-spawn 24 `ABox3DBodyActor` slots at BeginPlay. Each slot owns an explicit `UBox3DBoxShapeComponent`, a render-only `UGeometryCollectionComponent`, and no visible generic mesh. Park inactive Box3D bodies disabled at Z=-100000.

- [ ] **Step 4: Render exactly one matching leaf**

For activation, assign the enemy rest collection, collapse every local rest transform except the selected leaf, place the fragment actor at the selected leaf world centroid, preserve the source GC component transform as the child visual's world transform, and size the Box3D box from the transformed leaf bounds.

- [ ] **Step 5: Make source hiding atomic**

Call `ActivateFragment` first. Only when it returns true should `SetLocalRestTransforms` collapse the source leaf and add its index to `HiddenChunks`. Generic HeavyDebris becomes supplemental and cannot control source visibility.

- [ ] **Step 6: Run tests and commit**

Expected: one successful activation maps to one hidden index; failed activation hides none; actor count remains bounded after repeated releases.

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonHullFragmentPoolComponent.h \
        unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonHullFragmentPoolComponent.cpp \
        unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonEnemyShip.h \
        unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonEnemyShip.cpp \
        unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonEnemyShipTest.cpp
git commit -m "Drive matching enemy hull fragments with Box3D"
```

### Task 3: Deterministic Debris Waterlogging

**Files:**
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DRuntime/Public/Box3DDebrisPoolComponent.h`
- Modify: `unreal/HostProject/Plugins/Box3D/Source/Box3DRuntime/Private/Box3DDebrisPoolComponent.cpp`
- Test: `unreal/HostProject/Plugins/Box3D/Source/Box3DRuntime/Private/Tests/Box3DDebrisTest.cpp`

**Interfaces:**
- Produces: per-slot `FirstImmersedSimTime`, `WaterlogDurationSeconds`, and `GetEffectiveBuoyancyFactor(int32, double)`.
- Consumes: local surface query, submerged fraction, fixed simulation time, and stable chunk index.

- [ ] **Step 1: Write failing waterlogging tests**

Prove effective buoyancy is unchanged before immersion, decreases monotonically after immersion, crosses below neutral buoyancy at the expected deterministic time, varies by stable chunk index, and reinitializes on pool reuse.

- [ ] **Step 2: Run focused test and confirm RED**

Expected failure: waterlogging properties and query are missing.

- [ ] **Step 3: Implement fixed-step waterlogging state**

Add opt-in `bWaterlogDebris`, `WaterlogDelaySeconds`, `WaterlogDurationSeconds`, `WaterlogDurationJitter`, and `FounderedBuoyancyFactor`. Record first immersion on post-step. Lerp from `FloatBuoyancyFactor` to `FounderedBuoyancyFactor` using sim age and deterministic index jitter.

- [ ] **Step 4: Apply waterlogged buoyancy and underwater drag**

Replace the constant float factor with the effective value. Continue applying underwater linear and angular damping after buoyancy falls below one so fragments sink steadily rather than accelerate or bounce.

- [ ] **Step 5: Enable waterlogging for ship wreckage and hull fragments**

Configure splinters for 8-16 seconds, heavy beams for 18-32 seconds, and matching hull leaves for 20-40 seconds. Iron remains an immediate sinker.

- [ ] **Step 6: Run tests and commit**

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DRuntime/Public/Box3DDebrisPoolComponent.h \
        unreal/HostProject/Plugins/Box3D/Source/Box3DRuntime/Private/Box3DDebrisPoolComponent.cpp \
        unreal/HostProject/Plugins/Box3D/Source/Box3DRuntime/Private/Tests/Box3DDebrisTest.cpp \
        unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonShipPawn.cpp
git commit -m "Waterlog floating Box3D wreckage"
```

### Task 4: Build, Deploy, and Live Visibility Proof

**Files:**
- Modify only if evidence reveals a defect in Task 1-3 files.

**Interfaces:**
- Consumes: completed physical fragment and waterlogging behavior.
- Produces: build log, complete automation results, PIE screenshots, and output-log evidence.

- [ ] **Step 1: Build HostProjectEditor**

Run the UE 5.8 `Build.sh HostProjectEditor Mac Development` command from the repository root. Expected: exit code 0.

- [ ] **Step 2: Run the complete Box3D suite**

Patch stale hot-reload module mappings if necessary, then run `Automation RunTests Box3D`. Expected: every discovered test reports `Result={Success}`.

- [ ] **Step 3: Deploy with Unreal Editor closed**

Stop PIE, close the UMCP editor, run `scripts/deploy_umcp.sh`, and relaunch with `-ModelContextProtocolStartServer`.

- [ ] **Step 4: Verify repeated enemy impacts in PIE**

Use `Pharaon.BlowEnemyChunks 1` and cannon fire at bow, midships, and stern. Capture before/after screenshots and logs. Expected: each hidden leaf has a matching moving hull fragment, no large hull section vanishes, and fragment count remains bounded.

- [ ] **Step 5: Verify float-to-sink behavior**

Monitor fragment positions and logs over at least 40 simulation seconds. Expected: wood settles near the cartoon water first, then sinks at varied deterministic times without bouncing.

- [ ] **Step 6: Commit evidence-driven fixes**

Commit only files required by observed defects. Do not commit generated logs, screenshots, binaries, or project Saved data.

