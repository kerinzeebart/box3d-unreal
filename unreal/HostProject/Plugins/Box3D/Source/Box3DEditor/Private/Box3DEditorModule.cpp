// Copyright 2026 kerinzeebart. All Rights Reserved.

// Phase 3 tier 1: automatic Take Recorder capture of demo scenes.
//
// When a PIE/simulate session starts and the world contains an
// ABox3DSampleActor with bAutoRecordTake set, every ABox3DBodyActor the demo
// spawned is added as a Take Recorder actor source and recording starts;
// recording stops when PIE ends. This is deliberately zero custom Take code
// (PLAN.md tier 1): instanced-body demos cannot be recorded this way -- the
// demo must have bUseActorBodies set.
//
// The module also registers FBox3DSimInputProcessor for the lifetime of each
// PIE/simulate session: Shift+LMB shoots a projectile into the Box3D world,
// Ctrl+LMB grabs and drags a Box3D body (Box3D samples parity).

#include "Box3DBodyActor.h"
#include "Box3DFloodingComponent.h"
#include "Box3DFloodingVisualizer.h"
#include "Box3DRuntimeLog.h"
#include "Box3DSampleActor.h"
#include "Box3DSimInputProcessor.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Editor/UnrealEdEngine.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/FrameRate.h"
#include "Modules/ModuleManager.h"
#include "Recorder/TakeRecorderSubsystem.h"
#include "UnrealEdGlobals.h"

class FBox3DEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		PostPIEHandle = FEditorDelegates::PostPIEStarted.AddRaw(this, &FBox3DEditorModule::OnPostPIEStarted);
		EndPIEHandle = FEditorDelegates::EndPIE.AddRaw(this, &FBox3DEditorModule::OnEndPIE);
		RegisterComponentVisualizers();
	}

	virtual void ShutdownModule() override
	{
		FEditorDelegates::PostPIEStarted.Remove(PostPIEHandle);
		FEditorDelegates::EndPIE.Remove(EndPIEHandle);
		UnregisterSimInputProcessor();
		UnregisterComponentVisualizers();
	}

private:
	void RegisterComponentVisualizers()
	{
		if (!GUnrealEd)
		{
			return; // -game / commandlet: no editor engine, nothing to visualize.
		}
		const FName FloodingName = UBox3DFloodingComponent::StaticClass()->GetFName();
		TSharedPtr<FComponentVisualizer> FloodingVis = MakeShareable(new FBox3DFloodingVisualizer);
		GUnrealEd->RegisterComponentVisualizer(FloodingName, FloodingVis);
		FloodingVis->OnRegister();
		RegisteredVisualizerClassNames.Add(FloodingName);
	}

	void UnregisterComponentVisualizers()
	{
		if (GUnrealEd)
		{
			for (const FName& ClassName : RegisteredVisualizerClassNames)
			{
				GUnrealEd->UnregisterComponentVisualizer(ClassName);
			}
		}
		RegisteredVisualizerClassNames.Reset();
	}

	void RegisterSimInputProcessor()
	{
		if (!SimInputProcessor.IsValid() && FSlateApplication::IsInitialized())
		{
			SimInputProcessor = MakeShared<FBox3DSimInputProcessor>();
			FSlateApplication::Get().RegisterInputPreProcessor(SimInputProcessor);
		}
	}

	void UnregisterSimInputProcessor()
	{
		if (SimInputProcessor.IsValid())
		{
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().UnregisterInputPreProcessor(SimInputProcessor);
			}
			SimInputProcessor.Reset();
		}
	}

	void OnPostPIEStarted(bool /*bSimulating*/)
	{
		// Viewport interactions (Shift+LMB shoot, Ctrl+LMB grab) are available
		// for every session, independent of the take-recorder early-outs below.
		RegisterSimInputProcessor();

		const FWorldContext* PIEContext = GEditor ? GEditor->GetPIEWorldContext() : nullptr;
		UWorld* World = PIEContext ? PIEContext->World() : nullptr;
		if (!World)
		{
			return;
		}

		ABox3DSampleActor* Demo = nullptr;
		for (TActorIterator<ABox3DSampleActor> It(World); It; ++It)
		{
			if (It->bAutoRecordTake)
			{
				Demo = *It;
				break;
			}
		}
		if (!Demo)
		{
			return;
		}

		if (!Demo->bUseActorBodies || Demo->GetBodyActors().Num() == 0)
		{
			UE_LOG(LogBox3D, Warning,
				TEXT("%s requests take recording but has no body actors; set bUseActorBodies (instances are invisible to actor sources)"),
				*Demo->GetName());
			return;
		}

		UTakeRecorderSubsystem* TakeRecorder = GEngine->GetEngineSubsystem<UTakeRecorderSubsystem>();
		TakeRecorder->SetTargetSequence();

		// Sim runs at a fixed 60 Hz (PLAN.md recording-quality rule); the
		// default take frame rate is 24, which would let keys drift off the
		// sim frames. UTakeRecorderSubsystem::SetFrameRate writes through to
		// UTakeMetaData::SetFrameRate and UMovieScene::SetDisplayRate
		// (TakeRecorderSubsystemImplementation.cpp), and TakeRecorder.cpp's
		// asset-init path copies AssetMetaData->GetFrameRate() onto the
		// finalized take's MovieScene, so setting it here (after
		// SetTargetSequence has populated TakeMetaData/level sequence, before
		// StartRecording) lands on the finalized take.
		TakeRecorder->SetFrameRate(FFrameRate(60, 1));

		TakeRecorder->ClearSources();
		for (ABox3DBodyActor* BodyActor : Demo->GetBodyActors())
		{
			TakeRecorder->AddSourceForActor(BodyActor, /*bReduceKeys*/ true, /*bShowProgress*/ false);
		}

		bStartedRecording = TakeRecorder->StartRecording(/*bOpenSequencer*/ false, /*bShowErrorMessage*/ false);
		UE_LOG(LogBox3D, Log, TEXT("Take recording %s for %s (%d body actor sources)"),
			bStartedRecording ? TEXT("STARTED") : TEXT("FAILED TO START"), *Demo->GetName(), Demo->GetBodyActors().Num());
	}

	void OnEndPIE(bool /*bSimulating*/)
	{
		UnregisterSimInputProcessor();

		if (bStartedRecording)
		{
			GEngine->GetEngineSubsystem<UTakeRecorderSubsystem>()->StopRecording();
			bStartedRecording = false;
			UE_LOG(LogBox3D, Log, TEXT("Take recording stopped"));
		}
	}

	FDelegateHandle PostPIEHandle;
	FDelegateHandle EndPIEHandle;
	TSharedPtr<FBox3DSimInputProcessor> SimInputProcessor;
	TArray<FName> RegisteredVisualizerClassNames;
	bool bStartedRecording = false;
};

IMPLEMENT_MODULE(FBox3DEditorModule, Box3DEditor);
