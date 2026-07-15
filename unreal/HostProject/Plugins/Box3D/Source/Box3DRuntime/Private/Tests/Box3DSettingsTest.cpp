// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DMath.h"
#include "Box3DSettings.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DSettingsTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DProjectSettingsTest, "Box3D.Settings.ProjectSettings", Box3DSettingsTestFlags)
bool FBox3DProjectSettingsTest::RunTest(const FString& Parameters)
{
	const UBox3DSettings* Settings = GetDefault<UBox3DSettings>();
	bool bOk = TestNotNull(TEXT("Box3D-UMCP project settings are registered"), Settings);
	if (!Settings)
	{
		return false;
	}

	auto TestFloatCVar = [this, &bOk](const TCHAR* Name, float Value)
	{
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		bOk &= TestNotNull(FString::Printf(TEXT("%s is registered"), Name), CVar);
		if (CVar)
		{
			bOk &= TestEqual(FString::Printf(TEXT("%s matches Project Settings"), Name), CVar->GetFloat(), Value, KINDA_SMALL_NUMBER);
		}
	};

	auto TestIntCVar = [this, &bOk](const TCHAR* Name, int32 Value)
	{
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		bOk &= TestNotNull(FString::Printf(TEXT("%s is registered"), Name), CVar);
		if (CVar)
		{
			bOk &= TestEqual(FString::Printf(TEXT("%s matches Project Settings"), Name), CVar->GetInt(), Value);
		}
	};

	TestFloatCVar(TEXT("box3d.Hz"), Settings->SimulationHz);
	TestIntCVar(TEXT("box3d.SubSteps"), Settings->SubStepCount);
	TestIntCVar(TEXT("box3d.Workers"), Settings->WorkerCount);
	TestFloatCVar(TEXT("box3d.HitEventThreshold"), Settings->HitEventThresholdMetersPerSecond);
	TestIntCVar(TEXT("box3d.DebugDraw"), Settings->bEnableDebugDraw ? 1 : 0);
	TestIntCVar(TEXT("box3d.SmokeTest"), Settings->bCreateSmokeTestScene ? 1 : 0);
	const FVector& CustomGravity = Settings->GravityCmPerSecondSquared;
	bOk &= TestTrue(TEXT("Custom gravity is finite"),
		FMath::IsFinite(CustomGravity.X) && FMath::IsFinite(CustomGravity.Y) && FMath::IsFinite(CustomGravity.Z));
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCustomGravitySettingsTest, "Box3D.Settings.CustomGravityAtWorldCreation", Box3DSettingsTestFlags)
bool FBox3DCustomGravitySettingsTest::RunTest(const FString& Parameters)
{
	UBox3DSettings* Settings = GetMutableDefault<UBox3DSettings>();
	if (!TestNotNull(TEXT("Box3D-UMCP project settings are mutable"), Settings))
	{
		return false;
	}

	const bool bOriginalUseWorldGravity = Settings->bUseWorldGravity;
	const FVector OriginalGravity = Settings->GravityCmPerSecondSquared;
	const FVector ExpectedGravityCmPerSecondSquared(125.0, -250.0, -750.0);
	Settings->bUseWorldGravity = false;
	Settings->GravityCmPerSecondSquared = ExpectedGravityCmPerSecondSquared;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DCustomGravitySettings"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	if (UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>())
	{
		const b3Vec3 ActualGravity = b3World_GetGravity(Subsystem->GetBox3DWorldId());
		const b3Vec3 ExpectedGravity = Box3DMath::ToB3Vector(ExpectedGravityCmPerSecondSquared);
		bOk &= TestEqual(TEXT("Custom gravity X reaches Box3D"), ActualGravity.x, ExpectedGravity.x, KINDA_SMALL_NUMBER);
		bOk &= TestEqual(TEXT("Custom gravity Y reaches Box3D"), ActualGravity.y, ExpectedGravity.y, KINDA_SMALL_NUMBER);
		bOk &= TestEqual(TEXT("Custom gravity Z reaches Box3D"), ActualGravity.z, ExpectedGravity.z, KINDA_SMALL_NUMBER);
	}
	else
	{
		bOk &= TestTrue(TEXT("Box3D world subsystem exists"), false);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Settings->bUseWorldGravity = bOriginalUseWorldGravity;
	Settings->GravityCmPerSecondSquared = OriginalGravity;
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
