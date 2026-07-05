// Phase 3 tier 1: automatic Take Recorder capture of demo scenes.
//
// When a PIE/simulate session starts and the world contains an
// ABox3DSampleActor with bAutoRecordTake set, every ABox3DBodyActor the demo
// spawned is added as a Take Recorder actor source and recording starts;
// recording stops when PIE ends. This is deliberately zero custom Take code
// (PLAN.md tier 1): instanced-body demos cannot be recorded this way -- the
// demo must have bUseActorBodies set.

#include "Box3DBodyActor.h"
#include "Box3DRuntimeLog.h"
#include "Box3DSampleActor.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Modules/ModuleManager.h"
#include "Recorder/TakeRecorderSubsystem.h"

class FBox3DEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		PostPIEHandle = FEditorDelegates::PostPIEStarted.AddRaw(this, &FBox3DEditorModule::OnPostPIEStarted);
		EndPIEHandle = FEditorDelegates::EndPIE.AddRaw(this, &FBox3DEditorModule::OnEndPIE);
	}

	virtual void ShutdownModule() override
	{
		FEditorDelegates::PostPIEStarted.Remove(PostPIEHandle);
		FEditorDelegates::EndPIE.Remove(EndPIEHandle);
	}

private:
	void OnPostPIEStarted(bool /*bSimulating*/)
	{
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
		if (bStartedRecording)
		{
			GEngine->GetEngineSubsystem<UTakeRecorderSubsystem>()->StopRecording();
			bStartedRecording = false;
			UE_LOG(LogBox3D, Log, TEXT("Take recording stopped"));
		}
	}

	FDelegateHandle PostPIEHandle;
	FDelegateHandle EndPIEHandle;
	bool bStartedRecording = false;
};

IMPLEMENT_MODULE(FBox3DEditorModule, Box3DEditor);
