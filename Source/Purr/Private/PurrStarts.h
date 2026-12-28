#pragma once

#include "CoreMinimal.h"

/** Where a game starts a match, hosts or joins by itself, by Project Settings' start flags. */
struct FPurrStarts
{
	static constexpr int32 Port = 7777; // The one Open and ConnectTo have where none is said

	/** Whether this process is one that Flags names. */
	static bool Has(int32 Flags);
	/** Whether the project's flags have games meet in the test room, and name this one. */
	static bool Meets();
	/** Whether what this process opens is that room: where the flags host, in a Consensus game where they join too, and in the editor where they say anything, for its Host button. */
	static bool OpensRoom();
	/** The code of the room its games meet in: this computer's own, of this project. */
	static FString Room();
	/** Whether a game on this computer takes players on the port, which is then joined directly. */
	static bool HostsHere(int32 At = Port);
	/** Whether this process runs a match for players and draws nothing, packaged. */
	static bool IsServerBuild();
};
