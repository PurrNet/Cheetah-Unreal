#pragma once

#include "CoreMinimal.h"

/**
 * Anonymous usage counts, as Unity's package sends them (docs/pages/telemetry.md says what, and how to turn it off): one as
 * the project is opened in the editor, and one as this machine opens a room or is in a match with others.
 */
struct PURR_API FPurrTelemetry
{
	static void Started();
	static void Connection(const FString& Transport, int32 Players);

	/** What carries a match, or nothing for one with no room and nobody else in it, which isn't counted. */
	static FString TransportOf(int32 Consensus, bool bServer, int32 Players, const FString& Room);

	/** Whether a process may send at all, whatever the project says. */
	static bool MaySend(bool bWindow, const FString& Ci);

	/** Whether this one does: that, and Project Settings > Plugins > PurrNet Cheetah > Privacy > Send Telemetry. */
	static bool IsOn();

	/** The project's id: a hash of the one Unreal gave it (Project Settings > Description > Project ID), "" for none. */
	static FString ProjectOf(const FGuid& Id);

	// A test's own
	static FString Endpoint;
	static TFunction<bool()> Allowed;
	static TFunction<void(const FString& Json)> Send;
};
