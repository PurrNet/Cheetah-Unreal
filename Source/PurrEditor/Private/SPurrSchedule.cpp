#include "SPurrSchedule.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/FileHelper.h"
#include "PurrHeld.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "PurrSchedule"

const FName SPurrSchedule::Tab = "PurrSchedule";

namespace
{
	// Purr lays its text out in columns
	const FTextBlockStyle& Words(bool bLink)
	{
		static const FTextBlockStyle Plain = FTextBlockStyle(FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText")).SetFont(FCoreStyle::GetDefaultFontStyle("Mono", 9));
		static const FTextBlockStyle Link = FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FHyperlinkStyle>("Hyperlink").TextStyle).SetFont(Plain.Font);
		return bLink ? Link : Plain;
	}
}

void SPurrSchedule::Construct(const FArguments&)
{
	const float Letter = float(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(FString::ChrN(100, 'M'), Words(false).Font).X) / 100;
	ChildSlot.Padding(8)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SButton).Text(LOCTEXT("Copy", "Copy")).ToolTipText(LOCTEXT("CopyTip", "Copies the whole text.")).IsEnabled_Lambda([this] { return Lines.Num() > 0; }).OnClicked_Lambda([this]
				{
					FString All;
					for (const FLine& Line : Lines)
					{
						for (const FPurrSpan& Span : *Line)
						{
							All += Span.Text;
						}
						All += LINE_TERMINATOR;
					}
					FPlatformApplicationMisc::ClipboardCopy(*All);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(8, 0, 0, 0)[SNew(STextBlock).AutoWrapText(true).Text(this, &SPurrSchedule::Said)]
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SScrollBox).Orientation(Orient_Horizontal)
			+ SScrollBox::Slot().FillSize(1)
			[
				SNew(SBox).MinDesiredWidth_Lambda([this, Letter] { return FOptionalSize(float(Widest + 4) * Letter); })
				[
					// Only the lines in view have widgets, so a game of a thousand systems scrolls as one of five
					SAssignNew(List, SListView<FLine>).ListItemsSource(&Lines).SelectionMode(ESelectionMode::None).OnGenerateRow(this, &SPurrSchedule::Row)
				]
			]
		]
	];
	Follow();
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
	{
		Follow();
		return true;
	}), 0.25f);
}

SPurrSchedule::~SPurrSchedule()
{
	FTSTicker::RemoveTicker(Ticker);
}

TSharedRef<ITableRow> SPurrSchedule::Row(FLine Line, const TSharedRef<STableViewBase>& Owner) const
{
	const TSharedRef<SHorizontalBox> Its = SNew(SHorizontalBox);
	for (const FPurrSpan& Span : *Line)
	{
		const FText Text = FText::FromString(Span.Text);
		if (Span.Place.IsKnown())
		{
			Its->AddSlot().AutoWidth()[SNew(SHyperlink).TextStyle(&Words(true)).Text(Text).ToolTipText(FText::FromString(Span.Tip.IsEmpty() ? Span.Place.ToString() : Span.Tip)).OnNavigate_Lambda([Place = Span.Place] { Place.Open(); })];
		}
		else
		{
			Its->AddSlot().AutoWidth()[SNew(STextBlock).TextStyle(&Words(false)).Text(Text)];
		}
	}
	return SNew(STableRow<FLine>, Owner).ShowSelection(false)[Its];
}

// The last build's, read again after each
void SPurrSchedule::Follow()
{
	const FString File = FPurrPlaces::Built(TEXT("schedule.txt"));
	const FDateTime Now = IFileManager::Get().GetTimeStamp(*File);
	if (!Places.Renew() && Now == Of)
	{
		return;
	}
	Of = Now;
	Lines.Reset();
	Widest = 0;
	FString Whole;
	FFileHelper::LoadFileToString(Whole, *File, FFileHelper::EHashOptions::None, FILEREAD_Silent); // None is no error: nothing was built yet
	TArray<FString> Text;
	Whole.ParseIntoArrayLines(Text, false);
	const TMap<FString, FPurrHeld> Held = FPurrHeld::Of(Text, Places);
	for (FString& One : Text)
	{
		if (Lines.IsEmpty())
		{
			One.RemoveFromStart(TEXT("PurrSource: ")); // The folder it was built of
		}
		Lines.Add(MakeShared<TArray<FPurrSpan>>(Places.Read(One)));
		if (const FPurrHeld* Its = One.StartsWith(TEXT("stage ")) ? Held.Find(FPurrHeld::Method(One)) : nullptr)
		{
			Lines.Last()->Add({ TEXT("   <- hint: ") });
			Lines.Last()->Add({ Its->Place.ToString(), Its->Place, Its->Says });
		}
		int32 Letters = 0;
		for (const FPurrSpan& Span : *Lines.Last())
		{
			Letters += Span.Text.Len();
		}
		Widest = FMath::Max(Widest, Letters);
	}
	List->RebuildList();
}

FText SPurrSchedule::Said() const
{
	return Lines.IsEmpty() ? LOCTEXT("None", "Press Play in a level with simulated Actors: its match's schedule shows here once it's built.")
		: FText::Format(LOCTEXT("From", "From the build of {0}"), FText::AsDateTime(Of));
}

#undef LOCTEXT_NAMESPACE
