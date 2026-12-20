#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/InteractAction.h"
#include "Battle/EvacuateAction.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/ScenarioPresentationComponent.h"
#include "Objectives/ObjectiveObject.h"
#include "Save/DungeonSaveGame.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Data/BattlefieldConfig.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "HighResScreenshot.h"
#include "ShaderCompiler.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "UI/ExpeditionFlowWidget.h"
#include "Units/HeroUnit.h"

namespace Art06
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase& InTest) : Test(InTest) {}

	bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - Start > 150) { Test.AddError(TEXT("Scenario capture timed out")); return true; }
		auto* Current = GEngine->GameViewport->GetWorld()->GetSubsystem<UBattleSubsystem>();
		if (WaveCount != INDEX_NONE && Current->GetGrid()->GetScenarioPresentation()->GetCueCount() > WaveCount)
		{
			WaveCount = INDEX_NONE;
			Capture(TEXT("arrival"));
		}
		if (Now < Next || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) { return false; }
		Next = Now + 1.5;
		if (!Pending.IsEmpty())
		{
			if (bMotion)
			{
				FScreenshotRequest::RequestScreenshot(Pending.Replace(TEXT("ART-06"), TEXT("ANIM-04")), true, false);
				bMotion = false;
				return false;
			}
			FScreenshotRequest::RequestScreenshot(Pending, true, false);
			Pending.Reset();
			return false;
		}

		UWorld* World = GEngine->GameViewport->GetWorld();
		auto& Battle = *World->GetSubsystem<UBattleSubsystem>();
		auto& Expedition = *World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
		if (!Initial.IsSet()) { Initial = Expedition.CaptureState(); }
		if (!Battle.IsPlayerTurn())
		{
			TArray<UUserWidget*> Flows;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Flows, UExpeditionFlowWidget::StaticClass());
			if (!Flows.IsEmpty()) { CastChecked<UExpeditionFlowWidget>(Flows[0])->HandleAction(EExpeditionUIAction::Depart); }
			return false;
		}
		if (Stage == 1 && !bCapturedWave)
		{
			if (Battle.GetTurnNumber() < 2) { Battle.EndPlayerTurn(); return false; }
			Test.TestTrue(TEXT("scheduled wave marked on the board"), Battle.GetPendingSpawns().ContainsByPredicate(
				[](const FPendingSpawn& Spawn) { return Spawn.bHasAssignedTile; }));
			Capture(TEXT("warning"));
			bCapturedWave = true;
			return false;
		}

		auto* View = Battle.GetGrid()->GetScenarioPresentation();
		auto Count = [&]()
		{
			int32 Total = View->GetCueCount();
			for (const auto& State : Battle.GetObjects()) { Total += View->FindObject(State.ObjectId)->GetTransitionCount(); }
			return Total;
		};
		const int32 Before = Count();
		switch (Stage++)
		{
		case 0:
			Capture(TEXT("route"));
			break;
		case 1:
			WaveCount = View->GetCueCount();
			Battle.EndPlayerTurn();
			break;
		case 2:
			if (!Test.TestEqual(TEXT("arrival captured"), WaveCount, INDEX_NONE)) return true;
			if (!StartFixture(Battle, Expedition, false)) { return true; }
			Capture(TEXT("closed-cache"));
			break;
		case 3:
			{
				const auto& Seals = Battle.GetScenario().SealIds;
				if (!Interact(Battle, 0, Seals[0]) || !Interact(Battle, 1, Seals[1])
					|| !Interact(Battle, 2, Battle.GetCacheState().ObjectId)) { return true; }
				View->Refresh();
				Test.TestEqual(TEXT("two seals and cache once"), Count() - Before, 3);
				Capture(TEXT("active"));
			}
			break;
		case 4:
			Battle.EndPlayerTurn();
			Battle.EndPlayerTurn();
			if (!Test.TestTrue(TEXT("forward exit opened"), Battle.GetScenario().bForwardExitOpen)) { return true; }
			Test.TestEqual(TEXT("mechanism and exits once"), Count() - Before, 1 + Battle.GetEvacuationState().ExitTiles.Num());
			Capture(TEXT("open"));
			break;
		case 5:
		case 6:
			{
				FString Error;
				auto* Save = NewObject<UDungeonSaveGame>();
				if (!Battle.CaptureSave(*Save, Error)) { Test.AddError(Error); return true; }
				if (Stage == 6)
				{
					// Change the displayed pose before loading the open passage.
					if (!StartFixture(Battle, Expedition, false)) { return true; }
					for (auto& Unit : Save->Units)
						if (Unit.UnitId == Battle.GetHeroes()[0]->UnitId) Unit.GridPosition = Save->Evacuation.ExitTiles[0];
				}
				for (int32 I = 0; I < 2; ++I)
				{
					if (!Battle.RestoreSave(*Save, Battle.GetGrid(), Error)) { Test.AddError(Error); return true; }
					Test.TestEqual(TEXT("zero replays"), Count() - Before, 0);
				}
				if (Stage == 7)
				{
					Capture(TEXT("restored"));
					break;
				}
				auto* Action = NewObject<UEvacuateAction>();
				Action->Unit = Battle.GetHeroes()[0];
				Action->Direction = EEvacuationDirection::Forward;
				Action->bConfirmDirection = true;
				Battle.BuildEvacuationConfirmation(Action->Unit, Action->Direction, Action->Confirmation);
				if (!Test.TestEqual(TEXT("leave"), Battle.TryExecute(Action), EBattleActionResult::Success)) return true;
				Battle.OnHeroEvacuated.Broadcast(CastChecked<AHeroUnit>(Action->Unit.Get()));
				Test.TestEqual(TEXT("one departure"), Count() - Before, 1);
				Capture(TEXT("departure"));
			}
			break;
		case 7:
			if (!StartFixture(Battle, Expedition, false) || !Strike(Battle)) { return true; }
			Test.TestEqual(TEXT("mechanism damaged"), Battle.FindObjectById(2)->Health, 3);
			Test.TestEqual(TEXT("one hit"), Count() - Before, 1);
			Capture(TEXT("damaged"));
			break;
		case 8:
			if (!Strike(Battle)) { return true; }
			Test.TestTrue(TEXT("mechanism destroyed"), Battle.FindObjectById(2)->bDestroyed);
			Test.TestFalse(TEXT("forward exit remains closed"), Battle.GetScenario().bForwardExitOpen);
			Test.TestEqual(TEXT("one collapse"), Count() - Before, 1);
			Capture(TEXT("destroyed"));
			break;
		case 9:
			if (!StartFixture(Battle, Expedition, true)) { return true; }
			Capture(TEXT("source"));
			break;
		case 10:
			for (int32 Round = 0; Round < Battle.GetScenario().ProtectionIntentPhases; ++Round) { Battle.EndPlayerTurn(); }
			Test.TestTrue(TEXT("source protected"), Battle.GetScenario().State == EObjectiveState::Completed);
			Capture(TEXT("source-protected"));
			break;
		default:
			return true;
		}
		return false;
	}

private:
	bool StartFixture(UBattleSubsystem& Battle, UExpeditionSubsystem& Expedition, bool bSource)
	{
		auto* Control = LoadObject<UFloorDefinition>(nullptr, TEXT("/Game/Data/Scenarios/DA_Floor_Passage.DA_Floor_Passage"));
		if (!Test.TestNotNull(TEXT("control floor"), Control)) { return false; }
		auto* Floor = DuplicateObject<UFloorDefinition>(Control, GetTransientPackage());
		Floor->Battlefield = DuplicateObject<UBattlefieldConfig>(Control->Battlefield, Floor);
		Floor->Battlefield->HeroSpawnArea = FGridArea{0, 0, 6, 8};
		Floor->Battlefield->MonsterSpawnArea = FGridArea{6, 0, 2, 8};
		Floor->Battlefield->HeroPlacements[0].Position = {2, 2};
		Floor->Battlefield->HeroPlacements[1].Position = {4, 5};
		Floor->Battlefield->HeroPlacements[2].Position = {5, 2};
		Floor->Waves.Reset();
		Floor->bRequirePreparationConfirmation = false;
		if (bSource)
		{
			Floor->Scenario = DuplicateObject<UScenarioDefinition>(Control->Scenario, Floor);
			Floor->Scenario->Type = EScenarioType::ProtectSource;
			Floor->Scenario->SealIds.Reset();
			Floor->Scenario->MainObjective = FText::FromString(TEXT("Защитить источник"));
			FObjectiveObjectDefinition Source = Floor->Objects.Last();
			Source.Type = EObjectiveObjectType::Source;
			Floor->Objects = {Source};
		}
		FString Error;
		const bool bStarted = Expedition.RestoreState(Initial.GetValue(), Error)
			&& Expedition.StartExpedition(Initial->SelectedHeroIds, *GetDefault<UExpeditionDefinition>(), Error)
			&& Expedition.StartFloor(Battle, Floor, Battle.GetGrid(), Error);
		if (!bStarted) { Test.AddError(Error); }
		return bStarted;
	}

	bool Interact(UBattleSubsystem& Battle, int32 HeroIndex, int32 ObjectId)
	{
		auto* Action = NewObject<UInteractAction>();
		Action->Unit = Battle.GetHeroes()[HeroIndex];
		Action->ObjectId = ObjectId;
		return Test.TestEqual(TEXT("objective interaction"), Battle.TryExecute(Action), EBattleActionResult::Success);
	}

	bool Strike(UBattleSubsystem& Battle)
	{
		// The disposable fixture uses two controlled half-HP strikes through the ability pipeline.
		auto* Attacker = Striker.Get();
		if (!IsValid(Attacker))
		{
			auto* Ability = Definitions.MakeAbility(
				{AbilityTest::MakeDamage(3, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)}, 1, 1);
			Attacker = Battle.SpawnUnit(Definitions.MakeMonsterDefinition(1, 0, {Ability}), {4, 3});
			Striker = Attacker;
		}
		if (!Test.TestNotNull(TEXT("controlled attacker"), Attacker)) { return false; }
		FAbilityCast Cast;
		if (!Test.TestTrue(TEXT("target mechanism"), FAbilityRules::MakeCast(Battle.MakeSimState(), Attacker->UnitId,
			Attacker->GetAbilities()[0].Ability, {4, 4}, Cast))) { return false; }
		Battle.ExecuteAbilityInternal(Attacker, 0, Cast);
		return true;
	}

	void Capture(const TCHAR* Name)
	{
		bMotion = true;
		Next = FPlatformTime::Seconds() + .19;
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		Pending = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-06")
			/ FString::Printf(TEXT("%d-%s.png"), FMath::RoundToInt(Size.Y), Name);
	}

	FAutomationTestBase& Test;
	TOptional<FExpeditionSaveState> Initial;
	FBattleTestWorld Definitions;
	TWeakObjectPtr<ADungeonUnit> Striker;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;
	bool bMotion = false;
	int32 WaveCount = INDEX_NONE;
	bool bCapturedWave = false;
	FString Pending;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArt06, "Dungeon.Art.ScenarioObjects", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FArt06::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Run in L_Battle -game -DungeonNoSave with rendering."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(Art06::FCapture(*this));
	return true;
}
#endif
