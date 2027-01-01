#pragma once

#include "CoreMinimal.h"

namespace Purr
{
	/** What a function of Unreal's libraries is in simulated C++, by its name, null for none. {0} is the first thing it takes, by its own order. */
	PURREDITOR_API const TCHAR* LibraryForm(FName Function);

	/** What of an Actor's own a simulated graph may call. */
	PURREDITOR_API const TCHAR* ActorForm(FName Function);
	/** Of Cheetah > Input, a call that gives its answers by its outputs: {Name} is the pin of that name. */
	PURREDITOR_API const TCHAR* AskedForm(FName Function);

	/** Add_VectorVector and its like: the operator, where the match has it for their type. */
	PURREDITOR_API const TCHAR* OperatorOf(const FString& Function);

	/** What to say of Random Array Item and its like, which would roll on each machine alone, null for any other. */
	const TCHAR* RollsArray(FName Function);

	/** `Said` as C++ writes it: TEXT("..."). */
	FString Quoted(const FString& Said);
}
