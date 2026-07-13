// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonHullFragmentPoolComponent.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Kismet/GameplayStatics.h"

UPharaonHullFragmentPoolComponent::UPharaonHullFragmentPoolComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UPharaonHullFragmentPoolComponent::BeginPlay()
{
	Super::BeginPlay();
	if (const UWorld* World = GetWorld())
	{
		Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	}
	if (Subsystem)
	{
		PostStepHandle = Subsystem->OnPostStep.AddUObject(
			this, &UPharaonHullFragmentPoolComponent::HandlePostStep);
	}
}

bool UPharaonHullFragmentPoolComponent::InitializePool(UGeometryCollection* RestCollection)
{
	if (Collection && ActiveSlots.Num() > 0)
	{
		return Collection == RestCollection;
	}
	UWorld* World = GetWorld();
	if (!World || !RestCollection)
	{
		return false;
	}

	UGeometryCollectionComponent* TemplateVisual = NewObject<UGeometryCollectionComponent>(
		GetOwner(), NAME_None, RF_Transient);
	if (!TemplateVisual)
	{
		return false;
	}
	TemplateVisual->SetRestCollection(RestCollection);
	TemplateVisual->SetSimulatePhysics(false);
	TemplateVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TemplateVisual->RegisterComponent();
	OriginalLocalTransforms = TemplateVisual->GetLocalRestTransforms();
	TemplateVisual->DestroyComponent();
	if (OriginalLocalTransforms.Num() == 0)
	{
		return false;
	}

	Collection = RestCollection;
	const int32 Desired = FMath::Clamp(PoolSize, 1, 64);
	FragmentActors.SetNum(Desired);
	FragmentVisuals.SetNum(Desired);
	FragmentBuoyancies.SetNum(Desired);
	ActiveSlots.Init(false, Desired);
	FirstImmersedSimTimes.Init(-1.0, Desired);
	ActivationSimTimes.Init(-1.0, Desired);
	ResolvedWaterlogDurations.SetNum(Desired);
	FragmentBuoyancyScales.Init(1.0f, Desired);
	FragmentHalfExtents.Init(FVector::ZeroVector, Desired);
	for (int32 SlotIndex = 0; SlotIndex < Desired; ++SlotIndex)
	{
		const double UnitJitter = FMath::Frac((SlotIndex + 1) * 0.6180339887498949);
		const double SignedJitter = UnitJitter * 2.0 - 1.0;
		ResolvedWaterlogDurations[SlotIndex] = FMath::Max(
			0.01f, WaterlogDurationSeconds * (1.0f + float(SignedJitter) * WaterlogDurationJitter));
	}
	return true;
}

bool UPharaonHullFragmentPoolComponent::ActivateFragment(const FPharaonHullFragmentActivation& Activation)
{
	if (!Collection || !OriginalLocalTransforms.IsValidIndex(Activation.TransformIndex))
	{
		return false;
	}

	if (!HasAvailableSlot(GetActiveFragmentCount(), ActiveSlots.Num()))
	{
		return false;
	}
	const int32 SlotIndex = ActiveSlots.IndexOfByKey(false);
	UWorld* World = GetWorld();
	if (!World || !ActiveSlots.IsValidIndex(SlotIndex))
	{
		return false;
	}

	TArray<FTransform> LeafOnly = OriginalLocalTransforms;
	for (int32 Index = 0; Index < LeafOnly.Num(); ++Index)
	{
		if (Index != Activation.TransformIndex)
		{
			LeafOnly[Index].SetScale3D(FVector(KINDA_SMALL_NUMBER));
		}
	}

	const FTransform SpawnTransform(FQuat::Identity, Activation.WorldCentroid);
	ABox3DBodyActor* Fragment = World->SpawnActorDeferred<ABox3DBodyActor>(
		ABox3DBodyActor::StaticClass(), SpawnTransform, GetOwner(), nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Fragment)
	{
		return false;
	}

	UBox3DBodyComponent* Body = Fragment->GetBodyComponent();
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->bEnableSleep = true;
	const FVector HalfExtent = ComputeProxyHalfExtent(
		Activation.WorldSizeCm, MinPhysicsHalfExtentCm, MaxPhysicsHalfExtentCm);

	UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Fragment);
	Fragment->AddInstanceComponent(Shape);
	Shape->HalfExtent = HalfExtent;
	Shape->Density = WoodDensityKgM3;
	Shape->Friction = 0.45f;
	Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();

	if (UStaticMeshComponent* GenericMesh = Fragment->GetMeshComponent())
	{
		GenericMesh->SetVisibility(false);
	}

	UGeometryCollectionComponent* Visual = NewObject<UGeometryCollectionComponent>(Fragment);
	Fragment->AddInstanceComponent(Visual);
	Visual->SetRestCollection(Collection);
	Visual->SetSimulatePhysics(false);
	Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Visual->SetGenerateOverlapEvents(false);
	Visual->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
	Visual->RegisterComponent();
	Visual->SetWorldTransform(Activation.SourceComponentTransform, false, nullptr, ETeleportType::TeleportPhysics);
	Visual->SetLocalRestTransforms(LeafOnly, false);
	Visual->MarkRenderStateDirty();

	UBox3DBuoyancyComponent* Buoyancy = NewObject<UBox3DBuoyancyComponent>(Fragment);
	Fragment->AddInstanceComponent(Buoyancy);
	Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody;
	Buoyancy->WaterLevelZ = WaterLevelZ;
	Buoyancy->WaterBodyWaveAmplitudeScale = 80.0f / 508.125f;
	Buoyancy->FluidDensity = 1025.0f;
	Buoyancy->AutoSampleGrid = FIntPoint(2, 2);
	Buoyancy->LinearDragCoefficient = 4500.0f;
	Buoyancy->AngularDragCoefficient = 3000.0f;
	TWeakObjectPtr<UPharaonHullFragmentPoolComponent> WeakThis(this);
	Buoyancy->SampleVolumeScale = [WeakThis, SlotIndex](int32, const FVector&) -> float
	{
		const UPharaonHullFragmentPoolComponent* Self = WeakThis.Get();
		return Self && Self->FragmentBuoyancyScales.IsValidIndex(SlotIndex)
			? Self->FragmentBuoyancyScales[SlotIndex] : 1.0f;
	};
	Buoyancy->RegisterComponent();

	UGameplayStatics::FinishSpawningActor(Fragment, SpawnTransform);
	if (!Body->HasValidBody())
	{
		Buoyancy->SampleVolumeScale = nullptr;
		Fragment->Destroy();
		return false;
	}

	FragmentActors[SlotIndex] = Fragment;
	FragmentVisuals[SlotIndex] = Visual;
	FragmentBuoyancies[SlotIndex] = Buoyancy;
	FragmentHalfExtents[SlotIndex] = HalfExtent;
	ActiveSlots[SlotIndex] = true;
	FirstImmersedSimTimes[SlotIndex] = -1.0;
	ActivationSimTimes[SlotIndex] = Subsystem ? Subsystem->GetSimTimeSeconds() : 0.0;
	FragmentBuoyancyScales[SlotIndex] = 1.0f;

	Body->SetLinearVelocity(ComputeLaunchVelocity(Activation));
	const double Seed = FMath::Frac((Activation.TransformIndex + 1) * 0.7548776662466927);
	Body->SetAngularVelocity(FVector(0.35 + 0.45 * Seed, 0.55 - 0.25 * Seed, 0.12 + 0.18 * Seed));
	const FVector SafeImpactNormal = Activation.ImpactNormal.GetSafeNormal(
		SMALL_NUMBER, FVector::UpVector);
	const FVector Outward = (Activation.WorldCentroid - Activation.ImpactPoint).GetSafeNormal(
		SMALL_NUMBER, SafeImpactNormal);
	const float TierImpulse = 8000.0f * float(FMath::Clamp(Activation.Tier, 1, 3));
	const FVector ImpulseDirection = (Outward + FVector::UpVector * 0.35).GetSafeNormal();
	const FVector ImpactFacingPoint = Activation.WorldCentroid - Outward * HalfExtent.GetMax();
	Body->AddImpulseAtLocation(ImpulseDirection * TierImpulse, ImpactFacingPoint, true);
	Body->WakeBody();
	return true;
}

FVector UPharaonHullFragmentPoolComponent::ComputeProxyHalfExtent(
	FVector WorldSizeCm, FVector MinHalfExtentCm, FVector MaxHalfExtentCm)
{
	const auto ClampAxis = [](double Size, double MinHalf, double MaxHalf)
	{
		const double Low = FMath::Max(0.1, FMath::Min(FMath::Abs(MinHalf), FMath::Abs(MaxHalf)));
		const double High = FMath::Max(Low, FMath::Max(FMath::Abs(MinHalf), FMath::Abs(MaxHalf)));
		return FMath::Clamp(0.5 * FMath::Abs(Size), Low, High);
	};
	return FVector(
		ClampAxis(WorldSizeCm.X, MinHalfExtentCm.X, MaxHalfExtentCm.X),
		ClampAxis(WorldSizeCm.Y, MinHalfExtentCm.Y, MaxHalfExtentCm.Y),
		ClampAxis(WorldSizeCm.Z, MinHalfExtentCm.Z, MaxHalfExtentCm.Z));
}

FVector UPharaonHullFragmentPoolComponent::ComputeLaunchVelocity(
	const FPharaonHullFragmentActivation& Activation)
{
	const int32 Tier = FMath::Clamp(Activation.Tier, 1, 3);
	const FVector SafeImpactNormal = Activation.ImpactNormal.GetSafeNormal(
		SMALL_NUMBER, FVector::UpVector);
	const FVector Outward = (Activation.WorldCentroid - Activation.ImpactPoint).GetSafeNormal(
		SMALL_NUMBER, SafeImpactNormal);
	const FVector ProjectileCarry = Activation.InitialLinearVelocityCmS.GetClampedToMaxSize(1600.0) * 0.12;
	return Activation.ShipVelocityCmS + ProjectileCarry
		+ Outward * (180.0 + 90.0 * Tier)
		+ FVector::UpVector * (100.0 + 100.0 * Tier);
}

bool UPharaonHullFragmentPoolComponent::ShouldReclaim(
	double ActivationTime, double SimTime, double Z, double SurfaceZ,
	float MaxLifetime, float CleanupDepth)
{
	if (ActivationTime < 0.0)
	{
		return false;
	}
	const bool bExpired = SimTime - ActivationTime >= FMath::Max(0.01f, MaxLifetime);
	const bool bTooDeep = Z < SurfaceZ - FMath::Max(1.0f, CleanupDepth);
	return bExpired || bTooDeep;
}

float UPharaonHullFragmentPoolComponent::EvaluateWaterloggedBuoyancyScale(
	double FirstImmersedSimTime, double SimTimeSeconds, float DelaySeconds,
	float DurationSeconds, float FounderedScale)
{
	if (FirstImmersedSimTime < 0.0)
	{
		return 1.0f;
	}
	const double WaterloggingTime = SimTimeSeconds - FirstImmersedSimTime - FMath::Max(0.0f, DelaySeconds);
	const double Alpha = FMath::Clamp(WaterloggingTime / FMath::Max(0.01f, DurationSeconds), 0.0, 1.0);
	return FMath::Lerp(1.0f, FMath::Clamp(FounderedScale, 0.0f, 1.0f), float(Alpha));
}

void UPharaonHullFragmentPoolComponent::HandlePostStep(UBox3DWorldSubsystem& InSubsystem, int64)
{
	const double SimTime = InSubsystem.GetSimTimeSeconds();
	for (int32 SlotIndex = 0; SlotIndex < ActiveSlots.Num(); ++SlotIndex)
	{
		if (!ActiveSlots[SlotIndex] || !FragmentActors.IsValidIndex(SlotIndex)
			|| !FragmentBuoyancies.IsValidIndex(SlotIndex))
		{
			continue;
		}
		const ABox3DBodyActor* Fragment = FragmentActors[SlotIndex];
		const UBox3DBuoyancyComponent* Buoyancy = FragmentBuoyancies[SlotIndex];
		if (!Fragment || !Buoyancy)
		{
			ReclaimSlot(SlotIndex);
			continue;
		}

		const FVector Location = Fragment->GetActorLocation();
		const double SurfaceZ = Buoyancy->GetWaterSurfaceZ(Location, float(SimTime));
		if (FirstImmersedSimTimes[SlotIndex] < 0.0)
		{
			if (Location.Z - FragmentHalfExtents[SlotIndex].Z <= SurfaceZ)
			{
				FirstImmersedSimTimes[SlotIndex] = SimTime;
			}
		}
		FragmentBuoyancyScales[SlotIndex] = EvaluateWaterloggedBuoyancyScale(
			FirstImmersedSimTimes[SlotIndex], SimTime, WaterlogDelaySeconds,
			ResolvedWaterlogDurations[SlotIndex], FounderedBuoyancyScale);
		if (ShouldReclaim(ActivationSimTimes[SlotIndex], SimTime, Location.Z, SurfaceZ,
			MaxFragmentLifetimeSeconds, CleanupDepthCm))
		{
			ReclaimSlot(SlotIndex);
		}
	}
}

void UPharaonHullFragmentPoolComponent::ReclaimSlot(int32 SlotIndex)
{
	if (!ActiveSlots.IsValidIndex(SlotIndex))
	{
		return;
	}
	if (FragmentBuoyancies.IsValidIndex(SlotIndex) && FragmentBuoyancies[SlotIndex])
	{
		FragmentBuoyancies[SlotIndex]->SampleVolumeScale = nullptr;
	}
	if (FragmentActors.IsValidIndex(SlotIndex) && FragmentActors[SlotIndex])
	{
		FragmentActors[SlotIndex]->Destroy();
	}
	FragmentActors[SlotIndex] = nullptr;
	FragmentVisuals[SlotIndex] = nullptr;
	FragmentBuoyancies[SlotIndex] = nullptr;
	ActiveSlots[SlotIndex] = false;
	FirstImmersedSimTimes[SlotIndex] = -1.0;
	ActivationSimTimes[SlotIndex] = -1.0;
	FragmentBuoyancyScales[SlotIndex] = 1.0f;
	FragmentHalfExtents[SlotIndex] = FVector::ZeroVector;
}

int32 UPharaonHullFragmentPoolComponent::GetActiveFragmentCount() const
{
	int32 Count = 0;
	for (const bool bActive : ActiveSlots)
	{
		Count += bActive ? 1 : 0;
	}
	return Count;
}

void UPharaonHullFragmentPoolComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Subsystem && PostStepHandle.IsValid())
	{
		Subsystem->OnPostStep.Remove(PostStepHandle);
		PostStepHandle.Reset();
	}
	for (int32 SlotIndex = 0; SlotIndex < ActiveSlots.Num(); ++SlotIndex)
	{
		ReclaimSlot(SlotIndex);
	}
	FragmentActors.Reset();
	FragmentVisuals.Reset();
	FragmentBuoyancies.Reset();
	OriginalLocalTransforms.Reset();
	ActiveSlots.Reset();
	FirstImmersedSimTimes.Reset();
	ActivationSimTimes.Reset();
	ResolvedWaterlogDurations.Reset();
	FragmentBuoyancyScales.Reset();
	FragmentHalfExtents.Reset();
	Subsystem = nullptr;
	Collection = nullptr;
	Super::EndPlay(EndPlayReason);
}
