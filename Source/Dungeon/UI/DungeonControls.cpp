#include "UI/DungeonControls.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Button.h"
#include "Widgets/SCompoundWidget.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateRoundedBoxBrush.h"

class SDungeonButtonBoundary : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDungeonButtonBoundary) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, UDungeonButtonHost* Host)
	{
		Owner = Host;
		ChildSlot[Args._Content.Widget];
	}

	virtual bool SupportsKeyboardFocus() const override
	{
		return Owner.IsValid() && Owner->Button && !Owner->Button->GetIsEnabled();
	}

	virtual FVector2D ComputeDesiredSize(float Scale) const override
	{
		const float Min = Owner.IsValid() ? Owner->Theme.MinButtonSize : 0;
		return SCompoundWidget::ComputeDesiredSize(Scale).ComponentMax(FVector2D(Min, Min));
	}

	virtual void Tick(const FGeometry&, double, float Delta) override
	{
		if (!Owner.IsValid()) return;
		const bool Over = IsHovered();
		const bool Focused = HasKeyboardFocus() || (Owner->Button && Owner->Button->HasKeyboardFocus());
		if (Over != WasHovered || Focused != WasFocused || Revision != Owner->Revision)
		{
			if (auto* Service = UDungeonTooltipService::Get(Owner.Get()))
			{
				if (Over || Focused) Service->Request(Owner.Get(), Owner->Hint);
				else Service->Cancel(Owner.Get());
			}
			WasHovered = Over;
			WasFocused = Focused;
			Revision = Owner->Revision;
		}
		if (!Owner->Button) return;
		const UButton& Button = *Owner->Button;
		const bool Active = Button.GetIsEnabled() && !Owner->bBusy;
		const float Speed = 1.f / Owner->Theme.TransitionSeconds;
		bool Hovered = IsHovered(), Pressed = Button.IsPressed(), Focus = Focused;
#if WITH_DEV_AUTOMATION_TESTS
		Hovered |= Owner->PreviewHover;
		Pressed |= Owner->PreviewPress;
		Focus |= Owner->PreviewFocus;
#endif
		const float NextHover = FMath::FInterpConstantTo(Hover, Active && Hovered ? 1.f : 0.f, Delta, Speed);
		const float NextPress = FMath::FInterpConstantTo(Press, Active && Pressed ? 1.f : 0.f, Delta, Speed);
		if (Focus != bFocus || Hover != NextHover || Press != NextPress || Owner->bSelected != bSelected || Owner->bBusy != bBusy)
		{
			bFocus = Focus;
			Hover = NextHover;
			Press = NextPress;
			bSelected = Owner->bSelected;
			bBusy = Owner->bBusy;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Clip,
		FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool Enabled) const override
	{
		Layer = SCompoundWidget::OnPaint(Args, Geo, Clip, Out, Layer, Style, Enabled);
		if (!Owner.IsValid()) return Layer;
		const auto& T = Owner->Theme;
		auto Draw = [&](const FSlateBrush& Brush, float Inset, FLinearColor Color)
		{
			FSlateDrawElement::MakeBox(Out, ++Layer, Geo.ToPaintGeometry(
				Geo.GetLocalSize() - FVector2f(Inset * 2), FSlateLayoutTransform(FVector2f(Inset))),
				&Brush, ESlateDrawEffect::None, Color * Style.GetColorAndOpacityTint());
		};
		if (Hover > 0) Draw(Fill, 0, T.Text.CopyWithNewOpacity(.15f * Hover));
		if (Press > 0) Draw(Fill, 0, FLinearColor(0,0,0,.34f * Press));
		if (bSelected) Draw(T.SelectionFrame, 0, T.Accent);
		if (bFocus)
		{
			const FVector2f End = Geo.GetLocalSize() - FVector2f(6);
			const TArray<FVector2f> Points{{6,6}, {End.X,6}, End, {6,End.Y}, {6,6}};
			FSlateDrawElement::MakeLines(Out, ++Layer, Geo.ToPaintGeometry(), Points,
				ESlateDrawEffect::None, T.Text, true, 2.f);
		}
		if (bBusy)
		{
			Draw(Fill, 0, FLinearColor(0,0,0,.48f));
			for (int i = -1; i <= 1; ++i)
			{
				FSlateDrawElement::MakeBox(Out, ++Layer, Geo.ToPaintGeometry(FVector2f(6,6),
					FSlateLayoutTransform(FVector2f(Geo.GetLocalSize().X * .5f - 3 + i * 10, 5))),
					&Fill, ESlateDrawEffect::None, T.Accent);
			}
		}
		return Layer;
	}

	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
	{
		const FKey Key = Event.GetEffectingButton();
		return Key == EKeys::LeftMouseButton || Key == EKeys::RightMouseButton ? FReply::Handled() : FReply::Unhandled();
	}
	virtual FReply OnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& Event) override
	{
		return OnMouseButtonDown(Geo, Event);
	}
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geo, const FPointerEvent& Event) override
	{
		return OnMouseButtonDown(Geo, Event);
	}

private:
	TWeakObjectPtr<UDungeonButtonHost> Owner;
	FSlateRoundedBoxBrush Fill{FLinearColor::White, 4.f};
	float Hover = 0, Press = 0;
	uint32 Revision = 0;
	bool WasHovered = false, WasFocused = false;
	bool bFocus = false, bSelected = false, bBusy = false;
};

TSharedRef<SWidget> UDungeonButtonHost::RebuildWidget()
{
	return SNew(SDungeonButtonBoundary, this)[Super::RebuildWidget()];
}

void UDungeonButtonHost::AttachButton(UButton* Target, bool bPrimary, bool bCompact)
{
	if (Button) Button->OnClicked.RemoveDynamic(this, &UDungeonButtonHost::Dispatch);
	Button = Target;
	if (!Button) return;
	SetVisibility(ESlateVisibility::Visible);
	SetPadding(FMargin(0));
	SetBrushColor(FLinearColor::Transparent);
	Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	FButtonStyle Style = bPrimary ? Theme.Primary : Theme.Standard;
	// The boundary animates feedback over a fixed base and identical content padding.
	Style.SetHovered(Style.Normal).SetPressed(Style.Normal);
	// Slate also applies a disabled effect to the child text.
	Style.SetDisabledForeground(FLinearColor::White);
	if (bCompact) Style.SetNormalPadding(FMargin(2)).SetPressedPadding(FMargin(2));
	Button->SetStyle(Style);
	Button->OnClicked.AddUniqueDynamic(this, &UDungeonButtonHost::Dispatch);
}

void UDungeonButtonHost::ReleaseSlateResources(bool bReleaseChildren)
{
	if (auto* Service = UDungeonTooltipService::Get(this)) Service->Cancel(this);
	Super::ReleaseSlateResources(bReleaseChildren);
}

void UDungeonButtonHost::Dispatch()
{
	if (!Button || !Button->GetIsEnabled() || bBusy) return;
	// Current subsystem commands return synchronously, including validation failures.
	TGuardValue<bool> Guard(bBusy, true);
	OnCommand.Broadcast();
}

UBorder* DungeonUI::MakePanel(UWidgetTree& Tree, UWidget* Content, float DPI)
{
	const auto Theme = UDungeonUITheme::DarkFantasy(DPI);
	UBorder* Surface = Tree.ConstructWidget<UBorder>();
	Surface->SetBrush(Theme.Surface);
	Surface->SetPadding(FMargin(0));
	UBorder* Frame = Tree.ConstructWidget<UBorder>();
	Frame->SetBrush(Theme.Frame);
	Frame->SetPadding(Theme.PanelPadding);
	Surface->SetContent(Frame);
	Frame->SetContent(Content);
	return Surface;
}
