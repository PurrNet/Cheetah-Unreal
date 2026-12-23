#include "PurrOptimizedPlay.h"

#include "Editor.h"
#include "Framework/Commands/UICommandList.h"
#include "Kismet2/DebuggerCommands.h"
#include "PurrMatch.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"

#define LOCTEXT_NAMESPACE "PurrOptimizedPlay"

bool FPurrOptimizedPlay::bAsked = false;

void FPurrOptimizedPlay::Press()
{
	if (GEditor->PlayWorld || GEditor->IsPlaySessionRequestQueued())
	{
		GEditor->RequestEndPlayMap();
		return;
	}
	// Unreal's own, so where a player starts and which window it plays in are as they're set. Another process than this editor
	// has its build from here and isn't told of this one, so it's always in the editor, and what Play itself does stays as it was
	ULevelEditorPlaySettings* Settings = GetMutableDefault<ULevelEditorPlaySettings>();
	const TEnumAsByte<EPlayModeType> Was = Settings->LastExecutedPlayModeType;
	const FPlayWorldCommands& Commands = FPlayWorldCommands::Get();
	bAsked = true;
	const bool bBegan = FPlayWorldCommands::GlobalPlayWorldActions->ExecuteAction((Was == PlayMode_InEditorFloating ? Commands.PlayInEditorFloating : Commands.PlayInViewport).ToSharedRef());
	Settings->LastExecutedPlayModeType = Was;
	bAsked = bBegan && GEditor->IsPlaySessionRequestQueued();
}

void FPurrOptimizedPlay::Begins()
{
	UPurrMatch::bOptimized = bAsked;
	bAsked = false;
}

bool FPurrOptimizedPlay::Plays()
{
	return UPurrMatch::bOptimized && GEditor->PlayWorld;
}

void SPurrPlayButton::Construct(const FArguments&)
{
	ChildSlot
	[
		SNew(SButton).ButtonStyle(FAppStyle::Get(), "SimpleButton").VAlign(VAlign_Center)
		.IsEnabled_Lambda([] { return !GEditor->PlayWorld || FPurrOptimizedPlay::Plays(); })
		.ToolTipText_Lambda([]
		{
			return FPurrOptimizedPlay::Plays() ? LOCTEXT("Stop", "Stop. The match's code runs as fast as in a packaged game")
				: LOCTEXT("Play", "Play Optimized: play with the match's code compiled as a packaged game's is, to see its real speed. Building it takes longer than for Play.");
		})
		.OnClicked_Lambda([]
		{
			FPurrOptimizedPlay::Press();
			return FReply::Handled();
		})
		[
			SNew(SImage)
			.Image_Lambda([] { return FAppStyle::GetBrush(FPurrOptimizedPlay::Plays() ? "PlayWorld.StopPlaySession.Small" : "PlayWorld.PlayInViewport"); })
			.ColorAndOpacity_Lambda([]
			{
				// It glows for as long as it plays, for whoever forgets which Play this is
				const float Glow = FPurrOptimizedPlay::Plays() ? 0.75f + 0.25f * FMath::Sin(static_cast<float>(FMath::Fmod(FPlatformTime::Seconds(), 2.0)) * UE_PI) : 1.0f;
				return FSlateColor(FLinearColor(Glow, 0.3f * Glow, 0.02f));
			})
		]
	];
}

#undef LOCTEXT_NAMESPACE
