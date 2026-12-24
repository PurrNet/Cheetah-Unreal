#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrMatch.h"

class FPurrProgram;
class SNotificationItem;

/**
 * Edits in every editor of a match, its host's or in a Consensus room every player's (notes/unreal/shared-play.md): what
 * the project's code changed since the build the match runs, joined with what others changed, another machine's change
 * built here once the person said yes, and the asking. Who can take one,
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
	using FFiles = TMap<FString, TSharedPtr<TArray<uint8>>>; // By name under their folder
	// A build of the match that this run of the editor made
	struct FBuild
	{
		FString Identity;               // Its simulation's, as hex: what a match says it runs
		FString Layout, Library, PackFile;
		TArray<uint8> Pack;             // Its assets'
		FFiles Files;                   // What it was built from
		FString Failure;

		/** Before: one it may share files with. */
		static TSharedRef<FBuild> Of(const FString& From, const FString& To, const FBuild* Before);
		/** Why a match that runs Then can't take this in. Empty where it can. */
		FString Unlike(const FBuild& Then) const;
	};
	// Another's edit, built here over what the build the match runs was made of, or this project's joined with others'
	struct FJob
	{
		FString Identity, From, To;     // What another's has to come to. Empty for one joined here...
		TSharedPtr<FBuild> Then, Of;    // ...of this project's build
		TArray<FString> Over;           // ...and the files where another changed the same lines
		TUniquePtr<FPurrProgram> Program;
	};

	void Offer();
	void Offer(FBuild& Code, const FBuild& Then, const FBuild& Of, const TArray<FString>& Over);
	void Undo(const FBuild& Then);
	void Forget();
	void Went();
	void Waits(const FString& Why);
	void Build(const FString& Identity, TConstArrayView<uint8> Bytes);
	void Start(FString Why, const FFiles& Files);
	static bool Unpack(TConstArrayView<uint8> Bytes, FFiles& Files, FString& Why);
	FString Lay(const FFiles& Files);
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
	int32 Pack = 0;                           // ...and the last pack, counted on from the project's
	bool bRoom = false;                       // The match has no host: everyone's edits go in, at a tick the players agree on
	FFiles Last;                              // The project's files as they last were in the match
	FString Looked;                           // What ran and the project's build, compared last
	FString Offered;                          // This project's edit that isn't in yet...
	TMap<FString, FFiles> Offers;             // ...and the project's files each of them was made of
	FString Coming;                           // Another's that isn't in yet...
	bool bSent = false;                       // ...which came with its files: this project's go in after it
	bool bDisplaces = false;                  // This project's took its place, whose Drops is still to come
	TOptional<FJob> Job;
	FTSTicker::FDelegateHandle Ticker;
	TSharedPtr<SNotificationItem> Asking, Noted;
};
