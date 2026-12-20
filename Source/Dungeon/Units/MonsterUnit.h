#pragma once

#include "CoreMinimal.h"
#include "AI/MonsterAITypes.h"
#include "Units/DungeonUnit.h"
#include "MonsterUnit.generated.h"

class UMonsterDefinition;

// Монстр под управлением AI
UCLASS(Blueprintable)
class DUNGEON_API AMonsterUnit : public ADungeonUnit
{
	GENERATED_BODY()

public:
	AMonsterUnit();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Monster")
	TObjectPtr<class UStaticMeshComponent> Weapon;

	// Текущее намерение. Меняет только UBattleSubsystem
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Monster")
	FMonsterIntent Intent;

	// Cast определения, может быть nullptr. Вызывает любой
	const UMonsterDefinition* GetMonsterDefinition() const;

	// Опыт за убийство или 0. Вызывает UBattleSubsystem
	int32 GetExperienceReward() const;

	// Профиль из определения или по умолчанию. Вызывает UBattleSubsystem
	FMonsterBehaviorProfile GetBehaviorProfile() const;

	// Вызывает UBattleSubsystem
	void SetIntent(const FMonsterIntent& InIntent);

	// Вызывает UBattleSubsystem
	void ClearIntent();

	// Вызывает любой
	bool HasIntent() const;

	void PrepareStrike(const FVector& Direction);
	void PlayStrike(int32 Index, const FVector& Direction);

private:
	virtual void SetIdlePose(bool bIdle) override;
	UAnimSequence* StrikeClip(int32 Index) const;

	UPROPERTY() TMap<FName, TObjectPtr<UAnimSequence>> Strikes;
	FVector Aim = FVector::ZeroVector;
	FQuat IdleRotation = FQuat::Identity;
	FQuat WeaponRotation = FQuat::Identity;
	bool bPrepared = false;
};
