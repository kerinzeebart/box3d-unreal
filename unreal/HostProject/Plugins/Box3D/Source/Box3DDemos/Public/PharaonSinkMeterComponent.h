// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "PharaonSinkMeterComponent.generated.h"

/**
 * Screen-space widget component that hovers a UPharaonSinkMeterWidget over the
 * owning APharaonShipPawn, showing how close she is to foundering: flooded water
 * against the sinking threshold (half the hull's interior volume). It auto-hides
 * while she is dry and reappears as soon as a breach lets water in, so in play it
 * naturally pops up over the enemy you are sinking.
 *
 * Cosmetic: every tick it reads the ship's flooding getters and pushes the fill
 * into its widget. It drives no gameplay and never touches the Box3D sim. Reuses
 * UPharaonCombatHUDWidget::ComputeFloodFill so the sink threshold has one source.
 */
UCLASS(ClassGroup = (Pharaon), meta = (BlueprintSpawnableComponent))
class BOX3DDEMOS_API UPharaonSinkMeterComponent : public UWidgetComponent
{
	GENERATED_BODY()

public:
	UPharaonSinkMeterComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/** Fill at or below which the meter hides (she is essentially dry). */
	UPROPERTY(EditAnywhere, Category = "Pharaon|SinkMeter", meta = (ClampMin = "0", ClampMax = "1"))
	float HideBelowFill = 0.02f;
};
