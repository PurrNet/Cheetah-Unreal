#pragma once

#include "CoreMinimal.h"

struct purr_get;

/**
 * The plugin's own purr: the one its release names (purr.json, written by tools/release.mjs), fetched once a machine,
 * without asking, into the folder every engine's package keeps its own in. The fetch is the native library's, and
 * Godot's is the same (platform/editor/get_purr.h, notes/unreal/purr-fetch.md).
 */
class PURREDITOR_API FPurrToolchain
{
public:
	enum class EPhase : uint8 // PURR_UNREAL_GET_*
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

	/** Release: the text of purr.json. Version: the plugin's. RetrySeconds: a test's first wait before asking again, 0 for the usual. */
	FPurrToolchain(const FString& Release, const FString& InVersion, float RetrySeconds = 0.0f);
	~FPurrToolchain();
	UE_NONCOPYABLE(FPurrToolchain)

	/** Begins the fetch where purr isn't there and none is going on. One that failed is made again. */
	void Begin();

	/** Ends the fetch. What came stays, and the next goes on from there. */
	void Stop();

	EPhase GetPhase() const;
	FString GetWords() const;
	FString GetFolder() const;
	FString GetCommand() const;
	float GetProgress() const;

	/** The purr that builds the game: the one $PURR_COMMAND, $PURR or the preferences' Purr Path names, the plugin's own, then
	 * PATH's where the plugin names none. Empty for none yet, or for a named one of another version than the plugin's, which
	 * Why says. */
	static FString FindPurr(FString* Why = nullptr);

	/** Whether the developer named a purr, which is then built with in place of the plugin's own. */
	static bool IsNamed();

	/** Whether a purr the developer named builds for this plugin: `purr --for` says so of the plugin's version and its -dev, and
	 * any does for a checkout's plugin. Else Why says both and what to do. Variable: the environment variable that names it, null
	 * for the preferences. Asked once of a file as it is. */
	bool Fits(const FString& Purr, const TCHAR* Variable, FString& Why) const;

	static const TCHAR* Executable();

private:
	static FString Named(const TCHAR*& Variable);
	EPhase Read(FString* Words, float* Progress) const;

	FString Version, Broken; // Broken: why the native library isn't there
	purr_get* Get = nullptr;
};
