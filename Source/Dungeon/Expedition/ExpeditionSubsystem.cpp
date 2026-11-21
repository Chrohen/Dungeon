#include "Expedition/ExpeditionSubsystem.h"
#include "Battle/BattleSubsystem.h"
#include "Data/BattlefieldConfig.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/UnitDefinition.h"
#include "Progression/HeroProgressionRules.h"
#include "Units/HeroUnit.h"
#include "Town/TownRules.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"

namespace
{
	bool Reject(FString& Error, const TCHAR* Message) { Error = Message; return false; }
	FHeroRecord* Find(TArray<FHeroRecord>& Heroes, const FGuid& Id)
	{
		return Heroes.FindByPredicate([&](const FHeroRecord& Hero) { return Hero.HeroId == Id; });
	}
}

const FHeroRecord* UExpeditionSubsystem::FindHero(const FGuid& Id) const
{
	return State.Heroes.FindByPredicate([&](const FHeroRecord& Hero) { return Hero.HeroId == Id; });
}

bool UExpeditionSubsystem::StartNewGame(const UBattlefieldConfig& InitialParty, FString& Error)
{
	Error.Reset();
	if (InitialParty.HeroPlacements.IsEmpty() || InitialParty.HeroPlacements.Num() > 6)
	{ return Reject(Error, TEXT("A new roster requires one to six heroes.")); }
	FExpeditionSaveState NewState;
	NewState.TownVisitId = FGuid::NewGuid();
	for (const FHeroPlacement& Placement : InitialParty.HeroPlacements)
	{
		const UUnitDefinition* Def = Placement.Hero;
		if (!IsValid(Def) || !Def->UnitClass || !Def->UnitClass->IsChildOf(AHeroUnit::StaticClass()) || Def->MaxHealth <= 0)
		{ return Reject(Error, TEXT("The initial party contains an invalid hero class.")); }
		FHeroRecord& Hero = NewState.Heroes.AddDefaulted_GetRef();
		Hero.HeroId = FGuid::NewGuid(); Hero.Name = Placement.Name.IsEmpty() ? Def->DisplayName : Placement.Name;
		Hero.Definition = Placement.Hero.Get(); Hero.Health = Hero.MaxHealth = Def->MaxHealth;
		FHeroProgressionRules::Initialize(Hero);
		if (!FHeroProgressionRules::IsValid(Hero)) { return Reject(Error, TEXT("Invalid initial hero progression catalog.")); }
		NewState.HireCatalog.AddUnique(Hero.Definition);
		if (NewState.SelectedHeroIds.Num() < 3) { NewState.SelectedHeroIds.Add(Hero.HeroId); }
	}
	State = MoveTemp(NewState);
	return true;
}

bool UExpeditionSubsystem::StartExpedition(const TArray<FGuid>& HeroIds, const UExpeditionDefinition& Definition, FString& Error)
{
	Error.Reset();
	if (State.Expedition.Phase != EExpeditionPhase::Town || HeroIds.IsEmpty() || HeroIds.Num() > 3 || Definition.TargetDepth < 1 || Definition.DeliveryRewardGold < 0)
	{ return Reject(Error, TEXT("An expedition requires town, a target depth and one to three living heroes.")); }
	TSet<FGuid> Unique;
	for (const FGuid& Id : HeroIds)
	{
		const FHeroRecord* Hero = FindHero(Id);
		if (Hero == nullptr || Hero->bPermanentlyDead || Hero->Health <= 0 || Unique.Contains(Id))
		{ return Reject(Error, TEXT("The expedition party contains a missing, dead or duplicate hero.")); }
		Unique.Add(Id);
	}
	FExpeditionState Expedition;
	Expedition.ExpeditionId = FGuid::NewGuid(); Expedition.Phase = EExpeditionPhase::Preparing; Expedition.Depth = 1;
	Expedition.ParticipantIds = HeroIds; Expedition.TargetDepth = Definition.TargetDepth; Expedition.RelicId = Definition.RelicId; Expedition.Floors = Definition.Floors;
	Expedition.Goal = Definition.Goal; Expedition.UnlockMilestoneId = Definition.UnlockMilestoneId;
	Expedition.DeliveryRewardGold = Definition.DeliveryRewardGold;
	State.SelectedHeroIds = HeroIds;
	State.Expedition = MoveTemp(Expedition);
	return true;
}

bool UExpeditionSubsystem::StartFloor(UBattleSubsystem& Battle, UFloorDefinition* Floor, ADungeonGridActor* Grid, FString& Error)
{
	Error.Reset();
	if (State.Expedition.Phase != EExpeditionPhase::Preparing)
	{ return Reject(Error, TEXT("The expedition is not preparing a floor.")); }
	if (!Battle.StartFloor(Floor, Grid, Error, this)) { return false; }
	ActiveBattle = &Battle; return true;
}

bool UExpeditionSubsystem::CommitFloorResult(FFloorResult& Result, FString& Error)
{
	Error.Reset();
	// Retry is a read: the archived transaction is authoritative even if the caller kept an older copy.
	for (const FFloorResult& Prior : State.Expedition.Results)
	{
		if (Prior.GetFloorInstanceId() == Result.GetFloorInstanceId())
		{
			Result = Prior;
			return true;
		}
	}
	const FExpeditionState& Expedition = State.Expedition;
	if (Expedition.Phase != EExpeditionPhase::Battle || !Result.IsFinalized() || Result.bCommitted
		|| Result.FloorInstanceId != Expedition.ActiveFloorId || Result.Heroes.Num() != Expedition.ParticipantIds.Num()
		|| Result.ExperienceSixths < 0 || Result.ExperienceSixths % 6 != 0 || Result.MainRewardGold < 0)
	{ return Reject(Error, TEXT("The result does not belong to the active, uncommitted floor.")); }
	TSet<FGuid> Seen;
	int32 Survivors = 0;
	for (const FFloorHeroResult& Entry : Result.Heroes)
	{
		const FHeroRecord* Hero = FindHero(Entry.HeroId);
		const bool bDead = Entry.Presence == EHeroBattlePresence::Dead;
		if (!Expedition.ParticipantIds.Contains(Entry.HeroId) || Seen.Contains(Entry.HeroId) || Hero == nullptr
			|| Entry.MaxHealth != Hero->MaxHealth || Entry.Health < 0 || Entry.Health > Hero->MaxHealth || bDead != (Entry.Health == 0)
			|| (!bDead && Entry.Presence != EHeroBattlePresence::Evacuated))
		{ return Reject(Error, TEXT("The result contains invalid participants, presence or health.")); }
		Seen.Add(Entry.HeroId);
		if (!bDead) { ++Survivors; }
	}
	if ((Result.Outcome == EBattleResult::Defeat) != (Survivors == 0)
		|| (Survivors > 0 && Result.Outcome != EBattleResult::Victory && Result.Outcome != EBattleResult::Retreat)
		|| (Result.Outcome == EBattleResult::Victory && Result.Direction != EEvacuationDirection::Forward)
		|| (Result.Outcome == EBattleResult::Retreat && Result.Direction != EEvacuationDirection::Entrance))
	{ return Reject(Error, TEXT("The outcome does not match the survivors and evacuation direction.")); }
	// Stage every mutation; neither XP nor gold can be applied without its commit marker.
	FExpeditionSaveState Next = State;
	FFloorResult Committed = Result;
	for (FFloorHeroResult& Entry : Committed.Heroes)
	{
		FHeroRecord& Hero = *Find(Next.Heroes, Entry.HeroId);
		Hero.Health = Entry.Health; Hero.bPermanentlyDead = Entry.Presence == EHeroBattlePresence::Dead;
		Entry.PreviousExperienceSixths = Hero.ExperienceSixths;
		if (!Hero.bPermanentlyDead)
		{
			Entry.AllocatedExperienceSixths = Result.ExperienceSixths / Survivors;
			const int64 Before = Hero.ExperienceSixths;
			FHeroProgressionRules::AddExperience(Hero, Entry.AllocatedExperienceSixths);
			Entry.GainedExperienceSixths = Hero.ExperienceSixths - Before;
		}
		Entry.TotalExperienceSixths = Hero.ExperienceSixths;
		Entry.Level = Hero.Level; Entry.UnspentPoints = Hero.UnspentPoints; Entry.OpenAbilitySlots = Hero.OpenAbilitySlots;
	}
	if (Survivors == 0) { Next.Expedition.LootGold = 0; Next.Expedition.bHasRelic = false; }
	else
	{
		// Cache loot was credited when opened; results never pay it a second time.
		if (Result.IsMainRewardEligible())
		{
			Next.Expedition.LootGold += Result.MainRewardGold;
			if (Expedition.Depth == Expedition.TargetDepth && !Expedition.RelicId.IsNone()) { Next.Expedition.bHasRelic = true; }
		}
	}
	Committed.bCommitted = true;
	Next.Expedition.Results.Add(Committed); Next.Expedition.Phase = EExpeditionPhase::Result;
	State = MoveTemp(Next); Result = MoveTemp(Committed);
	return true;
}

bool UExpeditionSubsystem::ContinueExpedition(UBattleSubsystem& Battle, UFloorDefinition* NextFloor, ADungeonGridActor* Grid, FString& Error)
{
	Error.Reset();
	if (State.Expedition.Phase != EExpeditionPhase::Result || State.Expedition.Results.IsEmpty()
		|| !State.Expedition.Results.Last().IsMainRewardEligible() || State.Expedition.Depth == MAX_int32)
	{ return Reject(Error, TEXT("Only a successful forward exit can continue an expedition.")); }
	const FExpeditionSaveState Before = State;
	State.Expedition.ParticipantIds = State.Expedition.Results.Last().GetSurvivorIds();
	++State.Expedition.Depth; State.Expedition.ActiveFloorId.Invalidate(); State.Expedition.Phase = EExpeditionPhase::Preparing;
	if (!StartFloor(Battle, NextFloor, Grid, Error)) { State = Before; return false; }
	return true;
}

UFloorDefinition* UExpeditionSubsystem::GetNextFloor() const
{
	const FExpeditionState& E = State.Expedition;
	return E.Phase == EExpeditionPhase::Result && !E.Results.IsEmpty() && E.Results.Last().IsMainRewardEligible()
		&& E.Floors.IsValidIndex(E.Depth) ? E.Floors[E.Depth].LoadSynchronous() : nullptr;
}

bool UExpeditionSubsystem::ReturnToTown(FString& Error)
{
	Error.Reset();
	if (State.Expedition.Phase == EExpeditionPhase::Town && State.Expedition.bReturned) { return true; }
	if (State.Expedition.Phase != EExpeditionPhase::Result || State.Expedition.Results.IsEmpty())
	{ return Reject(Error, TEXT("Return to town requires committed floor results.")); }
	const bool bSurvivors = !State.Expedition.Results.Last().GetSurvivorIds().IsEmpty();
	if (bSurvivors && State.TownGold > MAX_int64 - State.Expedition.LootGold - (State.Expedition.bHasRelic ? State.Expedition.DeliveryRewardGold : 0))
	{ return Reject(Error, TEXT("Town gold would overflow.")); }
	if (bSurvivors)
	{
		State.TownGold += State.Expedition.LootGold + (State.Expedition.bHasRelic ? State.Expedition.DeliveryRewardGold : 0);
	}
	State.Expedition.bGoalCompleted = bSurvivors && State.Expedition.bHasRelic;
	if (State.Expedition.bGoalCompleted && !State.Expedition.UnlockMilestoneId.IsNone())
	{ State.UnlockedMilestones.AddUnique(State.Expedition.UnlockMilestoneId); }
	State.TownVisitId = FGuid::NewGuid(); State.HiresThisVisit = 0; State.HireTransactions.Reset();
	State.SelectedHeroIds = State.Expedition.Results.Last().GetSurvivorIds();
	State.Expedition.LootGold = 0; State.Expedition.bPaidOut = true; State.Expedition.bReturned = true;
	State.Expedition.Phase = EExpeditionPhase::Town;
	for (FHeroRecord& Hero : State.Heroes) { if (!Hero.bPermanentlyDead) { Hero.Health = Hero.MaxHealth; } }
	return true;
}

bool UExpeditionSubsystem::ValidateState(const FExpeditionSaveState& Saved, FString& Error)
{
	Error.Reset();
	if (Saved.TownGold < 0 || !Saved.TownVisitId.IsValid() || Saved.HiresThisVisit < 0 || Saved.HiresThisVisit > 2) { return Reject(Error, TEXT("Invalid persistent roster or town gold.")); }
	if ((Saved.Expedition.Phase == EExpeditionPhase::Town && !Saved.SelectedHeroIds.IsEmpty() && !FTownRules::ValidateSelection(Saved, Saved.SelectedHeroIds))
		|| Saved.HireTransactions.Num() != Saved.HiresThisVisit)
	{ return Reject(Error, TEXT("Invalid town selection or hire counter.")); }
	TSet<FGuid> Operations, HiredHeroes;
	for (const FTownHireTransaction& Hire : Saved.HireTransactions)
	{
		const FHeroRecord* Hero = Saved.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == Hire.HeroId; });
		if (!Hire.OperationId.IsValid() || Operations.Contains(Hire.OperationId) || HiredHeroes.Contains(Hire.HeroId)
			|| Hero == nullptr || (Hire.Price != 0 && Hire.Price != 100))
		{ return Reject(Error, TEXT("Invalid hire transaction ledger.")); }
		Operations.Add(Hire.OperationId); HiredHeroes.Add(Hire.HeroId);
	}
	TSet<FName> Milestones;
	for (const FName Id : Saved.UnlockedMilestones)
	{
		if (Id.IsNone() || Milestones.Contains(Id)) { return Reject(Error, TEXT("Invalid permanent milestone ledger.")); }
		Milestones.Add(Id);
	}
	TSet<FGuid> Ids;
	int32 Living = 0;
	for (const FHeroRecord& Hero : Saved.Heroes)
	{
		const UUnitDefinition* Def = Hero.Definition.LoadSynchronous();
		if (!FHeroProgressionRules::IsValid(Hero) || Ids.Contains(Hero.HeroId) || !IsValid(Def)
			|| !Def->UnitClass || !Def->UnitClass->IsChildOf(AHeroUnit::StaticClass()))
		{ return Reject(Error, TEXT("Invalid persistent hero identity, health or progression.")); }
		Ids.Add(Hero.HeroId); if (!Hero.bPermanentlyDead) { ++Living; }
	}
	const FExpeditionState& E = Saved.Expedition;
	if (Living > 6 || E.LootGold < 0 || E.DeliveryRewardGold < 0 || E.TargetDepth < 1 || E.Depth < 0
		|| !StaticEnum<EExpeditionPhase>()->IsValidEnumValue(int64(E.Phase))
		|| (E.Phase != EExpeditionPhase::Town && (!E.ExpeditionId.IsValid() || E.Depth < 1 || E.ParticipantIds.IsEmpty() || E.ParticipantIds.Num() > 3))
		|| (E.Phase == EExpeditionPhase::Battle && !E.ActiveFloorId.IsValid())
		|| (E.bReturned != E.bPaidOut) || (E.bReturned && E.Phase != EExpeditionPhase::Town))
	{ return Reject(Error, TEXT("Invalid expedition phase or resources.")); }
	TSet<FGuid> Party;
	for (const FGuid& Id : E.ParticipantIds)
	{
		if (!Ids.Contains(Id) || Party.Contains(Id)) { return Reject(Error, TEXT("Invalid expedition party.")); }
		Party.Add(Id);
	}
	TSet<FGuid> CacheIds;
	for (const FGuid& Id : E.CacheRewardIds)
	{
		if (!Id.IsValid() || CacheIds.Contains(Id)) { return Reject(Error, TEXT("Invalid or duplicate cache transaction.")); }
		CacheIds.Add(Id);
	}
	TSet<FGuid> Floors;
	int64 ExpectedLoot = int64(CacheIds.Num()) * 30;
	bool bExpectedRelic = false;
	TMap<FGuid, int64> LastExperience;
	TArray<FGuid> PreviousSurvivors;
	for (const FFloorResult& Result : E.Results)
	{
		if (!Result.IsFinalized() || !Result.IsCommitted() || !Result.GetFloorInstanceId().IsValid() || Floors.Contains(Result.GetFloorInstanceId()))
		{ return Reject(Error, TEXT("Invalid or duplicate floor commit.")); }
		Floors.Add(Result.GetFloorInstanceId());
		if (Result.GetHeroes().IsEmpty() || Result.GetHeroes().Num() > 3 || Result.GetExperienceSixths() < 0
			|| Result.GetExperienceSixths() % 6 != 0 || Result.GetMainRewardGold() < 0)
		{ return Reject(Error, TEXT("Invalid committed floor facts.")); }
		TArray<FGuid> Survivors, Fallen, Evacuated, Participants;
		for (const FFloorHeroResult& Hero : Result.GetHeroes())
		{
			if (!Ids.Contains(Hero.HeroId) || Participants.Contains(Hero.HeroId) || Hero.Health < 0 || Hero.Health > Hero.MaxHealth
				|| (Hero.Presence == EHeroBattlePresence::Dead) != (Hero.Health == 0)
				|| (Hero.Presence != EHeroBattlePresence::Dead && Hero.Presence != EHeroBattlePresence::Evacuated))
			{ return Reject(Error, TEXT("Invalid committed hero facts.")); }
			Participants.Add(Hero.HeroId);
			if (Hero.Presence == EHeroBattlePresence::Dead) { Fallen.Add(Hero.HeroId); }
			else { Survivors.Add(Hero.HeroId); Evacuated.Add(Hero.HeroId); }
		}
		if (Survivors != Result.GetSurvivorIds() || Fallen != Result.GetFallenHeroIds() || Evacuated != Result.GetEvacuatedHeroIds()
			|| (!PreviousSurvivors.IsEmpty() && Participants != PreviousSurvivors)
			|| (Result.GetOutcome() == EBattleResult::Defeat) != Survivors.IsEmpty()
			|| (Result.GetOutcome() == EBattleResult::Victory && Result.GetDirection() != EEvacuationDirection::Forward)
			|| (Result.GetOutcome() == EBattleResult::Retreat && Result.GetDirection() != EEvacuationDirection::Entrance)
			|| (Result.GetOutcome() != EBattleResult::Defeat && Result.GetOutcome() != EBattleResult::Victory && Result.GetOutcome() != EBattleResult::Retreat))
		{ return Reject(Error, TEXT("Invalid committed outcome or participant chain.")); }
		for (const FFloorHeroResult& Hero : Result.GetHeroes())
		{
			if (Hero.PreviousExperienceSixths < 0 || Hero.PreviousExperienceSixths > FHeroProgressionRules::MaxExperienceSixths)
			{ return Reject(Error, TEXT("Invalid previous XP in a committed result.")); }
			const int64 Share = Hero.Presence != EHeroBattlePresence::Dead ? Result.GetExperienceSixths() / Survivors.Num() : 0;
			const int64 Total = Hero.PreviousExperienceSixths + FMath::Min(Share, FHeroProgressionRules::MaxExperienceSixths - Hero.PreviousExperienceSixths);
			if (Hero.PreviousExperienceSixths < 0 || Hero.PreviousExperienceSixths > FHeroProgressionRules::MaxExperienceSixths
				|| Hero.AllocatedExperienceSixths != Share || Hero.TotalExperienceSixths != Total
				|| Hero.GainedExperienceSixths != Total - Hero.PreviousExperienceSixths
				|| Hero.Level != FHeroProgressionRules::LevelForExperience(Total) || Hero.UnspentPoints < 0 || Hero.UnspentPoints > Hero.Level - 1
				|| Hero.OpenAbilitySlots != (Hero.Level >= 3 ? 2 : 1)
				|| (LastExperience.Contains(Hero.HeroId) && LastExperience[Hero.HeroId] != Hero.PreviousExperienceSixths))
			{ return Reject(Error, TEXT("Invalid XP allocation or progression in a committed result.")); }
			LastExperience.Add(Hero.HeroId, Total);
		}
		if (&Result != &E.Results.Last() && !Result.IsMainRewardEligible()) { return Reject(Error, TEXT("An expedition continued after retreat or defeat.")); }
		PreviousSurvivors = Survivors;
		if (Result.IsMainRewardEligible())
		{
			ExpectedLoot += Result.GetMainRewardGold();
			if (Floors.Num() == E.TargetDepth && !E.RelicId.IsNone()) { bExpectedRelic = true; }
		}
		if (Result.GetOutcome() == EBattleResult::Defeat) { ExpectedLoot = 0; bExpectedRelic = false; }
	}
	if (E.bGoalCompleted != (E.bReturned && bExpectedRelic)
		|| (E.bGoalCompleted && !E.UnlockMilestoneId.IsNone() && !Milestones.Contains(E.UnlockMilestoneId)))
	{ return Reject(Error, TEXT("Delivered goal and permanent milestone differ from the expedition history.")); }
	if (E.bPaidOut) { ExpectedLoot = 0; }
	if (E.LootGold != ExpectedLoot || E.bHasRelic != bExpectedRelic
		|| (E.Depth > 0 && E.Results.Num() != E.Depth - ((E.Phase == EExpeditionPhase::Battle || E.Phase == EExpeditionPhase::Preparing) ? 1 : 0)))
	{ return Reject(Error, TEXT("Expedition rewards, relic or floor count differ from the transaction history.")); }
	for (const FHeroRecord& Hero : Saved.Heroes)
	{
		if (LastExperience.Contains(Hero.HeroId) && LastExperience[Hero.HeroId] != Hero.ExperienceSixths)
		{ return Reject(Error, TEXT("Persistent XP differs from the committed results.")); }
	}
	if (!E.Results.IsEmpty() && (E.Phase == EExpeditionPhase::Battle || E.Phase == EExpeditionPhase::Preparing)
		&& (!E.Results.Last().IsMainRewardEligible() || E.ParticipantIds != PreviousSurvivors))
	{ return Reject(Error, TEXT("Invalid party after a committed floor.")); }
	if ((E.Phase == EExpeditionPhase::Result || E.bReturned) && (E.Results.IsEmpty() || E.Results.Last().GetFloorInstanceId() != E.ActiveFloorId))
	{ return Reject(Error, TEXT("The expedition is missing its committed floor result.")); }
	if (E.Phase == EExpeditionPhase::Battle && Floors.Contains(E.ActiveFloorId)) { return Reject(Error, TEXT("An active floor is already committed.")); }
	return true;
}

bool UExpeditionSubsystem::RestoreState(const FExpeditionSaveState& Saved, FString& Error)
{
	if (!ValidateState(Saved, Error)) { return false; }
	FExpeditionSaveState Restored = Saved;
	// Version-six snapshots predate the town catalog and persisted selection.
	if (Restored.HireCatalog.IsEmpty())
	{
		for (const FHeroRecord& Hero : Restored.Heroes) { Restored.HireCatalog.AddUnique(Hero.Definition); }
		if (Restored.SelectedHeroIds.IsEmpty())
		{
			for (const FHeroRecord& Hero : Restored.Heroes)
			{ if (!Hero.bPermanentlyDead && Restored.SelectedHeroIds.Num() < 3) { Restored.SelectedHeroIds.Add(Hero.HeroId); } }
		}
	}
	State = MoveTemp(Restored);
	return true;
}

void UExpeditionSubsystem::UpdateBattleHealth(const FGuid& Id, int32 Health)
{
	if (State.Expedition.Phase != EExpeditionPhase::Battle || !State.Expedition.ParticipantIds.Contains(Id)) { return; }
	if (FHeroRecord* Hero = Find(State.Heroes, Id))
	{
		if (Hero->bPermanentlyDead) { return; }
		Hero->Health = FMath::Clamp(Health, 0, Hero->MaxHealth);
		Hero->bPermanentlyDead = Hero->Health == 0;
	}
}

void UExpeditionSubsystem::CreditCache(const FGuid& RewardId)
{
	if (State.Expedition.Phase != EExpeditionPhase::Battle || !RewardId.IsValid() || State.Expedition.CacheRewardIds.Contains(RewardId)) { return; }
	State.Expedition.CacheRewardIds.Add(RewardId);
	State.Expedition.LootGold += 30;
}

bool UExpeditionSubsystem::BindMissingRoute(const UExpeditionDefinition& Definition, FString& Error)
{
	Error.Reset();
	if (!State.Expedition.Floors.IsEmpty()) { return true; }
	if (State.Expedition.Phase == EExpeditionPhase::Town || Definition.Floors.IsEmpty())
	{ Error = TEXT("No active expedition or configured route."); return false; }
	FExpeditionSaveState Next = State;
	Next.Expedition.Floors = Definition.Floors;
	if (Next.Expedition.Goal.IsEmpty()) { Next.Expedition.Goal = Definition.Goal; }
	// Preserve historical rewards, target and relic facts when upgrading a one-floor prototype save.
	if (!ValidateState(Next, Error)) { return false; }
	State = MoveTemp(Next); return true;
}
