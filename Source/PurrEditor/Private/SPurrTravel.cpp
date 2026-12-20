#include "SPurrTravel.h"

#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "PurrEditorSettings.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PurrTravel"

const FName SPurrTravel::Tab = "PurrTimeTravel";

namespace
{
	const TCHAR* Files = TEXT("Match recording (*.purrrec)|*.purrrec");

	/** The ticks kept, with the one shown marked: clicked or dragged, it asks for another. */
	class SPurrTicks : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPurrTicks) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, SPurrTravel* InOwner)
		{
			Owner = InOwner;
			SetCursor(EMouseCursor::ResizeLeftRight);
			SetToolTipText(LOCTEXT("TicksTip", "Drag to show an earlier tick."));
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(200, 28); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FPurrTravel& Is = Owner->Get();
			const FSlateBrush* White = FAppStyle::GetBrush("WhiteBrush");
			const FVector2f Size = Geometry.GetLocalSize();
			const auto Draw = [&](float From, float To, const FLinearColor& Color)
			{
				FSlateDrawElement::MakeBox(Out, Layer++, Geometry.ToPaintGeometry(FVector2f(FMath::Max(To - From, 0.0f), Size.Y), FSlateLayoutTransform(FVector2f(From, 0))), White, ESlateDrawEffect::None, Color);
			};
			const auto At = [&](int32 Tick) { return Size.X * FMath::Clamp(float(Tick - Is.First) / float(FMath::Max(Is.Last - Is.First, 1)), 0.0f, 1.0f); };
			Draw(0, Size.X, FStyleColors::Recessed.GetSpecifiedColor());
			if (!Is.CanPause())
			{
				return Layer;
			}
			// Those before Kept are made again from the match's start as they're shown: a little slower to reach
			const FLinearColor Accent = FStyleColors::Primary.GetSpecifiedColor();
			Draw(0, At(Is.Kept), Accent.CopyWithNewOpacity(0.15f));
			Draw(At(Is.Kept), Size.X, Accent.CopyWithNewOpacity(0.4f));
			if (Is.Differs)
			{
				Draw(At(Is.Differs) - 1, At(Is.Differs) + 1, FStyleColors::Error.GetSpecifiedColor());
			}
			const float Head = FMath::Clamp(At(Is.State == FPurrTravel::EState::Live ? Is.Last : Is.Shown) - 1, 0.0f, FMath::Max(Size.X - 3, 0.0f));
			Draw(Head, Head + 3, FStyleColors::Warning.GetSpecifiedColor());
			return Layer;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			return Owner->Get().CanPause() && Event.GetEffectingButton() == EKeys::LeftMouseButton ? Ask(Geometry, Event).CaptureMouse(SharedThis(this)) : FReply::Unhandled();
		}

		virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			return HasMouseCapture() ? Ask(Geometry, Event) : FReply::Unhandled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override
		{
			return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
		}

	private:
		FReply Ask(const FGeometry& Geometry, const FPointerEvent& Event)
		{
			const FPurrTravel& Is = Owner->Get();
			const float Part = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X / FMath::Max(Geometry.GetLocalSize().X, 1.0f);
			Owner->Choose(Is.First + FMath::RoundToInt32(FMath::Clamp(Part, 0.0f, 1.0f) * float(Is.Last - Is.First)));
			return FReply::Handled();
		}

		SPurrTravel* Owner = nullptr; // Whose child it is
	};
}

TSharedRef<SWidget> SPurrTravel::Button(const FText& Text, const FText& Tip, TFunction<void(UPurrMatch&)> Does, TFunction<bool()> Can)
{
	return SNew(SButton).Text(Text).ToolTipText(Tip).IsEnabled_Lambda([this, Can] { return Match.IsValid() && Can(); }).OnClicked_Lambda([this, Does]
	{
		Problem.Reset();
		if (UPurrMatch* On = Match.Get())
		{
			Does(*On);
		}
		Refresh();
		return FReply::Handled();
	});
}

void SPurrTravel::Construct(const FArguments&)
{
	using EState = FPurrTravel::EState;
	const auto Paused = [this] { return Is.IsPaused(); };
	const auto Replays = [this] { return Is.State == EState::Replay; };
	const auto Seen = [](TSharedRef<SWidget> Its, TFunction<bool()> When)
	{
		Its->SetVisibility(TAttribute<EVisibility>::CreateLambda([When] { return When() ? EVisibility::Visible : EVisibility::Collapsed; }));
		return Its;
	};
	const auto Can = [this] { return Is.CanPause(); };

	const TSharedRef<SWrapBox> Row = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4, 4));
	const auto Add = [&Row](TSharedRef<SWidget> Its) { Row->AddSlot().VAlign(VAlign_Center)[Its]; };
	Add(Seen(Button(LOCTEXT("Pause", "Pause"), LOCTEXT("PauseTip", "Pauses at the latest tick. Other players keep playing."), [](UPurrMatch& On) { On.SetPaused(true); }, Can), [Paused] { return !Paused(); }));
	Add(Seen(Button(LOCTEXT("Resume", "Resume"), LOCTEXT("ResumeTip", "Goes on from the latest tick, or plays the recording."), [](UPurrMatch& On) { On.SetPaused(false); }, Can), Paused));
	Add(Button(LOCTEXT("Back", "Back"), LOCTEXT("BackTip", "Shows the previous tick."), [this](UPurrMatch&) { Choose(Is.Shown - 1); }, [this, Paused] { return Paused() && Is.Shown > Is.First; }));
	Add(Button(LOCTEXT("Step", "Step"), LOCTEXT("StepTip", "Shows the next tick, or runs one at the latest."), [](UPurrMatch& On) { On.StepTick(); }, Paused));
	Add(Button(LOCTEXT("Continue", "Continue From Here"), LOCTEXT("ContinueTip", "Resumes the match from this tick and drops the later ones, for every player."),
		[](UPurrMatch& On) { On.ContinueFromHere(); }, [this] { return Is.State == EState::Paused && !Is.Followed; }));
	Add(Button(LOCTEXT("Save", "Save Recording..."), LOCTEXT("SaveTip", "Saves the match from its start as a .purrrec file."), [this](UPurrMatch& On) { Save(On); },
		[this, Can, Replays] { return Can() && !Replays() && Is.Followed != 1 && Is.Followed != 2; }));
	Add(Seen(Button(LOCTEXT("Open", "Open Recording..."), LOCTEXT("OpenTip", "Replays a .purrrec file and checks that this build gives the same results."), [this](UPurrMatch& On) { Open(On); },
		[this] { return Is.State != EState::Off; }), [Replays] { return !Replays(); }));
	Add(Seen(Button(LOCTEXT("End", "Back to the Match"), LOCTEXT("EndTip", "Closes the recording and returns to the paused match."), [](UPurrMatch& On) { On.EndReplay(); }, Replays), Replays));
	Add(SNew(STextBlock).Text(LOCTEXT("Keep", "Keep")));
	Add(SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(120.0f).Delta(1.0f).MinDesiredWidth(50.0f).ToolTipText(LOCTEXT("KeepTip", "How many seconds of the match to keep. 0 turns time travel off."))
		.Value_Lambda([] { return GetDefault<UPurrEditorSettings>()->KeepSeconds; })
		.OnValueChanged_Lambda([](float Seconds) { GetMutableDefault<UPurrEditorSettings>()->KeepSeconds = Seconds; })
		.OnValueCommitted_Lambda([this](float Seconds, ETextCommit::Type)
		{
			UPurrEditorSettings* Settings = GetMutableDefault<UPurrEditorSettings>();
			Settings->KeepSeconds = Seconds;
			Settings->SaveConfig();
			UPurrMatch::KeepSeconds = Seconds;
			if (UPurrMatch* On = Match.Get())
			{
				On->KeepTicks(Seconds);
			}
		}));
	Add(SNew(STextBlock).Text(LOCTEXT("Seconds", "seconds")));

	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
	{
		Follow();
		return true;
	}));

	ChildSlot.Padding(8)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Row]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 4)[SNew(SPurrTicks, this)]
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(this, &SPurrTravel::Where)]
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Text(this, &SPurrTravel::Note)]
	];
}

void SPurrTravel::Choose(int32 Tick)
{
	Chosen = Tick;
}

void SPurrTravel::Refresh()
{
	Is = Match.IsValid() && Match->IsRunning() ? Match->GetTravel() : FPurrTravel();
}

SPurrTravel::~SPurrTravel()
{
	FTSTicker::RemoveTicker(Ticker);
}

void SPurrTravel::Follow()
{
	const UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
	const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	UPurrMatch* Plays = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	if (Match.Get() != Plays)
	{
		Match = Plays;
		Problem.Reset();
		Chosen = INDEX_NONE;
	}
	if (Chosen != INDEX_NONE && Plays)
	{
		if (!Is.IsPaused())
		{
			Plays->SetPaused(true);
		}
		Plays->ShowTick(Chosen);
	}
	Chosen = INDEX_NONE;
	Refresh();
}

FText SPurrTravel::Where() const
{
	const FText Shown = FText::AsNumber(Is.Shown, &FNumberFormattingOptions::DefaultNoGrouping()), Last = FText::AsNumber(Is.Last, &FNumberFormattingOptions::DefaultNoGrouping());
	switch (Is.State)
	{
	case FPurrTravel::EState::Live:
		return FText::Format(LOCTEXT("Live", "Tick {0}, keeping from {1}, {2} a second"), Last, FText::AsNumber(Is.First, &FNumberFormattingOptions::DefaultNoGrouping()), Is.TickRate);
	case FPurrTravel::EState::Paused:
		return FText::Format(Is.bBackground ? LOCTEXT("Behind", "Tick {0} of {1}. The match keeps running for the others") : LOCTEXT("Paused", "Tick {0} of {1}"), Shown, Last);
	case FPurrTravel::EState::Replay:
		return FText::Format(Is.bPlaying ? LOCTEXT("Playing", "Recording: tick {0} of {1}, playing") : LOCTEXT("Recording", "Recording: tick {0} of {1}"), Shown, Last);
	default:
		return FText();
	}
}

FText SPurrTravel::Note() const
{
	const auto Number = [](int32 Tick) { return FText::AsNumber(Tick, &FNumberFormattingOptions::DefaultNoGrouping()); };
	if (!Problem.IsEmpty())
	{
		return FText::FromString(Problem);
	}
	if (!Match.IsValid() || !Match->IsRunning())
	{
		return LOCTEXT("NoPlay", "Press Play in a level with simulated Actors to use time travel.");
	}
	if (Is.State == FPurrTravel::EState::Off)
	{
		return LOCTEXT("Off", "Set Keep above 0 to keep ticks.");
	}
	if (Is.State == FPurrTravel::EState::None)
	{
		return Is.Why.IsEmpty() ? LOCTEXT("NoMatch", "No match yet.") : FText::FromString(Is.Why);
	}
	if (!Is.Refused.IsEmpty())
	{
		return FText::FromString(Is.Refused);
	}
	if (Is.State != FPurrTravel::EState::Replay)
	{
		return FText();
	}
	if (Is.Differs)
	{
		return FText::Format(LOCTEXT("Differs", "Tick {0} gives a different result in this build than in the recording (world hash {1}, recorded {2})."), Number(Is.Differs),
			FText::FromString(FString::Printf(TEXT("%016llx"), Is.Got)), FText::FromString(FString::Printf(TEXT("%016llx"), Is.Expected)));
	}
	if (Is.Unreadable)
	{
		return FText::Format(LOCTEXT("Unreadable", "This build can't replay tick {0} of the recording."), Number(Is.Unreadable));
	}
	return Is.OtherBuild == 2 ? LOCTEXT("OtherData", "This recording comes from a build with other data, so its ticks aren't checked.") : FText();
}

void SPurrTravel::Save(UPurrMatch& On)
{
	TArray<FString> Chose;
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (Desktop && Desktop->SaveFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()), TEXT("Save the match's recording"), FPaths::ProjectSavedDir(), TEXT("match.purrrec"), Files, EFileDialogFlags::None, Chose)
		&& Chose.Num() && !On.SaveRecording(Chose[0]))
	{
		Problem = FString::Printf(TEXT("Can't save the recording to %s. Check that the match has started and the folder can be written to."), *Chose[0]);
	}
}

void SPurrTravel::Open(UPurrMatch& On)
{
	TArray<FString> Chose;
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (Desktop && Desktop->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()), TEXT("Replay a recording"), FPaths::ProjectSavedDir(), FString(), Files, EFileDialogFlags::None, Chose) && Chose.Num())
	{
		On.Replay(Chose[0], Problem);
	}
}

#undef LOCTEXT_NAMESPACE
