#pragma once

#include "CoreMinimal.h"

namespace Purr
{
	/** What a class is called in the match: a C++ one's own name, a Blueprint's with which one it is, as two may share a name. */
	PURR_API FString CodeName(const UClass& Class);

	/** What a property is called there. A Blueprint's may have spaces, or any letter. */
	PURR_API FString CodeName(const FProperty& Property);

	/** Any name as C++ takes one. */
	PURR_API FString CodeName(const FString& Name);

	/** The hash the match's animators know a name by: Unity's Animator.StringToHash of it in small letters (compiler/unreal/animator.inc). The game thread's. */
	PURR_API int32 NameHash(const FString& Name);
	PURR_API int32 NameHash(FName Name);
}
