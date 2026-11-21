#include "Units/HeroUnit.h"
#include "Expedition/HeroRecord.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Battle/BattleSubsystem.h"
#include "Engine/World.h"
#include "Data/UnitDefinition.h"
#include "Progression/HeroProgressionRules.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"

AHeroUnit::AHeroUnit()
{
	Team = EUnitTeam::Hero;
}

void AHeroUnit::SetHeroName(const FText& InName)
{
	HeroName = InName;
	RefreshVisuals();
}

void AHeroUnit::InitializeUnit(UUnitDefinition* Def, FIntPoint Coord, int32 InUnitId)
{
	bHasProgressionBuild = false;
	Super::InitializeUnit(Def, Coord, InUnitId);
}

FText AHeroUnit::GetDisplayName() const
{
	if (!HeroName.IsEmpty())
	{
		return HeroName;
	}
	return Definition != nullptr ? Definition->DisplayName : FText::GetEmpty();
}

void AHeroUnit::ApplyRecord(const FHeroRecord& Record, bool bRebuildAbilities)
{
	const UBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (bHasProgressionBuild && Battle && !Battle->IsBattleOver()) { return; }
	HeroId = Record.HeroId;
	HeroName = Record.Name;
	ExperienceSixths = Record.ExperienceSixths;
	Experience = int32(Record.ExperienceSixths / 6); // Legacy UI projection only.
	Level = Record.Level;
	UnspentPoints = Record.UnspentPoints;
	OpenAbilitySlots = Record.OpenAbilitySlots;
	ProgressionMaxHealth = Record.MaxHealth;
	ProgressionMovementBonus = Record.MovementBonus;
	if (bRebuildAbilities && Definition && Definition->Progression)
	{
		Abilities = FHeroProgressionRules::BuildLoadout(Record);
		bHasProgressionBuild = true;
	}
	Super::SetHealth(Record.Health);
}

void AHeroUnit::SetHealth(int32 NewHealth)
{
	UBattleSubsystem* Battle = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UBattleSubsystem>() : nullptr;
	const FHeroRecord* Record = Battle != nullptr && Battle->GetExpedition() != nullptr ? Battle->GetExpedition()->FindHero(HeroId) : nullptr;
	Super::SetHealth(Record != nullptr && Record->bPermanentlyDead ? 0 : NewHealth);
	if (Battle != nullptr && Battle->GetExpedition() != nullptr) { Battle->GetExpedition()->UpdateBattleHealth(HeroId, Health); }
}

void AHeroUnit::RefreshVisuals()
{
	Super::RefreshVisuals();

	const bool bInactive = TurnState.bHasMoved && TurnState.bHasActed;
	Mesh->SetOverlayMaterial(bInactive ? InactiveMaterial.Get() : nullptr);
}
