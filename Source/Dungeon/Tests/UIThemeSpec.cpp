#if WITH_DEV_AUTOMATION_TESTS
#include "UI/DungeonUITheme.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/UserInterfaceSettings.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "UObject/StrongObjectPtr.h"
#include "HighResScreenshot.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDungeonThemeMetrics, "Dungeon.UI.Theme.Metrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDungeonThemeMetrics::RunTest(const FString&)
{
	for (int32 Height : {720,1080,1440})
	{
		const float DPI = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize({Height*16/9,Height});
		const auto Style = UDungeonUITheme::DarkFantasy(DPI);
		const float Pixels = DPI * FontConstants::RenderDPI / 72.f;
		TestTrue(TEXT("Body"), Style.Body.Size * Pixels >= 13.99f);
		TestTrue(TEXT("Caption"), Style.Caption.Size * Pixels >= 11.99f);
		TestTrue(TEXT("Hit area"), Style.MinButtonSize * DPI >= 44.f);
		TestTrue(TEXT("Nine slice"), Style.Frame.DrawAs == ESlateBrushDrawType::Box && Style.Frame.Margin.Left == .25f);
		if (Height == 1080)
		{
			TestTrue(TEXT("Body 1080"), FMath::IsNearlyEqual(Style.Body.Size * Pixels,18.f));
			TestTrue(TEXT("Heading 1080"), FMath::IsNearlyEqual(Style.Heading.Size * Pixels,27.f));
		}
	}
	return true;
}

namespace
{
class FThemePreview : public IAutomationLatentCommand
{
	FDungeonUIStyle Style;
	TStrongObjectPtr<UObject> Surface, Frame;
	TSharedPtr<SWidget> Root;
	TSharedPtr<SButton> Button;
	FAutomationTestBase& Test;
	int32 Step = 0;

	TSharedRef<SWidget> Panel(float Width, const TCHAR* Title, const TCHAR* Name, const TCHAR* HP,
		const TCHAR* Detail, bool bHero)
	{
		auto Row = [this](const TCHAR* Label, const FSlateFontInfo& Font, FLinearColor Color)
		{
			return SNew(STextBlock).Text(FText::FromString(Label)).Font(Font).ColorAndOpacity(Color).WrapTextAt(480);
		};
		return SNew(SBox).WidthOverride(Width)
		[
			SNew(SBorder).BorderImage(&Style.Surface).Padding(0)
			[
				SNew(SBorder).BorderImage(bHero ? &Style.SelectionFrame : &Style.Frame).Padding(Style.PanelPadding)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Row(Title,Style.Heading,Style.Text)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,24,0,0)[Row(Name,Style.Body,Style.Text)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,Style.Gap)[Row(HP,Style.Body,bHero ? Style.HeroHP : Style.MonsterHP)]
					+ SVerticalBox::Slot().AutoHeight()[Row(Detail,Style.Caption,bHero ? Style.Secondary : Style.Threat)]
				]
			]
		];
	}

public:
	explicit FThemePreview(FAutomationTestBase& InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		UGameViewportClient* View = GEngine->GameViewport;
		if (!View || !View->Viewport) return true;
		if (++Step == 1)
		{
			const float DPI = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(View->Viewport->GetSizeXY());
			Style = UDungeonUITheme::DarkFantasy(DPI);
			Surface.Reset(Style.Surface.GetResourceObject());
			Frame.Reset(Style.Frame.GetResourceObject());
			Root = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Style.Background)
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,24)
					[SNew(STextBlock).Text(FText::FromString(TEXT("Отряд   /   Этаж № 3"))).Font(Style.Heading).ColorAndOpacity(Style.Secondary)]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[Panel(610,TEXT("Выбранный герой"),TEXT("Алёна «Серебряная стрела»"),TEXT("Здоровье   17 / 24 HP"),TEXT("Цена найма — 1 250 золотых"),true)]
						+ SHorizontalBox::Slot().AutoWidth().Padding(24,0,0,0)[Panel(420,TEXT("Намерение врага"),TEXT("Скелет-маг"),TEXT("Здоровье   8 / 12 HP"),TEXT("Под ударом!   Урон  3–5"),false)]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,24)
					[SNew(STextBlock).Text(FText::FromString(TEXT("Аа Бб Ёё Йй Щщ Ъъ Ыы Ьь Ээ Юю Яя   ·   0123456789   ₽ € $   «…»   +  /  %   5′ 20″"))).Font(Style.Caption).ColorAndOpacity(Style.Secondary)]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
					[
						SNew(SBox).WidthOverride(240).MinDesiredHeight(Style.MinButtonSize)
						[SAssignNew(Button,SButton).ButtonStyle(&Style.Primary).HAlign(HAlign_Center).VAlign(VAlign_Center)
							[SNew(STextBlock).Text(FText::FromString(TEXT("Продолжить"))).Font(Style.Body).ColorAndOpacity(Style.OnAccent)]]
					]
				];
			View->AddViewportWidgetContent(Root.ToSharedRef(),9999);
		}
		if (Step == 30)
		{
			const FVector2D Size = Button->GetCachedGeometry().GetAbsoluteSize();
			Test.AddInfo(FString::Printf(TEXT("Button %.2f x %.2f px"), Size.X, Size.Y));
			Test.TestTrue(TEXT("Rendered hit area"), Size.X >= 44 && Size.Y >= 44);
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots/UI1/Theme.png"),true,false);
		}
		if (Step < 35 || FScreenshotRequest::IsScreenshotRequested()) return false;
		View->RemoveViewportWidgetContent(Root.ToSharedRef());
		return true;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDungeonThemeCapture, "Dungeon.UI.Theme.Preview",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FDungeonThemeCapture::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FParse::Param(FCommandLine::Get(),TEXT("DungeonNoSave"))) return false;
	ADD_LATENT_AUTOMATION_COMMAND(FThemePreview(*this));
	return true;
}
#endif
