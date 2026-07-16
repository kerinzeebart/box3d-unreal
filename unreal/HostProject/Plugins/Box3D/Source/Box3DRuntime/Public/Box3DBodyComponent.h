// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Box3DBodyTypes.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DBodyComponent.generated.h"

class UBox3DShapeComponent;
class UBox3DWorldSubsystem;

/**
 * Fired when a shape on this body begins / ends touching another body's shape.
 * BOTH shapes must have bContactEvents enabled. OtherActor / OtherComponent are
 * null when the other body was created via the C API (e.g. a demo ground slab)
 * or belongs to an instanced-bodies component.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FBox3DContactSignature, AActor*, OtherActor, USceneComponent*, OtherComponent);

/**
 * Fired when a shape on this body collides with another shape faster than
 * box3d.HitEventThreshold (m/s). Requires bEnableHitEvents on at least one of
 * the two colliding shapes (this body's own opt-in is not required to RECEIVE
 * the event, only for one side of the pair to have generated it).
 *
 * ImpactPoint is world space (cm). ImpactNormal is a unit direction, oriented
 * per-listener so it always points away from the OTHER body and into THIS
 * body — a falling sphere's own hit normal points up, away from the ground —
 * matching UE FHitResult::ImpactNormal intuition. ApproachSpeedCmS is
 * always positive (closing speed, cm/s).
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FBox3DHitSignature, AActor*, OtherActor, FVector, ImpactPoint, FVector, ImpactNormal, float, ApproachSpeedCmS);

/**
 * Owns one Box3D rigid body. The driven component's world transform seeds the
 * body; after every fixed step the body's new pose is received via move events
 * and the driven component's transform is interpolated toward it on render
 * frames.
 *
 * Driven component: when this component IS the owner's root it drives itself;
 * otherwise it drives the OWNER'S ROOT (see GetDrivenComponent) so that adding
 * a body component to an existing mesh actor moves the whole actor —
 * UE-physics-like authoring.
 *
 * External moves (editor gizmo during Simulate, SetActorLocation from script)
 * of the driven component are written back to Box3D: the body is teleported to
 * the new pose, its velocities are zeroed, and it is woken.
 *
 * Attach UBox3DShapeComponent children to define collision. If there are no
 * shape children and the driven primitive has physics-enabled UBodySetup simple
 * collision, ordered sphere/box/capsule/convex shapes are auto-derived from it.
 * Tapered capsules, level sets, and skinned geometry are deliberately not
 * auto-cooked. A UStaticMeshComponent with no simple collision falls back to a
 * box from its local bounds. Otherwise dynamic bodies with no shapes get unit
 * mass and no collision (Box3D default) — a warning is logged.
 *
 * v1 limitation: explicit shape children compute their local offset relative
 * to THIS component (UBox3DShapeComponent::GetShapeLocalTransform), not the
 * driven component. When root-driving, keep this component at the root's
 * origin (identity relative transform) or shape offsets will be biased; the
 * auto-shape path uses the driven component and is unaffected.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DBodyComponent : public USceneComponent, public IBox3DBodyEventSink
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	EBox3DBodyType BodyType = EBox3DBodyType::Dynamic;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0"))
	float LinearDamping = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0"))
	float AngularDamping = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	float GravityScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bEnableSleep = true;

	/** Continuous collision (fast-moving projectiles). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bIsBullet = false;

	/** Initial linear velocity in UE units (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	FVector InitialLinearVelocity = FVector::ZeroVector;

	/** Initial angular velocity in rad/s (UE axes, left-handed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	FVector InitialAngularVelocity = FVector::ZeroVector;

	/** Generate b3ContactHitEvents for this body's auto-derived shape (the
	 *  no-shape-children path; see class comment). Explicit
	 *  UBox3DShapeComponent children have their own bEnableHitEvents instead.
	 *  Only applies to kinematic and dynamic bodies. Dispatch of the
	 *  resulting events to Blueprint is not implemented yet (a later task). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Physics")
	bool bEnableHitEvents = false;

	b3BodyId GetBodyId() const { return BodyId; }
	bool HasValidBody() const;

	// --- Runtime physics control (Blueprint) ---
	// All values are UE units (cm, cm/s, kg). Safe to call from game code and
	// Blueprint; must not be called during a simulation step (asserted). No-ops
	// on an invalid body. All conversion goes through Box3DMath.h.

	/** Apply an impulse (kg*cm/s) at the center of mass. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void AddImpulse(FVector Impulse, bool bWake = true);

	/** Apply an impulse (kg*cm/s) at a world-space point; off-center imparts spin. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void AddImpulseAtLocation(FVector Impulse, FVector Location, bool bWake = true);

	/** Apply a force (kg*cm/s^2) at the center of mass; acts over the next step. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void AddForce(FVector Force, bool bWake = true);

	/** Apply a force (kg*cm/s^2) at a world-space point; off-center imparts a
	 *  torque. Acts over the next step (steady forces integrate better than
	 *  impulses under the sub-stepping solver). */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void AddForceAtLocation(FVector Force, FVector Location, bool bWake = true);

	/** Apply a torque (kg*cm^2/s^2, UE axes) about the center; acts over the next step. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void AddTorque(FVector Torque, bool bWake = true);

	/** Apply an angular impulse (kg*cm^2/s, UE axes) about the center. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void AddAngularImpulse(FVector AngularImpulse, bool bWake = true);

	/** Set linear velocity (cm/s). */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void SetLinearVelocity(FVector Velocity);

	/** Current linear velocity (cm/s); zero on an invalid body. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	FVector GetLinearVelocity() const;

	/** Set angular velocity (rad/s, UE axes). */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void SetAngularVelocity(FVector AngularVelocity);

	/** Current angular velocity (rad/s, UE axes); zero on an invalid body. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	FVector GetAngularVelocity() const;

	/** Wake the body. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void WakeBody();

	/** Put the body to sleep. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void PutBodyToSleep();

	/** Whether the body is currently awake; false on an invalid body. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	bool IsBodyAwake() const;

	/** Body mass in kg; 0 for static or invalid bodies. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	float GetBodyMass() const;

	/** Enable/disable hit events live on every shape currently on this body
	 *  (auto-derived and explicit children alike) and mirror the new value
	 *  onto bEnableHitEvents. No-op on an invalid body. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	void SetHitEventsEnabled(bool bEnabled);

	/** A shape on this body started touching another body's shape (both shapes
	 *  need bContactEvents). */
	UPROPERTY(BlueprintAssignable, Category = "Box3D|Physics")
	FBox3DContactSignature OnBox3DContactBegin;

	/** A shape on this body stopped touching another body's shape. */
	UPROPERTY(BlueprintAssignable, Category = "Box3D|Physics")
	FBox3DContactSignature OnBox3DContactEnd;

	/** A shape on this body collided with another shape above the hit speed
	 *  threshold. See FBox3DHitSignature for the normal-direction contract. */
	UPROPERTY(BlueprintAssignable, Category = "Box3D|Physics")
	FBox3DHitSignature OnBox3DHit;

	/** Fire the contact delegates. Called by the subsystem after a step (never
	 *  mid-step); not for game code. */
	void NotifyBox3DContact(bool bBegin, AActor* OtherActor, USceneComponent* OtherComponent);

	/** Fire the hit delegate. Called by the subsystem after a step (never
	 *  mid-step); not for game code. */
	void NotifyBox3DHit(AActor* OtherActor, const FVector& ImpactPoint, const FVector& ImpactNormal, float ApproachSpeedCmS);

	/** Registered by child shape components (or discovered at body creation). */
	void AddShape(UBox3DShapeComponent* Shape);
	void RemoveShape(UBox3DShapeComponent* Shape);

	// IBox3DBodyEventSink
	virtual void OnBox3DBodyMoved(int32 InstanceIndex, const b3WorldTransform& NewTransform, bool bFellAsleep) override;
	virtual UObject* GetBox3DSinkObject() override { return this; }

	/**
	 * The scene component this body reads its pose from and writes simulation
	 * results to: this component when it is the owner's root (or has no
	 * owner), otherwise the owner's root component. Never returns null.
	 */
	USceneComponent* GetDrivenComponent() const;

	/** World transform of the driven component — the frame the b3 body lives in. */
	FTransform GetBodyFrameTransform() const;

	/** Exact transform cached from the latest fixed-step move event. Unlike the
	 *  driven component's interpolated render transform, this is safe to consume
	 *  from post-step gameplay. Falls back to the driven transform until a valid
	 *  body has established its initial fixed-step pose. */
	FTransform GetCurrentFixedStepTransform() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void CreateBody();
	void DestroyBody();
	void HandleSyncRender(float Alpha);
	void ApplySimTransform(const FTransform& NewTransform);
	void HandleDrivenTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport);
	bool TryCreateAutoShape(USceneComponent* Driven);
	bool DeriveAutoShapesFromComponent(USceneComponent* Source);

	b3BodyId BodyId = b3_nullBodyId;
	FBox3DBodyUserData UserData;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBox3DShapeComponent>> Shapes;

	FDelegateHandle SyncRenderHandle;

	// Fixed-step poses for render interpolation.
	FTransform PrevStepTransform;
	FTransform CurrStepTransform;
	bool bHasPendingMotion = false;
	bool bHasEverMoved = false;

	// Component whose TransformUpdated we subscribed to in CreateBody (the
	// driven component at that time); the owner's root can be reassigned, so
	// unsubscribe must target the same object.
	TWeakObjectPtr<USceneComponent> ObservedComponent;
	FDelegateHandle TransformUpdatedHandle;

	// True while WE are writing the driven component's transform (sleep snap,
	// render sync) so the TransformUpdated write-back ignores our own moves.
	bool bApplyingSimTransform = false;
};
