#pragma once

#include "CoreMinimal.h"
#include "Units/DungeonUnit.h"
#include "HeroUnit.generated.h"

class UMaterialInterface;
struct FHeroRecord;

// Герой игрока
UCLASS(Blueprintable)
class DUNGEON_API AHeroUnit : public ADungeonUnit
{
	GENERATED_BODY()

public:
	AHeroUnit();
	void PlayAbilityContact(int32 Index, const FAbilityCast& Cast, class ADungeonGridActor& Grid);
	void SkipAbilityContact();
	virtual void InitializeUnit(UUnitDefinition* Def, FIntPoint Coord, int32 InUnitId) override;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hero")
	FGuid HeroId;

	// Имя героя
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hero")
	FText HeroName;

	// Whole-XP compatibility projection; use ExperienceSixths for exact values.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hero")
	int32 Experience = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hero")
	int64 ExperienceSixths = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hero")
	int32 OpenAbilitySlots = 1;

	// Projection of the persistent unspent progression points.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hero")
	int32 UnspentPoints = 0;

	// M_Unit_Inactive: полупрозрачный серый overlay героя, выполнившего оба действия.
	// Задаётся в BP_HeroUnit_*
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	TObjectPtr<UMaterialInterface> InactiveMaterial;

	// Вызывает UPreparationPhase сразу после SpawnUnit
	void SetHeroName(const FText& InName);

	// HeroName, а если оно пустое - название класса из Definition (//CURRENT-STAGE). Вызывает любой
	FText GetDisplayName() const;

	// Refreshes the actor projection; progression changes only in expedition transactions.
	void ApplyRecord(const FHeroRecord& Record, bool bRebuildAbilities = true);
	virtual void SetHealth(int32 NewHealth) override;

	// Базовые деления здоровья и обесцвечивание: герой с bHasMoved и bHasActed получает
	// overlay InactiveMaterial, иначе overlay снимается
	virtual void RefreshVisuals() override;
private:
	virtual void OnPresentationFinished() override;
	UPROPERTY() TMap<FName, TObjectPtr<UAnimSequence>> ActionClips;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Blade;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Shield;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> ContactTile;
	UPROPERTY() TObjectPtr<UStaticMesh> SwordMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> DaggerMesh;
	bool bPlayingAbility = false;
	FName EquippedClass;
	void RefreshEquipment();
	friend class UBattleSubsystem;
	bool bHasProgressionBuild = false;
};
