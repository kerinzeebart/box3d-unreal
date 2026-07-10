// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DSimInputProcessor.h"

#include "Box3DWorldSubsystem.h"
#include "Editor.h" // GEditor, GCurrentLevelEditingViewportClient
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "LevelEditorViewport.h"
#include "UnrealClient.h"

namespace
{
	// Cursor rays from FViewportCursorLocation are unit direction vectors;
	// scale them so grab raycasts cover any plausible level (1 km).
	constexpr float GBox3DGrabRayLengthCm = 100000.0f;

	// Spawn projectiles slightly ahead of the camera so they never start
	// inside the near plane / editor camera.
	constexpr float GBox3DShootSpawnAheadCm = 50.0f;
} // namespace

UBox3DWorldSubsystem* FBox3DSimInputProcessor::GetPlayWorldSubsystem()
{
	if (GEditor == nullptr || GEditor->PlayWorld == nullptr)
	{
		return nullptr;
	}
	// GetSubsystem returns null for worlds that never created one (e.g. tearing down).
	return GEditor->PlayWorld->GetSubsystem<UBox3DWorldSubsystem>();
}

bool FBox3DSimInputProcessor::GetCursorRay(FVector& OutOrigin, FVector& OutDirection, bool bRequireCursorInsideViewport)
{
	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (ViewportClient == nullptr || ViewportClient->Viewport == nullptr)
	{
		return false;
	}

	if (bRequireCursorInsideViewport)
	{
		const FIntPoint Size = ViewportClient->Viewport->GetSizeXY();
		const int32 MouseX = ViewportClient->Viewport->GetMouseX();
		const int32 MouseY = ViewportClient->Viewport->GetMouseY();
		if (MouseX < 0 || MouseY < 0 || MouseX >= Size.X || MouseY >= Size.Y)
		{
			return false;
		}
	}

	// Builds an FSceneView via CalcSceneView and deprojects the current mouse
	// position (FViewportCursorLocation); verified against UE 5.8
	// EditorViewportClient.h/.cpp.
	const FViewportCursorLocation Cursor = ViewportClient->GetCursorWorldLocationFromMousePos();
	OutOrigin = Cursor.GetOrigin();
	OutDirection = Cursor.GetDirection();
	return !OutDirection.IsNearlyZero();
}

bool FBox3DSimInputProcessor::HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return false;
	}

	// Shift+LMB = shoot, Ctrl+LMB = grab; exact single-modifier combos only so
	// editor bindings (Ctrl+Shift selection, Alt camera orbit, ...) are untouched.
	const bool bShoot = MouseEvent.IsShiftDown() && !MouseEvent.IsControlDown() && !MouseEvent.IsAltDown();
	const bool bGrab = MouseEvent.IsControlDown() && !MouseEvent.IsShiftDown() && !MouseEvent.IsAltDown();
	if (!bShoot && !bGrab)
	{
		return false;
	}

	UBox3DWorldSubsystem* Subsystem = GetPlayWorldSubsystem();
	if (Subsystem == nullptr)
	{
		return false;
	}

	FVector Origin, Direction;
	if (!GetCursorRay(Origin, Direction, /*bRequireCursorInsideViewport*/ true))
	{
		return false;
	}

	if (bShoot)
	{
		Subsystem->ShootProjectile(Origin + Direction * GBox3DShootSpawnAheadCm, Direction);
		return true;
	}

	// Grab: only consume the click when a body was actually hit; otherwise the
	// editor gets its normal Ctrl+click behavior.
	return Subsystem->TryGrabBody(Origin, Direction * GBox3DGrabRayLengthCm);
}

bool FBox3DSimInputProcessor::HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	UBox3DWorldSubsystem* Subsystem = GetPlayWorldSubsystem();
	if (Subsystem == nullptr || !Subsystem->IsGrabbing())
	{
		return false;
	}

	FVector Origin, Direction;
	if (GetCursorRay(Origin, Direction, /*bRequireCursorInsideViewport*/ false))
	{
		Subsystem->UpdateGrab(Origin, Direction * GBox3DGrabRayLengthCm);
	}
	// Swallow moves for the whole drag so the editor does not box-select underneath.
	return true;
}

bool FBox3DSimInputProcessor::HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return false;
	}

	UBox3DWorldSubsystem* Subsystem = GetPlayWorldSubsystem();
	if (Subsystem == nullptr || !Subsystem->IsGrabbing())
	{
		return false;
	}

	Subsystem->ReleaseGrab();
	return true;
}
