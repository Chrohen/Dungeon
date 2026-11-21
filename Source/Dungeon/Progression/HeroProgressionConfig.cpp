#include "Progression/HeroProgressionConfig.h"
#include "Data/AbilityDefinition.h"
#include "Abilities/AbilityParams.h"
#include "Misc/DataValidation.h"

const FHeroAbilityCatalogEntry* UHeroProgressionConfig::FindAbility(FName Id) const
{ return Abilities.FindByPredicate([Id](const FHeroAbilityCatalogEntry& A) { return A.AbilityId == Id; }); }
const FHeroAcquisition* UHeroProgressionConfig::FindAcquisition(FName Id) const
{ return Acquisitions.FindByPredicate([Id](const FHeroAcquisition& A) { return A.AcquisitionId == Id; }); }
const FHeroAcquisition* UHeroProgressionConfig::FindStep(FName Direction, int32 Step) const
{ return Acquisitions.FindByPredicate([=](const FHeroAcquisition& A) { return A.DirectionId == Direction && A.Step == Step; }); }

bool UHeroProgressionConfig::ValidateConfiguration(TArray<FString>& Errors) const
{
	const int32 Before = Errors.Num();
	if (ClassId.IsNone() || StartingAbilityId.IsNone() || !FindAbility(StartingAbilityId))
	{ Errors.Add(TEXT("A progression catalog requires a class and a starting ability.")); }
	TSet<FName> Ids;
	TSet<const UAbilityDefinition*> Definitions;
	for (const FHeroAbilityCatalogEntry& A : Abilities)
	{
		if (A.AbilityId.IsNone() || Ids.Contains(A.AbilityId) || !IsValid(A.Ability.Ability)
			|| Definitions.Contains(A.Ability.Ability) || A.Ability.Level < 1
			|| (A.Ability.Ability && A.Ability.Level > A.Ability.Ability->GetMaxLevel()))
		{ Errors.Add(TEXT("Ability IDs and definitions must be valid and unique within the class.")); }
		Ids.Add(A.AbilityId); Definitions.Add(A.Ability.Ability);
		if (A.Ability.Ability)
		{
			A.Ability.Ability->ValidateConfiguration(Errors);
			for (const FAbilityParamValue& Override : A.Ability.Overrides)
			{ if (!A.Ability.Ability->HasParam(Override.Key)) { Errors.Add(TEXT("A catalog override addresses an absent parameter.")); } }
		}
	}
	Ids.Reset();
	TSet<FName> Directions, Learned;
	for (const FHeroAcquisition& A : Acquisitions)
	{
		if (A.AcquisitionId.IsNone() || Ids.Contains(A.AcquisitionId)
			|| !StaticEnum<EHeroAcquisitionKind>()->IsValidEnumValue(int64(A.Kind)))
		{ Errors.Add(TEXT("Acquisition IDs must be valid and unique.")); }
		Ids.Add(A.AcquisitionId);
		if (A.Upgrade.Traits.WoundedDamageBonus < 0 || A.Upgrade.Traits.CollisionDamageBonus < 0)
		{ Errors.Add(TEXT("Conditional and collision damage bonuses cannot be negative.")); }
		const bool bStat = A.Kind == EHeroAcquisitionKind::Health || A.Kind == EHeroAcquisitionKind::Movement;
		if (bStat)
		{
			if (!A.DirectionId.IsNone() || A.Step != 0 || !A.AbilityId.IsNone() || !A.Upgrade.Changes.IsEmpty())
			{ Errors.Add(TEXT("Stat purchases cannot belong to a direction or modify abilities.")); }
			continue;
		}
		const FHeroAbilityCatalogEntry* Ability = FindAbility(A.AbilityId);
		if (A.DirectionId.IsNone() || A.Step < 1 || A.Step > 4 || !Ability || FindStep(A.DirectionId, A.Step) != &A
			|| (A.Step == 1) != (A.Kind == EHeroAcquisitionKind::LearnAbility)
			|| (A.Step == 4) != (A.Kind == EHeroAcquisitionKind::Specialization))
		{ Errors.Add(TEXT("A direction requires unique steps: learn, upgrade, upgrade, specialization.")); }
		Directions.Add(A.DirectionId);
		if (A.Kind == EHeroAcquisitionKind::LearnAbility)
		{
			if (A.AbilityId == StartingAbilityId || Learned.Contains(A.AbilityId) || !A.Upgrade.Changes.IsEmpty())
			{ Errors.Add(TEXT("Each new ability must be learned exactly once.")); }
			Learned.Add(A.AbilityId);
		}
		else if (Ability)
		{
			FString UpgradeError;
			if (!FAbilityParams::ValidateUpgrade(Ability->Ability.Ability, A.Upgrade, UpgradeError)) { Errors.Add(UpgradeError); }
			const FHeroAcquisition* First = FindStep(A.DirectionId, 1);
			if (A.AbilityId != StartingAbilityId && (!First || A.AbilityId != First->AbilityId))
			{ Errors.Add(TEXT("Upgrades must affect the starter or the direction's learned ability.")); }
			for (const FAbilityParamValue& Change : A.Upgrade.Changes)
			{
				if (!Ability->Ability.Ability || !Ability->Ability.Ability->HasParam(Change.Key))
				{ Errors.Add(TEXT("An upgrade addresses an absent ability parameter.")); }
			}
		}
	}
	for (FName Direction : Directions)
	{
		for (int32 Step = 1; Step <= 4; ++Step)
		{ if (!FindStep(Direction, Step)) { Errors.Add(TEXT("Directions must contain all four steps.")); } }
	}
	for (const FHeroAbilityCatalogEntry& A : Abilities)
	{ if (A.AbilityId != StartingAbilityId && !Learned.Contains(A.AbilityId)) { Errors.Add(TEXT("An ability has no learning acquisition.")); } }
	return Errors.Num() == Before;
}

#if WITH_EDITOR
EDataValidationResult UHeroProgressionConfig::IsDataValid(FDataValidationContext& Context) const
{
	TArray<FString> Errors;
	const bool bValid = ValidateConfiguration(Errors);
	for (const FString& Error : Errors) { Context.AddError(FText::FromString(Error)); }
	return bValid ? EDataValidationResult::Valid : EDataValidationResult::Invalid;
}
#endif
