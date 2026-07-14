// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PharaonSinkMeterWidget.generated.h"

class UProgressBar;
class UTextBlock;

/**
 * Floating flood-to-sink meter shown over a ship: a small label + bar that fills
 * and reddens as she takes on water, reading "FOUNDERING" at the sinking waterline.
 * Built ENTIRELY in C++ (no UMG asset), the same programmatic-tree pattern as
 * UPharaonCombatHUDWidget. It carries NO gameplay reference — the owning
 * UPharaonSinkMeterComponent polls the ship's flooding and pushes SetFill each
 * tick. Cosmetic: it only draws; it never touches the Box3D sim.
 */
UCLASS()
class BOX3DDEMOS_API UPharaonSinkMeterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Assemble the programmatic tree before Super builds the Slate widget. */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** Drive the meter, Fill01 in [0,1] where 1 = at the sinking waterline (half the
	 *  hull volume flooded). Updates the bar percent + colour and the label. Safe with
	 *  no tree (a bare NewObject in a test) — writes only the widgets it has. */
	void SetFill(float Fill01);

	/** Label for a given fill: empty below ~2 %, "SINKING nn%" up to the waterline,
	 *  "FOUNDERING" at/over it. Pure — unit-testable without a widget tree. */
	static FString FormatSinkLabel(float Fill01);

private:
	void BuildWidgetTree();

	UPROPERTY(Transient) TObjectPtr<UProgressBar> Bar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Label;
};
