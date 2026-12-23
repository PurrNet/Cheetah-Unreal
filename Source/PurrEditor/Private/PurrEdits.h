#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrMatch.h"

class FPurrProgram;
class SNotificationItem;

/**
 * The host's edits in every editor of its match (notes/unreal/shared-play.md): what the project's code changed since the
 * build the match runs, another machine's change built here once the person said yes, and the asking. Who can take one,
 * and when it goes in, is the match's to say (purr/share.h).
 */
class FPurrEdits final : public IPurrEdits
{
public:
	FPurrEdits();
	virtual ~FPurrEdits() override;

	/** The project's match was just built, for Play or since, from the files in From into To. */
	void Built(const FString& From, const FString& To);

	virtual void Began(UPurrMatch& Match, const FString& Folder) override;
	virtual void Ended(UPurrMatch& Match) override;
	virtual void Told(UPurrMatch& Match, uint32 Event, TConstArrayView<uint8> Bytes) override;
	virtual void TookIn(UPurrMatch& Match, const FString& Why) override;

	/** There once the person answered Always: this project's on this machine, and in no commit. */
	static FString AlwaysFile();

private:
	// A build of the match that this run of the editor made
	struct FBuild
	{
		FString Identity;               // Its simulation's, as hex: what a match says it runs
		FString Layout, Library;
		TArray<uint8> Pack;             // Its assets'
		TMap<FString, TSharedPtr<TArray<uint8>>> Files; // What it was built from, by name under its folder
		FString Failure;

		/** Before: one it may share files with. */
		static TSharedRef<FBuild> Of(const FString& From, const FString& To, const FBuild* Before);
		/** Why a match that runs Then can't take this in. Empty where it can. */
		FString Unlike(const FBuild& Then) const;
	};
	// The host's edit, built here over what the build the match runs was made of
	struct FJob
	{
		FString Identity, From, To;
		TSharedPtr<FBuild> Then;
		TUniquePtr<FPurrProgram> Program;
	};

	void Offer();
	void Build(const FString& Identity, TConstArrayView<uint8> Bytes);
	FString Lay(TConstArrayView<uint8> Bytes);
	bool Follow(float);
	void Answer(const FString& Why);
	void Swap(const FString& Identity);
	bool Keep(const FBuild& Build);
	void Ask();
	void Answered(bool bYes, bool bAlways);
	void Dismiss();
	void Note(const FString& Text);
	void Warn(const FString& Text);
	bool Say(uint32 Word, FStringView Text = FStringView());

	const FString Machine;
	TSharedPtr<FBuild> Find(const FString& Identity) const;
	void Add(const TSharedRef<FBuild>& Build);
	TArray<TSharedPtr<FBuild>> Builds;        // The newest last: what a match runs is one of them
	TSharedPtr<FBuild> Newest;
	TArray<FString> Kept;                     // Identities whose library is kept, the newest last
	UPurrMatch* Match = nullptr;              // The one that Play runs
	bool bHeld = false;                       // It runs only what every machine in it has
	FString Running, Swapping;                // Which is this build, and the one it's taking in
	int32 Number = 0;                         // The last put in its folder
	bool bOffered = false;                    // An edit was, and isn't in yet
	TOptional<FJob> Job;
	FTSTicker::FDelegateHandle Ticker;
	TSharedPtr<SNotificationItem> Asking, Noted;
};
