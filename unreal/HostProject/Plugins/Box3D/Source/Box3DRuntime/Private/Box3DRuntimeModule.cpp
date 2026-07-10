// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DRuntimeLog.h"
#include "Modules/ModuleManager.h"

#if PLATFORM_WINDOWS
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "HAL/PlatformProcess.h"
#endif

DEFINE_LOG_CATEGORY(LogBox3D);

// On Mac/Linux this is a no-op module (box3d is a static lib linked into this
// module). On Windows box3d is a DLL that is delay-loaded and staged next to
// the plugin binaries; the Windows loader searches next to the executable, not
// next to a plugin module, so we load box3d.dll explicitly here. Doing it in
// Box3DRuntime's StartupModule guarantees the DLL is resident before any
// delay-load thunk fires -- in this module or in Box3DDemos, which also imports
// b3* and binds to this same box3d.dll instance.
class FBox3DRuntimeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
#if PLATFORM_WINDOWS
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Box3D"));
		if (Plugin.IsValid())
		{
			const FString DllPath = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Binaries"), TEXT("Win64"), TEXT("box3d.dll"));
			Box3DDllHandle = FPlatformProcess::GetDllHandle(*DllPath);
			if (Box3DDllHandle == nullptr)
			{
				UE_LOG(LogBox3D, Error, TEXT("Box3D: failed to load box3d.dll from %s"), *DllPath);
			}
		}
		else
		{
			UE_LOG(LogBox3D, Error, TEXT("Box3D: could not locate the Box3D plugin to load box3d.dll"));
		}
#endif
	}

	virtual void ShutdownModule() override
	{
#if PLATFORM_WINDOWS
		if (Box3DDllHandle != nullptr)
		{
			FPlatformProcess::FreeDllHandle(Box3DDllHandle);
			Box3DDllHandle = nullptr;
		}
#endif
	}

#if PLATFORM_WINDOWS
private:
	void* Box3DDllHandle = nullptr;
#endif
};

IMPLEMENT_MODULE(FBox3DRuntimeModule, Box3DRuntime);
