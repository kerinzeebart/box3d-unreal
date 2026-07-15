// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
#include "box3d/types.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DShapeComponent.generated.h"

class UBox3DBodyComponent;

/**
 * Base class for collision shapes attached (directly or indirectly) under a
 * UBox3DBodyComponent. On registration the shape adds itself to the owning
 * body; the shape's transform relative to the body becomes the shape's local
 * offset in Box3D.
 */
UCLASS(Abstract, ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DShapeComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	/** Mass density in kg/m^3 (water = 1000). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0"))
	float Density = 1000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0"))
	float Friction = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0", ClampMax = "1"))
	float Restitution = 0.0f;

	/** Generate begin/end contact events for this shape. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bContactEvents = false;

	/** Generate a b3ContactHitEvent when this shape collides above the
	 *  world's box3d.HitEventThreshold speed. Only applies to kinematic and
	 *  dynamic bodies; ignored for sensors. Dispatch of the resulting events
	 *  to Blueprint is not implemented yet (a later task). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Physics")
	bool bEnableHitEvents = false;

	/** The body this shape was added to, if any. */
	UBox3DBodyComponent* GetOwningBody() const { return OwningBody; }

	/** The native shape created by this component. Shape components currently
	 *  create exactly one native shape; returns b3_nullShapeId before creation
	 *  and after teardown. */
	b3ShapeId GetBox3DShapeId() const;

	// Called by UBox3DBodyComponent (or on registration if the body already
	// exists). Implementations create one or more b3 shapes on BodyId using
	// GetShapeLocalTransform() as the local offset.
	virtual void CreateBox3DShapes(UBox3DBodyComponent* Body, b3BodyId BodyId)
		PURE_VIRTUAL(UBox3DShapeComponent::CreateBox3DShapes, );

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

	/** Shape def prefilled from the properties above. */
	b3ShapeDef MakeShapeDef() const;

	/** This shape's transform relative to the owning body component (UE units). */
	FTransform GetShapeLocalTransform() const;

	/** Record a shape created by a derived component. */
	void TrackBox3DShape(b3ShapeId ShapeId);

	UPROPERTY(Transient)
	TObjectPtr<UBox3DBodyComponent> OwningBody;

private:
	friend class UBox3DBodyComponent;

	void SetOwningBody(UBox3DBodyComponent* InOwningBody);
	void DestroyBox3DShapes();
	void ForgetBox3DShapes();

	TArray<b3ShapeId> ShapeIds;
};
