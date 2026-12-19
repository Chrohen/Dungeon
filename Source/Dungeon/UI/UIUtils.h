#pragma once

#include "CoreMinimal.h"

class UBattleSelectionComponent;
class UBattleSubsystem;
class UImage;
class UWidgetTree;
class UHorizontalBox;
class UTexture2D;
class UUserWidget;

// Общие функции виджетов боя
namespace DungeonUI
{
	inline constexpr int32 ExpeditionFlowZOrder = 1000;
	inline constexpr int32 HeroProgressionZOrder = ExpeditionFlowZOrder + 100;

	// Подсистема боя мира виджета или nullptr
	UBattleSubsystem* GetBattle(const UUserWidget& Widget);

	// Компонент выбора контроллера игрока виджета (ABattlePlayerController::GetSelection) или nullptr
	UBattleSelectionComponent* GetSelection(const UUserWidget& Widget);

	// Показывает текстуру в UImage. Без текстуры (иконки пока временные) картинка скрыта, но место сохраняется
	void SetIcon(UImage* Image, UTexture2D* Texture);
	void AddPortrait(UWidgetTree& Tree, UHorizontalBox& Row, UTexture2D* Texture, float Size, bool bFallen = false);
}
