#include "UI/DungeonTooltip.h"
#include "UI/DungeonControls.h"
#include "Progression/HeroProgressionRules.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Framework/Application/SlateApplication.h"
#include "TimerManager.h"

static TAutoConsoleVariable<float> TooltipDelay(TEXT("Dungeon.UI.TooltipDelay"), .25f, TEXT("Hover delay in seconds"));

FString FDungeonHint::Explain(EBattleActionResult Result)
{
	switch (Result)
	{
	case EBattleActionResult::Success: return {};
	case EBattleActionResult::AlreadyActed: return TEXT("Общее действие потрачено");
	case EBattleActionResult::InvalidPhase: return TEXT("Недоступно в этой фазе");
	case EBattleActionResult::InvalidTarget: return TEXT("Подойдите на соседнюю клетку");
	case EBattleActionResult::InvalidObject: return TEXT("Нет доступной печати или тайника");
	case EBattleActionResult::InvalidEvacuationZone: return TEXT("Нужна доступная зона эвакуации");
	case EBattleActionResult::InvalidEvacuationDirection: return TEXT("Направление эвакуации недоступно");
	case EBattleActionResult::LockedAbilitySlot: return FHeroProgressionRules::LockedSlotReason;
	case EBattleActionResult::OnCooldown: return TEXT("Перезарядка");
	case EBattleActionResult::ConfirmationRequired: return TEXT("Завершите подтверждение");
	default: return TEXT("Выберите действующего героя");
	}
}

void UDungeonTooltipWidget::Present(const FString& Value, UWidget* Extra)
{
	if (!Stack)
	{
		const float Scale = UWidgetLayoutLibrary::GetViewportScale(this);
		const auto Theme = UDungeonUITheme::DarkFantasy(Scale);
		Stack = WidgetTree->ConstructWidget<UVerticalBox>();
		Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetFont(Theme.Body);
		Label->SetColorAndOpacity(Theme.Text);
		Label->SetWrapTextAt(390);
		Label->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
		WidgetTree->RootWidget = DungeonUI::MakePanel(*WidgetTree, Stack, Scale);
		SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	Stack->ClearChildren();
	if (Extra) Stack->AddChild(Extra);
	Label->SetText(FText::FromString(Value));
	if (!Value.IsEmpty()) Stack->AddChild(Label);
	if (!IsInViewport()) AddToViewport(20000);
	ForceLayoutPrepass();
}

FVector2D UDungeonTooltipWidget::Position(FVector2D Min, FVector2D Max, FVector2D Size, FVector2D Start, FVector2D End)
{
	FVector2D P((Start.X + End.X - Size.X) * .5, Start.Y - Size.Y - 10);
	if (P.Y < Min.Y)
	{
		P.Y = End.Y + 10;
		if (P.Y + Size.Y > Max.Y)
		{
			P.X = End.X + Size.X + 10 <= Max.X ? End.X + 10 : Start.X - Size.X - 10;
			P.Y = Start.Y;
		}
	}
	return P.ComponentMin(Max - Size).ComponentMax(Min);
}

void UDungeonTooltipWidget::Place(UWidget* Anchor)
{
	const FVector2D Pixels = UWidgetLayoutLibrary::GetViewportSize(this);
	const double DPI = FMath::Max(.01f, UWidgetLayoutLibrary::GetViewportScale(this));
	FMargin Safe;
	FSlateApplication::Get().GetSafeZoneSize(Safe, Pixels);
	const FVector2D Min = FVector2D(Safe.Left + 8, Safe.Top + 8) / DPI;
	const FVector2D Max = (Pixels - FVector2D(Safe.Right + 8, Safe.Bottom + 8)) / DPI;
	FVector2D Start = UWidgetLayoutLibrary::GetMousePositionOnViewport(this), End = Start;
	if (Anchor)
	{
		const FGeometry View = UWidgetLayoutLibrary::GetViewportWidgetGeometry(this);
		const FGeometry& Geo = Anchor->GetCachedGeometry();
		Start = View.AbsoluteToLocal(Geo.LocalToAbsolute(FVector2D::ZeroVector));
		End = View.AbsoluteToLocal(Geo.LocalToAbsolute(Geo.GetLocalSize()));
	}
	const FVector2D P = Position(Min, Max, GetDesiredSize(), Start, End);
	if (!P.Equals(LastPosition)) SetPositionInViewport(P, false);
	LastPosition = P;
}

UDungeonTooltipService* UDungeonTooltipService::Get(const UWidget* Widget)
{
	UWorld* World = Widget ? Widget->GetWorld() : nullptr;
	return World && World->IsGameWorld() ? World->GetSubsystem<UDungeonTooltipService>() : nullptr;
}

void UDungeonTooltipService::Request(UWidget* Source, const FDungeonHint& Hint, bool WorldTarget, UWidget* Extra)
{
	const FString Next = Hint.Text();
	if (Next.IsEmpty() && !Extra) { Cancel(Source); return; }
	if (Owner == Source && Content == Extra && Next == Value) return;
	Cancel();
	Owner = Source;
	Content = Extra;
	bCursor = WorldTarget;
	Value = Next;
	GetWorld()->GetTimerManager().SetTimer(Delay, this, &ThisClass::Update, FMath::Max(.001f, TooltipDelay.GetValueOnGameThread()), false);
}

void UDungeonTooltipService::Update()
{
	UWidget* Source = Owner.Get();
	FWidgetPath Path;
	if (!Source || !Source->GetCachedWidget() || !GetWorld()->GetGameViewport() ||
		(!bCursor && !FSlateApplication::Get().GeneratePathToWidgetUnchecked(Source->GetCachedWidget().ToSharedRef(), Path)))
	{
		Cancel();
		return;
	}
	if (!Popup)
	{
		Popup = CreateWidget<UDungeonTooltipWidget>(GetWorld());
		if (Content.IsValid()) OriginalParent = Content->GetParent();
		Popup->Present(Value, Content.Get());
	}
	Popup->Place(bCursor ? nullptr : Source);
	Delay = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::Update);
}

void UDungeonTooltipService::Cancel(UWidget* Source)
{
	if (Source && Owner != Source) return;
	GetWorld()->GetTimerManager().ClearTimer(Delay);
	if (Popup) Popup->RemoveFromParent();
	if (OriginalParent.IsValid() && Content.IsValid()) OriginalParent->AddChild(Content.Get());
	OriginalParent.Reset();
	Popup = nullptr;
	Owner.Reset();
	Content.Reset();
	Value.Reset();
}

void UDungeonTooltipService::Deinitialize()
{
	Cancel();
	Super::Deinitialize();
}
