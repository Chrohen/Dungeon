#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Expedition/ExpeditionState.h"
#include "ExpeditionSubsystem.generated.h"

class UBattlefieldConfig;
class UBattleSubsystem;
class UExpeditionDefinition;
class UFloorDefinition;
class ADungeonGridActor;
struct FHeroRespecPreview;

UCLASS()
class DUNGEON_API UExpeditionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	bool StartNewGame(const UBattlefieldConfig& InitialParty, FString& Error);
	bool StartExpedition(const TArray<FGuid>& HeroIds, const UExpeditionDefinition& Definition, FString& Error);
	bool StartFloor(UBattleSubsystem& Battle, UFloorDefinition* Floor, ADungeonGridActor* Grid, FString& Error);
	bool CommitFloorResult(FFloorResult& Result, FString& Error);
	bool ContinueExpedition(UBattleSubsystem& Battle, UFloorDefinition* NextFloor, ADungeonGridActor* Grid, FString& Error);
	bool ReturnToTown(FString& Error);
	bool PurchaseUpgrade(const FGuid& HeroId, FName AcquisitionId, FString& Error);
	bool SetLoadout(const FGuid& HeroId, const TArray<FName>& Slots, FString& Error);
	bool PreviewRespec(const FGuid& HeroId, FHeroRespecPreview& Out, FString& Error) const;
	bool RespecHero(const FGuid& HeroId, FString& Error);
	bool SelectTownParty(const TArray<FGuid>& Ids, FString& Error);
	TArray<FGuid> GetReserveIds() const;
	int32 GetHirePrice() const;
	FString GetHireUnavailableReason(UUnitDefinition* Definition) const;
	int32 GetVacantPartySlots() const { return 3 - State.SelectedHeroIds.Num(); }
	bool StartSelectedExpedition(const UExpeditionDefinition& Definition, bool bConfirmIncomplete, FString& Error);
	bool HireHero(UUnitDefinition* Definition, const FText& Name, const FGuid& VisitId, const FGuid& OperationId, FGuid& OutHeroId, FString& Error);
	// An optional slot makes town mutations durable before they become visible.
	void ConfigureTownSaveSlot(const FString& Slot) { TownSaveSlot = Slot; }
	bool SaveTown(const FString& Slot, FString& Error) const;
	bool LoadTown(const FString& Slot, FString& Error);
	UFloorDefinition* GetNextFloor() const;
	bool BindMissingRoute(const UExpeditionDefinition& Definition, FString& Error);
	const FHeroRecord* FindHero(const FGuid& Id) const;
	const TArray<FHeroRecord>& GetHeroes() const { return State.Heroes; }
	const FExpeditionState& GetExpedition() const { return State.Expedition; }
	int64 GetTownGold() const { return State.TownGold; }
	const FExpeditionSaveState& CaptureState() const { return State; }
	static bool ValidateState(const FExpeditionSaveState& Saved, FString& Error);
	bool RestoreState(const FExpeditionSaveState& Saved, FString& Error);
private:
	friend class UBattleSubsystem;
	friend class AHeroUnit;
	void UpdateBattleHealth(const FGuid& Id, int32 Health);
	void CreditCache(const FGuid& RewardId);
	bool CommitTownState(FExpeditionSaveState&& Next, FString& Error);
	bool CanChangeProgression(const FGuid& HeroId, FString& Error) const;
	static bool WriteTownState(const FExpeditionSaveState& Saved, const FString& Slot, FString& Error);
	FString TownSaveSlot;
	UPROPERTY(Transient)
	TWeakObjectPtr<UBattleSubsystem> ActiveBattle;
	UPROPERTY()
	FExpeditionSaveState State;
};
