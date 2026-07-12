// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ComponentVisualizer.h"

/**
 * Editor component visualizer for UBox3DFloodingComponent — the "Box3D owns this
 * hull" authoring signal for combat / damage authoring.
 *
 * When the owning actor is selected (editor viewport and Simulate-In-Editor), it
 * draws, from the component's public read-only accessors:
 *   - each compartment as a wireframe box tinted by its fill fraction
 *     (blue at 0 -> red at 1),
 *   - each breach as a small sphere; plugged breaches are dimmed and X-ed out,
 *   - the current water plane where it cuts the hull footprint (sampled from the
 *     sibling buoyancy component's deterministic surface function).
 *
 * The hull bounds are only derived after the flooding component's first pre-step
 * with a valid body, so before Simulate (bounds still zero) this draws nothing.
 */
class FBox3DFloodingVisualizer : public FComponentVisualizer
{
public:
	virtual void DrawVisualization(const UActorComponent* Component, const FSceneView* View,
		FPrimitiveDrawInterface* PDI) override;
};
