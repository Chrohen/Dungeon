#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Battle/BattleSubsystem.h"
#include "Core/BattlePlayerController.h"
#include "Input/BattleSelectionComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridPathfinder.h"
#include "HighResScreenshot.h"
#include "Save/DungeonSaveGame.h"
#include "UI/ExpeditionFlowWidget.h"
#include "Units/DungeonUnit.h"

namespace Anim01
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		auto* World = GEngine->GameViewport->GetWorld();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		if (FPlatformTime::Seconds() - Start > 90) { Test->AddError(TEXT("Timeout")); return true; }
		if (World->GetTimeSeconds() < Next) return false;
		Next = World->GetTimeSeconds() + .95;
		if (!Battle->IsPlayerTurn())
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UExpeditionFlowWidget::StaticClass());
			if (Widgets.Num()) CastChecked<UExpeditionFlowWidget>(Widgets[0])->HandleAction(EExpeditionUIAction::Depart);
			return false;
		}
		auto* Grid = Battle->GetGrid();
		auto* PC = CastChecked<ABattlePlayerController>(World->GetFirstPlayerController());
		if (Stage == 5)
		{
			auto* Save = NewObject<UDungeonSaveGame>();
			FString Error;
			if (!Battle->CaptureSave(*Save, Error) || !Battle->RestoreSave(*Save, Grid, Error))
				Test->AddError(TEXT("Reload ") + Error);
		}
		auto Shot = [](const TCHAR* Name)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ANIM-01") /
				(FString(Name) + TEXT(".png")), true, false);
		};
		if (Stage == 0)
		{
			Shot(TEXT("idle"));
			++Stage;
			return false;
		}
		TSet<UClass*> Classes;
		for (auto Unit : Battle->GetUnits())
		{
			Classes.Add(Unit->GetClass());
			auto* Mesh = Unit->Mesh.Get();
			const auto Tile = Unit->GridPosition;
			const auto Floor = Grid->GridToWorld(Tile);
			auto Clip = [&]()
			{
				auto* Instance = Mesh->GetSingleNodeInstance();
				return GetNameSafe(Instance ? Instance->GetCurrentAsset() : nullptr);
			};
			if (Stage == 1 || Stage == 3)
			{
				Test->TestTrue(TEXT("Rig"), Mesh->GetBoneIndex(TEXT("root")) == 0 &&
					Mesh->DoesSocketExist(TEXT("handslot_r")) && Mesh->DoesSocketExist(TEXT("handslot_l")));
				FPathQuery Query;
				Query.Origin = Tile;
				Query.MovePoints = 10;
				Query.Team = Unit->Team;
				const auto Area = FGridPathfinder::ComputeReachable(Grid->GetModel(), Query);
				TArray<FIntPoint> Steps;
				bool Found = false;
				for (auto Dest : Area.GetDestinations())
				{
					if (!FGridPathfinder::BuildPath(Area, Dest, Steps)) continue;
					if (Stage == 1 ? Steps.Num() == 1 : (Steps.Num() == 2 && Tile.X != Dest.X && Tile.Y != Dest.Y))
					{
						Found = true;
						break;
					}
				}
				if (!Test->TestTrue(Unit->GetName(), Found)) return true;
				TArray<FVector> Points;
				for (int32 I = Steps.Num()-1; I >= 0; --I) Points.Add(Grid->GridToWorld(Steps[I]));
				Points.Add(Floor);
				const int32 HP = Unit->Health;
				for (bool Skip : {true, false})
				{
					if (!Battle->MoveUnitInternal(Unit, Steps.Last()) || !Battle->MoveUnitInternal(Unit, Tile))
					{
						Test->AddError(TEXT("Staging failed")); return true;
					}
					Unit->PlayPath(Points);
					Test->TestEqual(TEXT("Walk"), Clip(), FString(TEXT("AS_Hero_Walking_A")));
					if (Skip) Unit->FinishPresentation();
					Test->TestTrue(TEXT("State"), Unit->GridPosition == Tile && Battle->IsUnitOnField(Unit) &&
						Unit->Health == HP && Battle->IsPlayerTurn() && PC->Selection->GetState() != ESelectionState::Locked &&
						!Grid->GetModel().IsOccupied(Steps.Last()) &&
						Mesh->GetComponentLocation().Equals(Skip ? Floor : Points[0], .1));
				}
				Next = World->GetTimeSeconds() + (Stage == 1 ? .16 : .43);
			}
			else if (Stage == 2 || Stage == 4)
			{
				const double Toe = FMath::Min(Mesh->GetSocketLocation(TEXT("toes_l")).Z, Mesh->GetSocketLocation(TEXT("toes_r")).Z) - Floor.Z;
				Test->AddInfo(FString::Printf(TEXT("%s toe %.2f yaw %.1f"), *Unit->GetName(), Toe, Mesh->GetComponentRotation().Yaw));
				Test->TestTrue(TEXT("Support"), FMath::Abs(Toe) < 6 && !Mesh->GetComponentLocation().Equals(Floor,.1));
			}
			else if (Stage == 5 || Stage == 7)
			{
				Test->TestTrue(TEXT("Rest"), Clip() == TEXT("AS_Hero_Idle_A") && Mesh->GetComponentLocation().Equals(Floor,.1));
				if (Stage == 5)
				{
					// Allow a nonlethal hit on the one-HP minion in this disposable world.
					if (Unit->Health == 1)
					{
						Unit->ProgressionMaxHealth = 2;
						Unit->SetHealth(2);
					}
					Unit->SetHealth(Unit->Health-1);
					Next = World->GetTimeSeconds() + .2;
				}
				else
				{
					Unit->MarkDead(true);
					Next = World->GetTimeSeconds() + .55;
				}
			}
			else if (Stage == 6) Test->TestEqual(TEXT("Hit"), Clip(), FString(TEXT("AS_Hero_Hit_A")));
			else if (Stage == 8) Test->TestEqual(TEXT("Death"), Clip(), FString(TEXT("AS_Hero_Death_A")));
			else if (Stage == 9) Test->TestTrue(TEXT("Hidden"), Unit->IsHidden());
		}
		Test->TestEqual(TEXT("Models"), Classes.Num(), 6);
		if (Stage == 2) Shot(TEXT("walk"));
		if (Stage == 4)
		{
			Shot(TEXT("turn"));
			Next = World->GetTimeSeconds() + .08;
		}
		if (Stage == 6) Shot(TEXT("hit"));
		if (Stage == 8) Shot(TEXT("death"));
		return ++Stage > 9;
	}
private:
	FAutomationTestBase* Test;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnim01, "Dungeon.Art.UnitAnimation", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FAnim01::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave"))) return false;
	ADD_LATENT_AUTOMATION_COMMAND(Anim01::FCapture(this));
	return true;
}
#endif
