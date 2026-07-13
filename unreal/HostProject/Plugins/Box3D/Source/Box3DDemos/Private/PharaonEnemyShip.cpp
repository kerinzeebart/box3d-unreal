// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonEnemyShip.h"
#include "PharaonCannonball.h"
#include "PharaonLog.h"
#include "PharaonHullFragmentPoolComponent.h"
#include "PharaonHullArmorComponent.h"
#include "PharaonSalvage.h"

#include "Box3DBodyComponent.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DFloodingComponent.h"

#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionAlgo.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectThreadContext.h"

APharaonEnemyShip::APharaonEnemyShip()
{
	// An AI hull, not the player's: never auto-possess player 0 (the Monte Cristo
	// keeps it). Everything else inherits from APharaonShipPawn.
	AutoPossessPlayer = EAutoReceiveInput::Disabled;

	// Showcase fractured-hull GC (soft + pack-gated). Object name repeats the folder
	// (…/SM_ShipMainBody_00_SM_ShipMainBody_00/GC_SM_ShipMainBody_00_Fractured). Only
	// resolves where the PharaonAssets pack ships; CI/HostProject keeps the static
	// HullMesh path (ApplyFracturedHullGC bails), so all existing tests stay green.
	FracturedHullGC = TSoftObjectPtr<UGeometryCollection>(FSoftObjectPath(
		TEXT("/Game/PharaonAssets/Meshes/Ship/SM_ShipMainBody_00_SM_ShipMainBody_00/GC_SM_ShipMainBody_00_Fractured.GC_SM_ShipMainBody_00_Fractured")));

	HullFragmentPool = CreateDefaultSubobject<UPharaonHullFragmentPoolComponent>(TEXT("HullFragmentPool"));
	HullArmor = CreateDefaultSubobject<UPharaonHullArmorComponent>(TEXT("HullArmor"));
}

void APharaonEnemyShip::BeginPlay()
{
	Super::BeginPlay();
	const bool bArmorInitialized = HullArmor && HullArmor->InitializeArmor(this);
	if (!bArmorInitialized)
	{
		UE_LOG(LogPharaon, Warning,
			TEXT("ENEMY MODULAR ARMOR FAILED TO INITIALIZE on %s; verify HullArmor, Body, panel mesh fallback and hull bounds"),
			*GetName());
	}
	if (bUseGeometryCollectionFractureCompatibility)
	{
		ApplyFracturedHullGC();
	}
	else if (HullMesh)
	{
		HullMesh->SetVisibility(true);
	}
}

int32 APharaonEnemyShip::GetDetachedArmorPanelCount() const
{
	return HullArmor ? HullArmor->GetDetachedPanelCount() : 0;
}

int32 APharaonEnemyShip::GetEngagementSide() const
{
	const AActor* Tgt = TargetActor.Get();
	if (!Tgt || !Body || !Body->HasValidBody())
	{
		return 0;
	}

	FVector ToTarget = Tgt->GetActorLocation() - GetActorLocation();
	ToTarget.Z = 0.0;
	const double Dist = ToTarget.Size();
	if (Dist < 1.0 || Dist > double(EngagementRangeCm))
	{
		return 0; // out of range (or on top of us)
	}
	const FVector ToTargetDir = ToTarget / Dist;

	FVector Fwd = GetActorForwardVector();
	Fwd.Z = 0.0;
	Fwd = Fwd.GetSafeNormal();
	// |cos| between bow and bearing: 0 = dead abeam, 1 = dead ahead/astern.
	const double AlongBow = FMath::Abs(FVector::DotProduct(ToTargetDir, Fwd));
	if (AlongBow > double(AbeamCosTolerance))
	{
		return 0; // target too fine off the bow/quarter — not a beam shot
	}

	// Same handedness as SelectFiringSide: body +Y is starboard, so a target with
	// a non-negative projection on the right vector is a starboard (+1) shot. Pure
	// UE space — no Box3D conversion.
	FVector Right = GetActorRightVector();
	Right.Z = 0.0;
	Right = Right.GetSafeNormal();
	return (FVector::DotProduct(ToTargetDir, Right) >= 0.0) ? 1 : -1;
}

void APharaonEnemyShip::RunAISteering()
{
	if (!bHasWaypoint || !Body || !Body->HasValidBody())
	{
		return; // no waypoint: hold station (leave sail/rudder inputs untouched).
	}

	FVector ToGoal = WaypointWorld - GetActorLocation();
	ToGoal.Z = 0.0;
	const double GoalDist = ToGoal.Size();

	// Hold cruise sail while under orders.
	SetSailSetting(AICruiseSail);

	if (GoalDist < 1.0)
	{
		SetRudderInput(0.0f); // sitting on the waypoint
		return;
	}
	const FVector ToGoalDir = ToGoal / GoalDist;

	FVector Right = GetActorRightVector();
	Right.Z = 0.0;
	Right = Right.GetSafeNormal();
	// Signed bearing error: +ve => waypoint to starboard => helm to starboard.
	const double BearingError = FVector::DotProduct(ToGoalDir, Right);
	SetRudderInput(float(FMath::Clamp(BearingError * double(AITurnGain), -1.0, 1.0)));
}

void APharaonEnemyShip::UpdateSail(float DeltaSeconds)
{
	// Steer first so the base consumes this step's inputs...
	RunAISteering();
	Super::UpdateSail(DeltaSeconds); // applies sail/rudder, ticks the reload clocks

	// ...then engage: FireBroadside self-gates on reload + ammo, so requesting it
	// every step just fires as fast as the crews can reload.
	const int32 Side = GetEngagementSide();
	if (Side != 0)
	{
		const int32 Fired = FireBroadside(Side);
		if (Fired > 0)
		{
			UE_LOG(LogPharaon, Log, TEXT("HOSTILE MAN-O-WAR: %s BROADSIDE AT THE MONTE CRISTO (%d GUNS)"),
				Side > 0 ? TEXT("STARBOARD") : TEXT("PORT"), Fired);
		}
	}
}

// --- Fractured hull GC + Box3D chunk blow-off --------------------------------

int32 APharaonEnemyShip::GetCompartmentHitCount(int32 Comp) const
{
	const int32* Found = CompartmentHitCount.Find(Comp);
	return Found ? *Found : 0;
}

TArray<int32> APharaonEnemyShip::SelectHullLeafCandidates(
	const TArray<FPharaonHullLeafCandidate>& Candidates,
	const FVector& WorldImpact, int32 MaxCount,
	float MinLongestDimensionCm, float MaxLongestDimensionCm,
	float MaxTotalAreaCm2)
{
	struct FScoredLeaf
	{
		int32 TransformIndex = INDEX_NONE;
		double DistanceSquared = 0.0;
		float VisualAreaCm2 = 0.0f;
	};

	TArray<FScoredLeaf> Scored;
	for (const FPharaonHullLeafCandidate& Candidate : Candidates)
	{
		const FVector Size = Candidate.SizeCm.GetAbs();
		const float Longest = Size.GetMax();
		if (!Candidate.bEligible || Candidate.TransformIndex == INDEX_NONE
			|| Longest < MinLongestDimensionCm || Longest > MaxLongestDimensionCm)
		{
			continue;
		}

		const float Area = FMath::Max3(
			static_cast<float>(Size.X * Size.Y),
			static_cast<float>(Size.X * Size.Z),
			static_cast<float>(Size.Y * Size.Z));
		if (Area <= 0.0f || Area > MaxTotalAreaCm2)
		{
			continue;
		}
		Scored.Add({ Candidate.TransformIndex,
			FVector::DistSquared(Candidate.WorldCentroid, WorldImpact), Area });
	}

	Scored.Sort([](const FScoredLeaf& A, const FScoredLeaf& B)
	{
		if (!FMath::IsNearlyEqual(A.DistanceSquared, B.DistanceSquared))
		{
			return A.DistanceSquared < B.DistanceSquared;
		}
		return A.TransformIndex < B.TransformIndex;
	});

	TArray<int32> Selected;
	const int32 Limit = FMath::Max(0, MaxCount);
	float UsedAreaCm2 = 0.0f;
	for (const FScoredLeaf& Leaf : Scored)
	{
		if (Selected.Num() >= Limit)
		{
			break;
		}
		if (UsedAreaCm2 + Leaf.VisualAreaCm2 <= MaxTotalAreaCm2)
		{
			Selected.Add(Leaf.TransformIndex);
			UsedAreaCm2 += Leaf.VisualAreaCm2;
		}
	}
	return Selected;
}

void APharaonEnemyShip::ApplyFracturedHullGC()
{
	if (HullGCComp || FracturedHullGC.IsNull() || !Body)
	{
		return;
	}
	// Pack-gated resolve (same policy as PharaonMeshFit): never load from a
	// constructor, and only where the package actually exists.
	if (FUObjectThreadContext::Get().IsInConstructor > 0)
	{
		return;
	}
	const FString Pkg = FracturedHullGC.ToSoftObjectPath().GetLongPackageName();
	if (Pkg.IsEmpty() || !FPackageName::DoesPackageExist(Pkg))
	{
		return; // no showcase pack — keep the static HullMesh path (CI stays green)
	}
	UGeometryCollection* GC = FracturedHullGC.LoadSynchronous();
	if (!GC)
	{
		return;
	}

	// Mount RENDER-ONLY: SetSimulatePhysics(false) means Chaos registers no proxy at
	// all (verified: UE 5.8 GeometryCollectionComponent.cpp:1335) — the piece just
	// renders and follows its attach parent. The Box3D body stays the ONLY mover.
	HullGCComp = NewObject<UGeometryCollectionComponent>(this, TEXT("FracturedHull"));
	HullGCComp->SetRestCollection(GC);
	HullGCComp->SetSimulatePhysics(false);
	HullGCComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HullGCComp->SetGenerateOverlapEvents(false);
	HullGCComp->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
	// Same art-frame gymnastics as HullMesh (Y-along-length -> X-forward body).
	HullGCComp->SetRelativeLocationAndRotation(MeshRelativeLocation, MeshRelativeRotation);
	HullGCComp->RegisterComponent();
	bool bFragmentPoolReady = false;
	if (HullFragmentPool)
	{
		HullFragmentPool->WaterLevelZ = WaterLevelZ;
		bFragmentPoolReady = HullFragmentPool->InitializePool(GC);
	}
	if (!bFragmentPoolReady)
	{
		HullGCComp->DestroyComponent();
		HullGCComp = nullptr;
		UE_LOG(LogPharaon, Warning,
			TEXT("ENEMY MAN-O-WAR: fractured hull rejected because Box3D fragment slots could not initialize"));
		return;
	}

	// The GC now IS the hull visual and every visible leaf has a physical release
	// path. Keep the static hull if that invariant cannot be established.
	if (HullMesh)
	{
		HullMesh->SetVisibility(false);
	}
	UE_LOG(LogPharaon, Log,
		TEXT("ENEMY MAN-O-WAR: fractured hull GC mounted (render-only, Box3D-driven)"));
}

void APharaonEnemyShip::OnHullHitProcessed(const FVector& ImpactPoint, const FVector& BodyLocalPointCm,
	const FVector& ImpactNormal, int32 Tier, const FVector& ImpactorVelCmS, AActor* ImpactActor)
{
	const bool bDirectCannonball = ImpactActor && ImpactActor->IsA<APharaonCannonball>();
	if (bDirectCannonball && HullArmor)
	{
		const FVector ShipVelocity = (Body && Body->HasValidBody())
			? Body->GetLinearVelocity() : FVector::ZeroVector;
		const int32 Released = HullArmor->ApplyCannonImpact(
			ImpactPoint, ImpactNormal, Tier, ImpactorVelCmS, ShipVelocity);
		UE_LOG(LogPharaon, Log,
			TEXT("ENEMY MODULAR ARMOR HIT - released %d, remaining %d (tier %d)"),
			Released, HullArmor->GetAttachedPanelCount(), Tier);
	}

	// "Good hits make cargo fly off": a big (tier-3) breach on the enemy ejects one
	// salvage cask from the deck near the impact, inheriting the ship's own way plus an
	// up-kick, so the player can sail through and rearm. Deterministic (no RNG); the
	// cask targets the first OTHER ship (the player). Independent of the chunk-release
	// bookkeeping below.
	if (Tier >= 3)
	{
		const FVector ShipVel = (Body && Body->HasValidBody()) ? Body->GetLinearVelocity() : FVector::ZeroVector;
		const FVector EjectVel = ShipVel + FVector(0.0, 0.0, FractureUpKickCmS);
		if (SpawnSalvageCask(ImpactPoint + FVector(0.0, 0.0, 200.0), EjectVel))
		{
			OnSalvageDropped.Broadcast(FName(TEXT("CARGO OVERBOARD")));
			UE_LOG(LogPharaon, Warning, TEXT("ENEMY CARGO OVERBOARD - A CASK BLOWN CLEAR BY A HEAVY HIT"));
		}
	}

	if (!bUseGeometryCollectionFractureCompatibility)
	{
		return;
	}

	// Bucket the hit by flooding compartment (deterministic pure ints; -1 before the
	// hull bounds are derived — its own bucket, still consistent frame to frame).
	int32 Comp = -1;
	if (Flooding)
	{
		Comp = Flooding->GetCompartmentForLocalPoint(BodyLocalPointCm);
	}
	const int32 Count = (CompartmentHitCount.FindOrAdd(Comp) += 1);

	// Blow chunks on the 2nd hit in a compartment, or immediately on a tier-3 hit —
	// exactly ONCE per compartment (a released compartment never re-releases). The
	// base HandleHullHit already booked the breach + flood + damage for this hit, so
	// we do NOT re-book any of it here (no double-booking).
	const bool bTrigger = bDirectCannonball
		|| (!ReleasedCompartments.Contains(Comp) && (Count >= 2 || Tier >= 3));
	if (!bTrigger)
	{
		return;
	}
	ReleasedCompartments.Add(Comp);
	++ChunkReleaseCount;

	const int32 K = bDirectCannonball
		? GetDirectHitFragmentCount(Tier)
		: (Tier >= 3) ? 3 : (Tier >= 2) ? 2 : 1;
	ReleaseHullChunksNear(ImpactPoint, ImpactNormal, Tier, K, ImpactorVelCmS);

	UE_LOG(LogPharaon, Warning,
		TEXT("ENEMY HULL CHUNKS BLOWN OFF - compartment %d (hit #%d, tier %d), K=%d"),
		Comp, Count, Tier, K);
}

void APharaonEnemyShip::ReleaseHullChunksNear(const FVector& WorldImpact,
	const FVector& ImpactNormal, int32 Tier, int32 K, const FVector& ImpactorVelCmS)
{
	K = FMath::Max(K, 1);
	const FVector BurstNormal(0.0, 0.0, 1.0); // debris fan-out reference (up)

	// Preferred path: hide the K nearest still-present chunk transforms in the GC so
	// the hull visibly loses its actual fractured pieces (holes appear), and record
	// their centroids to spawn matching Box3D debris there. Pack-gated: only when the
	// GC actually mounted (showcase). Uses the clean public transform API
	// (GetLocalRestTransforms / SetLocalRestTransforms — UE 5.8). No public per-index
	// hide flag exists, so a hidden piece is collapsed to a point (the same trick the
	// editor Fracture "Hide" attribute applies by zeroing the transform matrix).
	int32 ExactLeavesReleased = 0;
	const int32 AvailableExactSlots = HullFragmentPool
		? HullFragmentPool->GetAvailableFragmentSlots() : 0;
	if (AvailableExactSlots > 0 && HullGCComp && HullGCComp->GetRestCollection())
	{
		TArray<FTransform> Local = HullGCComp->GetLocalRestTransforms();
		const FTransform CompXf = HullGCComp->GetComponentTransform();
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Collection =
			HullGCComp->GetRestCollection()->GetGeometryCollection();

		TArray<FPharaonHullLeafCandidate> Candidates;
		Candidates.Reserve(Local.Num());
		for (int32 i = 0; i < Local.Num(); ++i)
		{
			if (Collection && Collection->IsGeometry(i)
				&& Collection->TransformToGeometryIndex.IsValidIndex(i))
			{
				const int32 GeometryIndex = Collection->TransformToGeometryIndex[i];
				if (Collection->BoundingBox.IsValidIndex(GeometryIndex))
				{
					const FTransform PieceInComponent = GeometryCollectionAlgo::GlobalMatrix(
						Collection->Transform, Collection->Parent, i);
					const FTransform PieceWorld = PieceInComponent * CompXf;
					const FBox WorldBounds = Collection->BoundingBox[GeometryIndex].TransformBy(PieceWorld);
					Candidates.Add({ i, WorldBounds.GetCenter(), WorldBounds.GetSize(),
						!HiddenChunks.Contains(i) && WorldBounds.IsValid });
				}
			}
		}
		const TArray<int32> Selected = SelectHullLeafCandidates(
			Candidates, WorldImpact, FMath::Min(K, AvailableExactSlots), MinHullChunkDimensionCm,
			MaxHullChunkDimensionCm, MaxHullChunkAreaPerHitCm2);
		const FVector ShipVelocity = (Body && Body->HasValidBody())
			? Body->GetLinearVelocity() : FVector::ZeroVector;
		for (const int32 Idx : Selected)
		{
			const FPharaonHullLeafCandidate* Candidate = Candidates.FindByPredicate(
				[Idx](const FPharaonHullLeafCandidate& C) { return C.TransformIndex == Idx; });
			if (!Candidate)
			{
				continue;
			}
			FPharaonHullFragmentActivation Activation;
			Activation.TransformIndex = Idx;
			Activation.WorldCentroid = Candidate->WorldCentroid;
			Activation.WorldSizeCm = Candidate->SizeCm;
			Activation.SourceComponentTransform = CompXf;
			Activation.InitialLinearVelocityCmS = ImpactorVelCmS;
			Activation.ImpactPoint = WorldImpact;
			Activation.ImpactNormal = ImpactNormal;
			Activation.ShipVelocityCmS = ShipVelocity;
			Activation.Tier = Tier;
			if (!HullFragmentPool || !HullFragmentPool->ActivateFragment(Activation))
			{
				UE_LOG(LogPharaon, Warning,
					TEXT("ENEMY HULL LEAF KEPT VISIBLE index=%d: no physical fragment slot"), Idx);
				continue;
			}

			Local[Idx].SetScale3D(FVector(KINDA_SMALL_NUMBER)); // collapse => hidden piece
			HiddenChunks.Add(Idx);
			++ExactLeavesReleased;
			UE_LOG(LogPharaon, Log,
				TEXT("ENEMY HULL LEAF SELECTED index=%d center=%s size=%s"),
				Idx, *Candidate->WorldCentroid.ToCompactString(), *Candidate->SizeCm.ToCompactString());
		}
		if (ExactLeavesReleased > 0)
		{
			HullGCComp->SetLocalRestTransforms(Local, /*bOnlyLeaves*/ false);
			// A render-only GC (no physics proxy) has nothing driving its render
			// state: without an explicit dirty the collapsed rest transforms are
			// never re-read and the hull LOOKS intact even though the chunks are
			// gone (first-live-run finding — headless CI can't see this).
			HullGCComp->MarkRenderStateDirty();
		}
	}

	// Exact leaves already are Box3D actors. Only fill any visual shortfall with the
	// generic debris path; never stack a barrel/crate proxy on an exact GC leaf.
	if (HeavyDebris)
	{
		const int32 FallbackCount = FMath::Max(0, K - ExactLeavesReleased);
		if (FallbackCount > 0)
		{
			HeavyDebris->SpawnBurst(WorldImpact, BurstNormal, ImpactorVelCmS, FallbackCount);
		}
	}
}

void APharaonEnemyShip::DebugBlowChunks(int32 K)
{
	if (!bUseGeometryCollectionFractureCompatibility)
	{
		UE_LOG(LogPharaon, Warning,
			TEXT("DEBUG: fractured-hull compatibility is disabled on %s"), *GetName());
		return;
	}
	// Bow-ish impact point so successive invocations march recognizably down the
	// hull as nearest-not-yet-hidden chunks are consumed.
	const FVector Impact = GetActorTransform().TransformPosition(FVector(KeelHalfExtent.X * 0.6, 0.0, 0.0));
	ReleaseHullChunksNear(Impact, FVector::UpVector, 2,
		FMath::Clamp(K, 1, 8), FVector(0.0, 0.0, 200.0));
	UE_LOG(LogPharaon, Warning, TEXT("DEBUG: blew %d chunk(s) off %s at bow"), FMath::Clamp(K, 1, 8), *GetName());
}

// DEV console command: `Pharaon.BlowEnemyChunks [K]` — visually verify the GC
// chunk release on the first enemy ship without needing to land real gunnery.
// Registered as a console object (works from the PIE console; no exec routing
// needed for an unpossessed actor). Manual tool only — never part of the loop.
static FAutoConsoleCommandWithWorldAndArgs GPharaonBlowEnemyChunksCmd(
	TEXT("Pharaon.BlowEnemyChunks"),
	TEXT("Blow K (default 3) fractured hull chunks off the first enemy ship, for visual verification."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(
		[](const TArray<FString>& Args, UWorld* World)
		{
			if (!World)
			{
				return;
			}
			const int32 K = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 3;
			TActorIterator<APharaonEnemyShip> It(World);
			if (It)
			{
				It->DebugBlowChunks(K);
				return;
			}
			UE_LOG(LogPharaon, Warning, TEXT("Pharaon.BlowEnemyChunks: no APharaonEnemyShip in world %s"), *World->GetName());
		}));
