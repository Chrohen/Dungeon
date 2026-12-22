#include "Audio/DungeonBattleAudioSubsystem.h"

#include "Battle/BattleSubsystem.h"
#include "Data/AbilityDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Engine/World.h"
#include "Progression/HeroProgressionConfig.h"
#include "Units/DungeonUnit.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

bool UDungeonBattleAudioSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UDungeonBattleAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Battle = Collection.InitializeDependency<UBattleSubsystem>();
	if (!Battle) return;
	Battle->OnBattleStarted.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleBattleStarted);
	Battle->OnFloorTransitionRequested.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleTransition);
	Battle->OnPhaseChanged.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandlePhaseChanged);
	Battle->OnUnitSpawned.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleUnitSpawned);
	Battle->OnWaveChanged.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleWaveChanged);
	Battle->OnUnitDied.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleUnitDied);
	Battle->OnObjectChanged.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleObjectChanged);
	Battle->OnScenarioChanged.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleScenarioChanged);
	Battle->OnSpawnQueueChanged.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleSpawnQueueChanged);
	Battle->OnIntentsChanged.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleIntentsChanged);
	Battle->OnHeroEvacuated.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleHeroEvacuated);
	Battle->OnAbilityUsed.AddDynamic(this, &UDungeonBattleAudioSubsystem::HandleAbilityUsed);
	Battle->OnUnitWalked.AddUObject(this, &UDungeonBattleAudioSubsystem::HandleWalked);
	Battle->OnAbilityStarted.AddUObject(this, &UDungeonBattleAudioSubsystem::HandleAbilityStarted);
	Battle->OnUnitDamaged.AddUObject(this, &UDungeonBattleAudioSubsystem::HandleUnitDamaged);
	Battle->OnObjectDamaged.AddUObject(this, &UDungeonBattleAudioSubsystem::HandleObjectDamaged);
}

void UDungeonBattleAudioSubsystem::Deinitialize()
{
	if (Battle)
	{
		Battle->OnBattleStarted.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleBattleStarted);
		Battle->OnFloorTransitionRequested.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleTransition);
		Battle->OnPhaseChanged.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandlePhaseChanged);
		Battle->OnUnitSpawned.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleUnitSpawned);
		Battle->OnWaveChanged.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleWaveChanged);
		Battle->OnUnitDied.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleUnitDied);
		Battle->OnObjectChanged.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleObjectChanged);
		Battle->OnScenarioChanged.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleScenarioChanged);
		Battle->OnSpawnQueueChanged.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleSpawnQueueChanged);
		Battle->OnIntentsChanged.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleIntentsChanged);
		Battle->OnHeroEvacuated.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleHeroEvacuated);
		Battle->OnAbilityUsed.RemoveDynamic(this, &UDungeonBattleAudioSubsystem::HandleAbilityUsed);
		Battle->OnUnitWalked.RemoveAll(this);
		Battle->OnAbilityStarted.RemoveAll(this);
		Battle->OnUnitDamaged.RemoveAll(this);
		Battle->OnObjectDamaged.RemoveAll(this);
	}
	SetScene(EDungeonAudioScene::Silent);
	Battle = nullptr;
	Super::Deinitialize();
}

bool UDungeonBattleAudioSubsystem::CanPlay() const
{
	return Battle && !Battle->IsRestoringSave();
}

void UDungeonBattleAudioSubsystem::Play(EDungeonSound Sound)
{
	if (!CanPlay()) return;
	OnSoundRequested.Broadcast(Sound);
	UDungeonAudioSubsystem::Play(this, Sound);
}

void UDungeonBattleAudioSubsystem::SetScene(EDungeonAudioScene InScene)
{
	if (Scene == InScene) return;
	Scene = InScene;
	OnSceneRequested.Broadcast(Scene);
	UDungeonAudioSubsystem::SetScene(this, Scene);
}

void UDungeonBattleAudioSubsystem::SyncScene()
{
	if (!Battle) return;
	if (Battle->GetFloorTransitionRequest() == EFloorTransitionRequest::ReturnToTown)
	{
		SetScene(EDungeonAudioScene::Silent);
		return;
	}
	switch (Battle->GetCurrentPhase())
	{
	case EBattlePhase::None:
	case EBattlePhase::Preparation: SetScene(EDungeonAudioScene::Preparation); break;
	case EBattlePhase::Finished: SetScene(EDungeonAudioScene::Result); break;
	default: SetScene(EDungeonAudioScene::Battle); break;
	}
}

void UDungeonBattleAudioSubsystem::HandleTransition(EFloorTransitionRequest Destination)
{
	if (Destination == EFloorTransitionRequest::ReturnToTown) SetScene(EDungeonAudioScene::Silent);
}

void UDungeonBattleAudioSubsystem::HandleBattleStarted()
{
	KnownObjects.Reset();
	AnnouncedSpawns.Reset();
	PreparedMagicTurns.Reset();
	bWaveHasArrival = false;
	bMetalContact = false;
	if (!Battle) return;
	for (const auto& Object : Battle->GetObjects()) KnownObjects.Add(Object.ObjectId, Object);
	for (const auto& Spawn : Battle->GetPendingSpawns()) if (Spawn.bHasAssignedTile) AnnouncedSpawns.Add(Spawn.SpawnId);
	for (const AMonsterUnit* Monster : Battle->GetLivingMonsters())
	{
		if (Monster->HasIntent()) PreparedMagicTurns.Add(Monster->UnitId, Battle->GetTurnNumber());
	}
	bExitOpen = Battle->GetScenario().bForwardExitOpen;
	SyncScene();
}

void UDungeonBattleAudioSubsystem::HandlePhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase)
{
	SyncScene();
}

void UDungeonBattleAudioSubsystem::HandleWalked(ADungeonUnit* Unit)
{
	if (IsValid(Unit) && Unit->IsOnField()) Play(EDungeonSound::Footsteps);
}

bool UDungeonBattleAudioSubsystem::IsMagic(const ADungeonUnit* Unit, int32 AbilityIndex) const
{
	if (!IsValid(Unit) || !Unit->Abilities.IsValidIndex(AbilityIndex)) return false;
	const UAbilityDefinition* Ability = Unit->Abilities[AbilityIndex].Ability.Definition;
	if (!Ability) return false;
	const UHeroProgressionConfig* Progression = Cast<AHeroUnit>(Unit) && Unit->Definition ? Unit->Definition->Progression.Get() : nullptr;
	if (Progression && Progression->ClassId == TEXT("Mage")
		&& Progression->Abilities.ContainsByPredicate([Ability](const FHeroAbilityCatalogEntry& Entry) { return Entry.Ability.Ability == Ability; })) return true;
	return MagicAbilities.ContainsByPredicate([Ability](const TSoftObjectPtr<UAbilityDefinition>& Entry) { return Entry.Get() == Ability; });
}

bool UDungeonBattleAudioSubsystem::UsesMetalContact(const ADungeonUnit* Unit, int32 AbilityIndex) const
{
	if (!IsValid(Unit) || !Unit->Abilities.IsValidIndex(AbilityIndex)) return false;
	const UAbilityDefinition* Ability = Unit->Abilities[AbilityIndex].Ability.Definition;
	if (!Ability) return false;
	const UHeroProgressionConfig* Progression = Cast<AHeroUnit>(Unit) && Unit->Definition ? Unit->Definition->Progression.Get() : nullptr;
	const FHeroAbilityCatalogEntry* Shield = Progression ? Progression->FindAbility(TEXT("ShieldBash")) : nullptr;
	if (Shield && Shield->Ability.Ability == Ability) return true;
	return MetalContactAbilities.ContainsByPredicate([Ability](const TSoftObjectPtr<UAbilityDefinition>& Entry) { return Entry.Get() == Ability; });
}

void UDungeonBattleAudioSubsystem::HandleAbilityStarted(ADungeonUnit* Unit, int32 AbilityIndex)
{
	if (!IsValid(Unit) || !Unit->Abilities.IsValidIndex(AbilityIndex)) return;
	bMetalContact = UsesMetalContact(Unit, AbilityIndex);
	Play(IsMagic(Unit, AbilityIndex) ? EDungeonSound::MagicSpell : EDungeonSound::Swing);
}

void UDungeonBattleAudioSubsystem::HandleUnitDamaged(ADungeonUnit* Unit, int32 Amount, bool bCollision)
{
	// This is shield contact, not a defensive block rule.
	if (IsValid(Unit) && Amount > 0) Play(bMetalContact && !bCollision ? EDungeonSound::Block : EDungeonSound::Impact);
}

void UDungeonBattleAudioSubsystem::HandleObjectDamaged(int32 ObjectId, int32 Amount)
{
	if (Amount > 0) Play(EDungeonSound::ObjectImpact);
}

void UDungeonBattleAudioSubsystem::HandleUnitDied(ADungeonUnit* Unit, ADungeonUnit* Killer)
{
	if (Cast<AHeroUnit>(Unit))
	{
		Play(EDungeonSound::HeroDeath);
		return;
	}
	const auto* Monster = Cast<AMonsterUnit>(Unit);
	const UMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (Definition && UndeadTypes.ContainsByPredicate([Definition](const TSoftObjectPtr<UMonsterDefinition>& Entry) { return Entry.Get() == Definition; })) Play(EDungeonSound::UndeadDeath);
}

void UDungeonBattleAudioSubsystem::HandleUnitSpawned(ADungeonUnit* Unit)
{
	if (CanPlay() && Cast<AMonsterUnit>(Unit)
		&& (Battle->GetCurrentPhase() == EBattlePhase::Preparation || Battle->GetCurrentPhase() == EBattlePhase::WaveSpawn))
	{
		bWaveHasArrival = true;
	}
}

void UDungeonBattleAudioSubsystem::HandleWaveChanged(int32 CurrentWave, int32 TotalWaves)
{
	if (bWaveHasArrival) Play(EDungeonSound::NewWave);
	bWaveHasArrival = false;
}

void UDungeonBattleAudioSubsystem::HandleObjectChanged(int32 ObjectId)
{
	const FObjectiveObjectState* Current = Battle ? Battle->FindObjectById(ObjectId) : nullptr;
	if (!Current) return;
	const FObjectiveObjectState* Previous = KnownObjects.Find(ObjectId);
	const bool bActivated = Previous && ((!Previous->bActivated && Current->bActivated) || (!Previous->bOpened && Current->bOpened));
	KnownObjects.Add(ObjectId, *Current);
	if (bActivated) Play(EDungeonSound::Mark);
}

void UDungeonBattleAudioSubsystem::HandleScenarioChanged()
{
	if (!Battle) return;
	const bool bNowOpen = Battle->GetScenario().bForwardExitOpen;
	const bool bOpened = !bExitOpen && bNowOpen;
	bExitOpen = bNowOpen;
	if (bOpened) Play(EDungeonSound::OpenDungeon);
}

void UDungeonBattleAudioSubsystem::HandleSpawnQueueChanged()
{
	if (!Battle) return;
	bool bNewWarning = false;
	for (const auto& Spawn : Battle->GetPendingSpawns())
	{
		if (Spawn.bHasAssignedTile && !AnnouncedSpawns.Contains(Spawn.SpawnId))
		{
			AnnouncedSpawns.Add(Spawn.SpawnId);
			bNewWarning = true;
		}
	}
	if (bNewWarning && Battle->GetCurrentPhase() != EBattlePhase::Preparation) Play(EDungeonSound::WaveWarning);
}

void UDungeonBattleAudioSubsystem::HandleIntentsChanged()
{
	if (!Battle) return;
	bool bNewMagic = false;
	for (const AMonsterUnit* Monster : Battle->GetLivingMonsters())
	{
		if (!Monster->HasIntent() || !IsMagic(Monster, Monster->Intent.AbilityIndex)) continue;
		const int32* PreparedTurn = PreparedMagicTurns.Find(Monster->UnitId);
		if (!PreparedTurn || *PreparedTurn != Battle->GetTurnNumber())
		{
			PreparedMagicTurns.Add(Monster->UnitId, Battle->GetTurnNumber());
			bNewMagic = true;
		}
	}
	if (bNewMagic) Play(EDungeonSound::MagicPrepare);
}

void UDungeonBattleAudioSubsystem::HandleHeroEvacuated(AHeroUnit* Hero)
{
	if (IsValid(Hero)) Play(EDungeonSound::Evacuation);
}

void UDungeonBattleAudioSubsystem::HandleAbilityUsed(ADungeonUnit* Unit, int32 AbilityIndex, FIntPoint TargetPoint)
{
	bMetalContact = false;
}
