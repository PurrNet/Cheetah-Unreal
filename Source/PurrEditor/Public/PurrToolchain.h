#pragma once

#include "Async/Future.h"
#include "CoreMinimal.h"
#include <atomic>

/**
 * The plugin's own purr: the one its release names (purr.json, written by tools/release.mjs), fetched once a machine,
 * without asking, into the folder the Unity package and the Godot addon keep theirs in (notes/unreal/purr-fetch.md).
 */
class PURREDITOR_API FPurrToolchain
{
public:
	enum class EPhase : uint8
	{
		None,     // The plugin names no purr (a checkout's)
		Missing,  // ...or none for this system: GetWords says what to do
		Idle,
		Fetching,
		Ready,
		Failed,   // GetWords says why, and what to do
	};

	/** The plugin's, read from its files once. */
	static FPurrToolchain& The();

	/** Release: the text of purr.json. Version: the plugin's. */
	FPurrToolchain(const FString& Release, const FString& InVersion, const FString& InHost = HostName());
	~FPurrToolchain() { Stop(); }

	/** Begins the fetch where purr isn't there and none is going on. One that failed is made again. */
	void Begin();

	/** Ends the fetch. What came stays, and the next goes on from there. */
	void Stop();

	EPhase GetPhase() const { return Phase; }
	const FString& GetWords() const { return Words; }
	const FString& GetFolder() const { return Folder; }
	FString GetCommand() const { return Folder / TEXT("bin") / Executable(); }
	float GetProgress() const { return Bytes > 0 ? float(double(Got) / double(Bytes)) : 0.0f; }

	/** The purr that builds the game: the preferences' Purr Path, $PURR, the plugin's own, then PATH's where it names none. Empty for
	 * none yet, or for a named one of another version than the plugin's, which Why says. */
	static FString FindPurr(FString* Why = nullptr);

	/** What a purr says its version is (`purr --version`: "purr 0.3.0"), or empty where it doesn't say. Asked once of a file as it is. */
	static FString VersionOf(const FString& Purr);

	/** Whether a purr Where names, which says it's Has, builds for a plugin that needs Wanted: the same, or its numbers with -dev.
	 * One that doesn't say is let through, as is any where the plugin needs none (a checkout's). Else Why says both and what to do. */
	static bool Fits(const FString& Wanted, const FString& Has, const FString& Purr, const TCHAR* Where, FString& Why);

	static FString HostName();
	static const TCHAR* Executable();

	float RetrySeconds = 2.0f; // The first wait before asking again; a test's is shorter

private:
	FString Fetch();
	FString Download();
	FString Ask(int64 Have, bool& bAgain);
	FString Unpack(const TArray64<uint8>& Zip);
	FString Place();
	bool Wait(float Seconds) const;

	FString Version, Host, Url, Folder, Part, Unpacked, Hash, Words;
	int64 Bytes = 0;
	std::atomic<int64> Got = 0;
	std::atomic<EPhase> Phase = EPhase::None;
	std::atomic<bool> bStop = false;
	TFuture<void> Running;
};
