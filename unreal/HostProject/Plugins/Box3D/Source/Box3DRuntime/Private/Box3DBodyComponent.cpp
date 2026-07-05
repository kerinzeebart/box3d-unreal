#include "Box3DBodyComponent.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DShapeComponent.h"
#include "Box3DWorldSubsystem.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

namespace
{
	b3BodyType ToB3BodyType(EBox3DBodyType Type)
	{
		switch (Type)
		{
			case EBox3DBodyType::Static: return b3_staticBody;
			case EBox3DBodyType::Kinematic: return b3_kinematicBody;
			default: return b3_dynamicBody;
		}
	}
}

bool UBox3DBodyComponent::HasValidBody() const
{
	return b3Body_IsValid(BodyId);
}

void UBox3DBodyComponent::BeginPlay()
{
	Super::BeginPlay();
	CreateBody();
}

void UBox3DBodyComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyBody();
	Super::EndPlay(EndPlayReason);
}

void UBox3DBodyComponent::CreateBody()
{
	Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		UE_LOG(LogBox3D, Warning, TEXT("%s: no Box3D subsystem in world %s; body not created"),
			*GetPathName(), GetWorld() ? *GetWorld()->GetName() : TEXT("<null>"));
		return;
	}

	checkf(!Subsystem->IsStepping(), TEXT("Cannot create Box3D bodies during a simulation step"));

	UserData.Sink = this;
	UserData.InstanceIndex = INDEX_NONE;

	const FTransform WorldTransform = GetComponentTransform();

	b3BodyDef Def = b3DefaultBodyDef();
	Def.type = ToB3BodyType(BodyType);
	Def.position = Box3DMath::ToB3Pos(WorldTransform.GetLocation());
	Def.rotation = Box3DMath::ToB3Quat(WorldTransform.GetRotation());
	Def.linearDamping = LinearDamping;
	Def.angularDamping = AngularDamping;
	Def.gravityScale = GravityScale;
	Def.enableSleep = bEnableSleep;
	Def.linearVelocity = Box3DMath::ToB3Vector(InitialLinearVelocity);
	Def.angularVelocity = Box3DMath::ToB3AngularVelocity(InitialAngularVelocity);
	Def.userData = &UserData;

	BodyId = b3CreateBody(Subsystem->GetBox3DWorldId(), &Def);

	PrevStepTransform = WorldTransform;
	CurrStepTransform = WorldTransform;

	// Shapes registered before the body existed (or discovered below if the
	// body registered first and shapes attached later add themselves).
	for (UBox3DShapeComponent* Shape : Shapes)
	{
		if (Shape)
		{
			Shape->CreateBox3DShapes(this, BodyId);
		}
	}

	if (BodyType == EBox3DBodyType::Dynamic && Shapes.Num() == 0)
	{
		UE_LOG(LogBox3D, Warning, TEXT("%s: dynamic body has no shape components yet; it will not collide until shapes register"),
			*GetPathName());
	}

	if (BodyType != EBox3DBodyType::Static)
	{
		SyncRenderHandle = Subsystem->OnSyncRender.AddUObject(this, &UBox3DBodyComponent::HandleSyncRender);
	}
}

void UBox3DBodyComponent::DestroyBody()
{
	if (Subsystem && SyncRenderHandle.IsValid())
	{
		Subsystem->OnSyncRender.Remove(SyncRenderHandle);
		SyncRenderHandle.Reset();
	}
	if (b3Body_IsValid(BodyId))
	{
		checkf(!Subsystem || !Subsystem->IsStepping(), TEXT("Cannot destroy Box3D bodies during a simulation step"));
		b3DestroyBody(BodyId);
	}
	BodyId = b3_nullBodyId;
	Subsystem = nullptr;
}

void UBox3DBodyComponent::AddShape(UBox3DShapeComponent* Shape)
{
	Shapes.AddUnique(Shape);
	if (HasValidBody())
	{
		checkf(!Subsystem->IsStepping(), TEXT("Cannot add Box3D shapes during a simulation step"));
		Shape->CreateBox3DShapes(this, BodyId);
	}
}

void UBox3DBodyComponent::RemoveShape(UBox3DShapeComponent* Shape)
{
	Shapes.Remove(Shape);
	// Per-shape destruction arrives with joint/shape id bookkeeping in a later
	// phase; today shapes live as long as the body.
}

void UBox3DBodyComponent::OnBox3DBodyMoved(int32 /*InstanceIndex*/, const b3WorldTransform& NewTransform, bool bFellAsleep)
{
	PrevStepTransform = bHasEverMoved ? CurrStepTransform : Box3DMath::ToUETransform(NewTransform);
	CurrStepTransform = Box3DMath::ToUETransform(NewTransform);
	CurrStepTransform.SetScale3D(GetComponentTransform().GetScale3D());
	PrevStepTransform.SetScale3D(CurrStepTransform.GetScale3D());
	bHasEverMoved = true;
	bHasPendingMotion = true;

	if (bFellAsleep)
	{
		// Snap to the final pose; no interpolation while asleep.
		SetWorldTransform(CurrStepTransform, false, nullptr, ETeleportType::TeleportPhysics);
		bHasPendingMotion = false;
	}
}

void UBox3DBodyComponent::HandleSyncRender(float Alpha)
{
	if (!bHasPendingMotion)
	{
		return;
	}

	FTransform Blended;
	Blended.Blend(PrevStepTransform, CurrStepTransform, Alpha);
	SetWorldTransform(Blended, false, nullptr, ETeleportType::TeleportPhysics);
}
