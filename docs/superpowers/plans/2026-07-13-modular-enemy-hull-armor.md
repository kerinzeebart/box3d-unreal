# Modular Enemy Hull Armor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a deterministic 24-board damage shell to every large enemy ship so confirmed cannon hits visibly loosen and detach wood as buoyant Box3D bodies while the base hull always remains visible.

**Architecture:** A focused `UPharaonHullArmorComponent` owns panel definitions, attached visuals, durability, transactional detachment, and fragment lifecycle. `APharaonEnemyShip` forwards direct cannon impacts to it and keeps the Geometry Collection path default-off as a compatibility experiment. Attached panels are render-only; detached panels use `ABox3DBodyActor`, `UBox3DBoxShapeComponent`, and `UBox3DBuoyancyComponent`.

**Tech Stack:** Unreal Engine 5.8 C++, Box3D-UMCP runtime/body/shape APIs, Box3DWater buoyancy, UE Automation Tests, PharaonAssets soft references, Niagara cosmetic hooks.

## Global Constraints

- Box3D remains the only authoritative rigid-body simulation; attached visuals have no collision and detached visuals never enable Chaos physics.
- `Box3DLibrary` remains linked only by `Box3DRuntime`; `Box3DDemos` uses its existing `Box3DRuntime` dependency.
- Create and destroy Box3D bodies only outside `b3World_Step`; hit delegates and `OnPostStep` are safe entry points.
- Validate every stored body through `UBox3DBodyComponent::HasValidBody()` before use.
- Generate exactly 24 panels per enemy: 8 port, 8 starboard, 4 bow, 4 stern, evenly split between upper and lower belts.
- Upper durability is 1; lower durability is 2; tier-three hits deal 2 damage; tiers one and two deal 1.
- Tier one, two, and three impacts select at most 1, 2, and 3 nearest intact panels.
- Never hide an attached panel until its matching Box3D fragment has activated successfully.
- Preserve the static enemy hull visual for the actor's entire lifetime.
- Preferred mesh is `/Game/PharaonAssets/Meshes/Props/SM_Pirate_Board_00`; fallback is `/Engine/BasicShapes/Cube.Cube`.
- Maximum fragment lifetime is 40 seconds and cleanup depth is 700 cm below the sampled water surface.
- Run the complete `Automation RunTests Box3D` suite before every commit.

## File Structure

- Create `Public/PharaonHullArmorComponent.h`: panel enums/data, component API, tuning properties, and pure test helpers.
- Create `Private/PharaonHullArmorComponent.cpp`: layout, attached visuals, hit selection, detachment, Box3D launch, waterlogging, and cleanup.
- Create `Private/Tests/PharaonHullArmorTest.cpp`: pure and transient-world component tests.
- Modify `Public/PharaonEnemyShip.h`: armor component/property/getters and default-off GC compatibility flag.
- Modify `Private/PharaonEnemyShip.cpp`: construct/initialize armor and route direct cannon hits.
- Modify `Private/Tests/PharaonEnemyShipTest.cpp`: replace GC-specific hit expectations with direct-cannon modular armor integration expectations.
- Modify `Box3DDemos.Build.cs`: revise the stale Geometry Collection comment; no dependency graph change until the compatibility code is removed.

---

### Task 1: Deterministic Panel Model

**Files:**
- Create: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Public/PharaonHullArmorComponent.h`
- Create: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/PharaonHullArmorComponent.cpp`
- Create: `unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/Private/Tests/PharaonHullArmorTest.cpp`

**Interfaces:**
- Consumes: `FVector KeelHalfExtent`, an impact point transformed into owner-local space, and damage tier `1..3`.
- Produces: `BuildPanelLayout`, `SelectNearestPanels`, `GetDamageForTier`, and `ApplyPanelDamage`, used by later runtime tasks.

- [ ] **Step 1: Write failing layout, selection, and durability tests**

Add automation tests that assert exact counts and rules:

```cpp
const TArray<FPharaonArmorPanelDefinition> Layout =
	UPharaonHullArmorComponent::BuildPanelLayout(FVector(1800.0, 500.0, 300.0));
TestEqual(TEXT("Twenty-four panels"), Layout.Num(), 24);
TestEqual(TEXT("Port count"), CountFace(Layout, EPharaonArmorFace::Port), 8);
TestEqual(TEXT("Starboard count"), CountFace(Layout, EPharaonArmorFace::Starboard), 8);
TestEqual(TEXT("Bow count"), CountFace(Layout, EPharaonArmorFace::Bow), 4);
TestEqual(TEXT("Stern count"), CountFace(Layout, EPharaonArmorFace::Stern), 4);
TestEqual(TEXT("Upper count"), CountUpper(Layout, true), 12);
TestEqual(TEXT("Lower count"), CountUpper(Layout, false), 12);

TArray<int32> Health;
for (const FPharaonArmorPanelDefinition& Panel : Layout)
{
	Health.Add(Panel.bUpper ? 1 : 2);
}
const TArray<int32> Selected = UPharaonHullArmorComponent::SelectNearestPanels(
	Layout, Health, Layout[5].LocalTransform.GetLocation(), 3);
TestEqual(TEXT("Three selected"), Selected.Num(), 3);
TestEqual(TEXT("Exact nearest first"), Selected[0], 5);

int32 UpperHealth = 1;
TestTrue(TEXT("Upper releases on light hit"),
	UPharaonHullArmorComponent::ApplyPanelDamage(UpperHealth, 1));
int32 LowerHealth = 2;
TestFalse(TEXT("Lower loosens on first light hit"),
	UPharaonHullArmorComponent::ApplyPanelDamage(LowerHealth, 1));
TestEqual(TEXT("Lower has one health"), LowerHealth, 1);
TestTrue(TEXT("Lower releases on second light hit"),
	UPharaonHullArmorComponent::ApplyPanelDamage(LowerHealth, 1));
LowerHealth = 2;
TestTrue(TEXT("Heavy hit releases lower immediately"),
	UPharaonHullArmorComponent::ApplyPanelDamage(LowerHealth, 2));
```

- [ ] **Step 2: Build and run the focused tests to verify RED**

Run the HostProjectEditor build, then:

```bash
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor-Cmd" \
  "$(pwd)/unreal/HostProject/HostProject.uproject" \
  -ExecCmds="Automation RunTests Box3D.Pharaon.HullArmor; Quit" \
  -unattended -nullrhi -nosplash -stdout -FullStdOutLogOutput
```

Expected: compile failure because the component and types do not exist.

- [ ] **Step 3: Add the minimal public model**

Define:

```cpp
UENUM()
enum class EPharaonArmorFace : uint8 { Port, Starboard, Bow, Stern };

USTRUCT()
struct FPharaonArmorPanelDefinition
{
	GENERATED_BODY()
	int32 Index = INDEX_NONE;
	EPharaonArmorFace Face = EPharaonArmorFace::Port;
	bool bUpper = false;
	FTransform LocalTransform = FTransform::Identity;
	FVector HalfExtentCm = FVector(100.0, 12.0, 100.0);
};

UCLASS(ClassGroup=(Pharaon), meta=(BlueprintSpawnableComponent))
class BOX3DDEMOS_API UPharaonHullArmorComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	static TArray<FPharaonArmorPanelDefinition> BuildPanelLayout(FVector HullHalfExtentCm);
	static TArray<int32> SelectNearestPanels(
		const TArray<FPharaonArmorPanelDefinition>& Layout,
		const TArray<int32>& Health, const FVector& LocalImpact, int32 MaxCount);
	static int32 GetDamageForTier(int32 Tier) { return Tier >= 3 ? 2 : 1; }
	static bool ApplyPanelDamage(int32& InOutHealth, int32 Damage)
	{
		InOutHealth = FMath::Max(0, InOutHealth - FMath::Max(0, Damage));
		return InOutHealth == 0;
	}
};
```

Generate side panels as four X columns by two Z rows at `Y=+/-HullHalfExtentCm.Y`; generate end panels as two Y columns by two Z rows at `X=+/-HullHalfExtentCm.X`. Use a 6% gap and stable indices in port, starboard, bow, stern order. Selection filters `Health[i] > 0`, sorts squared local distance then index, and returns `Clamp(MaxCount, 0, 3)` entries.

- [ ] **Step 4: Run focused tests and the complete gate**

Expected: all `Box3D.Pharaon.HullArmor*` tests pass; complete suite reports all tests successful and no `LogBox3D: Error`.

- [ ] **Step 5: Commit**

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/{Public/PharaonHullArmorComponent.h,Private/PharaonHullArmorComponent.cpp,Private/Tests/PharaonHullArmorTest.cpp}
git commit -m "Model modular enemy hull armor"
```

---

### Task 2: Attached Armor Visuals

**Files:**
- Modify: `Public/PharaonHullArmorComponent.h`
- Modify: `Private/PharaonHullArmorComponent.cpp`
- Modify: `Private/Tests/PharaonHullArmorTest.cpp`
- Modify: `Public/PharaonEnemyShip.h`
- Modify: `Private/PharaonEnemyShip.cpp`

**Interfaces:**
- Consumes: owning `APharaonEnemyShip`, its `Body`, `KeelHalfExtent`, and soft board mesh.
- Produces: `InitializeArmor`, 24 attached render components, count getters, and the enemy-owned `HullArmor` component.

- [ ] **Step 1: Write a failing transient-world initialization test**

```cpp
APharaonEnemyShip* Enemy = SpawnArmorEnemy(World);
TestNotNull(TEXT("Armor component"), Enemy->HullArmor.Get());
TestEqual(TEXT("Attached armor panels"), Enemy->HullArmor->GetAttachedPanelCount(), 24);
TestEqual(TEXT("No detached armor"), Enemy->HullArmor->GetDetachedPanelCount(), 0);
for (int32 Index = 0; Index < 24; ++Index)
{
	UStaticMeshComponent* Visual = Enemy->HullArmor->GetAttachedVisual(Index);
	TestNotNull(*FString::Printf(TEXT("Panel %d visual"), Index), Visual);
	TestFalse(TEXT("Attached panel has no collision"),
		Visual->GetCollisionEnabled() != ECollisionEnabled::NoCollision);
}
```

- [ ] **Step 2: Run focused test and verify RED**

Expected: failure because `HullArmor`, initialization, and getters are absent.

- [ ] **Step 3: Implement attached visuals**

Add these fields and methods to the component:

```cpp
bool InitializeArmor(APharaonEnemyShip* InOwner);
int32 GetAttachedPanelCount() const;
int32 GetDetachedPanelCount() const;
UStaticMeshComponent* GetAttachedVisual(int32 Index) const;

UPROPERTY(EditAnywhere, Category="Pharaon|Armor")
TSoftObjectPtr<UStaticMesh> PanelMesh;
UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> AttachedVisuals;
TArray<FPharaonArmorPanelDefinition> Panels;
TArray<int32> PanelHealth;
TArray<bool> Detached;
```

In the component constructor set `PanelMesh` to the Pharaon board path. In
`InitializeArmor`, resolve it outside constructors, then load the engine cube if
the package is unavailable. Create 24 `UStaticMeshComponent`s, attach them to
the owner's `Body` with `KeepRelativeTransform`, set the panel transform, scale
from `Panel.HalfExtentCm / Mesh->GetBounds().BoxExtent`, set `NoCollision`, disable
overlaps, register, and initialize health to `bUpper ? 1 : 2`.

In `APharaonEnemyShip`:

```cpp
HullArmor = CreateDefaultSubobject<UPharaonHullArmorComponent>(TEXT("HullArmor"));
```

Call `HullArmor->InitializeArmor(this)` from `BeginPlay` after `Super::BeginPlay`.

- [ ] **Step 4: Run focused tests and complete suite**

Expected: 24 visible attached components in the transient world and every Box3D test green.

- [ ] **Step 5: Commit**

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos
git commit -m "Attach modular armor to enemy hulls"
```

---

### Task 3: Transactional Box3D Panel Detachment

**Files:**
- Modify: `Public/PharaonHullArmorComponent.h`
- Modify: `Private/PharaonHullArmorComponent.cpp`
- Modify: `Private/Tests/PharaonHullArmorTest.cpp`

**Interfaces:**
- Consumes: initialized panel state and `ApplyCannonImpact(WorldImpact, ImpactNormal, Tier, ProjectileVelocity, ShipVelocity)`.
- Produces: detached `ABox3DBodyActor`s, active fragment getters, launch/waterlogging helpers, and atomic rollback on failure.

- [ ] **Step 1: Write failing detachment and lifecycle tests**

Use an initialized enemy in a transient play world:

```cpp
const int32 Upper = Armor->FindNearestPanel(LocalUpperImpact, true);
const int32 Before = Armor->GetAttachedPanelCount();
const int32 Released = Armor->ApplyCannonImpact(
	WorldUpperImpact, FVector(0,-1,0), 1, FVector(0,2500,200), FVector(300,0,0));
TestEqual(TEXT("Light upper hit releases one"), Released, 1);
TestEqual(TEXT("One attached visual removed"), Armor->GetAttachedPanelCount(), Before - 1);
ABox3DBodyActor* Fragment = Armor->GetDetachedPanelActor(Upper);
TestNotNull(TEXT("Detached actor"), Fragment);
TestTrue(TEXT("Detached actor has valid Box3D body"),
	Fragment && Fragment->GetBodyComponent()->HasValidBody());

const int32 Lower = Armor->FindNearestPanel(LocalLowerImpact, false);
TestEqual(TEXT("First lower light hit releases none"),
	Armor->ApplyCannonImpact(WorldLowerImpact, FVector(0,-1,0), 1,
		FVector(0,2500,200), FVector::ZeroVector), 0);
TestTrue(TEXT("Lower visual remains visible"), Armor->GetAttachedVisual(Lower)->IsVisible());
TestEqual(TEXT("Second lower hit releases one"),
	Armor->ApplyCannonImpact(WorldLowerImpact, FVector(0,-1,0), 1,
		FVector(0,2500,200), FVector::ZeroVector), 1);
```

Also test pure waterlogging with the same monotonic inputs used by
`UPharaonHullFragmentPoolComponent::EvaluateWaterloggedBuoyancyScale`, and tick
past 40 seconds to assert the actor is destroyed while the panel stays detached.

- [ ] **Step 2: Run focused tests and verify RED**

Expected: missing impact/detachment interfaces.

- [ ] **Step 3: Implement atomic detachment**

Add:

```cpp
int32 ApplyCannonImpact(const FVector& WorldImpact, const FVector& ImpactNormal,
	int32 Tier, const FVector& ProjectileVelocityCmS, const FVector& ShipVelocityCmS);
ABox3DBodyActor* GetDetachedPanelActor(int32 Index) const;
bool TryDetachPanel(int32 Index, const FPharaonArmorImpact& Impact);
void HandlePostStep(UBox3DWorldSubsystem& World, int64 StepIndex);
```

For each selected panel, save `OldHealth`, apply tier damage, and either call
`ApplyLoosenedVisual(Index)` or attempt detachment. `TryDetachPanel` must spawn
deferred, configure the dynamic body and box shape before finish, add a
collision-disabled board visual, add buoyancy, finish spawning, and check
`HasValidBody()`. Only then set `Detached[Index]=true` and hide the attached
visual. On failure restore `PanelHealth[Index]=OldHealth` and leave its visual
unchanged.

Configure the physical fragment:

```cpp
Shape->HalfExtent = Panels[Index].HalfExtentCm;
Shape->Density = 520.0f;
Shape->Friction = 0.45f;
Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody;
Buoyancy->WaterBodyWaveAmplitudeScale = 80.0f / 508.125f;
Buoyancy->FluidDensity = 1025.0f;
Buoyancy->AutoSampleGrid = FIntPoint(2, 2);
Buoyancy->LinearDragCoefficient = 4500.0f;
Buoyancy->AngularDragCoefficient = 3000.0f;
```

Launch velocity is ship velocity plus 20%/30%/40% of projectile velocity by
tier, clamped to 2200 cm/s contribution, plus 180/260/340 cm/s outward and
120/180/240 cm/s upward. Apply `8000 * Tier` kg-cm/s at the impact-facing edge,
then wake the body. Use deterministic index-derived angular velocity with Z no
greater than `0.18 rad/s` to avoid the previous yaw oscillation.

Use the component's `OnPostStep` callback to detect first immersion, evaluate
the existing waterlogging curve through a per-panel buoyancy scale lambda, and
destroy fragments after 40 seconds or 700 cm below sampled water. Clear the
lambda before destruction and remove the post-step delegate in `EndPlay`.

- [ ] **Step 4: Run focused tests and complete suite**

Expected: valid body, correct durability transitions, monotonic waterlogging,
bounded cleanup, and every Box3D test green.

- [ ] **Step 5: Commit**

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos/{Public/PharaonHullArmorComponent.h,Private/PharaonHullArmorComponent.cpp,Private/Tests/PharaonHullArmorTest.cpp}
git commit -m "Detach enemy armor with Box3D"
```

---

### Task 4: Route Cannon Hits And Retire GC As Default

**Files:**
- Modify: `Public/PharaonEnemyShip.h`
- Modify: `Private/PharaonEnemyShip.cpp`
- Modify: `Private/Tests/PharaonEnemyShipTest.cpp`
- Modify: `Box3DDemos.Build.cs`

**Interfaces:**
- Consumes: `APharaonShipPawn::OnHullHitProcessed` and `APharaonCannonball` identity.
- Produces: direct-hit armor routing, `GetDetachedArmorPanelCount`, and a default-off `bUseGeometryCollectionFractureCompatibility` switch.

- [ ] **Step 1: Write a failing direct-cannon integration test**

Replace the GC-centric second-hit assertion with a real cannonball identity:

```cpp
APharaonCannonball* Ball = World->SpawnActor<APharaonCannonball>();
const int32 Before = Enemy->GetDetachedArmorPanelCount();
Enemy->HandleHullHit(Ball, WorldUpperImpact, Normal, Enemy->BreachSpeedSmall + 100.0f);
TestEqual(TEXT("Direct cannon hit detaches upper armor immediately"),
	Enemy->GetDetachedArmorPanelCount(), Before + 1);
TestTrue(TEXT("Static hull remains visible"), Enemy->HullMesh->IsVisible());
```

Add a lower-belt test that calls two light impacts at the same point and expects
zero then one detach, plus a tier-three lower hit that detaches immediately.

- [ ] **Step 2: Run focused integration tests and verify RED**

Expected: detached armor getter/routing absent and old GC behavior still active.

- [ ] **Step 3: Implement routing and compatibility policy**

Add:

```cpp
UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Pharaon|Fracture")
bool bUseGeometryCollectionFractureCompatibility = false;

UFUNCTION(BlueprintCallable, Category="Pharaon|Armor")
int32 GetDetachedArmorPanelCount() const;
```

In `BeginPlay`, always initialize armor. Call `ApplyFracturedHullGC()` only when
the compatibility flag is true. In `OnHullHitProcessed`, if `ImpactActor` is an
`APharaonCannonball`, forward the hit to `HullArmor->ApplyCannonImpact` and log
the released/remaining counts. Do not use compartment latches for armor. Keep
the old GC method only inside the compatibility branch, and never hide
`HullMesh` in the modular production path.

Update the `Box3DDemos.Build.cs` comment to say GeometryCollection/Chaos are
compatibility-only dependencies. Do not remove them while the old path remains.

- [ ] **Step 4: Run focused tests, build, and complete suite**

Expected: direct cannon impacts detach modular panels, non-cannon contacts do
not consume armor, static hull remains visible, and every Box3D test passes.

- [ ] **Step 5: Commit**

```bash
git add unreal/HostProject/Plugins/Box3D/Source/Box3DDemos
git commit -m "Route enemy cannon hits through modular armor"
```

---

### Task 5: UMCP Deployment And Live Verification

**Files:**
- Modify only if live evidence requires a narrowly scoped tuning correction.
- Verify: `/Users/bb/Documents/Unreal Projects/UMCP/Plugins/BOX3D-UMCP`

**Interfaces:**
- Consumes: committed, fully tested modular armor implementation.
- Produces: deployed UMCPEditor build and a running PIE session ready for playtesting.

- [ ] **Step 1: Stop PIE and close all Unreal Editor instances**

Use MCP `StopPIE`, quit Unreal Editor, and wait until the process exits. This
prevents hot-reload `-000N` binaries and stale `UnrealEditor.modules` mappings.

- [ ] **Step 2: Run final build and complete automation gate**

Run `Build.sh HostProjectEditor Mac Development` and `Automation RunTests Box3D`.
Expected: all tests succeed, no `LogBox3D: Error`, assertion, ensure, or fatal.

- [ ] **Step 3: Deploy and relaunch UMCP**

```bash
./scripts/deploy_umcp.sh
open -a "/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app" --args \
  "/Users/bb/Documents/Unreal Projects/UMCP/UMCP.uproject" \
  -ModelContextProtocolStartServer
```

Expected: `UMCPEditor` build succeeds and port 8000 becomes available.

- [ ] **Step 4: Execute the live impact matrix**

Load `/Game/PharaonAssets/Maps/PharaonFloatTest`, start floating PIE, and verify:

- both large enemies show 24 broad boards;
- upper port, starboard, bow, and stern hits each release the nearest board;
- first lower light hit loosens a board and the second releases it;
- a heavy lower hit releases immediately;
- boards inherit impact motion, tumble without high-Z yaw jitter, splash, float
  at the cartoon surface, waterlog, and sink;
- base enemy hulls remain visible after repeated impacts; and
- live logs contain no Box3D errors, invalid handles, activation loops, or actor
  growth beyond 48 armor fragments.

- [ ] **Step 5: Capture evidence and leave PIE running**

Capture a screenshot with at least one visible hull gap and one airborne or
floating board. Query `LogPharaon` for armor-release counts and `LogBox3D` for
errors. Confirm `git status --short` is empty, then leave PIE active for user
playtesting.
