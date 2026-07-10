// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
THIRD_PARTY_INCLUDES_END

class UWorld;

namespace Box3DDebugDraw
{
	/**
	 * Draws the Box3D world's debug data into World via DrawDebug* helpers
	 * (one-frame lines through the world's line batcher). Must not be called
	 * while the world is stepping. Toggled by the box3d.DebugDraw CVar.
	 */
	void Draw(const UWorld* World, b3WorldId WorldId);
}
