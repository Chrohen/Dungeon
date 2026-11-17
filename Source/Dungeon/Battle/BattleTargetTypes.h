#pragma once

#include "CoreMinimal.h"
#include "BattleTargetTypes.generated.h"

UENUM(BlueprintType)
enum class EBattleTargetKind : uint8
{
	Unit,
	Object
};

// Id is local to Kind: unit 7 and object 7 are different targets.
USTRUCT(BlueprintType)
struct DUNGEON_API FBattleTargetRef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EBattleTargetKind Kind = EBattleTargetKind::Unit;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Id = INDEX_NONE;

	static FBattleTargetRef Unit(int32 Id) { return { EBattleTargetKind::Unit, Id }; }
	static FBattleTargetRef Object(int32 Id) { return { EBattleTargetKind::Object, Id }; }
	bool IsValid() const { return Id >= 0; }
	bool operator==(const FBattleTargetRef& Other) const { return Kind == Other.Kind && Id == Other.Id; }
	bool operator!=(const FBattleTargetRef& Other) const { return !(*this == Other); }
	friend uint32 GetTypeHash(const FBattleTargetRef& Target)
	{
		return HashCombine(::GetTypeHash(static_cast<uint8>(Target.Kind)), ::GetTypeHash(Target.Id));
	}
};
