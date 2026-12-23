// The match's numbers on the screen, as Unity's CheetahStatistics.cs has them (notes/unreal/match-window.md)

#include "CheetahStatistics.h"

#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "PurrMatch.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

UCheetahStatisticsComponent::UCheetahStatisticsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

void UCheetahStatisticsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (FPlatformTime::Seconds() - LookedAt >= CheckInterval)
	{
		Look();
	}
}

void UCheetahStatisticsComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Draw(FString());
	Super::EndPlay(Reason);
}

void UCheetahStatisticsComponent::Look()
{
	const UPurrMatch* On = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UPurrMatch>() : nullptr;
	const FPurrStatus Is = On && On->IsRunning() ? On->ReadStatus() : FPurrStatus();
	const bool bOn = Is.State == EPurrSessionState::Connected;
	const double Now = FPlatformTime::Seconds();
	// The counts are a match's: the first look at another has none before it to compare with
	const auto Rate = [&](uint64 Before, uint64 Count) { return bOn && LookedAt > 0 && Is.Match == Match && Count > Before ? float((Count - Before) / (Now - LookedAt)) : 0.0f; };
	Upload = Rate(Sent, Is.Sent) / 1024;
	Download = Rate(Received, Is.Received) / 1024;
	Resimulated = Rate(Again, Is.Again);
	Ping = bOn && !Is.bServer ? Is.PingMs : 0;
	Desyncs = bOn ? int32(Is.Desyncs) : 0;
	Sent = Is.Sent;
	Received = Is.Received;
	Again = Is.Again;
	Match = Is.Match;
	LookedAt = Now;

	TArray<FString> Lines;
	if (bOn && Placement != ECheetahPlacement::None && (GIsEditor ? bInEditor : bInBuilds))
	{
		if (bShowPing) Lines.Add(Is.bServer ? FString(TEXT("Ping: host")) : FString::Printf(TEXT("Ping: %dms"), Ping));
		if (bShowUsage) Lines.Append({ FString::Printf(TEXT("Upload: %.2fKB/s"), Upload), FString::Printf(TEXT("Download: %.2fKB/s"), Download) });
		if (bShowResimulation) Lines.Append({ FString::Printf(TEXT("Resimulated: %.0f ticks/s"), Resimulated), FString::Printf(TEXT("Desyncs: %d"), Desyncs) });
	}
	Draw(FString::Join(Lines, TEXT("\n")));
}

void UCheetahStatisticsComponent::Draw(const FString& Text)
{
	UGameViewportClient* Screen = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (Text.IsEmpty() || !Screen)
	{
		if (Shown && Screen)
		{
			Screen->RemoveViewportWidgetContent(Shown.ToSharedRef());
		}
		Shown.Reset();
		Words.Reset();
		return;
	}
	if (!Shown)
	{
		const auto Right = [this] { return Placement == ECheetahPlacement::TopRight || Placement == ECheetahPlacement::BottomRight; };
		const auto Bottom = [this] { return Placement == ECheetahPlacement::BottomLeft || Placement == ECheetahPlacement::BottomRight; };
		SAssignNew(Words, STextBlock).ShadowOffset(FVector2D(1, 1)).Justification(Right() ? ETextJustify::Right : ETextJustify::Left);
		Shown = SNew(SBox).Padding(10).HAlign(Right() ? HAlign_Right : HAlign_Left).VAlign(Bottom() ? VAlign_Bottom : VAlign_Top).Visibility(EVisibility::HitTestInvisible)[Words.ToSharedRef()];
		Drawn = Placement;
		Screen->AddViewportWidgetContent(Shown.ToSharedRef(), 100);
	}
	else if (Drawn != Placement) // Moved to another corner while it plays
	{
		Draw(FString());
		Draw(Text);
		return;
	}
	Words->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", FontSize));
	Words->SetColorAndOpacity(TextColor);
	Words->SetText(FText::FromString(Text));
}
