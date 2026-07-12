// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DDebrisPoolComponent.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DRuntimeLog.h"
#include "Box3DWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

// Live-tunable combat knobs (UBox3DCombatSettings), consulted fresh on every
// SpawnBurst so a designer can retune debris density mid-Simulate. The
// IConsoleVariable*s are cached on first call; GetFloat/GetInt per call is cheap.
static float Box3DReadDebrisBurstScale()
{
	static IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.combat.DebrisBurstScale"));
	return CVar ? CVar->GetFloat() : 1.0f;
}

static int32 Box3DReadDebrisMaxActive()
{
	static IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.combat.DebrisMaxActive"));
	return CVar ? CVar->GetInt() : MAX_int32;
}

UBox3DDebrisPoolComponent::UBox3DDebrisPoolComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UBox3DDebrisPoolComponent::BeginPlay()
{
	Super::BeginPlay();

	Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		UE_LOG(LogBox3D, Warning, TEXT("%s: no Box3D subsystem in world; debris pool inactive"), *GetPathName());
		return;
	}

	// Pre-spawn the whole pool now; the pool never allocates during play.
	const int32 DesiredPool = FMath::Max(PoolSize, 1);
	Chunks.Reserve(DesiredPool);
	for (int32 i = 0; i < DesiredPool; ++i)
	{
		SpawnChunkActor();
	}

	// Lifecycle runs on the deterministic sim clock, not engine time.
	PostStepHandle = Subsystem->OnPostStep.AddUObject(this, &UBox3DDebrisPoolComponent::HandlePostStep);

	UE_LOG(LogBox3D, Log, TEXT("%s: debris pool pre-spawned %d chunk actors"), *GetPathName(), Chunks.Num());
}

void UBox3DDebrisPoolComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Subsystem && PostStepHandle.IsValid())
	{
		Subsystem->OnPostStep.Remove(PostStepHandle);
	}
	PostStepHandle.Reset();

	for (FBox3DDebrisChunk& Chunk : Chunks)
	{
		if (Chunk.Actor)
		{
			Chunk.Actor->Destroy();
		}
	}
	Chunks.Reset();
	Subsystem = nullptr;

	Super::EndPlay(EndPlayReason);
}

int32 UBox3DDebrisPoolComponent::SpawnChunkActor()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return INDEX_NONE;
	}

	const FTransform ParkXform(GetParkLocation());

	// Deferred spawn so the box shape exists before the body component's
	// BeginPlay creates the body (avoids the shapeless-body warning window).
	ABox3DBodyActor* Actor = World->SpawnActorDeferred<ABox3DBodyActor>(
		ABox3DBodyActor::StaticClass(), ParkXform, /*Owner=*/nullptr, /*Instigator=*/nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Actor)
	{
		return INDEX_NONE;
	}
	Actor->SetActorHiddenInGame(true);

	UBox3DBodyComponent* Body = Actor->GetBodyComponent();
	if (Body)
	{
		Body->BodyType = EBox3DBodyType::Dynamic;
	}

	// Box collision shape sized to the chunk. Attached at the body's origin so
	// the root-driving offset stays identity (see body component v1 trap).
	if (Body)
	{
		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = ChunkHalfExtentCm;
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
	}

	// Visual mesh (engine cube fallback), scaled to the chunk half extents.
	if (UStaticMeshComponent* Mesh = Actor->GetMeshComponent())
	{
		UStaticMesh* MeshAsset = ChunkMesh
			? ChunkMesh.Get()
			: LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (MeshAsset)
		{
			Mesh->SetStaticMesh(MeshAsset);
			// Engine cube spans 100 cm (50 cm half extent) per axis.
			Mesh->SetRelativeScale3D(ChunkHalfExtentCm / 50.0);
		}
	}

	UGameplayStatics::FinishSpawningActor(Actor, ParkXform);

	FBox3DDebrisChunk Chunk;
	Chunk.Actor = Actor;
	Chunk.Body = Body;
	Chunk.bActive = false;
	const int32 Index = Chunks.Add(Chunk);

	// Park it: disabled + hidden below the playfield.
	ParkChunk(Index);
	return Index;
}

void UBox3DDebrisPoolComponent::ActivateChunk(
	int32 ChunkIndex, const FVector& Location, const FVector& LaunchVelocity,
	const FVector& AngularVelocity, const FRotator& Rotation)
{
	if (!Chunks.IsValidIndex(ChunkIndex))
	{
		return;
	}
	FBox3DDebrisChunk& Chunk = Chunks[ChunkIndex];

	UBox3DBodyComponent* Body = Chunk.Body;
	const bool bHasBody = Body && Body->HasValidBody();

	// Re-add to the simulation if parked (Enable/Disable are expensive and not
	// idempotent, so guard on the current state).
	if (bHasBody && !b3Body_IsEnabled(Body->GetBodyId()))
	{
		b3Body_Enable(Body->GetBodyId());
	}

	if (Chunk.Actor)
	{
		Chunk.Actor->SetActorHiddenInGame(false);
		if (UStaticMeshComponent* Mesh = Chunk.Actor->GetMeshComponent())
		{
			Mesh->SetRelativeScale3D(ChunkHalfExtentCm / 50.0);
		}
		// Teleport into the cluster. The body component write-back teleports the
		// body, zeroes velocity, and wakes it -- so the launch velocity is set
		// AFTER this move.
		Chunk.Actor->SetActorLocationAndRotation(Location, Rotation, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);
	}

	if (bHasBody)
	{
		Body->SetLinearVelocity(LaunchVelocity);
		Body->SetAngularVelocity(AngularVelocity);
		Body->WakeBody();
	}

	Chunk.bActive = true;
	Chunk.SpawnSimTime = Subsystem ? Subsystem->GetSimTimeSeconds() : 0.0;
	Chunk.Serial = NextSerial++;
}

void UBox3DDebrisPoolComponent::ParkChunk(int32 ChunkIndex)
{
	if (!Chunks.IsValidIndex(ChunkIndex))
	{
		return;
	}
	FBox3DDebrisChunk& Chunk = Chunks[ChunkIndex];

	if (Chunk.Actor)
	{
		// Teleport to the park spot while the body is still enabled so the
		// write-back (teleport + zero velocity) applies cleanly.
		Chunk.Actor->SetActorLocation(GetParkLocation(), /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);
		Chunk.Actor->SetActorHiddenInGame(true);
	}

	UBox3DBodyComponent* Body = Chunk.Body;
	if (Body && Body->HasValidBody())
	{
		Body->SetLinearVelocity(FVector::ZeroVector);
		Body->SetAngularVelocity(FVector::ZeroVector);
		if (b3Body_IsEnabled(Body->GetBodyId()))
		{
			b3Body_Disable(Body->GetBodyId());
		}
	}

	Chunk.bActive = false;
}

int32 UBox3DDebrisPoolComponent::SpawnBurst(FVector ImpactPoint, FVector ImpactNormal, FVector InheritedVelocityCmS, int32 Count)
{
	if (!Subsystem || Chunks.Num() == 0 || Count <= 0)
	{
		return 0;
	}
	checkf(!Subsystem->IsStepping(), TEXT("SpawnBurst called during a Box3D simulation step"));

	// Live combat knobs (read fresh per burst): scale the requested count, and cap
	// the number of CONCURRENTLY active chunks. EffectiveCount = floor(Count *
	// DebrisBurstScale); Cap = min(pool size, DebrisMaxActive).
	const float BurstScale = FMath::Max(0.0f, Box3DReadDebrisBurstScale());
	const int32 EffectiveCount = FMath::FloorToInt(static_cast<float>(Count) * BurstScale);
	const int32 MaxActive = FMath::Max(0, Box3DReadDebrisMaxActive());
	const int32 Cap = FMath::Min(Chunks.Num(), MaxActive);
	const int32 NumToSpawn = FMath::Min(EffectiveCount, Cap);
	if (NumToSpawn <= 0)
	{
		return 0;
	}

	// Determinism: seed from the sim step index so a recorded run replays with
	// an identical scatter pattern.
	FRandomStream Stream(static_cast<int32>(Subsystem->GetStepCount()));

	// Free chunks first, but no more than the headroom below the active cap
	// (FreeQuota); the shortfall is met by recycling the oldest active chunks
	// (which does not raise the active count), so GetActiveCount() <= Cap after the
	// burst. Never allocates a new actor.
	const int32 ActiveBefore = GetActiveCount();
	const int32 FreeQuota = FMath::Max(0, Cap - ActiveBefore);
	const int32 FreeToSelect = FMath::Min(NumToSpawn, FreeQuota);
	TArray<int32> Selected;
	Selected.Reserve(NumToSpawn);
	for (int32 i = 0; i < Chunks.Num() && Selected.Num() < FreeToSelect; ++i)
	{
		if (!Chunks[i].bActive)
		{
			Selected.Add(i);
		}
	}
	if (Selected.Num() < NumToSpawn)
	{
		TArray<int32> ActiveIdx;
		ActiveIdx.Reserve(Chunks.Num());
		for (int32 i = 0; i < Chunks.Num(); ++i)
		{
			if (Chunks[i].bActive)
			{
				ActiveIdx.Add(i);
			}
		}
		ActiveIdx.Sort([this](int32 A, int32 B) { return Chunks[A].Serial < Chunks[B].Serial; });
		for (int32 i = 0; i < ActiveIdx.Num() && Selected.Num() < NumToSpawn; ++i)
		{
			Selected.Add(ActiveIdx[i]);
		}
	}

	// Cone basis: map local +Z onto the impact normal so a small polar angle is
	// a small deviation from the normal.
	FVector Axis = ImpactNormal.GetSafeNormal();
	if (Axis.IsNearlyZero())
	{
		Axis = FVector::UpVector;
	}
	const FQuat ConeRot = FQuat::FindBetweenNormals(FVector::UpVector, Axis);
	const float CosMax = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(ConeHalfAngleDeg, 0.0f, 89.0f)));
	const float InheritSpeed = static_cast<float>(InheritedVelocityCmS.Size()) * VelocityInheritFraction;
	const float ClusterRadius = FMath::Max(1.0f, static_cast<float>(ChunkHalfExtentCm.GetAbsMax()) * 2.0f);

	for (int32 Idx : Selected)
	{
		const FVector Jitter(
			Stream.FRandRange(-ClusterRadius, ClusterRadius),
			Stream.FRandRange(-ClusterRadius, ClusterRadius),
			Stream.FRandRange(-ClusterRadius, ClusterRadius));
		const FVector Pos = ImpactPoint + Jitter;

		// Uniform direction inside the cone around Axis. Dir . Axis == CosTheta,
		// which is >= CosMax > 0, so every chunk flies "outward" along Axis.
		const float CosTheta = Stream.FRandRange(CosMax, 1.0f);
		const float SinTheta = FMath::Sqrt(FMath::Max(0.0f, 1.0f - CosTheta * CosTheta));
		const float Phi = Stream.FRandRange(0.0f, 2.0f * static_cast<float>(PI));
		const FVector LocalDir(SinTheta * FMath::Cos(Phi), SinTheta * FMath::Sin(Phi), CosTheta);
		const FVector Dir = ConeRot.RotateVector(LocalDir);

		const float Speed = InheritSpeed * Stream.FRandRange(0.85f, 1.15f);
		const FVector LaunchVel = Dir * Speed;

		// Seeded random spin (rad/s) about a random axis.
		const FVector AngularVel = Stream.VRand() * Stream.FRandRange(4.0f, 12.0f);

		const FRotator Rot(
			Stream.FRandRange(0.0f, 360.0f),
			Stream.FRandRange(0.0f, 360.0f),
			Stream.FRandRange(0.0f, 360.0f));

		ActivateChunk(Idx, Pos, LaunchVel, AngularVel, Rot);
	}

	const int32 SpawnedCount = Selected.Num();
	OnDebrisSpawned.Broadcast(ImpactPoint, SpawnedCount);
	return SpawnedCount;
}

int32 UBox3DDebrisPoolComponent::GetActiveCount() const
{
	int32 Num = 0;
	for (const FBox3DDebrisChunk& Chunk : Chunks)
	{
		if (Chunk.bActive)
		{
			++Num;
		}
	}
	return Num;
}

void UBox3DDebrisPoolComponent::HandlePostStep(UBox3DWorldSubsystem& InSubsystem, int64 /*StepIndex*/)
{
	const double Now = InSubsystem.GetSimTimeSeconds();
	const double Lifetime = static_cast<double>(ActiveSeconds) + static_cast<double>(FadeSeconds);

	for (int32 i = 0; i < Chunks.Num(); ++i)
	{
		FBox3DDebrisChunk& Chunk = Chunks[i];
		if (!Chunk.bActive)
		{
			continue;
		}

		const double Age = Now - Chunk.SpawnSimTime;
		if (Age >= Lifetime)
		{
			ParkChunk(i);
			continue;
		}

		// Best-effort v1 fade: shrink the visual mesh over the fade window. The
		// mesh is a non-colliding child, so this never perturbs the body pose.
		if (FadeSeconds > 0.0f && Age > static_cast<double>(ActiveSeconds) && Chunk.Actor)
		{
			const float FadeT = FMath::Clamp(static_cast<float>((Age - ActiveSeconds) / FadeSeconds), 0.0f, 1.0f);
			if (UStaticMeshComponent* Mesh = Chunk.Actor->GetMeshComponent())
			{
				Mesh->SetRelativeScale3D((ChunkHalfExtentCm / 50.0) * (1.0 - 0.9 * FadeT));
			}
		}
	}
}
