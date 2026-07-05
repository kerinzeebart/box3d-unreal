using System.IO;
using UnrealBuildTool;

public class Box3DRuntime : ModuleRules
{
	public Box3DRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"RenderCore"
		});

		// Box3D's static lib must be linked into EXACTLY ONE module: its global
		// state (the world table) would otherwise be duplicated per dylib in
		// modular builds, and a world created via Box3DRuntime segfaults when
		// touched from another module's copy. Box3DRuntime links it privately
		// and re-exports the b3* symbols (default visibility on Mac/Linux);
		// consumer modules (Box3DDemos, Box3DEditor) must depend on Box3DRuntime
		// only and get the headers through the public include path below.
		// Windows modular builds will need the lib built as a DLL with
		// BOX3D_EXPORT dllexport instead -- see PLAN.md risk table.
		PrivateDependencyModuleNames.Add("Box3DLibrary");
		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "..", "Box3DLibrary", "include"));
		PublicDefinitions.Add("BOX3D_DOUBLE_PRECISION=1");
	}
}
