#pragma once

#include "CoreMinimal.h"
#include "Abilities/AbilityTypes.h"
#include "Battle/BattleTargetTypes.h"
#include "MonsterAITypes.generated.h"

UENUM(BlueprintType)
enum class EAIPrimaryTarget : uint8
{
	Hero,
	ProtectedObject
};

// Профиль поведения монстра: веса оценки вариантов действия
USTRUCT(BlueprintType)
struct FMonsterBehaviorProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float DamageWeight = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float KillWeight = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ObjectDamageWeight = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ObjectKillWeight = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float AdjacencyMultiplier = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EAIPrimaryTarget PrimaryTarget = EAIPrimaryTarget::Hero;

	static FMonsterBehaviorProfile Destroyer()
	{
		FMonsterBehaviorProfile Profile;
		Profile.DamageWeight = 6.f; Profile.KillWeight = 24.f;
		Profile.ObjectDamageWeight = 12.f; Profile.ObjectKillWeight = 24.f;
		Profile.PreferredDistance = 3; Profile.PrimaryTarget = EAIPrimaryTarget::ProtectedObject;
		return Profile;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 PreferredDistance = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float DistanceWeight = 1.f;
};

// Намерение монстра: способность, направление, положение выбранной клетки
// относительно монстра и номер порядка реализации
USTRUCT(BlueprintType)
struct FMonsterIntent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bActive = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 AbilityIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EGridDirection Direction = EGridDirection::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint SelectedOffset = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Order = 0;
};

// Вариант действия. AbilityIndex = INDEX_NONE - вариант без способности
// (движение к героям или ожидание)
struct FAIVariant
{
	FIntPoint MoveTile = FIntPoint::ZeroValue;
	int32 PathCost = 0;
	int32 AbilityIndex = INDEX_NONE;
	FIntPoint SelectedTile = FIntPoint::ZeroValue;
	FAbilityOutcome Outcome;
	float Score = 0.f;
	bool bAttacking = false;
	bool bSafe = false;
};

// Что выбрали предыдущие монстры в этой фазе: тайлы их областей действия
// и ожидаемое здоровье героев/объектов по типизированным ссылкам
struct FMonsterAIContext
{
	TSet<FIntPoint> DangerTiles;
	TMap<FBattleTargetRef, int32> ExpectedHealth;
};
