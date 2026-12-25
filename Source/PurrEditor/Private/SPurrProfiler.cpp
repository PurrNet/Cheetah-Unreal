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
	constexpr float SpanSeconds[] = { 1, 5, 0 }; // 0: since it was cleared
	constexpr double AskEvery = 0.125;           // Whether the match has other numbers, which it has four times a second
	constexpr int32 MostBars = 64;               // 16 seconds
	constexpr float ColumnWidth = 82;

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
			const TArray<double>& Bars = Owner->GetBars();
			const double Most = Bars.IsEmpty() ? 0 : FMath::Max(Bars);
			const float Width = Size.X / MostBars;
			for (int32 i = 0; i < Bars.Num() && Most > 0; i++)
			{
				const float X = Size.X - float(Bars.Num() - i) * Width, High = float(Bars[i] / Most) * (Size.Y - 2);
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
	const auto Line = [Seen](TFunction<FText()> Of, const TCHAR* Style) { return SNew(STextBlock).TextStyle(FAppStyle::Get(), Style).AutoWrapText(true).Text_Lambda([Of] { return Of(); }).Visibility(Seen([Of] { return !Of().IsEmpty(); })); };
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
				SNew(SSegmentedControl<int32>).Value_Lambda([this] { return Span; }).OnValueChanged_Lambda([this](int32 Of)
				{
					Span = Of;
					Show();
				})
				+ SSegmentedControl<int32>::Slot(0).Text(LOCTEXT("Second", "Last second"))
				+ SSegmentedControl<int32>::Slot(1).Text(LOCTEXT("Five", "Last 5 seconds"))
				+ SSegmentedControl<int32>::Slot(2).Text(LOCTEXT("Since", "Since cleared"))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)
			[
				SNew(STextBlock).TextStyle(FAppStyle::Get(), "SmallText").Text_Lambda([this] { return State(); }).Visibility(Seen([this] { return Shows(); }))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
		[
			SNew(STextBlock).AutoWrapText(true).Visibility(Seen([this] { return !Shows(); })).Text_Lambda([this]
			{
				return !Match.IsValid() || !Match->IsRunning() ? LOCTEXT("NoPlay", "Press Play in a level with simulated Actors to time its match.")
					: !GetDefault<UPurrEditorSettings>()->bRecordProfile ? LOCTEXT("Off", "Turn on Record to see where the match's time goes.") : LOCTEXT("Measuring", "Measuring...");
			})
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SScrollBox).Visibility(Seen([this] { return Shows(); }))
			+ SScrollBox::Slot()[Line([this] { return Now().Summary; }, TEXT("NormalText.Important"))]
			+ SScrollBox::Slot()[Line([this] { return Now().Cost; }, TEXT("NormalText"))]
			+ SScrollBox::Slot()[Line([this] { return Frame; }, TEXT("NormalText"))]
			+ SScrollBox::Slot().Padding(0, 8, 0, 0)[SNew(SPurrBars, this)]
			+ SScrollBox::Slot().Padding(0, 0, 0, 8)[Line([this] { return Now().Highest; }, TEXT("SmallText"))]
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
	const auto Is = [this, &Table, Index]() -> const FPurrProfileRow&
	{
		static const FPurrProfileRow None;
		const TArray<FPurrProfileRow>& Rows = Now().*Table.Of;
		return Rows.IsValidIndex(Index) ? Rows[Index] : None;
	};
	const auto At = [&Table, Index] { return Table.Places.IsValidIndex(Index) ? Table.Places[Index] : FPurrPlace(); };
	const auto When = [At](bool bLink) { return TAttribute<EVisibility>::CreateLambda([At, bLink] { return At().IsKnown() == bLink ? EVisibility::Visible : EVisibility::Collapsed; }); };
	const TSharedRef<SHorizontalBox> Its = SNew(SHorizontalBox);
	Its->AddSlot().FillWidth(1)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SHyperlink).Visibility(When(true)).Text_Lambda([Is] { return FText::FromString(Is().Name); })
			.ToolTipText_Lambda([At] { return FText::FromString(At().ToString()); }).OnNavigate_Lambda([At] { At().Open(); })]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Visibility(When(false)).Text_Lambda([Is] { return FText::FromString(Is().Name); })]
	];
	for (int32 i = 0; i < 5; i++)
	{
		Its->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(ColumnWidth).HAlign(HAlign_Right)[SNew(STextBlock).Text_Lambda([Is, i] { return Is().Columns[i]; })]];
	}
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Is] { return float(Is().Share); }))
			[
				SNew(SImage).Image(FAppStyle::GetBrush("WhiteBrush")).ColorAndOpacity(FStyleColors::Primary.GetSpecifiedColor().CopyWithNewOpacity(0.2f))
			]
			+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Is] { return float(1 - Is().Share); }))
		]
		+ SOverlay::Slot().Padding(0, 1)[Its];
}

void SPurrProfiler::Fill(FTable& Table)
{
	const TArray<FPurrProfileRow>& Rows = Now().*Table.Of;
	Table.Places.Reset(Rows.Num());
	for (const FPurrProfileRow& Row : Rows)
	{
		const FPurrPlace* Place = Places.Find(Row.Name); // Where it's now, as the code may have changed under the match
		Table.Places.Add(Place ? *Place : FPurrPlaces::At(Row.File, Row.Line, Row.Column));
	}
	if (Table.Made != Rows.Num())
	{
		Table.Made = Rows.Num();
		Table.Box->ClearChildren();
		for (int32 i = 0; i < Table.Made; i++)
		{
			Table.Box->AddSlot().AutoHeight()[Row(Table, i)];
		}
	}
}

void SPurrProfiler::Clear()
{
	for (FPurrProfile& One : Spans)
	{
		One = FPurrProfile();
	}
	if (Match.IsValid())
	{
		Match->ClearProfile();
	}
}

// What the match that plays has measured, where that's other than what is shown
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
		for (FPurrProfile& One : Spans)
		{
			One = FPurrProfile();
		}
	}
	const double Clock = FPlatformTime::Seconds();
	if (!Plays || !bRecord || Clock - AskedAt < AskEvery)
	{
		return;
	}
	AskedAt = Clock;
	bool bOther = false;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Spans); i++)
	{
		bOther |= Plays->ReadProfile(SpanSeconds[i], Spans[i]);
	}
	if (bOther)
	{
		const FVector2D Of = Plays->ProfiledFrame();
		Frame = FText::FromString(FString::Printf(TEXT("In Unreal's frame: the match %.2f ms, updating Actors %.2f ms"), Of.X, Of.Y));
		Places.Renew();
		Show();
	}
}

// Which numbers these are, where they aren't the match's as it runs
FText SPurrProfiler::State() const
{
	const UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
	return !World || !Match.IsValid() || !Match->IsRunning() ? LOCTEXT("LastPlay", "Last Play")
		: !GetDefault<UPurrEditorSettings>()->bRecordProfile ? LOCTEXT("RecordOff", "Record is off")
		: World->bDebugPauseExecution || Now().bPaused ? LOCTEXT("Paused", "Paused") : FText();
}

void SPurrProfiler::Show()
{
	Fill(Systems);
	Fill(Views);
}

#undef LOCTEXT_NAMESPACE
