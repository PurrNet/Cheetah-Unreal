#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class UPurrMatch;

/** Tools > Cheetah Match: whether each match that plays in this editor hosts, joined or failed, with Host and Join, its players and its numbers. */
class SPurrStatus : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPurrStatus) {}
	SLATE_END_ARGS()

	static const FName Tab;

	void Construct(const FArguments&);
	virtual ~SPurrStatus() override;

private:
	void Follow();

	FTSTicker::FDelegateHandle Ticker;
	TArray<TWeakObjectPtr<UPurrMatch>> Matches; // One for each player that Play has in this editor
	TSharedPtr<SVerticalBox> Boxes;
};
