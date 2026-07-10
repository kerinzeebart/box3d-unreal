// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/math_functions.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DBodyTypes.generated.h"

/**
 * Receiver for per-body move events dispatched by UBox3DWorldSubsystem after
 * each fixed step. Implemented by UBox3DBodyComponent (InstanceIndex unused)
 * and UBox3DInstancedBodiesComponent (InstanceIndex identifies the instance).
 */
class IBox3DBodyEventSink
{
public:
	virtual ~IBox3DBodyEventSink() = default;
	virtual void OnBox3DBodyMoved(int32 InstanceIndex, const b3WorldTransform& NewTransform, bool bFellAsleep) = 0;

	/**
	 * The UObject backing this sink (the owning component). Lets a b3 body's
	 * user data be resolved to a UObject/actor without a cross-cast from this
	 * plain C++ interface — used by ray casts and contact-event routing.
	 */
	virtual UObject* GetBox3DSinkObject() = 0;
};

/**
 * Tagged user data attached to every b3Body created by this plugin via
 * b3BodyDef.userData.
 *
 * Lifetime invariant: the b3 body MUST be destroyed before the sink (bodies
 * are destroyed in EndPlay/OnUnregister), so Sink is never dangling when a
 * move event carries it. The struct itself must live at a stable address for
 * the body's lifetime (member of the component, or element of a chunked array).
 */
struct FBox3DBodyUserData
{
	IBox3DBodyEventSink* Sink = nullptr;
	int32 InstanceIndex = INDEX_NONE;
};

UENUM(BlueprintType)
enum class EBox3DBodyType : uint8
{
	Static,
	Kinematic,
	Dynamic
};
