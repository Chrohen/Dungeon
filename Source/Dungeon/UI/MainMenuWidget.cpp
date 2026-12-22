#include "UI/MainMenuWidget.h"

#include "Audio/DungeonAudioSubsystem.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Core/DungeonMenuPlayerController.h"
#include "InputCoreTypes.h"
#include "UI/MenuSettingsWidget.h"

#include "UI/DungeonUITheme.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Brushes/SlateRoundedBoxBrush.h"

namespace
{
void StyleMenu(UUserWidget& Menu, const FDungeonUIStyle& Theme)
{
	Menu.WidgetTree->ForEachWidget([&](UWidget* Widget)
	{
		if (auto* Border = Cast<UBorder>(Widget))
		{
			if (Border->GetName().EndsWith(TEXT("Card")))
			{
				Border->SetBrush(FSlateRoundedBoxBrush(Theme.Raised, 4.f, Theme.Border, 1.f));
				Border->SetBrushColor(FLinearColor::White);
			}
			else if (Border->GetName().EndsWith(TEXT("Background")))
			{
				Border->SetBrush(Theme.Surface);
				Border->SetBrushColor(FLinearColor::White);
			}
		}
		else if (auto* Button = Cast<UButton>(Widget))
		{
			Button->SetStyle(Theme.Standard);
			Button->SetBackgroundColor(FLinearColor::White);
			Button->SetColorAndOpacity(FLinearColor::White);
		}
		else if (auto* Label = Cast<UTextBlock>(Widget))
		{
			const bool bTitle = Label->GetName().EndsWith(TEXT("Title"));
			Label->SetFont(bTitle ? Theme.Heading : Theme.Body);
			Label->SetColorAndOpacity(Cast<UButton>(Label->GetParent()) ? FSlateColor::UseForeground()
				: FSlateColor(bTitle ? Theme.Accent : Theme.Text));
		}
	});
}
}

void UMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	NewGameButton->OnClicked.AddUniqueDynamic(this, &UMainMenuWidget::OnNewGameClicked);
	ContinueButton->OnClicked.AddUniqueDynamic(this, &UMainMenuWidget::OnContinueClicked);
	SettingsButton->OnClicked.AddUniqueDynamic(this, &UMainMenuWidget::ShowSettings);
	QuitButton->OnClicked.AddUniqueDynamic(this, &UMainMenuWidget::OnQuitClicked);
	ConfirmNewGameButton->OnClicked.AddUniqueDynamic(this, &UMainMenuWidget::OnConfirmNewGameClicked);
	CancelNewGameButton->OnClicked.AddUniqueDynamic(this, &UMainMenuWidget::OnCancelNewGameClicked);
	SettingsPanel->OnClosed.AddUniqueDynamic(this, &UMainMenuWidget::OnSettingsClosed);
}

void UMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	const auto Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	StyleMenu(*this, Theme);
	StyleMenu(*SettingsPanel, Theme);
	ConfirmNewGameButton->SetStyle(Theme.Primary);
	ShowMainMenu();
}

void UMainMenuWidget::RefreshMenu()
{
	ADungeonMenuPlayerController* Controller = GetOwningPlayer<ADungeonMenuPlayerController>();
	const bool bCanContinue = Controller != nullptr && Controller->CanContinueGame();
	const auto Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	NewGameButton->SetStyle(bCanContinue ? Theme.Standard : Theme.Primary);
	ContinueButton->SetStyle(bCanContinue ? Theme.Primary : Theme.Standard);
	ContinueButton->SetIsEnabled(bCanContinue);
	const FText Error = Controller != nullptr ? Controller->LastMenuError : FText::GetEmpty();
	StatusText->SetColorAndOpacity(Error.IsEmpty() ? Theme.Secondary : Theme.MonsterHP);
	StatusText->SetText(!Error.IsEmpty() ? Error : (bCanContinue ? FText::GetEmpty()
		: NSLOCTEXT("MainMenu", "NoSave", "Нет доступного сохранения")));
	StatusText->SetVisibility(StatusText->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UMainMenuWidget::FocusDefaultButton()
{
	if (SettingsPanel->GetVisibility() == ESlateVisibility::Visible)
	{
		SettingsPanel->FocusBackButton();
	}
	else if (NewGameConfirmPanel->GetVisibility() == ESlateVisibility::Visible)
	{
		CancelNewGameButton->SetKeyboardFocus();
	}
	else
	{
		(ContinueButton->GetIsEnabled() ? ContinueButton : NewGameButton)->SetKeyboardFocus();
	}
}

void UMainMenuWidget::ShowSettings()
{
	if (SettingsPanel->GetVisibility() != ESlateVisibility::Visible)
	{
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIClick);
	}
	MainPanel->SetVisibility(ESlateVisibility::Collapsed);
	NewGameConfirmPanel->SetVisibility(ESlateVisibility::Collapsed);
	SettingsPanel->RefreshVolumes();
	SettingsPanel->SetVisibility(ESlateVisibility::Visible);
	SettingsPanel->FocusBackButton();
}

void UMainMenuWidget::ShowMainMenu()
{
	MainPanel->SetVisibility(ESlateVisibility::Visible);
	SettingsPanel->SetVisibility(ESlateVisibility::Collapsed);
	NewGameConfirmPanel->SetVisibility(ESlateVisibility::Collapsed);
	RefreshMenu();
	FocusDefaultButton();
}

void UMainMenuWidget::OnSettingsClosed()
{
	ShowMainMenu();
	SettingsButton->SetKeyboardFocus();
}

void UMainMenuWidget::OnNewGameClicked()
{
	ADungeonMenuPlayerController* Controller = GetOwningPlayer<ADungeonMenuPlayerController>();
	if (Controller == nullptr) return;
	if (Controller->HasExistingSave())
	{
		MainPanel->SetVisibility(ESlateVisibility::Collapsed);
		NewGameConfirmPanel->SetVisibility(ESlateVisibility::Visible);
		CancelNewGameButton->SetKeyboardFocus();
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIClick);
		return;
	}
	Controller->StartNewGame();
	UDungeonAudioSubsystem::Play(this, Controller->LastMenuError.IsEmpty() ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
}

void UMainMenuWidget::OnContinueClicked()
{
	if (ADungeonMenuPlayerController* Controller = GetOwningPlayer<ADungeonMenuPlayerController>())
	{
		Controller->ContinueGame();
		UDungeonAudioSubsystem::Play(this, Controller->LastMenuError.IsEmpty() ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
	}
}

void UMainMenuWidget::OnQuitClicked()
{
	if (ADungeonMenuPlayerController* Controller = GetOwningPlayer<ADungeonMenuPlayerController>())
	{
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIConfirm);
		Controller->QuitGame();
	}
}

void UMainMenuWidget::OnConfirmNewGameClicked()
{
	if (ADungeonMenuPlayerController* Controller = GetOwningPlayer<ADungeonMenuPlayerController>())
	{
		Controller->StartNewGame();
		UDungeonAudioSubsystem::Play(this, Controller->LastMenuError.IsEmpty() ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		// Restore the main panel if travel fails before it starts.
		ShowMainMenu();
	}
}

void UMainMenuWidget::OnCancelNewGameClicked()
{
	UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
	ShowMainMenu();
	NewGameButton->SetKeyboardFocus();
}

FReply UMainMenuWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	if (KeyEvent.GetKey() == EKeys::Escape || KeyEvent.GetKey() == EKeys::Gamepad_FaceButton_Right)
	{
		if (NewGameConfirmPanel->GetVisibility() == ESlateVisibility::Visible)
		{
			OnCancelNewGameClicked();
			return FReply::Handled();
		}
		if (SettingsPanel->GetVisibility() == ESlateVisibility::Visible)
		{
			SettingsPanel->CloseSettings();
			return FReply::Handled();
		}
	}
	return Super::NativeOnKeyDown(Geometry, KeyEvent);
}
