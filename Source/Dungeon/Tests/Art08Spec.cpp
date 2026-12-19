#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityParams.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Core/BattlePlayerController.h"
#include "Data/AbilityDefinition.h"
#include "Data/UnitDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HighResScreenshot.h"
#include "Input/BattleSelectionComponent.h"
#include "Progression/HeroProgressionConfig.h"
#include "ShaderCompiler.h"
#include "UI/AbilityButtonWidget.h"
#include "UI/ExpeditionFlowWidget.h"
#include "UI/HeroCardWidget.h"
#include "UI/HeroPanelWidget.h"
#include "UI/SquadPanelWidget.h"
#include "UI/UnitTooltipWidget.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

namespace Art08
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase& InTest) : Test(InTest) {}

	bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - Start > 120) { Test.AddError(TEXT("Icon capture timeout")); return true; }
		if (Now < Next || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) { return false; }
		Next = Now + 1.;
		if (!Pending.IsEmpty())
		{
			FScreenshotRequest::RequestScreenshot(Pending, true, false);
			Pending.Reset();
			return false;
		}
		if (Stage == 4) { return true; }
		auto* World = GEngine->GameViewport->GetWorld();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		TArray<UUserWidget*> Widgets;
		if (!Battle->IsPlayerTurn())
		{
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UExpeditionFlowWidget::StaticClass());
			if (!Widgets.IsEmpty()) { CastChecked<UExpeditionFlowWidget>(Widgets[0])->HandleAction(EExpeditionUIAction::Depart); }
			return false;
		}
		auto* PC = CastChecked<ABattlePlayerController>(World->GetFirstPlayerController());
		PC->SetActorTickEnabled(false);
		auto* Selection = PC->GetSelection();
		Selection->ClearSelection();
		const TCHAR* Ids[][2] = {{TEXT("ForceSweep"), TEXT("HeavyStrike")}, {TEXT("Hook"), TEXT("PreciseStrike")},
			{TEXT("MagicProjectile"), TEXT("Impulse")}};
		const TCHAR* Roles[] = {TEXT("Minion"), TEXT("Warrior"), TEXT("Mage")};
		const int32 Index = FMath::Min(Stage, 2);
		if (!Test.TestEqual(TEXT("party size"), Battle->GetHeroes().Num(), 3)) { return true; }
		auto* Hero = Battle->GetHeroes()[Index];
		const auto* Catalog = Hero->Definition->Progression.Get();
		// Disposable presentation fixture, including mutually exclusive specialization choices.
		Hero->OpenAbilitySlots = 2;
		Hero->Abilities.SetNum(2);
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const auto* Entry = Catalog->FindAbility(Ids[Index][Slot]);
			if (!Test.TestNotNull(TEXT("catalog entry"), Entry)) { return true; }
			Hero->Abilities[Slot].Ability = FAbilityParams::Resolve(Entry->Ability.Ability, {}, 1);
		}
		if (Stage == 3)
		{
			Hero->TurnState.bHasActed = true;
			Hero->StartCooldown(1, Battle->GetTurnNumber());
			Battle->OnUnitChanged.Broadcast(Hero);
		}
		Selection->SelectHeroFromCard(Hero);
		if (Stage == 2) { Selection->SelectAbility(0); }
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, USquadPanelWidget::StaticClass(), false);
		if (!Test.TestEqual(TEXT("squad panel"), Widgets.Num(), 1)) { return true; }
		const auto& Cards = CastChecked<USquadPanelWidget>(Widgets[0])->GetCards();
		Test.TestEqual(TEXT("squad cards"), Cards.Num(), 3);
		for (UHeroCardWidget* Card : Cards)
		{
			if (!Test.TestNotNull(TEXT("bound hero"), Card->GetHero())) { return true; }
			auto Brush = [Card](FName Name)
			{
				return CastChecked<UImage>(Card->GetWidgetFromName(Name))->GetBrush().GetResourceObject();
			};
			Test.TestTrue(TEXT("class portrait"), Brush(TEXT("ClassIcon")) == Card->GetHero()->Definition->Icon.Get());
			Test.TestEqual(TEXT("move mark"), GetNameSafe(Brush(TEXT("MoveMark"))), FString(TEXT("T_Icon_Move")));
			Test.TestEqual(TEXT("action mark"), GetNameSafe(Brush(TEXT("AbilityMark"))), FString(TEXT("T_Icon_Action")));
		}
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UHeroPanelWidget::StaticClass(), false);
		if (!Test.TestEqual(TEXT("hero panel"), Widgets.Num(), 1)) { return true; }
		const auto& Buttons = CastChecked<UHeroPanelWidget>(Widgets[0])->GetAbilityButtons();
		if (!Test.TestEqual(TEXT("two buttons"), Buttons.Num(), 2)) { return true; }
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const auto Expected = Stage == 3 ? (Slot ? EAbilityButtonState::Cooldown : EAbilityButtonState::Unavailable)
				: Stage == 2 && !Slot ? EAbilityButtonState::Selected : EAbilityButtonState::Available;
			Test.TestEqual(TEXT("button state"), Buttons[Slot]->GetState(), Expected);
			auto* Icon = CastChecked<UImage>(Buttons[Slot]->GetWidgetFromName(TEXT("Icon")));
			Test.TestEqual(TEXT("button brush"), GetNameSafe(Icon->GetBrush().GetResourceObject()), FString(TEXT("T_Icon_")) + Ids[Index][Slot]);
		}
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UUnitTooltipWidget::StaticClass(), false);
		if (!Test.TestEqual(TEXT("unit tooltip"), Widgets.Num(), 1)) { return true; }
		auto* Tooltip = CastChecked<UUnitTooltipWidget>(Widgets[0]);
		ADungeonUnit* Target = Stage == 3 ? Hero : nullptr;
		for (auto Unit : Battle->GetUnits())
		{
			if (Stage != 3 && Unit->Definition->GetName() == FString(TEXT("DA_Monster_Skeleton")) + Roles[Index] + TEXT("_Target"))
			{ Target = Unit; }
		}
		if (!Test.TestNotNull(TEXT("tooltip unit"), Target)) { return true; }
		Tooltip->SetUnit(Target);
		bool bFound = false;
		Tooltip->WidgetTree->ForEachWidget([&](UWidget* Child)
		{
			auto* Image = Cast<UImage>(Child);
			if (Image && Image->IsVisible() && Image->GetBrush().GetResourceObject() == Target->Definition->Icon.Get()) { bFound = true; }
		});
		Test.TestTrue(TEXT("portrait bound to hovered unit"), bFound);
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		Pending = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-08")
			/ FString::Printf(TEXT("%d-%s.png"), FMath::RoundToInt(Size.Y), Stage == 3 ? TEXT("spent") : Roles[Index]);
		++Stage;
		return false;
	}
private:
	FAutomationTestBase& Test;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;
	FString Pending;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArt08, "Dungeon.Art.Icons", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FArt08::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Run in L_Battle -game -DungeonNoSave with rendering."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(Art08::FCapture(*this));
	return true;
}
#endif
