// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PharaonHullArmorComponent.generated.h"

class APharaonEnemyShip;
class UStaticMesh;
class UStaticMeshComponent;

UENUM()
enum class EPharaonArmorFace : uint8
{
	Port,
	Starboard,
	Bow,
	Stern
};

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

/** Deterministic panel layout and damage rules for a modular enemy hull. */
UCLASS(ClassGroup = (Pharaon), meta = (BlueprintSpawnableComponent))
class BOX3DDEMOS_API UPharaonHullArmorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPharaonHullArmorComponent();

	static TArray<FPharaonArmorPanelDefinition> BuildPanelLayout(FVector HullHalfExtentCm);
	static TArray<int32> SelectNearestPanels(
		const TArray<FPharaonArmorPanelDefinition>& Layout,
		const TArray<int32>& Health, const FVector& LocalImpact, int32 MaxCount);
	static int32 GetDamageForTier(int32 Tier)
	{
		return Tier >= 3 ? 2 : 1;
	}
	static bool ApplyPanelDamage(int32& InOutHealth, int32 Damage)
	{
		InOutHealth = FMath::Max(0, InOutHealth - FMath::Max(0, Damage));
		return InOutHealth == 0;
	}

	bool InitializeArmor(APharaonEnemyShip* InOwner);
	int32 GetAttachedPanelCount() const;
	int32 GetDetachedPanelCount() const;
	UStaticMeshComponent* GetAttachedVisual(int32 Index) const;

	UPROPERTY(EditAnywhere, Category = "Pharaon|Armor")
	TSoftObjectPtr<UStaticMesh> PanelMesh;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> AttachedVisuals;

	TArray<FPharaonArmorPanelDefinition> Panels;
	TArray<int32> PanelHealth;
	TArray<bool> Detached;
};
