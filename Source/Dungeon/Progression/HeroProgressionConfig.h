#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/AbilityTypes.h"
#include "HeroProgressionConfig.generated.h"

UENUM(BlueprintType)
enum class EHeroAcquisitionKind : uint8 { LearnAbility, AbilityUpgrade, Specialization, Health, Movement };

USTRUCT(BlueprintType)
struct DUNGEON_API FHeroAbilityCatalogEntry
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName AbilityId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FUnitAbilityEntry Ability;
};

// Direction steps are ordered 1..4. Steps 2..4 require the previous step.
USTRUCT(BlueprintType)
struct DUNGEON_API FHeroAcquisition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName AcquisitionId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EHeroAcquisitionKind Kind = EHeroAcquisitionKind::AbilityUpgrade;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName DirectionId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 Step = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName AbilityId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FAbilityUpgrade Upgrade;
};

// One catalog per class; sharing ability assets never grants another class's purchases.
UCLASS(BlueprintType)
class DUNGEON_API UHeroProgressionConfig : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName ClassId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName StartingAbilityId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FHeroAbilityCatalogEntry> Abilities;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FHeroAcquisition> Acquisitions;
	// Author the TD 6.1 catalogs as editable data (Knight, Rogue or Mage).
	UFUNCTION(BlueprintCallable, Category = "Progression")
	bool ConfigureTargetCatalog(FName InClassId);
	const FHeroAbilityCatalogEntry* FindAbility(FName Id) const;
	const FHeroAcquisition* FindAcquisition(FName Id) const;
	const FHeroAcquisition* FindStep(FName Direction, int32 Step) const;
	bool ValidateConfiguration(TArray<FString>& Errors) const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
