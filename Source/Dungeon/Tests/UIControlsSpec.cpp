#if WITH_DEV_AUTOMATION_TESTS
#include "UI/DungeonControls.h"
#include "UI/UIUtils.h"
#include "UI/AbilityButtonWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HighResScreenshot.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Layout/SBorder.h"

namespace
{
class FControlsPreview : public IAutomationLatentCommand
{
	FAutomationTestBase& Test;
	TStrongObjectPtr<UWidgetTree> Tree;
	TSharedPtr<SWidget> Root;
	TArray<UDungeonButtonHost*> Hosts;
	int32 Step = 0;

	void Build(UGameViewportClient& View)
	{
		UWorld* World = View.GetWorld();
		auto Class = LoadClass<UAbilityButtonWidget>(nullptr, TEXT("/Game/UI/WBP_AbilityButton.WBP_AbilityButton_C"));
		auto* Ability = CreateWidget<UAbilityButtonWidget>(World, Class);
		if (Ability)
		{
			Test.TestNotNull(TEXT("Button"), Cast<UButton>(Ability->GetWidgetFromName(TEXT("Button"))));
			Test.TestNotNull(TEXT("Icon"), Cast<UImage>(Ability->GetWidgetFromName(TEXT("Icon"))));
			Test.TestNotNull(TEXT("Cooldown"), Cast<UTextBlock>(Ability->GetWidgetFromName(TEXT("CooldownText"))));
			Test.TestNotNull(TEXT("Selected frame"), Ability->GetWidgetFromName(TEXT("SelectedFrame")));
			Test.TestNotNull(TEXT("Ability wrapper"), Cast<UDungeonButtonHost>(Ability->WidgetTree->RootWidget));
		}
		else
		{
			Test.AddError(TEXT("Cannot create WBP_AbilityButton"));
			return;
		}

		Tree.Reset(NewObject<UWidgetTree>(Ability));
		const float DPI = UWidgetLayoutLibrary::GetViewportScale(World);
		const auto Theme = UDungeonUITheme::DarkFantasy(DPI);
		auto* Rows = Tree->ConstructWidget<UVerticalBox>();
		Tree->RootWidget = DungeonUI::MakePanel(*Tree, Rows, DPI);
		auto* Icon = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Art/Icons/T_Icon_Move.T_Icon_Move"));
		Test.TestNotNull(TEXT("Move icon"), Icon);
		const TCHAR* Names[] = {TEXT("Normal"), TEXT("Hovered"), TEXT("Pressed"), TEXT("Focused"),
			TEXT("Selected"), TEXT("Selected + Hovered + Focused"), TEXT("Disabled"), TEXT("Busy")};
		for (int32 i = 0; i < UE_ARRAY_COUNT(Names); ++i)
		{
			auto* Row = Tree->ConstructWidget<UHorizontalBox>();
			Rows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,6));
			auto* Label = Tree->ConstructWidget<UTextBlock>();
			Label->SetText(FText::FromString(Names[i]));
			Label->SetFont(Theme.Body);
			Label->SetColorAndOpacity(Theme.Secondary);
			auto* Box = Tree->ConstructWidget<USizeBox>();
			Box->SetWidthOverride(340);
			Box->SetContent(Label);
			Row->AddChildToHorizontalBox(Box)->SetVerticalAlignment(VAlign_Center);
			for (bool Primary : {false, true})
			{
				auto* Host = Tree->ConstructWidget<UDungeonButtonHost>();
				Hosts.Add(Host);
				auto* Button = Tree->ConstructWidget<UButton>();
				Host->SetContent(Button);
				Host->AttachButton(Button, Primary);
				auto* Content = Tree->ConstructWidget<UHorizontalBox>();
				Button->SetContent(Content);
				DungeonUI::AddPortrait(*Tree, *Content, Icon, 28);
				auto* Text = Tree->ConstructWidget<UTextBlock>();
				Text->SetText(FText::FromString(Primary ? TEXT("Отправиться") : TEXT("В отряд")));
				Text->SetFont(Theme.Body);
				Text->SetColorAndOpacity(FSlateColor::UseForeground());
				Content->AddChildToHorizontalBox(Text)->SetVerticalAlignment(VAlign_Center);
				Button->SetIsEnabled(i != 6);
				Host->PreviewHover = i == 1 || i == 2 || i == 5;
				Host->PreviewPress = i == 2;
				Host->PreviewFocus = i == 3 || i == 5;
				Host->bSelected = i == 4 || i == 5;
				Host->bBusy = i == 7;
				auto* Width = Tree->ConstructWidget<USizeBox>();
				Width->SetWidthOverride(260);
				Width->SetContent(Host);
				Row->AddChildToHorizontalBox(Width)->SetPadding(FMargin(10,0));
			}
		}
		Root = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(Theme.Background).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[Tree->RootWidget->TakeWidget()];
		View.AddViewportWidgetContent(Root.ToSharedRef(), 9999);
	}

	void Click(int32 Index, FKey Key)
	{
		auto& App = FSlateApplication::Get();
		const FGeometry& Geo = Hosts[Index]->GetCachedGeometry();
		const FVector2D Pos = Geo.LocalToAbsolute(Geo.GetLocalSize() * .5f);
		auto Path = App.LocateWindowUnderMouse(Pos, App.GetInteractiveTopLevelWindows());
		if (!Test.TestTrue(TEXT("Hit outer host"), Path.ContainsWidget(Hosts[Index]->GetCachedWidget().Get()))) return;
		const TSet<FKey> Keys{Key}, None;
		const FPointerEvent Down(0, Pos, Pos, Keys, Key, 0.f, FModifierKeysState());
		const FPointerEvent Up(0, Pos, Pos, None, Key, 0.f, FModifierKeysState());
		App.RoutePointerMoveEvent(Path, Up, false);
		Test.TestTrue(TEXT("Down consumed"), App.RoutePointerDownEvent(Path, Down).IsEventHandled());
		Test.TestTrue(TEXT("Up consumed"), App.RoutePointerUpEvent(Path, Up).IsEventHandled());
	}

public:
	explicit FControlsPreview(FAutomationTestBase& InTest) : Test(InTest) {}
	virtual bool Update() override
	{
		auto& View = *GEngine->GameViewport;
		if (++Step == 1) Build(View);
		if (!Root) return true;
		if (Step == 25)
		{
			const FVector2D Size = Hosts[0]->GetCachedGeometry().GetAbsoluteSize();
			Test.TestTrue(TEXT("Minimum height"), Size.Y >= 44);
			for (const auto* Host : Hosts)
				Test.TestTrue(TEXT("Stable geometry"), Size.Equals(Host->GetCachedGeometry().GetAbsoluteSize(), .1));
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots/UI2/Controls.png"), true, false);
		}
		if (Step < 32 || FScreenshotRequest::IsScreenshotRequested()) return false;
		for (int32 Index : {12,14,0})
		{
			Click(Index, EKeys::RightMouseButton);
			Click(Index, EKeys::LeftMouseButton);
		}
		Test.TestTrue(TEXT("Mouse focus"), Hosts[0]->GetContent()->HasKeyboardFocus());
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Tab, FModifierKeysState(), 0, false, 0, 0));
		Test.TestTrue(TEXT("Tab moved focus"), Hosts[1]->GetContent()->HasKeyboardFocus());
		View.RemoveViewportWidgetContent(Root.ToSharedRef());
		return true;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDungeonControlsCapture, "Dungeon.UI.Controls.Preview",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FDungeonControlsCapture::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FParse::Param(FCommandLine::Get(),TEXT("DungeonNoSave"))) return false;
	ADD_LATENT_AUTOMATION_COMMAND(FControlsPreview(*this));
	return true;
}
#endif
