// Copyright 2026 kerinzeebart. All Rights Reserved.

// Editor-viewport mouse interactions for Box3D simulate/PIE sessions.
//
// Interaction contract (parity with the Box3D samples host MouseDown/MouseUp/
// MouseMove handlers):
//   Shift + LeftClick  -> shoot a projectile into the Box3D simulation along
//                         the cursor ray (samples: right-click "shoot").
//   Ctrl  + LeftDrag   -> grab the Box3D body under the cursor with a mouse
//                         joint and drag it; release on mouse-up
//                         (samples: left-click drag).
//
// Registered as a Slate input pre-processor only while a PIE/simulate session
// is running (see FBox3DEditorModule). The processor is deliberately
// conservative: it only consumes an event when the modifier/button combo
// matches, GEditor->PlayWorld is valid, the play world has a
// UBox3DWorldSubsystem, and the cursor ray can be derived from the active
// level editor viewport. Everything else falls through to normal editor
// handling.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Application/IInputProcessor.h"

class FSlateApplication;
class UBox3DWorldSubsystem;
struct FPointerEvent;

class FBox3DSimInputProcessor : public IInputProcessor
{
public:
	// ~IInputProcessor interface
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}
	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual const TCHAR* GetDebugName() const override { return TEXT("Box3DSimInput"); }

private:
	/** Box3D subsystem of the running PIE/simulate world, or null if none. */
	static UBox3DWorldSubsystem* GetPlayWorldSubsystem();

	/**
	 * World-space ray under the mouse cursor in the active level editor
	 * viewport. When bRequireCursorInsideViewport is set, fails unless the
	 * cursor is actually over that viewport (used for clicks; drags keep
	 * tracking even if the cursor slips off the viewport edge).
	 */
	static bool GetCursorRay(FVector& OutOrigin, FVector& OutDirection, bool bRequireCursorInsideViewport);
};
