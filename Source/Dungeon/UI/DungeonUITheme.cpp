#include "UI/DungeonUITheme.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "Fonts/CompositeFont.h"
#include "Styling/CoreStyle.h"

namespace
{
FLinearColor RGB(const TCHAR* Hex)
{
	return FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
}

TSharedRef<FCompositeFont> MakeTypeface(const TCHAR* File)
{
	auto Font = MakeShared<FCompositeFont>(NAME_None, FPaths::ProjectContentDir() / TEXT("UI/Fonts") / File,
		EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
	Font->FallbackTypeface.Typeface = FCoreStyle::GetDefaultFont()->DefaultTypeface;
	return Font;
}

// Symmetric 16 px corners, a repeatable stone grain and an empty frame centre.
FSlateBrush PanelLayer(bool bFrame, FLinearColor Tint)
{
	constexpr int32 Size = 64;
	static TWeakObjectPtr<UTexture2D> Layers[2];
	auto& Cached = Layers[bFrame ? 1 : 0];
	if (!Cached.IsValid())
	{
		TArray<FColor> Pixels;
		FRandomStream Noise(29);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const int32 U = FMath::Min(X, Size - 1 - X);
				const int32 V = FMath::Min(Y, Size - 1 - Y);
				const int32 Edge = FMath::Min(U,V);
				const int32 Diamond = FMath::Abs(U-9) + FMath::Abs(V-9);
				const bool bInlay = Diamond == 4 || Diamond <= 1 || (U+V == 12 && Edge >= 3);
				const uint8 Value = bFrame ? (bInlay || Edge == 2 ? 255 : 175) : Noise.RandRange(233,255);
				const bool bVisible = !bFrame || Edge == 2 || Edge == 3 || Edge == 6 || bInlay;
				Pixels.Emplace(Value, Value, Value, bVisible ? 255 : 0);
			}
		}
		UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8, NAME_None,
			MakeArrayView(reinterpret_cast<const uint8*>(Pixels.GetData()), Pixels.Num()*sizeof(FColor)));
		Texture->LODGroup = TEXTUREGROUP_UI;
		Texture->UpdateResource();
		Cached = Texture;
	}
	FSlateBrush Brush;
	Brush.SetResourceObject(Cached.Get());
	Brush.ImageSize = FVector2f(Size,Size);
	Brush.TintColor = Tint;
	Brush.DrawAs = bFrame ? ESlateBrushDrawType::Box : ESlateBrushDrawType::Image;
	Brush.Margin = bFrame ? FMargin(.25f) : FMargin(0);
	if (!bFrame) Brush.Tiling = ESlateBrushTileType::Both;
	return Brush;
}
}

FDungeonUIStyle UDungeonUITheme::DarkFantasy(float ViewportScale)
{
	FDungeonUIStyle S;
	S.Background = RGB(TEXT("191713"));
	S.Panel = RGB(TEXT("28231B"));
	S.Raised = RGB(TEXT("3B3325"));
	S.Border = RGB(TEXT("8D754A"));
	S.Accent = RGB(TEXT("D7B269"));
	S.OnAccent = RGB(TEXT("291E0B"));
	S.Text = RGB(TEXT("F1E8D3"));
	S.Secondary = RGB(TEXT("C4B394"));
	S.HeroHP = RGB(TEXT("83D587"));
	S.MonsterHP = RGB(TEXT("FF8074"));
	S.Threat = RGB(TEXT("FF695A"));
	S.Area = RGB(TEXT("FFAB54"));
	S.Surface = PanelLayer(false, S.Panel);
	S.Frame = PanelLayer(true, S.Border);
	S.SelectionFrame = PanelLayer(true, S.Accent);
	S.PanelPadding = FMargin(32);
	S.ButtonPadding = FMargin(20,8);
	S.Gap = 12;
	S.TransitionSeconds = .14f;

	static const auto Sans = MakeTypeface(TEXT("PTSans.ttf"));
	static const auto Serif = MakeTypeface(TEXT("PTSerif.ttf"));
	const float Scale = ViewportScale > 0 ? ViewportScale : 1.f;
	const auto Points = [Scale](float Design, float Minimum)
	{
		return FMath::Max(Design, Minimum/Scale) * 72.f / FontConstants::RenderDPI;
	};
	S.Body = FSlateFontInfo(Sans, Points(18,14));
	S.Caption = FSlateFontInfo(Sans, Points(16,12));
	S.Heading = FSlateFontInfo(Serif, Points(27,20));
	S.MinButtonSize = FMath::Max(52.f, FMath::CeilToFloat(44.f/Scale));

	auto Button = [&S](FLinearColor Fill, FLinearColor Label)
	{
		FButtonStyle Style;
		Style.SetNormal(FSlateRoundedBoxBrush(Fill, 4.f, S.Border, 1.f))
			.SetHovered(FSlateRoundedBoxBrush((Fill*1.16f).CopyWithNewOpacity(1.f), 4.f, S.Accent, 2.f))
			.SetPressed(FSlateRoundedBoxBrush((Fill*.8f).CopyWithNewOpacity(1.f), 4.f, S.Accent, 2.f))
			.SetDisabled(FSlateRoundedBoxBrush(S.Panel, 4.f, S.Border, 1.f))
			.SetNormalForeground(Label).SetHoveredForeground(Label).SetPressedForeground(Label)
			.SetDisabledForeground(S.Secondary)
			.SetNormalPadding(S.ButtonPadding).SetPressedPadding(S.ButtonPadding);
		return Style;
	};
	S.Primary = Button(S.Accent, S.OnAccent);
	S.Standard = Button(S.Raised, S.Text);
	return S;
}
