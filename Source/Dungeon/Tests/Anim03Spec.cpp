#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/Button.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/BattleRulesConfig.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Grid/DungeonGridActor.h"
#include "HighResScreenshot.h"
#include "Save/DungeonSaveGame.h"
#include "UI/BattleResultWidget.h"
#include "UI/ExpeditionFlowWidget.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

namespace Anim03
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase* InTest) : Test(InTest) {}

	bool Update() override
	{
		auto* World = GEngine->GameViewport->GetWorld();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		const double Now = World->GetTimeSeconds();
		if (FPlatformTime::Seconds() - Start > 65) { Test->AddError(TEXT("Timeout")); return true; }
		if (Now < Next) return false;
		auto Shot = [](const TCHAR* Name)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ANIM-03") /
				(FString(Name) + TEXT(".png")), true, false);
		};
		if (Follow && Now >= Begin + FollowTime)
		{
			Shot(Follow);
			Follow = nullptr;
		}
		if (!Stage && !Battle->IsPlayerTurn())
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UExpeditionFlowWidget::StaticClass());
			if (Widgets.Num()) CastChecked<UExpeditionFlowWidget>(Widgets[0])->HandleAction(EExpeditionUIAction::Depart);
			Next = Now + .6;
			return false;
		}
		if (Stage == 0 || Stage == 7)
		{
			FString Error;
			if (!Stage)
			{
				Save.Reset(NewObject<UDungeonSaveGame>());
				if (!Battle->CaptureSave(*Save, Error)) { Test->AddError(Error); return true; }
				for (auto* H : Battle->GetHeroes())
					if (H->Health > HP) { HeroId = H->UnitId; HP = H->Health; }
				if (!Test->TestTrue(TEXT("Durable hero"), HP > 3)) return true;
			}
			// The second queue leaves the minion's tile empty and kills the last hero before the mage.
			for (auto& Unit : Save->Units)
			{
				if (Unit.UnitId == HeroId) Unit.GridPosition = FIntPoint(3,6);
				if (Unit.Team != EUnitTeam::Monster) continue;
				const int32 Order = Unit.Health == 1 ? 1 : Unit.Health == 3 ? 2 : 3;
				Unit.GridPosition = Order == 1 ? FIntPoint(3,7) : Order == 2 ? FIntPoint(3,5) : FIntPoint(7,4);
				const FIntPoint Target = Order == 3 ? FIntPoint(4,4) : Stage && Order == 1 ? FIntPoint(2,7) : FIntPoint(3,6);
				Unit.Intent.bActive = true;
				Unit.Intent.Order = Order;
				Unit.Intent.AbilityIndex = 0;
				Unit.Intent.SelectedOffset = Target - Unit.GridPosition;
				Unit.Intent.Direction = FAbilityRules::GetDirection(Unit.GridPosition, Target);
			}
			if (!Battle->RestoreSave(*Save, Battle->GetGrid(), Error)) { Test->AddError(Error); return true; }
			if (!Test->TestEqual(TEXT("Threats"), Battle->GetIntentViews().Num(), 3)) return true;
			for (auto* M : Battle->GetLivingMonsters()) Actors[M->Intent.Order-1] = M;
			for (auto* H : Battle->GetHeroes())
			{
				if (H->UnitId == HeroId) Hero = H;
				else if (Stage) { H->SetHealth(0); H->MarkDead(); Battle->OnUnitChanged.Broadcast(H); }
			}
			if (Stage) Hero->SetHealth(1);
			Next = Now + .8;
			++Stage;
			return false;
		}
		auto ObjectHP = [&]() { return Battle->FindObjectById(2)->Health; };
		auto Check = [&](int32 Index, const TCHAR* Clip, int32 ExpectedHP, int32 Mechanism)
		{
			auto* M = Actors[Index].Get();
			auto* Node = M->Mesh->GetSingleNodeInstance();
			Test->TestEqual(TEXT("Contact"), GetNameSafe(Node ? Node->GetCurrentAsset() : nullptr), FString(Clip));
			Test->TestEqual(TEXT("Hero"), Hero->Health, ExpectedHP);
			Test->TestEqual(TEXT("Mechanism"), ObjectHP(), Mechanism);
			Test->AddInfo(FString::Printf(TEXT("%s +%.3fs HP %d object %d"), Clip, Now - Begin, Hero->Health, ObjectHP()));
		};
		if (Stage == 1 || Stage == 8)
		{
			for (const auto& View : Battle->GetIntentViews())
			{
				const auto Direction = Battle->GetGrid()->GridToWorld(View.Cast.TargetPoint) - Battle->GetGrid()->GridToWorld(View.Cast.SourcePosition);
				Test->TestTrue(TEXT("Ready"), Actors[View.Order-1]->Mesh->GetRightVector().Dot(Direction.GetSafeNormal()) > .99);
			}
			Shot(Stage == 1 ? TEXT("ready") : TEXT("empty"));
			Next = Now + .2;
			++Stage;
			return false;
		}
		if (Stage == 2 || Stage == 9)
		{
			Begin = Now;
			Battle->EndPlayerTurn();
			Check(0, TEXT("AS_Hero_PreciseStrike"), Stage == 2 ? HP-1 : 1, 6);
			Shot(Stage == 2 ? TEXT("minion") : TEXT("miss"));
			if (Stage == 2) { Follow = TEXT("minion-swing"); FollowTime = .12; }
			++Stage;
			return false;
		}
		if (Stage == 3 || Stage == 10)
		{
			if (Actors[1]->HasIntent()) return false;
			Check(1, TEXT("AS_Hero_HeavyStrike"), Stage == 3 ? HP-3 : 0, 6);
			if (Stage == 10)
			{
				Test->TestTrue(TEXT("Stopped"), Battle->IsBattleOver() && !Actors[2]->HasIntent());
				Next = Now + .85;
				Stage = 11;
			}
			else { Shot(TEXT("warrior")); Follow = TEXT("warrior-swing"); FollowTime = .52; Stage = 4; }
			return false;
		}
		if (Stage == 4)
		{
			if (Actors[2]->HasIntent()) return false;
			Check(2, TEXT("AS_Hero_MagicProjectile"), HP-3, 5);
			Shot(TEXT("mage"));
			Follow = TEXT("mage-cast");
			FollowTime = .92;
			Stage = 5;
			return false;
		}
		if (Stage == 5)
		{
			if (Battle->GetCurrentPhase() == EBattlePhase::ResolveIntents) return false;
			const float Budget = Battle->GetRules().MonsterActionDelay * 3;
			Test->AddInfo(FString::Printf(TEXT("Phase %.3fs budget %.3fs"), Now-Begin, Budget));
			Test->TestTrue(TEXT("Phase duration"), FMath::Abs(Now-Begin-Budget) < .18);
			Stage = 6;
			return false;
		}
		if (Stage == 6)
		{
			if (Battle->IsPlayerTurn()) Stage = 7;
			return false;
		}
		if (Stage == 11)
		{
			Test->TestEqual(TEXT("No late attack"), ObjectHP(), 6);
			Shot(TEXT("result"));
			Stage = 12;
			Next = Now + .2;
			return false;
		}
		TArray<UUserWidget*> Results;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Results, UBattleResultWidget::StaticClass(), false);
		for (auto* Result : Results)
		{
			if (!Result->IsVisible()) continue;
			auto* Button = Cast<UButton>(Result->GetWidgetFromName(TEXT("PrimaryButton")));
			if (!Test->TestTrue(TEXT("Result input"), Button && Button->IsVisible() && Button->GetIsEnabled())) return true;
			Button->OnClicked.Broadcast();
			Test->TestEqual(TEXT("Return to town"), World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>()->GetExpedition().Phase, EExpeditionPhase::Town);
			return true;
		}
		Test->AddError(TEXT("No result panel"));
		return true;
	}
private:
	FAutomationTestBase* Test;
	TStrongObjectPtr<UDungeonSaveGame> Save;
	TWeakObjectPtr<AHeroUnit> Hero;
	TWeakObjectPtr<AMonsterUnit> Actors[3];
	int32 Stage = 0, HP = 0, HeroId = INDEX_NONE;
	const TCHAR* Follow = nullptr;
	double FollowTime = 0;
	double Start = FPlatformTime::Seconds(), Next = 0, Begin = 0;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnim03, "Dungeon.Art.MonsterActions", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FAnim03::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave"))) return false;
	ADD_LATENT_AUTOMATION_COMMAND(Anim03::FCapture(this));
	return true;
}
#endif
