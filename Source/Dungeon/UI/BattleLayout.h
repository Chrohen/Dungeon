#pragma once

#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "UI/DungeonControls.h"

namespace BattleLayout
{
	constexpr float CommandHeight = 116.f;

	// Before the first viewport resize UE may report a scale for the loading window.
	inline FDungeonUIStyle Style(const UWidget& Widget)
	{
		return UDungeonUITheme::DarkFantasy(FMath::Max(2.f / 3.f, UWidgetLayoutLibrary::GetViewportScale(&Widget)));
	}

	inline UCanvasPanelSlot* Place(UCanvasPanel& Canvas, UWidget* Child, FVector2D Anchor, FVector2D Offset)
	{
		Child->RemoveFromParent();
		auto* Position = Canvas.AddChildToCanvas(Child);
		Position->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		Position->SetAlignment(Anchor);
		Position->SetPosition(Offset);
		Position->SetAutoSize(true);
		return Position;
	}

	inline UBorder* Frame(UWidgetTree& Tree, UWidget* Content, FMargin Padding)
	{
		auto* Surface = DungeonUI::MakePanel(Tree, Content, UWidgetLayoutLibrary::GetViewportScale(Content));
		CastChecked<UBorder>(Surface->GetContent())->SetPadding(Padding);
		return Surface;
	}
}
