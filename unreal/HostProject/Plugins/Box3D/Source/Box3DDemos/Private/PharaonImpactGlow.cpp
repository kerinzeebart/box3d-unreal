// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonImpactGlow.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "UObject/SoftObjectPath.h"

#include <initializer_list>

namespace
{
	// Match a discovered scalar parameter name against a candidate list (case
	// insensitive). Returns the first material param whose name contains a candidate
	// token, or NAME_None. Lets the glow drive whatever the SDF material happens to
	// expose (opacity/fade, pulse/radius/ring) without hard-coding one pack's names.
	FName FindScalarParam(UMaterialInterface* Material, std::initializer_list<const TCHAR*> Tokens)
	{
		if (!Material)
		{
			return NAME_None;
		}
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllScalarParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			const FString ParamName = Info.Name.ToString();
			for (const TCHAR* Token : Tokens)
			{
				if (ParamName.Contains(Token, ESearchCase::IgnoreCase))
				{
					return Info.Name;
				}
			}
		}
		return NAME_None;
	}
}

APharaonImpactGlow::APharaonImpactGlow()
{
	PrimaryActorTick.bCanEverTick = true;
	// Cosmetic overlay: draw after gameplay/physics; no sim coupling.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	PlaneMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaneMesh"));
	SetRootComponent(PlaneMesh);
	PlaneMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PlaneMesh->SetCollisionProfileName(TEXT("NoCollision"));
	PlaneMesh->CanCharacterStepUpOn = ECB_No;
	PlaneMesh->SetGenerateOverlapEvents(false);
	PlaneMesh->bReceivesDecals = false;
	PlaneMesh->CastShadow = false;
	// No mesh/material assigned here: only SpawnAtImpact (which has verified the
	// UIMaterialLab pack is present) dresses the glow. A bare placement stays blank.
}

APharaonImpactGlow* APharaonImpactGlow::SpawnAtImpact(UWorld* World, const FVector& WorldPoint, int32 Tier)
{
	if (!World)
	{
		return nullptr;
	}

	// Read the configured soft path off the CDO (respects any default override).
	const APharaonImpactGlow* CDO = GetDefault<APharaonImpactGlow>();
	const TSoftObjectPtr<UMaterialInterface>& Soft = CDO->GlowMaterial;
	if (Soft.IsNull())
	{
		return nullptr;
	}

	// Pack gate: the UIMaterialLab pack ships only in the showcase project. Absent
	// its package, spawn nothing (never a grey placeholder) so CI stays clean.
	const FString PackageName = Soft.ToSoftObjectPath().GetLongPackageName();
	if (PackageName.IsEmpty() || !FPackageName::DoesPackageExist(PackageName))
	{
		return nullptr;
	}

	UMaterialInterface* Material = Soft.LoadSynchronous();
	if (!Material)
	{
		return nullptr;
	}

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (!Plane)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APharaonImpactGlow* Glow = World->SpawnActor<APharaonImpactGlow>(
		APharaonImpactGlow::StaticClass(), FTransform(FRotator::ZeroRotator, WorldPoint), Params);
	if (!Glow || !Glow->PlaneMesh)
	{
		return nullptr;
	}

	// Size the plane by tier. The engine Plane is a 100x100 cm quad facing +Z, so
	// scale = edgeSize / 100 in X/Y.
	const int32 Idx = FMath::Clamp(Tier - 1, 0, 2);
	const double EdgeCm = Glow->TierSizesCm[Idx];
	const double S = FMath::Max(EdgeCm, 1.0) / 100.0;

	Glow->PlaneMesh->SetStaticMesh(Plane);
	Glow->PlaneMesh->SetWorldScale3D(FVector(S, S, 1.0));

	Glow->GlowMID = UMaterialInstanceDynamic::Create(Material, Glow);
	if (Glow->GlowMID)
	{
		Glow->PlaneMesh->SetMaterial(0, Glow->GlowMID);
		Glow->OpacityParam = FindScalarParam(Glow->GlowMID, { TEXT("Opacity"), TEXT("Alpha"), TEXT("Fade") });
		Glow->PulseParam = FindScalarParam(Glow->GlowMID, { TEXT("Pulse"), TEXT("Radius"), TEXT("Ring") });
		if (Glow->OpacityParam != NAME_None)
		{
			Glow->GlowMID->SetScalarParameterValue(Glow->OpacityParam, 1.0f);
		}
		if (Glow->PulseParam != NAME_None)
		{
			Glow->GlowMID->SetScalarParameterValue(Glow->PulseParam, 0.0f);
		}
	}

	Glow->FaceCamera();
	// Backstop lifetime in case Tick is starved; Tick destroys it first normally.
	Glow->SetLifeSpan(Glow->GlowLifeSeconds + 0.5f);
	return Glow;
}

void APharaonImpactGlow::FaceCamera()
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager)
	{
		return; // headless / no local camera: leave the plane as spawned (cosmetic)
	}
	const FVector ToCam = PC->PlayerCameraManager->GetCameraLocation() - GetActorLocation();
	if (ToCam.IsNearlyZero())
	{
		return;
	}
	// The plane's surface normal is +Z, so aim +Z at the camera.
	SetActorRotation(FRotationMatrix::MakeFromZ(ToCam.GetSafeNormal()).Rotator());
}

void APharaonImpactGlow::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Age += DeltaSeconds;
	const float Life = FMath::Max(GlowLifeSeconds, KINDA_SMALL_NUMBER);
	const float T = FMath::Clamp(Age / Life, 0.0f, 1.0f);

	if (GlowMID)
	{
		if (OpacityParam != NAME_None)
		{
			GlowMID->SetScalarParameterValue(OpacityParam, 1.0f - T); // fade out
		}
		if (PulseParam != NAME_None)
		{
			GlowMID->SetScalarParameterValue(PulseParam, T); // expand the ring
		}
	}

	FaceCamera();

	if (Age >= Life)
	{
		Destroy();
	}
}
