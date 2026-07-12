// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DCombatSettings.h"
#include "HAL/IConsoleManager.h"

// The four live-tunable combat CVars. Registered here at module static-init so
// they exist before any use site's FindConsoleVariable (and before the settings
// object's ImportConsoleVariableValues binds the Project Settings values). The
// ConsoleVariable="..." meta on each UPROPERTY links the settings panel to these.
// Box3DWater depends on Box3DRuntime, so these statics are constructed before the
// flooding component ever reads box3d.combat.FloodRateScale.
static TAutoConsoleVariable<float> CVarCombatImpulseScale(
	TEXT("box3d.combat.ImpulseScale"),
	2.0f,
	TEXT("Global multiplier on the extra combat 'juice' impulse dumped on a hull hit.\n")
	TEXT("Read per hit at APharaonShipPawn::HandleHullHit. 1 = no change, 0 = juice off."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarCombatDebrisMaxActive(
	TEXT("box3d.combat.DebrisMaxActive"),
	150,
	TEXT("Cap on concurrently active debris chunks. Read per burst at\n")
	TEXT("UBox3DDebrisPoolComponent::SpawnBurst (also bounded by the pool size)."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarCombatFloodRateScale(
	TEXT("box3d.combat.FloodRateScale"),
	1.0f,
	TEXT("Per-step multiplier on every breach's Torricelli inflow. Read each step at\n")
	TEXT("UBox3DFloodingComponent. 1 = shipped, 0 = fill frozen, >1 = faster flooding."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarCombatDebrisBurstScale(
	TEXT("box3d.combat.DebrisBurstScale"),
	1.0f,
	TEXT("Multiplier on the requested chunk count of each debris burst. Read per burst\n")
	TEXT("at UBox3DDebrisPoolComponent::SpawnBurst."),
	ECVF_Default);

UBox3DCombatSettings::UBox3DCombatSettings()
{
	// Surface the section under Project Settings -> Plugins (the default category
	// for an Engine-config DeveloperSettings would otherwise be "Engine").
	CategoryName = FName(TEXT("Plugins"));
}
