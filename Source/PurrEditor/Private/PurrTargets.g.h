// Written by tools/targets.mjs from notes/frontends/targets.json: change the list, and run it.
#pragma once

#include "CoreMinimal.h"

/** A system that the plugin packages a match and builds dedicated servers for: from the one list every engine's package has. */
struct FPurrTarget
{
	FString System, Name; // windows, Windows
	FString Flag;         // What purr is asked for it with: --linux. Empty where it's the system purr runs on
	TArray<FString> From; // The systems it's built on

	static const TArray<FPurrTarget>& All()
	{
		static const TArray<FPurrTarget> Is = {
			{ TEXT("windows"), TEXT("Windows"), TEXT(""), { TEXT("windows") } },
			{ TEXT("linux"), TEXT("Linux"), TEXT("--linux"), { TEXT("windows"), TEXT("linux"), TEXT("macos") } },
			{ TEXT("macos"), TEXT("macOS"), TEXT(""), { TEXT("macos") } },
		};
		return Is;
	}

	/** A system as the list names it, from Unreal's name of it: Windows, Win64, Linux, Mac. */
	static FString SystemOf(const FString& Unreal)
	{
		return Unreal.StartsWith(TEXT("Win")) ? FString(TEXT("windows")) : Unreal == TEXT("Mac") ? FString(TEXT("macos")) : Unreal.ToLower();
	}

	/** Null for one that has none. */
	static const FPurrTarget* Find(const FString& System) { return All().FindByPredicate([&System](const FPurrTarget& One) { return One.System == System; }); }

	/** The system this editor runs on. */
	static FString Here() { return SystemOf(FPlatformProperties::IniPlatformName()); }

	bool IsBuiltHere() const { return From.Contains(Here()); }
};
