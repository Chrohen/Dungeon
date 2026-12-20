#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Objectives/ObjectiveTypes.h"
#include "ObjectiveObject.generated.h"

class UStaticMeshComponent;
class UWidgetComponent;
class ADungeonGridActor;
class UBattleSubsystem;
class UMaterialInterface;
class UStaticMesh;
class UBoxComponent;
class UMaterialInstanceDynamic;

// Read-only representation. The battle subsystem owns HP and occupancy.
UCLASS(Blueprintable)
class DUNGEON_API AObjectiveObject : public AActor
{
	GENERATED_BODY()
public:
	AObjectiveObject();
	void Refresh(const FObjectiveObjectState& State, const ADungeonGridActor& Grid, const UBattleSubsystem& Battle);
	void RefreshLabel(const FObjectiveObjectState& State, const ADungeonGridActor& Grid, const UBattleSubsystem& Battle);
	int32 GetObjectId() const { return ObjectId; }
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UWidgetComponent> HealthLabel;
	void ResetPose();
	virtual void Tick(float DeltaSeconds) override;
	int32 GetTransitionCount() const { return TransitionCount; }
private:
	struct FMotion { FTransform From, To; };
	TArray<FMotion> Motion;
	float Elapsed = 0;
	int32 PreviousHealth = 0;
	int32 TransitionCount = 0;
	int32 ObjectId = INDEX_NONE;
	enum class EForm : uint8 { Closed, Active, Damaged, Open, Destroyed };
	void UpdateModel(EObjectiveObjectType Type, EForm Form);
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> PickBounds;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Finishes;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeShape;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderShape;
	EObjectiveObjectType ShownType = EObjectiveObjectType::Seal;
	TOptional<EForm> ShownForm;
};
