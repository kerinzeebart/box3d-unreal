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
 * Owns one Box3D rigid body. The component's world transform seeds the body;
 * after every fixed step the body's new pose is received via move events and
 * the component's transform is interpolated toward it on render frames.
 *
 * Attach UBox3DShapeComponent children to define collision. Dynamic bodies
 * with no shapes get unit mass and no collision (Box3D default) — a warning
 * is logged.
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

	/** Initial linear velocity in UE units (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	FVector InitialLinearVelocity = FVector::ZeroVector;

	/** Initial angular velocity in rad/s (UE axes, left-handed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	FVector InitialAngularVelocity = FVector::ZeroVector;

	b3BodyId GetBodyId() const { return BodyId; }
	bool HasValidBody() const;

	/** Registered by child shape components (or discovered at body creation). */
	void AddShape(UBox3DShapeComponent* Shape);
	void RemoveShape(UBox3DShapeComponent* Shape);

	// IBox3DBodyEventSink
	virtual void OnBox3DBodyMoved(int32 InstanceIndex, const b3WorldTransform& NewTransform, bool bFellAsleep) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void CreateBody();
	void DestroyBody();
	void HandleSyncRender(float Alpha);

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
};
