// Copyright 2026 kerinzeebart. All Rights Reserved.

using UnrealBuildTool;

public class Box3DDemos : ModuleRules
{
	public Box3DDemos(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Deliberately NOT depending on Box3DLibrary: the static lib may only
		// live in Box3DRuntime (single copy of Box3D global state; see
		// Box3DRuntime.Build.cs). Headers and b3* symbols come via Box3DRuntime.
		// Box3DWater supplies the buoyancy component the Operation Pharaon ship
		// and attack boats float on. EnhancedInput + InputCore drive the player
		// chopper/ship pawns (mapping contexts/actions are built in C++ — no
		// editor input assets), so this module carries them wherever it deploys.
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UMG",
			// SlateCore for the programmatic combat HUD's style plumbing
			// (FCoreStyle default fonts, FSlateBrush::SetResourceObject,
			// FProgressBarStyle) — added when the HUD link demanded these symbols.
			"Slate",
			"SlateCore",
			"Box3DRuntime",
			"Box3DWater",
			"EnhancedInput",
			"InputCore",
			// Cosmetic followers of Box3D cannon and hull-impact events.
			"Niagara",
			// The hostile man-o'-war's hull is a fractured Geometry Collection
			// (APharaonEnemyShip), mounted render-only on its Box3D body and
			// blown apart chunk-by-chunk. UGeometryCollectionComponent lives in
			// GeometryCollectionEngine (verified: UE 5.8 module .Build.cs); it
			// transitively brings Chaos + FieldSystemEngine. Soft + pack-gated,
			// so CI/HostProject never loads a GC.
			"GeometryCollectionEngine",
			// Direct use of GeometryCollectionAlgo::GlobalMatrix when selecting
			// renderable fracture leaves requires the owning Chaos module at link.
			"Chaos"
		});
	}
}
