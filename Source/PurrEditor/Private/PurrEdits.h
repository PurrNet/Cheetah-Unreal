#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrMatch.h"

class SNotificationItem;

/**
 * Edits in every editor of a match (notes/unreal/shared-play.md): the editor's side of it. `purr edits` does the work, and
 * runs while Play does: this carries the match's lines to it and its answers back, and shows what it asks and tells.
 */
class FPurrEdits final : public IPurrEdits
{
public:
	FPurrEdits();
	virtual ~FPurrEdits() override;

	/** purr has just begun on the files that the match which plays is built from... */
	void Building();
	/** ...and it's built, for Play or since, from those in From into To... */
	void Built(const FString& From, const FString& To);
	/** ...or has errors. */
	void Failed();
	/** Play is over. */
	void End();

	virtual bool Began(UPurrMatch& Match, const FString& Folder) override;
	virtual void Ended(UPurrMatch& Match) override;
	virtual void Told(UPurrMatch& Match, const char* Line) override;

private:
	bool Follow(float);
	void Hear(const FString& Line);
	void Ask(const TArray<FString>& Said);
	void Answer(const TCHAR* Word);
	void Dismiss();
	void Note(const FString& Text);
	void Warn(const FString& Text);

	struct FTool;
	TUniquePtr<FTool> Tool;
	UPurrMatch* Match = nullptr; // The one that Play runs...
	int32 Number = 0;            // ...by this name
	FTSTicker::FDelegateHandle Ticker;
	TSharedPtr<SNotificationItem> Asking, Noted;
};
