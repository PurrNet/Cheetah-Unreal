#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrMatch.h"
#include "PurrPlaces.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;

/**
 * Tools > Cheetah Profiler: how long each system and view of the match that plays takes, while Record is on, slowest first.
 * What was read stays while the match is paused, with Record off and once it ended, until another match runs.
 */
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
	FText State() const;

	FTSTicker::FDelegateHandle Ticker;
	TWeakObjectPtr<UPurrMatch> Match;
	FPurrPlaces Places;
	TArray<TSharedRef<FPurrProfile>> History; // The oldest first
	TSharedPtr<FPurrProfile> Cleared;         // Where "Since cleared" begins
	int32 Seconds = 1;                        // The span, 0 for since it was cleared
	bool bShows = false;                      // There's a span to show
	double Clock = 0;                         // Seconds the match was measured: a read's At
	double SeenAt = 0, ReadAt = 0;            // When it last went on (0: it isn't measured), and was last read
	uint32 TicksRead = 0;                     // As the last read had them, kept or not
	int32 Still = 0;                          // Reads one after another in which no tick ran
	FTable Systems, Views;
	TArray<float> Bars;
	FText Ticks, Again, Frame, Slowest;
};
