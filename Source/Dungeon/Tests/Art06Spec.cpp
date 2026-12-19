#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/InteractAction.h"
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
		if (Now < Next || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) { return false; }
		Next = Now + 1.5;
		if (!Pending.IsEmpty())
		{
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

		switch (Stage++)
		{
		case 0:
			Capture(TEXT("route"));
			break;
		case 1:
			if (!StartFixture(Battle, Expedition, false)) { return true; }
			Capture(TEXT("closed-cache"));
			break;
		case 2:
			{
				const auto& Seals = Battle.GetScenario().SealIds;
				if (!Interact(Battle, 0, Seals[0]) || !Interact(Battle, 1, Seals[1])
					|| !Interact(Battle, 2, Battle.GetCacheState().ObjectId)) { return true; }
				Capture(TEXT("active"));
			}
			break;
		case 3:
			Battle.EndPlayerTurn();
			Battle.EndPlayerTurn();
			if (!Test.TestTrue(TEXT("forward exit opened"), Battle.GetScenario().bForwardExitOpen)) { return true; }
			Capture(TEXT("open"));
			break;
		case 4:
			if (!StartFixture(Battle, Expedition, false) || !Strike(Battle)) { return true; }
			Test.TestEqual(TEXT("mechanism damaged"), Battle.FindObjectById(2)->Health, 3);
			Capture(TEXT("damaged"));
			break;
		case 5:
			if (!Strike(Battle)) { return true; }
			Test.TestTrue(TEXT("mechanism destroyed"), Battle.FindObjectById(2)->bDestroyed);
			Test.TestFalse(TEXT("forward exit remains closed"), Battle.GetScenario().bForwardExitOpen);
			Capture(TEXT("destroyed"));
			break;
		case 6:
			if (!StartFixture(Battle, Expedition, true)) { return true; }
			Capture(TEXT("source"));
			break;
		case 7:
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
