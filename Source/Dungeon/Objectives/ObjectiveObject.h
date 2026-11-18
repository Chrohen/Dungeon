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

// Read-only representation. The battle subsystem owns HP and occupancy.
UCLASS(Blueprintable)
class DUNGEON_API AObjectiveObject : public AActor
{
	GENERATED_BODY()
public:
	AObjectiveObject();
	void Refresh(const FObjectiveObjectState& State, const ADungeonGridActor& Grid, const UBattleSubsystem& Battle);
	int32 GetObjectId() const { return ObjectId; }
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UWidgetComponent> HealthLabel;
private:
	int32 ObjectId = INDEX_NONE;
	UPROPERTY() TMap<EObjectiveObjectType, TObjectPtr<UMaterialInterface>> Materials;
	UPROPERTY() TMap<EObjectiveObjectType, TObjectPtr<UStaticMesh>> Shapes;
};
