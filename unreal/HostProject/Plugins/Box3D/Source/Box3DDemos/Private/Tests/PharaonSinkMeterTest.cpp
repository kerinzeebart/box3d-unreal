// Copyright 2026 kerinzeebart. All Rights Reserved.

// Sink-meter display contract: the floating flood-to-sink meter labels how close a
// ship is to foundering, driven by UPharaonCombatHUDWidget::ComputeFloodFill (fill
// vs the 0.5-hull-volume sinking threshold). Pure static helpers, no viewport
// needed. Named Box3D.Pharaon.* so the "Automation RunTests Box3D" gate picks it up.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonCombatHUDWidget.h"
#include "PharaonShipPawn.h" // complete type for UPharaonCombatHUDWidget's inline SetTrackedShip
#include "PharaonSinkMeterWidget.h"

static constexpr EAutomationTestFlags PharaonSinkMeterTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonSinkMeterLabelsFloodProgress,
	"Box3D.Pharaon.SinkMeterLabelsFloodProgress", PharaonSinkMeterTestFlags)

bool FPharaonSinkMeterLabelsFloodProgress::RunTest(const FString& /*Parameters*/)
{
	// Dry (and below the show epsilon) => no label, so a pristine hull shows nothing.
	TestEqual(TEXT("dry hull: empty label"), UPharaonSinkMeterWidget::FormatSinkLabel(0.0f), FString());
	TestEqual(TEXT("below epsilon: empty label"), UPharaonSinkMeterWidget::FormatSinkLabel(0.01f), FString());

	// Taking water but afloat => "SINKING nn%".
	TestEqual(TEXT("half-fill label"), UPharaonSinkMeterWidget::FormatSinkLabel(0.5f), FString(TEXT("SINKING 50%")));

	// At/over the sinking waterline => "FOUNDERING" (clamped).
	TestEqual(TEXT("at waterline: foundering"), UPharaonSinkMeterWidget::FormatSinkLabel(1.0f), FString(TEXT("FOUNDERING")));
	TestEqual(TEXT("over waterline clamps to foundering"), UPharaonSinkMeterWidget::FormatSinkLabel(2.0f), FString(TEXT("FOUNDERING")));

	// The fill the meter feeds the label: sinking trips at HALF the hull volume, so
	// flooding half the capacity reads full (founder) and a quarter reads half.
	const float Cap = 1000.0f; // liters
	TestTrue(TEXT("half-capacity flooded => full meter"),
		FMath::IsNearlyEqual(UPharaonCombatHUDWidget::ComputeFloodFill(0.5f * Cap, Cap), 1.0f, 1.0e-3f));
	TestTrue(TEXT("quarter-capacity flooded => half meter"),
		FMath::IsNearlyEqual(UPharaonCombatHUDWidget::ComputeFloodFill(0.25f * Cap, Cap), 0.5f, 1.0e-3f));
	TestTrue(TEXT("unknown capacity => empty meter"),
		FMath::IsNearlyEqual(UPharaonCombatHUDWidget::ComputeFloodFill(100.0f, 0.0f), 0.0f, 1.0e-3f));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
