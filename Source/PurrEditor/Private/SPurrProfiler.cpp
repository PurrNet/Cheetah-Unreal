#include "SPurrProfiler.h"

#include "Editor.h"
#include "Engine/GameInstance.h"
#include "PurrEditorSettings.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PurrProfiler"

const FName SPurrProfiler::Tab = "PurrProfiler";

namespace
{
	constexpr double ReadEvery = 0.25, KeptSeconds = 16;
	constexpr int32 PausedReads = 2; // So many with no tick are a pause
	constexpr float ColumnWidth = 82;

	/** Milliseconds, as precise as they are small. */
	FString Ms(double Of, bool bUnit = true)
	{
		return (Of >= 10 ? FString::Printf(TEXT("%.1f"), Of) : Of >= 1 ? FString::Printf(TEXT("%.2f"), Of) : FString::Printf(TEXT("%.3f"), Of)) + (bUnit ? TEXT(" ms") : TEXT(""));
	}

	/** A tick's time over the last seconds, a bar a quarter second, the newest at the right. */
	class SPurrBars : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPurrBars) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const SPurrProfiler* InOwner)
		{
			Owner = InOwner;
			SetToolTipText(LOCTEXT("BarsTip", "What a tick took, a bar for each quarter second of the last 16."));
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(200, 64); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FSlateBrush* White = FAppStyle::GetBrush("WhiteBrush");
			const FVector2f Size = Geometry.GetLocalSize();
			const auto Draw = [&](int32 On, FVector2f At, FVector2f Of, const FLinearColor& Color)
			{
				FSlateDrawElement::MakeBox(Out, On, Geometry.ToPaintGeometry(Of, FSlateLayoutTransform(At)), White, ESlateDrawEffect::None, Color);
			};
			Draw(Layer, FVector2f::ZeroVector, Size, FStyleColors::Recessed.GetSpecifiedColor());
			const TArray<float>& Bars = Owner->GetBars();
			const float Most = Bars.IsEmpty() ? 0 : FMath::Max(Bars), Width = Size.X / float(KeptSeconds / ReadEvery);
			for (int32 i = 0; i < Bars.Num() && Most > 0; i++)
			{
				const float X = Size.X - float(Bars.Num() - i) * Width, High = Bars[i] / Most * (Size.Y - 2);
				if (X >= 0)
				{
					Draw(Layer + 1, FVector2f(X + 1, Size.Y - High), FVector2f(FMath::Max(Width - 2, 1.0f), High), FStyleColors::Primary.GetSpecifiedColor());
				}
			}
			return Layer + 1;
		}

	private:
		const SPurrProfiler* Owner = nullptr; // Whose child it is
	};
}

void SPurrProfiler::Construct(const FArguments&)
{
	const auto Seen = [](TFunction<bool()> When) { return TAttribute<EVisibility>::CreateLambda([When] { return When() ? EVisibility::Visible : EVisibility::Collapsed; }); };
	const auto Line = [Seen](const FText& Of, const TCHAR* Style) { return SNew(STextBlock).TextStyle(FAppStyle::Get(), Style).AutoWrapText(true).Text_Lambda([&Of] { return Of; }).Visibility(Seen([&Of] { return !Of.IsEmpty(); })); };
	ChildSlot.Padding(8)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SCheckBox).ToolTipText(LOCTEXT("RecordTip", "Times each system and view of the match. Turn it off to hold the numbers still while the game goes on."))
				.IsChecked_Lambda([] { return GetDefault<UPurrEditorSettings>()->bRecordProfile ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
				{
					UPurrEditorSettings* Settings = GetMutableDefault<UPurrEditorSettings>();
					Settings->bRecordProfile = State == ECheckBoxState::Checked;
					Settings->SaveConfig();
					Follow();
				})[SNew(STextBlock).Text(LOCTEXT("Record", "Record"))]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)
			[
				SNew(SButton).Text(LOCTEXT("Clear", "Clear")).ToolTipText(LOCTEXT("ClearTip", "Starts \"Since cleared\" again.")).OnClicked_Lambda([this]
				{
					Clear();
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SSegmentedControl<int32>).Value_Lambda([this] { return Seconds; }).OnValueChanged_Lambda([this](int32 Of)
				{
					Seconds = Of;
					Show();
				})
				+ SSegmentedControl<int32>::Slot(1).Text(LOCTEXT("Second", "Last second"))
				+ SSegmentedControl<int32>::Slot(5).Text(LOCTEXT("Five", "Last 5 seconds"))
				+ SSegmentedControl<int32>::Slot(0).Text(LOCTEXT("Since", "Since cleared"))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)
			[
				SNew(STextBlock).TextStyle(FAppStyle::Get(), "SmallText").Text_Lambda([this] { return State(); }).Visibility(Seen([this] { return bShows; }))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
		[
			SNew(STextBlock).AutoWrapText(true).Visibility(Seen([this] { return !bShows; })).Text_Lambda([this]
			{
				return !Match.IsValid() || !Match->IsRunning() ? LOCTEXT("NoPlay", "Press Play in a level with simulated Actors to time its match.")
					: !GetDefault<UPurrEditorSettings>()->bRecordProfile ? LOCTEXT("Off", "Turn on Record to see where the match's time goes.") : LOCTEXT("Measuring", "Measuring...");
			})
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SScrollBox).Visibility(Seen([this] { return bShows; }))
			+ SScrollBox::Slot()[Line(Ticks, TEXT("NormalText.Important"))]
			+ SScrollBox::Slot()[Line(Again, TEXT("NormalText"))]
			+ SScrollBox::Slot()[Line(Frame, TEXT("NormalText"))]
			+ SScrollBox::Slot().Padding(0, 8, 0, 0)[SNew(SPurrBars, this)]
			+ SScrollBox::Slot().Padding(0, 0, 0, 8)[Line(Slowest, TEXT("SmallText"))]
			+ SScrollBox::Slot()[Head(LOCTEXT("Systems", "Systems"), LOCTEXT("ATick", "a tick"))]
			+ SScrollBox::Slot()[SAssignNew(Systems.Box, SVerticalBox)]
			+ SScrollBox::Slot().Padding(0, 12, 0, 0)[Head(LOCTEXT("Views", "Views"), LOCTEXT("AFrame", "a frame"))]
			+ SScrollBox::Slot()[SAssignNew(Views.Box, SVerticalBox)]
			+ SScrollBox::Slot().Padding(0, 8, 0, 0)[SNew(STextBlock).TextStyle(FAppStyle::Get(), "SmallText").AutoWrapText(true).Text(LOCTEXT("AtOnce", "Systems that run at the same time on several threads can add up to more than the tick took."))]
		]
	];
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
	{
		Follow();
		return true;
	}));
}

SPurrProfiler::~SPurrProfiler()
{
	FTSTicker::RemoveTicker(Ticker);
	UPurrMatch::bProfiled = false; // Nothing is timed with no window to show it
}

TSharedRef<SWidget> SPurrProfiler::Head(const FText& Name, const FText& Per) const
{
	const TSharedRef<SHorizontalBox> Its = SNew(SHorizontalBox);
	Its->AddSlot().FillWidth(1)[SNew(STextBlock).TextStyle(FAppStyle::Get(), "NormalText.Important").Text(Name)];
	const TPair<FText, FText> Columns[] = {
		{ FText::Format(LOCTEXT("MsPer", "ms {0}"), Per), FText::Format(LOCTEXT("MsPerTip", "Average time in {0}."), Per) },
		{ LOCTEXT("Percent", "%"), FText::Format(LOCTEXT("PercentTip", "Share of the time of all {0}."), Name.ToLower()) },
		{ LOCTEXT("MsRun", "ms a run"), LOCTEXT("MsRunTip", "Average time of one run.") },
		{ LOCTEXT("LastMs", "last ms"), LOCTEXT("LastMsTip", "Time of the last run.") },
		{ FText::Format(LOCTEXT("RunsPer", "runs {0}"), Per), FText::Format(LOCTEXT("RunsPerTip", "Average runs in {0}."), Per) },
	};
	for (const TPair<FText, FText>& Column : Columns)
	{
		Its->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(ColumnWidth).HAlign(HAlign_Right)[SNew(STextBlock).TextStyle(FAppStyle::Get(), "SmallText").Text(Column.Key).ToolTipText(Column.Value)]];
	}
	return Its;
}

// The row that is now at that place: they change places as they're read
TSharedRef<SWidget> SPurrProfiler::Row(const FTable& Table, int32 Index) const
{
	const auto Is = [&Table, Index]() -> const FRow&
	{
		static const FRow None;
		return Table.Rows.IsValidIndex(Index) ? Table.Rows[Index] : None;
	};
	const auto When = [Is](bool bLink) { return TAttribute<EVisibility>::CreateLambda([Is, bLink] { return Is().Place.IsKnown() == bLink ? EVisibility::Visible : EVisibility::Collapsed; }); };
	const TSharedRef<SHorizontalBox> Its = SNew(SHorizontalBox);
	Its->AddSlot().FillWidth(1)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SHyperlink).Visibility(When(true)).Text_Lambda([Is] { return Is().Name; })
			.ToolTipText_Lambda([Is] { return FText::FromString(Is().Place.ToString()); }).OnNavigate_Lambda([Is] { Is().Place.Open(); })]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Visibility(When(false)).Text_Lambda([Is] { return Is().Name; })]
	];
	for (int32 i = 0; i < 5; i++)
	{
		Its->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(ColumnWidth).HAlign(HAlign_Right)[SNew(STextBlock).Text_Lambda([Is, i] { return Is().Words[i]; })]];
	}
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Is] { return Is().Share; }))
			[
				SNew(SImage).Image(FAppStyle::GetBrush("WhiteBrush")).ColorAndOpacity(FStyleColors::Primary.GetSpecifiedColor().CopyWithNewOpacity(0.2f))
			]
			+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Is] { return 1 - Is().Share; }))
		]
		+ SOverlay::Slot().Padding(0, 1)[Its];
}

void SPurrProfiler::Fill(FTable& Table, const TArray<FPurrProfileRow>& Now, const TArray<FPurrProfileRow>& Then, double Per)
{
	Table.Rows.Reset(Now.Num());
	double All = 0;
	for (int32 i = 0; i < Now.Num(); i++)
	{
		const FPurrProfileRow None, &Of = Now[i], &Was = Then.IsValidIndex(i) && Then[i].Revision == Of.Revision ? Then[i] : None; // Another declaration's starts over
		const double Took = Of.Ms - Was.Ms, Runs = double(Of.Runs - Was.Runs);
		FRow& Its = Table.Rows.AddDefaulted_GetRef();
		const FPurrPlace* Place = Places.Find(Of.Name);
		Its.Place = Place ? *Place : FPurrPlace();
		Its.Name = FText::FromString(Place ? Place->Name : Of.Name);
		Its.Ms = Took / Per;
		Its.Words[2] = FText::FromString(Ms(Runs > 0 ? Took / Runs : 0, false));
		Its.Words[3] = FText::FromString(Ms(Of.LastMs, false));
		Its.Words[4] = FText::FromString(Runs / Per < 10 ? FString::Printf(TEXT("%.2f"), Runs / Per) : FString::Printf(TEXT("%.0f"), Runs / Per));
		All += Its.Ms;
	}
	Table.Rows.Sort([](const FRow& A, const FRow& B) { return A.Ms > B.Ms; });
	for (FRow& Its : Table.Rows)
	{
		Its.Share = All > 0 ? float(Its.Ms / All) : 0;
		Its.Words[0] = FText::FromString(Ms(Its.Ms, false));
		Its.Words[1] = FText::FromString(FString::Printf(TEXT("%.1f"), Its.Share * 100));
	}
	if (Table.Made != Table.Rows.Num())
	{
		Table.Made = Table.Rows.Num();
		Table.Box->ClearChildren();
		for (int32 i = 0; i < Table.Made; i++)
		{
			Table.Box->AddSlot().AutoHeight()[Row(Table, i)];
		}
	}
}

// The read the span begins at, null where it has none but the last
const FPurrProfile* SPurrProfiler::Before() const
{
	if (History.Num() < 2)
	{
		return nullptr;
	}
	const FPurrProfile* From = Seconds ? &*History[0] : Cleared.Get();
	for (const TSharedRef<FPurrProfile>& Read : History)
	{
		if (Seconds && Read->At <= History.Last()->At - Seconds)
		{
			From = &*Read;
		}
	}
	return From == &*History.Last() ? nullptr : From;
}

void SPurrProfiler::Clear()
{
	Cleared.Reset();
	if (History.Num())
	{
		Cleared = History.Last();
		History = { Cleared.ToSharedRef() };
	}
	Show();
}

// Four times a second, what the match that plays has measured
void SPurrProfiler::Follow()
{
	const bool bRecord = GetDefault<UPurrEditorSettings>()->bRecordProfile;
	UPurrMatch::bProfiled = bRecord;
	const UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
	const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	UPurrMatch* Plays = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	Plays = Plays && Plays->IsRunning() ? Plays : nullptr;
	if (Plays && Match.Get() != Plays) // The last match's numbers stay until another one's come
	{
		Match = Plays;
		History.Reset();
		Cleared.Reset();
		Still = 0;
		bShows = false;
	}
	if (!Plays || !bRecord || World->bDebugPauseExecution)
	{
		SeenAt = 0;
		return;
	}
	const double Now = FPlatformTime::Seconds();
	Clock += SeenAt > 0 ? Now - SeenAt : 0;
	SeenAt = Now;
	if (History.Num() && Clock - ReadAt < ReadEvery)
	{
		return;
	}
	ReadAt = Clock;
	const TSharedRef<FPurrProfile> Read = MakeShared<FPurrProfile>();
	if (!Plays->ReadProfile(*Read))
	{
		return;
	}
	if (History.Num() && Read->Ticks == TicksRead) // Not kept: a pause pushes nothing out, and its time isn't the ticks'
	{
		if (++Still == PausedReads && History.Num() > 2) // The read it began in has some of its time
		{
			History.Pop();
			Show();
		}
		return;
	}
	TicksRead = Read->Ticks;
	if (History.Num() && Still >= PausedReads)
	{
		ReadAt = Clock = History.Last()->At + ReadEvery;
	}
	Still = 0;
	Read->At = Clock;
	if (History.Num() && Read->Ticks < History.Last()->Ticks) // Another match, begun in the same game
	{
		History.Reset();
		Cleared.Reset();
	}
	History.Add(Read);
	Cleared = Cleared ? Cleared : Read;
	while (History.Num() > 2 && Read->At - History[0]->At > KeptSeconds)
	{
		History.RemoveAt(0);
	}
	Places.Renew();
	Show();
}

// Which numbers these are, where they aren't the match's as it runs
FText SPurrProfiler::State() const
{
	const UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
	return !World || !Match.IsValid() || !Match->IsRunning() ? LOCTEXT("LastPlay", "Last Play")
		: !GetDefault<UPurrEditorSettings>()->bRecordProfile ? LOCTEXT("RecordOff", "Record is off")
		: World->bDebugPauseExecution || Still >= PausedReads ? LOCTEXT("Paused", "Paused") : FText();
}

void SPurrProfiler::Show()
{
	const FPurrProfile* Then = Before();
	bShows = Then != nullptr;
	if (!Then)
	{
		return;
	}
	const FPurrProfile& Now = *History.Last();
	const double Took = Now.At - Then->At, Ran = double(Now.Ticks - Then->Ticks), Of = FMath::Max(Ran, 1.0);
	const double InSystems = Now.SystemsMs - Then->SystemsMs, InRest = Now.AfterMs - Then->AfterMs;
	// A client's rollbacks are among the ticks, and said apart: the rest are as many a second as the match's rate
	const double Reran = double(Now.TicksAgain) - double(Then->TicksAgain), InThose = Now.AgainMs - Then->AgainMs;
	Ticks = Ran == 0 ? LOCTEXT("NoTick", "No tick ran.") : FText::FromString(FString::Printf(TEXT("%.0f ticks a second, %s a tick: systems %s, then %s for adds, removes, handlers and tasks"),
		(Ran - Reran) / Took, *Ms((InSystems + InRest) / Of), *Ms(InSystems / Of), *Ms(InRest / Of)));
	Again = Reran <= 0 ? FText() : FText::FromString(FString::Printf(TEXT("Run again after corrections: %.0f more ticks a second, %s each. All ticks take %s a second"), Reran / Took, *Ms(InThose / Reran), *Ms((InSystems + InRest) / Took)));
	const double Frames = FMath::Max(double(Now.Frames - Then->Frames), 1.0);
	Frame = FText::FromString(FString::Printf(TEXT("In Unreal's frame: the match %s, updating Actors %s"), *Ms((Now.FrameMs - Then->FrameMs) / Frames), *Ms((Now.ShowMs - Then->ShowMs) / Frames)));
	Bars.Reset();
	for (int32 i = 1; i < History.Num(); i++)
	{
		const FPurrProfile &A = *History[i - 1], &B = *History[i];
		Bars.Add(B.Ticks == A.Ticks ? 0.0f : float((B.SystemsMs - A.SystemsMs + B.AfterMs - A.AfterMs) / double(B.Ticks - A.Ticks)));
	}
	Slowest = FText::FromString(FString::Printf(TEXT("Highest bar: %s a tick"), *Ms(FMath::Max(Bars))));
	Fill(Systems, Now.Systems, Then->Systems, Of);
	Fill(Views, Now.Views, Then->Views, Frames);
}

#undef LOCTEXT_NAMESPACE
