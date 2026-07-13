// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonHullArmorComponent.h"

#include "PharaonEnemyShip.h"

#include "Box3DBodyComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/PackageName.h"

namespace
{
	constexpr double PanelFill = 0.94;
	constexpr double PanelThicknessCm = 12.0;

	void AddPanel(
		TArray<FPharaonArmorPanelDefinition>& Layout, EPharaonArmorFace Face,
		bool bUpper, const FVector& Location, const FVector& HalfExtentCm)
	{
		FPharaonArmorPanelDefinition& Panel = Layout.AddDefaulted_GetRef();
		Panel.Index = Layout.Num() - 1;
		Panel.Face = Face;
		Panel.bUpper = bUpper;
		Panel.LocalTransform.SetLocation(Location);
		Panel.HalfExtentCm = HalfExtentCm;
	}
}

UPharaonHullArmorComponent::UPharaonHullArmorComponent()
{
	PanelMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
		TEXT("/Game/PharaonAssets/Meshes/Props/SM_Pirate_Board_00.SM_Pirate_Board_00")));
}

bool UPharaonHullArmorComponent::InitializeArmor(APharaonEnemyShip* InOwner)
{
	if (!InOwner || !InOwner->Body)
	{
		return false;
	}
	if (AttachedVisuals.Num() > 0)
	{
		return AttachedVisuals.Num() == Panels.Num();
	}

	UStaticMesh* Mesh = nullptr;
	const FString PackageName = PanelMesh.ToSoftObjectPath().GetLongPackageName();
	if (!PackageName.IsEmpty() && FPackageName::DoesPackageExist(PackageName))
	{
		Mesh = PanelMesh.LoadSynchronous();
	}
	if (!Mesh)
	{
		Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	}
	if (!Mesh)
	{
		return false;
	}

	Panels = BuildPanelLayout(InOwner->KeelHalfExtent);
	AttachedVisuals.Reserve(Panels.Num());
	PanelHealth.Reserve(Panels.Num());
	Detached.Reserve(Panels.Num());
	const FVector MeshHalfExtent = Mesh->GetBounds().BoxExtent;
	for (const FPharaonArmorPanelDefinition& Panel : Panels)
	{
		UStaticMeshComponent* Visual = NewObject<UStaticMeshComponent>(
			InOwner, *FString::Printf(TEXT("HullArmorPanel_%02d"), Panel.Index));
		Visual->SetStaticMesh(Mesh);
		Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Visual->SetGenerateOverlapEvents(false);
		Visual->AttachToComponent(InOwner->Body, FAttachmentTransformRules::KeepRelativeTransform);
		Visual->SetRelativeTransform(Panel.LocalTransform);
		Visual->SetRelativeScale3D(Panel.HalfExtentCm / MeshHalfExtent);
		Visual->RegisterComponent();

		AttachedVisuals.Add(Visual);
		PanelHealth.Add(Panel.bUpper ? 1 : 2);
		Detached.Add(false);
	}
	return AttachedVisuals.Num() == 24;
}

int32 UPharaonHullArmorComponent::GetAttachedPanelCount() const
{
	return AttachedVisuals.Num() - GetDetachedPanelCount();
}

int32 UPharaonHullArmorComponent::GetDetachedPanelCount() const
{
	int32 Count = 0;
	for (const bool bDetached : Detached)
	{
		Count += bDetached ? 1 : 0;
	}
	return Count;
}

UStaticMeshComponent* UPharaonHullArmorComponent::GetAttachedVisual(int32 Index) const
{
	return AttachedVisuals.IsValidIndex(Index) && (!Detached.IsValidIndex(Index) || !Detached[Index])
		? AttachedVisuals[Index].Get()
		: nullptr;
}

TArray<FPharaonArmorPanelDefinition> UPharaonHullArmorComponent::BuildPanelLayout(
	FVector HullHalfExtentCm)
{
	HullHalfExtentCm = HullHalfExtentCm.GetAbs();

	TArray<FPharaonArmorPanelDefinition> Layout;
	Layout.Reserve(24);

	const FVector SideHalfExtent(
		HullHalfExtentCm.X * PanelFill / 4.0,
		PanelThicknessCm,
		HullHalfExtentCm.Z * PanelFill / 2.0);
	for (EPharaonArmorFace Face : {EPharaonArmorFace::Port, EPharaonArmorFace::Starboard})
	{
		const double Y = Face == EPharaonArmorFace::Port
			? -HullHalfExtentCm.Y
			: HullHalfExtentCm.Y;
		for (int32 Column = 0; Column < 4; ++Column)
		{
			const double X = -HullHalfExtentCm.X +
				(Column + 0.5) * HullHalfExtentCm.X / 2.0;
			for (int32 Row = 0; Row < 2; ++Row)
			{
				const bool bUpper = Row == 1;
				const double Z = (bUpper ? 0.5 : -0.5) * HullHalfExtentCm.Z;
				AddPanel(Layout, Face, bUpper, FVector(X, Y, Z), SideHalfExtent);
			}
		}
	}

	const FVector EndHalfExtent(
		PanelThicknessCm,
		HullHalfExtentCm.Y * PanelFill / 2.0,
		HullHalfExtentCm.Z * PanelFill / 2.0);
	for (EPharaonArmorFace Face : {EPharaonArmorFace::Bow, EPharaonArmorFace::Stern})
	{
		const double X = Face == EPharaonArmorFace::Bow
			? HullHalfExtentCm.X
			: -HullHalfExtentCm.X;
		for (int32 Column = 0; Column < 2; ++Column)
		{
			const double Y = (Column == 0 ? -0.5 : 0.5) * HullHalfExtentCm.Y;
			for (int32 Row = 0; Row < 2; ++Row)
			{
				const bool bUpper = Row == 1;
				const double Z = (bUpper ? 0.5 : -0.5) * HullHalfExtentCm.Z;
				AddPanel(Layout, Face, bUpper, FVector(X, Y, Z), EndHalfExtent);
			}
		}
	}

	return Layout;
}

TArray<int32> UPharaonHullArmorComponent::SelectNearestPanels(
	const TArray<FPharaonArmorPanelDefinition>& Layout,
	const TArray<int32>& Health, const FVector& LocalImpact, int32 MaxCount)
{
	TArray<int32> Candidates;
	const int32 CandidateCount = FMath::Min(Layout.Num(), Health.Num());
	Candidates.Reserve(CandidateCount);
	for (int32 LayoutIndex = 0; LayoutIndex < CandidateCount; ++LayoutIndex)
	{
		if (Health[LayoutIndex] > 0)
		{
			Candidates.Add(LayoutIndex);
		}
	}

	Candidates.Sort([&Layout, &LocalImpact](int32 A, int32 B)
	{
		const double DistanceA = FVector::DistSquared(
			Layout[A].LocalTransform.GetLocation(), LocalImpact);
		const double DistanceB = FVector::DistSquared(
			Layout[B].LocalTransform.GetLocation(), LocalImpact);
		if (DistanceA != DistanceB)
		{
			return DistanceA < DistanceB;
		}
		return Layout[A].Index < Layout[B].Index;
	});

	Candidates.SetNum(FMath::Min(Candidates.Num(), FMath::Clamp(MaxCount, 0, 3)));
	return Candidates;
}
