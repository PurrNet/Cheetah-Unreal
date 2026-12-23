#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrMatch.h"
#include "PurrPlaces.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;

/** Tools > Cheetah Profiler: how long each system and view of the match that plays takes, while Record is on, slowest first. */
class SPurrProfiler : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPurrProfiler) {}
	SLATE_END_ARGS()

	static const FName Tab;

	void Construct(const FArguments&);
	virtual ~SPurrProfiler() override;

	/** What a tick took in each quarter second kept, in milliseconds, the newest last. */
	const TArray<float>& GetBars() const { return Bars; }

private:
	/** A row worked out over the span, its words made once a read. */
	struct FRow
	{
		FPurrPlace Place;
		double Ms = 0; // In a tick, or a frame for a view
		float Share = 0;
		FText Name, Words[5];
	};
	struct FTable
	{
		TArray<FRow> Rows;
		TSharedPtr<SVerticalBox> Box;
		int32 Made = 0; // Its rows' widgets
	};

	TSharedRef<SWidget> Head(const FText& Name, const FText& Per) const;
	TSharedRef<SWidget> Row(const FTable& Table, int32 Index) const;
	void Fill(FTable& Table, const TArray<FPurrProfileRow>& Now, const TArray<FPurrProfileRow>& Then, double Per);
	const FPurrProfile* Before() const;
	void Follow();
	void Clear();
	void Show();

	FTSTicker::FDelegateHandle Ticker;
	TWeakObjectPtr<UPurrMatch> Match;
	FPurrPlaces Places;
	TArray<TSharedRef<FPurrProfile>> History; // The oldest first
	TSharedPtr<FPurrProfile> Cleared;         // Where "Since cleared" begins
	int32 Seconds = 1;                        // The span, 0 for since it was cleared
	bool bShows = false;                      // There's a span to show
	FTable Systems, Views;
	TArray<float> Bars;
	FText Ticks, Again, Frame, Slowest;
};
