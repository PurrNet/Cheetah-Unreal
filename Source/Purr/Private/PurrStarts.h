#pragma once

#include "CoreMinimal.h"

/** Where a game hosts or joins by itself as it starts, by Project Settings' start flags (notes/unreal/start-flags.md). */
struct FPurrStarts
{
	static constexpr int32 Port = 7777; // The one Open and ConnectTo have where none is said

	/** Whether this process is one that Flags names. */
	static bool Has(int32 Flags);
	/** Whether the project's flags name it, to host or to join. */
	static bool Any();
	/** The code of the room its games meet in: this computer's own, of this project. */
	static FString Room();
	/** Whether a game on this computer takes players on the port, which is then joined directly. */
	static bool HostsHere();
};
