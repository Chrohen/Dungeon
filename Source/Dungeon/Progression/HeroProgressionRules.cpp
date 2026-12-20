#include "Progression/HeroProgressionRules.h"
#include "Expedition/HeroRecord.h"
#include "Progression/HeroProgressionConfig.h"
#include "Abilities/AbilityParams.h"
#include "Data/UnitDefinition.h"

namespace { constexpr int32 Thresholds[] = {0, 4, 9, 14, 20, 30, 42, 56}; }

namespace
{
	bool RejectProgression(FString& Error, const TCHAR* Message) { Error = Message; return false; }
	const UHeroProgressionConfig* Catalog(const FHeroRecord& Hero)
	{
		const UUnitDefinition* Def = Hero.Definition.LoadSynchronous();
		return Def ? Def->Progression.Get() : nullptr;
	}
	FLearnedAbilityRecord* Learned(FHeroRecord& Hero, FName Id)
	{ return Hero.LearnedAbilities.FindByPredicate([Id](const FLearnedAbilityRecord& A) { return A.AbilityId == Id; }); }
	bool ApplyPurchase(FHeroRecord& Hero, const UHeroProgressionConfig& Config, FName Id, FString* Reason = nullptr)
	{
		auto Reject = [Reason](const TCHAR* Message) { if (Reason) *Reason = Message; return false; };
		const FHeroAcquisition* A = Config.FindAcquisition(Id);
		if (!A) return Reject(TEXT("Приобретение отсутствует в каталоге"));
		if (Hero.UnspentPoints <= 0) return Reject(TEXT("Недостаточно очков развития"));
		const bool bHealth = A->Kind == EHeroAcquisitionKind::Health;
		const bool bMovement = A->Kind == EHeroAcquisitionKind::Movement;
		if (bHealth || bMovement)
		{
			int32 Count = 0;
			for (FName Prior : Hero.AcquisitionIds)
			{ if (Config.FindAcquisition(Prior)->Kind == A->Kind) { ++Count; } }
			if (Count >= (bHealth ? 2 : 1)) return Reject(TEXT("Достигнут предел покупок"));
			if (bHealth) { ++Hero.MaxHealth; } else { ++Hero.MovementBonus; }
		}
		else
		{
			if (Hero.AcquisitionIds.Contains(Id)) return Reject(TEXT("Уже приобретено"));
			if (A->Step > 1)
			{
				const FHeroAcquisition* Previous = Config.FindStep(A->DirectionId, A->Step - 1);
				if (!Previous || !Hero.AcquisitionIds.Contains(Previous->AcquisitionId)) return Reject(TEXT("Требуется предыдущий ранг"));
			}
			if (A->Kind == EHeroAcquisitionKind::LearnAbility)
			{
				if (Learned(Hero, A->AbilityId)) return Reject(TEXT("Способность уже изучена"));
				Hero.LearnedAbilities.AddDefaulted_GetRef().AbilityId = A->AbilityId;
			}
			else
			{
				FLearnedAbilityRecord* Ability = Learned(Hero, A->AbilityId);
				if (!Ability || (A->Kind == EHeroAcquisitionKind::Specialization && !Hero.SpecializationId.IsNone())) return Reject(Ability ? TEXT("Специализация уже выбрана") : TEXT("Сначала изучите способность"));
				Ability->UpgradeIds.Add(Id);
				Ability->UpgradeIds.Sort(FNameLexicalLess());
				if (A->Kind == EHeroAcquisitionKind::Specialization) { Hero.SpecializationId = Id; }
			}
		}
		Hero.AcquisitionIds.Add(Id); --Hero.UnspentPoints;
		return true;
	}
	bool ValidSlots(const FHeroRecord& Hero, const TArray<FName>& Slots)
	{
		if (Slots.Num() > Hero.OpenAbilitySlots) { return false; }
		TSet<FName> Seen;
		for (FName Id : Slots)
		{
			if (Id.IsNone()) { continue; }
			if (Seen.Contains(Id) || !Hero.LearnedAbilities.ContainsByPredicate([Id](const FLearnedAbilityRecord& A) { return A.AbilityId == Id; })) { return false; }
			Seen.Add(Id);
		}
		return true;
	}
}

int32 FHeroProgressionRules::LevelForExperience(int64 ExperienceSixths)
{
	int32 Level = 1;
	while (Level < UE_ARRAY_COUNT(Thresholds) && ExperienceSixths >= int64(Thresholds[Level]) * 6) { ++Level; }
	return Level;
}

int64 FHeroProgressionRules::NextLevelExperienceSixths(int32 Level)
{
	return int64(Thresholds[FMath::Clamp(Level, 1, 7)]) * 6;
}

void FHeroProgressionRules::AddExperience(FHeroRecord& Hero, int64 AmountSixths)
{
	if (Hero.bPermanentlyDead || AmountSixths <= 0) { return; }
	const int64 Available = MaxExperienceSixths - Hero.ExperienceSixths;
	Hero.ExperienceSixths += FMath::Min(AmountSixths, Available);
	const int32 NewLevel = LevelForExperience(Hero.ExperienceSixths);
	Hero.UnspentPoints += NewLevel - Hero.Level;
	Hero.Level = NewLevel;
	Hero.OpenAbilitySlots = Hero.Level >= 3 ? 2 : 1;
}

bool FHeroProgressionRules::IsValid(const FHeroRecord& Hero)
{
	const UUnitDefinition* Def = Hero.Definition.LoadSynchronous();
	if (!Hero.HeroId.IsValid() || !Def || Def->MaxHealth <= 0 || Hero.MaxHealth <= 0
		|| Hero.Health < 0 || Hero.Health > Hero.MaxHealth || Hero.bPermanentlyDead != (Hero.Health == 0)
		|| Hero.ExperienceSixths < 0 || Hero.ExperienceSixths > MaxExperienceSixths
		|| Hero.Level != LevelForExperience(Hero.ExperienceSixths) || Hero.UnspentPoints < 0
		|| Hero.OpenAbilitySlots != (Hero.Level >= 3 ? 2 : 1)) { return false; }
	const UHeroProgressionConfig* Config = Catalog(Hero);
	if (!Config)
	{
		return Hero.AcquisitionIds.IsEmpty() && Hero.SpecializationId.IsNone() && Hero.LearnedAbilities.IsEmpty()
			&& Hero.AbilitySlots.IsEmpty() && Hero.MovementBonus == 0 && Hero.MaxHealth == Def->MaxHealth
			&& Hero.UnspentPoints == Hero.Level - 1;
	}
	TArray<FString> Errors;
	if (!Config->ValidateConfiguration(Errors) || Def->MaxHealth > MAX_int32 - 2 || Def->MovePoints > MAX_int32 - 1) { return false; }
	FHeroRecord Expected = Hero;
	Initialize(Expected);
	for (FName Id : Hero.AcquisitionIds) { if (!ApplyPurchase(Expected, *Config, Id)) { return false; } }
	if (Expected.UnspentPoints != Hero.UnspentPoints || Expected.MaxHealth != Hero.MaxHealth
		|| Expected.MovementBonus != Hero.MovementBonus || Expected.SpecializationId != Hero.SpecializationId
		|| Expected.LearnedAbilities.Num() != Hero.LearnedAbilities.Num() || !ValidSlots(Hero, Hero.AbilitySlots)) { return false; }
	for (int32 Index = 0; Index < Expected.LearnedAbilities.Num(); ++Index)
	{
		const FLearnedAbilityRecord& A = Expected.LearnedAbilities[Index];
		const FLearnedAbilityRecord& B = Hero.LearnedAbilities[Index];
		if (A.AbilityId != B.AbilityId || A.UpgradeIds != B.UpgradeIds) { return false; }
	}
	return true;
}

void FHeroProgressionRules::Initialize(FHeroRecord& Hero)
{
	Hero.AcquisitionIds.Reset(); Hero.SpecializationId = NAME_None; Hero.MovementBonus = 0;
	Hero.LearnedAbilities.Reset(); Hero.AbilitySlots.Reset(); Hero.UnspentPoints = Hero.Level - 1;
	const UUnitDefinition* Def = Hero.Definition.LoadSynchronous();
	if (!Def) { return; }
	Hero.MaxHealth = Def->MaxHealth;
	Hero.Health = FMath::Min(Hero.Health, Hero.MaxHealth);
	if (const UHeroProgressionConfig* Config = Catalog(Hero))
	{
		Hero.LearnedAbilities.AddDefaulted_GetRef().AbilityId = Config->StartingAbilityId;
		Hero.AbilitySlots.Add(Config->StartingAbilityId);
	}
}

bool FHeroProgressionRules::Purchase(FHeroRecord& Hero, FName AcquisitionId, FString& Error)
{
	Error.Reset();
	const UHeroProgressionConfig* Config = Catalog(Hero);
	if (!Config || Hero.bPermanentlyDead || !IsValid(Hero)) { return RejectProgression(Error, TEXT("Invalid hero or missing class progression catalog.")); }
	FHeroRecord Next = Hero;
	if (!ApplyPurchase(Next, *Config, AcquisitionId, &Error)) { return false; }
	Hero = MoveTemp(Next); return true;
}

bool FHeroProgressionRules::SetLoadout(FHeroRecord& Hero, const TArray<FName>& Slots, FString& Error)
{
	Error.Reset();
	if (Slots.Num() == 2 && Hero.OpenAbilitySlots == 1) return RejectProgression(Error, LockedSlotReason);
	if (!Catalog(Hero) || Hero.bPermanentlyDead || !IsValid(Hero) || !ValidSlots(Hero, Slots))
	{ return RejectProgression(Error, TEXT("В открытых слотах должны быть разные изученные способности.")); }
	Hero.AbilitySlots = Slots; return true;
}

bool FHeroProgressionRules::PreviewRespec(const FHeroRecord& Hero, FHeroRespecPreview& Out, FString& Error)
{
	Error.Reset(); Out = {};
	if (!Catalog(Hero) || Hero.bPermanentlyDead || !IsValid(Hero) || Hero.AcquisitionIds.IsEmpty())
	{ return RejectProgression(Error, TEXT("Для сброса нужен живой герой с потраченными очками.")); }
	Out.ReturnedPoints = Hero.AcquisitionIds.Num();
	Out.ResultingUnspentPoints = Hero.UnspentPoints + Out.ReturnedPoints;
	Out.Price = int64(20) * Out.ReturnedPoints; return true;
}

bool FHeroProgressionRules::Respec(FHeroRecord& Hero, int64& TownGold, FString& Error)
{
	FHeroRespecPreview Preview;
	if (!PreviewRespec(Hero, Preview, Error)) { return false; }
	if (TownGold < Preview.Price) { return RejectProgression(Error, TEXT("Недостаточно золота для сброса.")); }
	FHeroRecord Next = Hero;
	const TArray<FName> PreviousSlots = Next.AbilitySlots;
	Initialize(Next);
	Next.AbilitySlots = PreviousSlots;
	for (FName& Slot : Next.AbilitySlots) { if (Slot != Catalog(Hero)->StartingAbilityId) { Slot = NAME_None; } }
	TownGold -= Preview.Price; Hero = MoveTemp(Next); return true;
}

TArray<FUnitAbilityState> FHeroProgressionRules::BuildLoadout(const FHeroRecord& Hero)
{
	TArray<FUnitAbilityState> Result;
	const UHeroProgressionConfig* Config = Catalog(Hero);
	if (!Config) { return Result; }
	for (FName Slot : Hero.AbilitySlots)
	{
		FUnitAbilityState& State = Result.AddDefaulted_GetRef();
		if (Slot.IsNone()) { continue; }
		const FHeroAbilityCatalogEntry* Entry = Config->FindAbility(Slot);
		const FLearnedAbilityRecord* Ability = Hero.LearnedAbilities.FindByPredicate([Slot](const FLearnedAbilityRecord& A) { return A.AbilityId == Slot; });
		if (!Entry || !Ability) { continue; }
		State.Level = Entry->Ability.Level;
		FString Error;
		if (!FAbilityParams::ResolveLearned(*Config, *Ability, State.Ability, Error)) { return {}; }
	}
	return Result;
}
