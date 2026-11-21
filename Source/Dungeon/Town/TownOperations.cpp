#include "Expedition/ExpeditionSubsystem.h"
#include "Town/TownRules.h"
#include "Data/UnitDefinition.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"
#include "Units/HeroUnit.h"
#include "Progression/HeroProgressionRules.h"
#include "Battle/BattleSubsystem.h"
#include "Engine/World.h"

int32 UExpeditionSubsystem::GetHirePrice() const { return FTownRules::HirePrice(State); }

FString UExpeditionSubsystem::GetHireUnavailableReason(UUnitDefinition* Definition) const
{
	if (State.Expedition.Phase != EExpeditionPhase::Town) { return TEXT("Найм доступен только в городе"); }
	if (FTownRules::LivingCount(State) >= 6) { return TEXT("Список героев заполнен"); }
	if (State.HiresThisVisit >= 2) { return TEXT("Лимит найма исчерпан"); }
	if (State.TownGold < GetHirePrice()) { return TEXT("Недостаточно золота"); }
	TArray<FString> Errors;
	if (!IsValid(Definition) || !State.HireCatalog.Contains(TSoftObjectPtr<UUnitDefinition>(Definition))
		|| !Definition->UnitClass || !Definition->UnitClass->IsChildOf(AHeroUnit::StaticClass())
		|| Definition->UnitClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
		|| !Definition->ValidateConfiguration(Errors)) { return TEXT("Класс найма недоступен"); }
	return FString();
}

TArray<FGuid> UExpeditionSubsystem::GetReserveIds() const
{
	TArray<FGuid> Ids;
	for (const FHeroRecord& H : State.Heroes)
	{
		if (!H.bPermanentlyDead && H.Health > 0 && !State.SelectedHeroIds.Contains(H.HeroId)) { Ids.Add(H.HeroId); }
	}
	return Ids;
}

bool UExpeditionSubsystem::WriteTownState(const FExpeditionSaveState& Saved, const FString& Slot, FString& Error)
{
	UDungeonSaveGame* Save = NewObject<UDungeonSaveGame>();
	Save->CheckpointUtcTicks = FDateTime::UtcNow().GetTicks();
	Save->bTownOnly = true; Save->bHasExpedition = true; Save->ExpeditionState = Saved;
	return FDungeonSaveStorage::Save(Slot, *Save, Error);
}

bool UExpeditionSubsystem::SaveTown(const FString& Slot, FString& Error) const
{
	Error.Reset();
	if (State.Expedition.Phase != EExpeditionPhase::Town) { Error = TEXT("Town saving requires town."); return false; }
	return WriteTownState(State, Slot, Error);
}

bool UExpeditionSubsystem::LoadTown(const FString& Slot, FString& Error)
{
	Error.Reset();
	if (State.Expedition.Phase != EExpeditionPhase::Town) { Error = TEXT("Cannot replace an active expedition with town data."); return false; }
	UDungeonSaveGame* Save = FDungeonSaveStorage::Load(Slot, Error);
	if (Save == nullptr) { return false; }
	if (!Save->bTownOnly) { Error = TEXT("This slot is a battle save."); return false; }
	return RestoreState(Save->ExpeditionState, Error);
}

bool UExpeditionSubsystem::CommitTownState(FExpeditionSaveState&& Next, FString& Error)
{
	if (!ValidateState(Next, Error)) { return false; }
	if (!TownSaveSlot.IsEmpty() && !WriteTownState(Next, TownSaveSlot, Error)) { return false; }
	State = MoveTemp(Next);
	return true;
}

bool UExpeditionSubsystem::SelectTownParty(const TArray<FGuid>& Ids, FString& Error)
{
	Error.Reset();
	if (State.Expedition.Phase != EExpeditionPhase::Town || !FTownRules::ValidateSelection(State, Ids))
	{ Error = TEXT("Выберите не более трёх разных живых героев в городе"); return false; }
	FExpeditionSaveState Next = State; Next.SelectedHeroIds = Ids;
	return CommitTownState(MoveTemp(Next), Error);
}

bool UExpeditionSubsystem::StartSelectedExpedition(const UExpeditionDefinition& Definition, bool bConfirmIncomplete, FString& Error)
{
	Error.Reset();
	if (State.SelectedHeroIds.IsEmpty()) { Error = TEXT("Добавьте хотя бы одного героя"); return false; }
	if (GetVacantPartySlots() > 0 && !GetReserveIds().IsEmpty() && !bConfirmIncomplete)
	{ Error = FString::Printf(TEXT("Confirm departure with %d vacant slots and %d reservists."), GetVacantPartySlots(), GetReserveIds().Num()); return false; }
	return StartExpedition(State.SelectedHeroIds, Definition, Error);
}

bool UExpeditionSubsystem::HireHero(UUnitDefinition* Definition, const FText& Name, const FGuid& VisitId,
	const FGuid& OperationId, FGuid& OutHeroId, FString& Error)
{
	Error.Reset();
	if (State.Expedition.Phase != EExpeditionPhase::Town || VisitId != State.TownVisitId || !OperationId.IsValid())
	{ Error = TEXT("Hiring requires the current town visit and a valid operation ID."); return false; }
	for (const FTownHireTransaction& Prior : State.HireTransactions)
	{
		if (Prior.OperationId == OperationId)
		{
			const FHeroRecord* H = FindHero(Prior.HeroId);
			if (H == nullptr || !IsValid(Definition) || H->Definition.Get() != Definition || !H->Name.EqualTo(Name.IsEmpty() ? Definition->DisplayName : Name))
			{ Error = TEXT("The operation ID belongs to another hire request."); return false; }
			OutHeroId = Prior.HeroId; return true;
		}
	}
	const int32 Price = GetHirePrice(); // Recomputed for every operation, never taken from a UI quote.
	Error = GetHireUnavailableReason(Definition);
	if (!Error.IsEmpty()) { return false; }
	FExpeditionSaveState Next = State;
	FHeroRecord& Hero = Next.Heroes.AddDefaulted_GetRef();
	Hero.HeroId = FGuid::NewGuid(); Hero.Name = Name.IsEmpty() ? Definition->DisplayName : Name;
	Hero.Definition = Definition; Hero.Health = Hero.MaxHealth = Definition->MaxHealth;
	FHeroProgressionRules::Initialize(Hero);
	const FGuid NewId = Hero.HeroId;
	FTownHireTransaction& Receipt = Next.HireTransactions.AddDefaulted_GetRef();
	Receipt.OperationId = OperationId; Receipt.HeroId = NewId; Receipt.Price = Price;
	Next.TownGold -= Price; ++Next.HiresThisVisit;
	if (!CommitTownState(MoveTemp(Next), Error)) { return false; }
	OutHeroId = NewId; return true;
}

bool UExpeditionSubsystem::CanChangeProgression(const FGuid& HeroId, FString& Error) const
{
	Error.Reset();
	const FHeroRecord* Hero = FindHero(HeroId);
	const FExpeditionState& E = State.Expedition;
	if (!Hero || Hero->bPermanentlyDead || (E.Phase != EExpeditionPhase::Town
		&& (E.Phase != EExpeditionPhase::Result || E.Results.IsEmpty() || !E.Results.Last().IsMainRewardEligible()
			|| !E.Results.Last().GetSurvivorIds().Contains(HeroId))))
	{ Error = TEXT("Progression requires a living hero in town or a surviving participant after a successful floor."); return false; }
	return true;
}

bool UExpeditionSubsystem::PurchaseUpgrade(const FGuid& HeroId, FName AcquisitionId, FString& Error)
{
	if (!CanChangeProgression(HeroId, Error)) { return false; }
	FExpeditionSaveState Next = State;
	FHeroRecord* Hero = Next.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == HeroId; });
	if (!FHeroProgressionRules::Purchase(*Hero, AcquisitionId, Error)) { return false; }
	if (State.Expedition.Phase == EExpeditionPhase::Town) { return CommitTownState(MoveTemp(Next), Error); }
	UBattleSubsystem* Battle = ActiveBattle.Get();
	if (!Battle) { Error = TEXT("The expedition has no active result checkpoint."); return false; }
	if (!Battle->CommitProgressionState(Next, Error)) { return false; }
	State = MoveTemp(Next); return true;
}

bool UExpeditionSubsystem::SetLoadout(const FGuid& HeroId, const TArray<FName>& Slots, FString& Error)
{
	if (!CanChangeProgression(HeroId, Error)) { return false; }
	FExpeditionSaveState Next = State;
	FHeroRecord* Hero = Next.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == HeroId; });
	if (!FHeroProgressionRules::SetLoadout(*Hero, Slots, Error)) { return false; }
	if (State.Expedition.Phase == EExpeditionPhase::Town) { return CommitTownState(MoveTemp(Next), Error); }
	UBattleSubsystem* Battle = ActiveBattle.Get();
	if (!Battle) { Error = TEXT("The expedition has no active result checkpoint."); return false; }
	if (!Battle->CommitProgressionState(Next, Error)) { return false; }
	State = MoveTemp(Next); return true;
}

bool UExpeditionSubsystem::PreviewRespec(const FGuid& HeroId, FHeroRespecPreview& Out, FString& Error) const
{
	Error.Reset(); Out = {};
	if (State.Expedition.Phase != EExpeditionPhase::Town)
	{ Error = TEXT("Respec is available only in town."); return false; }
	const FHeroRecord* Hero = FindHero(HeroId);
	if (!Hero) { Error = TEXT("Hero not found."); return false; }
	return FHeroProgressionRules::PreviewRespec(*Hero, Out, Error);
}

bool UExpeditionSubsystem::RespecHero(const FGuid& HeroId, FString& Error)
{
	FHeroRespecPreview Preview;
	if (!PreviewRespec(HeroId, Preview, Error)) { return false; }
	FExpeditionSaveState Next = State;
	FHeroRecord* Hero = Next.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == HeroId; });
	if (!FHeroProgressionRules::Respec(*Hero, Next.TownGold, Error)) { return false; }
	// Gold, refunded points, stats, learned abilities and slots share a single durable commit.
	return CommitTownState(MoveTemp(Next), Error);
}
