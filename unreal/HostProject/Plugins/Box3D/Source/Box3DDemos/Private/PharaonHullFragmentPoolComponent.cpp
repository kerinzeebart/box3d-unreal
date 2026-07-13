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

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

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
	if (Collection && FragmentActors.Num() > 0)
	{
		return Collection == RestCollection;
	}
	UWorld* World = GetWorld();
	if (!World || !RestCollection)
	{
		return false;
	}

	Collection = RestCollection;
	const int32 Desired = FMath::Clamp(PoolSize, 1, 64);
	FragmentActors.Reserve(Desired);
	FragmentVisuals.Reserve(Desired);
	FragmentBuoyancies.Reserve(Desired);
	ActiveSlots.Reserve(Desired);
	FirstImmersedSimTimes.Reserve(Desired);
	ResolvedWaterlogDurations.Reserve(Desired);
	FragmentBuoyancyScales.Reserve(Desired);

	for (int32 SlotIndex = 0; SlotIndex < Desired; ++SlotIndex)
	{
		const FTransform ParkTransform(ParkLocation());
		ABox3DBodyActor* Fragment = World->SpawnActorDeferred<ABox3DBodyActor>(
			ABox3DBodyActor::StaticClass(), ParkTransform, GetOwner(), nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Fragment)
		{
			break;
		}

		UBox3DBodyComponent* Body = Fragment->GetBodyComponent();
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->bEnableSleep = true;

		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Fragment);
		Shape->HalfExtent = PhysicsHalfExtentCm;
		Shape->Density = WoodDensityKgM3;
		Shape->Friction = 0.45f;
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();

		if (UStaticMeshComponent* GenericMesh = Fragment->GetMeshComponent())
		{
			GenericMesh->SetVisibility(false);
		}

		UGeometryCollectionComponent* Visual = NewObject<UGeometryCollectionComponent>(Fragment);
		Visual->SetRestCollection(RestCollection);
		Visual->SetSimulatePhysics(false);
		Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Visual->SetGenerateOverlapEvents(false);
		Visual->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Visual->RegisterComponent();
		Visual->SetVisibility(false);

		UBox3DBuoyancyComponent* Buoyancy = NewObject<UBox3DBuoyancyComponent>(Fragment);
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

		UGameplayStatics::FinishSpawningActor(Fragment, ParkTransform);
		Fragment->SetActorHiddenInGame(true);
		if (Body->HasValidBody() && b3Body_IsEnabled(Body->GetBodyId()))
		{
			b3Body_Disable(Body->GetBodyId());
		}

		if (OriginalLocalTransforms.Num() == 0)
		{
			OriginalLocalTransforms = Visual->GetLocalRestTransforms();
		}
		FragmentActors.Add(Fragment);
		FragmentVisuals.Add(Visual);
		FragmentBuoyancies.Add(Buoyancy);
		ActiveSlots.Add(false);
		FirstImmersedSimTimes.Add(-1.0);
		const double UnitJitter = FMath::Frac((SlotIndex + 1) * 0.6180339887498949);
		const double SignedJitter = UnitJitter * 2.0 - 1.0;
		ResolvedWaterlogDurations.Add(FMath::Max(
			0.01f, WaterlogDurationSeconds * (1.0f + float(SignedJitter) * WaterlogDurationJitter)));
		FragmentBuoyancyScales.Add(1.0f);
	}
	return FragmentActors.Num() > 0 && OriginalLocalTransforms.Num() > 0;
}

bool UPharaonHullFragmentPoolComponent::ActivateFragment(const FPharaonHullFragmentActivation& Activation)
{
	if (!Collection || !OriginalLocalTransforms.IsValidIndex(Activation.TransformIndex))
	{
		return false;
	}

	const int32 SlotIndex = ActiveSlots.IndexOfByKey(false);
	if (!FragmentActors.IsValidIndex(SlotIndex) || !FragmentVisuals.IsValidIndex(SlotIndex))
	{
		return false;
	}
	ABox3DBodyActor* Fragment = FragmentActors[SlotIndex];
	UGeometryCollectionComponent* Visual = FragmentVisuals[SlotIndex];
	UBox3DBodyComponent* Body = Fragment ? Fragment->GetBodyComponent() : nullptr;
	if (!Fragment || !Visual || !Body || !Body->HasValidBody())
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

	Fragment->SetActorLocationAndRotation(
		Activation.WorldCentroid, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
	Visual->SetWorldTransform(Activation.SourceComponentTransform, false, nullptr, ETeleportType::TeleportPhysics);
	Visual->SetLocalRestTransforms(LeafOnly, false);
	Visual->MarkRenderStateDirty();
	Visual->SetVisibility(true);
	Fragment->SetActorHiddenInGame(false);

	if (!b3Body_IsEnabled(Body->GetBodyId()))
	{
		b3Body_Enable(Body->GetBodyId());
	}
	Body->SetLinearVelocity(Activation.InitialLinearVelocityCmS);
	Body->SetAngularVelocity(FVector(0.8, 1.2, 0.6));
	Body->WakeBody();
	ActiveSlots[SlotIndex] = true;
	FirstImmersedSimTimes[SlotIndex] = -1.0;
	FragmentBuoyancyScales[SlotIndex] = 1.0f;
	return true;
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
			continue;
		}

		if (FirstImmersedSimTimes[SlotIndex] < 0.0)
		{
			const FVector Location = Fragment->GetActorLocation();
			const double SurfaceZ = Buoyancy->GetWaterSurfaceZ(Location, float(SimTime));
			if (Location.Z - PhysicsHalfExtentCm.Z <= SurfaceZ)
			{
				FirstImmersedSimTimes[SlotIndex] = SimTime;
			}
		}
		FragmentBuoyancyScales[SlotIndex] = EvaluateWaterloggedBuoyancyScale(
			FirstImmersedSimTimes[SlotIndex], SimTime, WaterlogDelaySeconds,
			ResolvedWaterlogDurations[SlotIndex], FounderedBuoyancyScale);
	}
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
	for (UBox3DBuoyancyComponent* Buoyancy : FragmentBuoyancies)
	{
		if (Buoyancy)
		{
			Buoyancy->SampleVolumeScale = nullptr;
		}
	}
	for (ABox3DBodyActor* Fragment : FragmentActors)
	{
		if (Fragment)
		{
			Fragment->Destroy();
		}
	}
	FragmentActors.Reset();
	FragmentVisuals.Reset();
	FragmentBuoyancies.Reset();
	OriginalLocalTransforms.Reset();
	ActiveSlots.Reset();
	FirstImmersedSimTimes.Reset();
	ResolvedWaterlogDurations.Reset();
	FragmentBuoyancyScales.Reset();
	Subsystem = nullptr;
	Collection = nullptr;
	Super::EndPlay(EndPlayReason);
}
