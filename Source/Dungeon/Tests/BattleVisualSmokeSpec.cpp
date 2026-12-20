#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/MoveAction.h"
#include "Tests/AbilityTestHelpers.h"
#include "UI/BattleHUDWidget.h"
#include "Components/Button.h"
#include "Battle/EvacuateAction.h"
#include "Core/BattlePlayerController.h"
#include "Data/BattlefieldConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Data/ExpeditionDefinition.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HighResScreenshot.h"
#include "Input/BattleSelectionComponent.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "UI/ExpeditionFlowWidget.h"
#include "ShaderCompiler.h"
#include "Units/HeroUnit.h"

// Opt-in rendered smoke check: run in L_Battle -game -DungeonNoSave.
class FBattleVisualCapture : public IAutomationLatentCommand
{
public:
	explicit FBattleVisualCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	virtual bool Update() override
	{
		if (!PendingCapture.IsEmpty())
		{
			if ((GShaderCompilingManager != nullptr && GShaderCompilingManager->IsCompiling()) || FPlatformTime::Seconds() - LastStep < 2.0) { return false; }
			FScreenshotRequest::RequestScreenshot(PendingCapture, true, false); PendingCapture.Reset(); LastStep = FPlatformTime::Seconds(); return false;
		}
		if (FPlatformTime::Seconds() - LastStep < 2.0) { return false; }
		UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		if (World == nullptr) { Test->AddError(TEXT("No game viewport")); return true; }
		UBattleSubsystem* Battle = World->GetSubsystem<UBattleSubsystem>();
		ABattlePlayerController* PC = Cast<ABattlePlayerController>(World->GetFirstPlayerController());
		UExpeditionSubsystem* Expedition = World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
		if (!bHaveInitial)
		{
			Initial = Expedition->CaptureState();
			if (!Test->TestEqual(TEXT("fresh scenario starts in town"), Initial.Expedition.Phase, EExpeditionPhase::Town)) { return true; }
			bHaveInitial = true;
		}
		// Scenario entry now starts in town, then pauses in Preparation. Exercise
		// both explicit departures before expecting the first player turn.
		if (Stage == 0 && Battle && PC && !Battle->IsPlayerTurn())
		{
			TArray<UUserWidget*> Flows;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Flows, UExpeditionFlowWidget::StaticClass());
			if (!Flows.IsEmpty())
			{
				CastChecked<UExpeditionFlowWidget>(Flows[0])->HandleAction(EExpeditionUIAction::Depart);
				LastStep = FPlatformTime::Seconds();
				if (++Waits > 30) { Test->AddError(TEXT("Town/preparation did not reach PlayerTurn")); return true; }
				return false;
			}
		}
		if (Battle == nullptr || PC == nullptr || (Stage < 3 && !Battle->IsPlayerTurn()))
		{
			if (FPlatformTime::Seconds() - LastStep > 30.0) { Test->AddError(TEXT("PlayerTurn did not start")); return true; }
			return false;
		}
		UBattleSelectionComponent* Selection = PC->GetSelection();
		if (Stage == 0)
		{
			PC->SetActorTickEnabled(false);
			Test->TestEqual(TEXT("scenario loaded with optional cache"), Battle->GetObjects().Num(), Battle->GetCacheState().bExists ? 4 : 3);
			Capture(TEXT("01-scenario"));
		}
		else if (Stage == 1)
		{
			AHeroUnit* Hero = Battle->GetHeroes().Last(); Selection->SelectHeroFromCard(Hero); Selection->SelectAbility(0);
			if (!Test->TestEqual(TEXT("ability aiming"), Selection->GetState(), ESelectionState::Aiming)) { return true; }
			if (!Selection->GetCachedTargetable().IsEmpty())
			{
				FCursorTarget Target; Target.bOnGrid = true; Target.Tile = Selection->GetCachedTargetable().Last(); Selection->HandleHover(Target);
			}
			Capture(TEXT("02-aiming"));
		}
		else if (Stage == 2 && Sample < 4)
		{
			AHeroUnit* Hero = Battle->GetHeroes().Last();
			Selection->ClearSelection();
			if (Sample == 0)
			{
				Original = Hero->Abilities;
				OriginalSlots = Hero->OpenAbilitySlots;
				Hero->OpenAbilitySlots = 2;
				Selection->SelectHeroFromCard(Hero);
				Capture(TEXT("02-empty"));
			}
			else if (Sample == 1)
			{
				Hero->Abilities.SetNum(2);
				Hero->Abilities[1] = Battle->GetHeroes()[0]->Abilities[0];
				auto& Ability = Hero->Abilities[1].Ability;
				Ability.Traits.bChooseDamageOrPush = true;
				Ability.Traits.bChooseAreaSubset = true;
				Ability.Area.Type = EAreaType::Diamond;
				Ability.Area.Size = 1;
				Selection->SelectHeroFromCard(Hero);
				Selection->SelectAbility(1);
				Test->TestEqual(TEXT("second slot aiming"), Selection->GetState(), ESelectionState::Aiming);
				if (Selection->GetCachedTargetable().IsEmpty()) { Test->AddError(TEXT("Missing target")); return true; }
				FCursorTarget Target;
				Target.bOnGrid = true;
				Target.Tile = Selection->GetCachedTargetable()[0];
				Selection->HandleHover(Target);
				Selection->HandleConfirm(Target);
				Test->TestTrue(TEXT("area choices available"), !Selection->GetAbilityChoiceTiles(false).IsEmpty());
				Capture(TEXT("02-options"));
			}
			else if (Sample == 2)
			{
				Hero->MarkActed();
				Hero->Abilities[0].RemainingCooldown = 2;
				Hero->Abilities[1].RemainingCooldown = 1;
				Selection->SelectHeroFromCard(Hero);
				Test->TestTrue(TEXT("movement independent of action"), Hero->CanMove() && !Hero->CanAct());
				Capture(TEXT("02-cooldowns"));
			}
			else
			{
				Hero->Abilities = Original;
				Hero->OpenAbilitySlots = OriginalSlots;
				Hero->ResetTurnState();
				Selection->SelectHeroFromCard(Hero);
				if (!Selection->CanBeginInteraction())
				{
					auto* Move = NewObject<UMoveAction>();
					Move->Unit = Hero;
					for (const auto& Object : Battle->GetObjects())
					{
						if (Object.Type != EObjectiveObjectType::Seal) continue;
						for (FIntPoint Delta : {FIntPoint(1,0), FIntPoint(-1,0), FIntPoint(0,1), FIntPoint(0,-1)})
						{
							Move->Target = Object.Position + Delta;
							if (Move->CanExecute(*Battle) != EBattleActionResult::Success) continue;
							Battle->TryExecute(Move);
							break;
						}
						if (!Hero->CanMove()) break;
					}
				}
				Selection->BeginInteraction();
				if (!Test->TestEqual(TEXT("interaction"), Selection->GetState(), ESelectionState::Interacting)) return true;
				Capture(TEXT("02-interaction"));
			}
			++Sample;
			LastStep = FPlatformTime::Seconds();
			return false;
		}
		else if (Stage == 2)
		{
			if (Selection->GetState() == ESelectionState::Interacting)
			{
				if (Selection->GetCachedTargetable().IsEmpty()) { Test->AddError(TEXT("No seal in reach")); return true; }
				FCursorTarget Target; Target.bOnGrid = true; Target.Tile = Selection->GetCachedTargetable()[0];
				Selection->HandleConfirm(Target);
				if (!Test->TestFalse(TEXT("interaction spent action"), Battle->GetHeroes().Last()->CanAct())) return true;
				Capture(TEXT("02-spent"));
				return false;
			}
			Selection->ClearSelection();
			if (Battle->GetTurnNumber() < 2) { Battle->EndPlayerTurn(); return false; }
			AHeroUnit* Hero = Battle->GetHeroes()[0];
			if (!Battle->GetEvacuationState().EntranceTiles.Contains(Hero->GridPosition))
			{
				UMoveAction* Move = NewObject<UMoveAction>(); Move->Unit = Hero; Move->Target = Battle->GetEvacuationState().EntranceTiles[0]; Battle->TryExecute(Move);
			}
			Selection->SelectHeroFromCard(Hero); Selection->BeginEvacuation();
			FCursorTarget Target; Target.bOnGrid = true; Target.Tile = Hero->GridPosition; Selection->HandleConfirm(Target);
			Test->TestEqual(TEXT("confirmation"), Selection->GetState(), ESelectionState::ConfirmEvacuation);
			TArray<UUserWidget*> Huds;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Huds, UBattleHUDWidget::StaticClass());
			if (Huds.IsEmpty()) { Test->AddError(TEXT("Missing HUD")); return true; }
			EndTurn = CastChecked<UButton>(Huds[0]->GetWidgetFromName(TEXT("EndTurnButton")));
			Test->TestFalse(TEXT("end turn blocked"), EndTurn->GetIsEnabled());
			Capture(TEXT("03-confirmation"));
		}
		else if (Stage == 3)
		{
			if (Selection->GetState() == ESelectionState::ConfirmEvacuation)
			{
				Selection->ConfirmEvacuation(true);
				Test->TestTrue(TEXT("end turn restored"), EndTurn->GetIsEnabled());
				Capture(TEXT("03-evacuated"));
				return false;
			}
			if (!EndTurn.IsValid()) { Test->AddError(TEXT("Missing end turn button")); return true; }
			EndTurn->OnClicked.Broadcast();
		}
		else if (Stage == 4)
		{
			if (!Battle->IsPlayerTurn())
			{
				if (FPlatformTime::Seconds() - LastStep > 30.0) { Test->AddError(TEXT("Wave timeout")); return true; }
				return false;
			}
			Test->TestEqual(TEXT("second wave"), Battle->GetCurrentWave(), 2);
			Capture(TEXT("03-wave"));
		}
		else if (Stage == 5 && Sample < 6)
		{
			if (Sample++ == 4)
			{
				AHeroUnit* Caster = nullptr;
				for (auto* Unit : Battle->GetHeroes()) if (Unit->IsOnField()) { Caster = Unit; break; }
				if (!Caster) { Test->AddError(TEXT("Missing caster")); return true; }
				auto Spell = AbilityTest::MakeTargeting(ETargetingShape::Diamond, 1, 16);
				Spell.Definition = Caster->Abilities[0].Ability.Definition;
				Spell.Effects = { AbilityTest::MakeDamage(9, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects) };
				Caster->Abilities[0].Ability = Spell;
				Selection->SelectHeroFromCard(Caster);
				Selection->SelectAbility(0);
				Mechanism.bOnGrid = true;
				Mechanism.ObjectId = Battle->GetScenario().ProtectedObjectId;
				const auto* Object = Battle->FindObjectById(Mechanism.ObjectId);
				if (!Test->TestNotNull(TEXT("protected mechanism"), Object)) return true;
				Mechanism.Tile = Object->Position;
				Selection->HandleHover(Mechanism);
				FAbilityOutcome Preview;
				Test->TestTrue(TEXT("own attack forecasts failure"), Battle->PreviewAbility(Caster, 0, Mechanism.Tile, Preview, {}) && Preview.WillFailObjective());
				Capture(TEXT("03-threat"));
			}
			else
			{
				Selection->HandleConfirm(Mechanism);
				Test->TestEqual(TEXT("objective failed"), Battle->GetScenario().State, EObjectiveState::Failed);
				Capture(TEXT("03-failure"));
			}
			LastStep = FPlatformTime::Seconds();
			return false;
		}
		else if (Stage >= 5 && Stage <= 7)
		{
			UFloorDefinition* Control = LoadObject<UFloorDefinition>(nullptr, TEXT("/Game/Data/Scenarios/DA_Floor_Passage.DA_Floor_Passage"));
			UFloorDefinition* Fixture = DuplicateObject<UFloorDefinition>(Control, GetTransientPackage());
			Fixture->Battlefield = DuplicateObject<UBattlefieldConfig>(Control->Battlefield, GetTransientPackage());
			Fixture->Battlefield->HeroPlacements.SetNum(1);
			Fixture->Battlefield->HeroSpawnArea = Stage == 5 ? FGridArea{4, 0, 4, 8} : FGridArea{0, 0, 4, 8};
			Fixture->Battlefield->MonsterSpawnArea = Stage == 5 ? FGridArea{0, 0, 4, 8} : FGridArea{4, 0, 4, 8};
			Fixture->Battlefield->HeroPlacements[0].Position = Stage == 5 ? Fixture->ExitTiles[0] : Fixture->EntranceTiles[0];
			Fixture->Scenario = NewObject<UScenarioDefinition>(); Fixture->Scenario->Type = EScenarioType::ProtectSource;
			Fixture->Scenario->ProtectedObjectId = 2; Fixture->Scenario->MainObjective = FText::FromString(TEXT("Защитить источник"));
			Fixture->Objects.Reset(); FObjectiveObjectDefinition Source; Source.ObjectId = 2;
			Source.Type = EObjectiveObjectType::Source; Source.Position = FIntPoint(4, 4); Source.MaxHealth = 6; Fixture->Objects.Add(Source);
			Fixture->Waves.Reset(); Fixture->CacheConfig.Chance = 0.f;
			Fixture->bRequirePreparationConfirmation = false;
			// Each result is an isolated visual fixture, started through the same
			// expedition owner as the real map. Never bypass its floor guard.
			FString Error;
			if (!Expedition->RestoreState(Initial, Error)
				|| !Expedition->StartExpedition({Initial.Heroes[0].HeroId}, *GetDefault<UExpeditionDefinition>(), Error)
				|| !Expedition->StartFloor(*Battle, Fixture, Battle->GetGrid(), Error)) { Test->AddError(Error); return true; }
			AHeroUnit* Hero = Battle->GetHeroes()[0];
			if (Stage == 7)
			{
				// Visual fixture for the death result; no save or production action is emitted.
				Hero->SetHealth(0); Hero->MarkDead(); Battle->CheckBattleEnd();
			}
			else
			{
				if (Stage == 5) { for (int32 Round = 0; Round < 5; ++Round) { Battle->EndPlayerTurn(); } }
				UEvacuateAction* Evacuate = NewObject<UEvacuateAction>(); Evacuate->Unit = Hero;
				Evacuate->Direction = Stage == 5 ? EEvacuationDirection::Forward : EEvacuationDirection::Entrance;
				Evacuate->bConfirmDirection = true; Battle->BuildEvacuationConfirmation(Hero, Evacuate->Direction, Evacuate->Confirmation);
				Test->TestEqual(TEXT("evacuation"), Battle->TryExecute(Evacuate), EBattleActionResult::Success);
			}
			Test->TestEqual(TEXT("finished result"), Battle->GetCurrentPhase(), EBattlePhase::Finished);
			Capture(Stage == 5 ? TEXT("04-victory") : Stage == 6 ? TEXT("05-retreat") : TEXT("06-defeat"));
		}
		else { PC->SetActorTickEnabled(true); return true; }
		++Stage; LastStep = FPlatformTime::Seconds(); return false;
	}
private:
	void Capture(const TCHAR* Name)
	{
		PendingCapture = FPaths::ProjectSavedDir() / TEXT("Screenshots/ScenarioUI") / (FString(Name) + TEXT(".png"));
	}
	FAutomationTestBase* Test;
	TWeakObjectPtr<UButton> EndTurn;
	TArray<FUnitAbilityState> Original;
	FCursorTarget Mechanism;
	int32 Sample = 0, OriginalSlots = 0;
	int32 Stage = 0, Waits = 0;
	double LastStep = FPlatformTime::Seconds();
	FString PendingCapture;
	FExpeditionSaveState Initial;
	bool bHaveInitial = false;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleVisualSmoke, "Dungeon.UI.VisualSmoke", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FBattleVisualSmoke::RunTest(const FString& Parameters)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender()) { AddError(TEXT("Rendered check requires L_Battle -game and a rendering viewport.")); return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FBattleVisualCapture(this));
	return true;
}
#endif
