#pragma once

#include "CoreMinimal.h"

namespace Purr
{
	/** What a class is called in the match: a C++ one's own name, a Blueprint's with which one it is, as two may share a name. */
	PURR_API FString CodeName(const UClass& Class);

	/** ...and an area's of a NavMesh, UNavArea_Road: a Blueprint's begins as that does too, so that simulated code knows it for one. */
	PURR_API FString AreaName(const UClass& Area);

	/** ...what reaches an interface, IDamageable of UDamageable, and with "U" that one: a Blueprint Interface's has neither. */
	PURR_API FString FaceName(const UClass& Interface, const TCHAR* First = TEXT("I"));

	/** ...a struct, and an enum: a C++ one's own, and one made in the editor with which it is. */
	PURR_API FString CodeName(const UScriptStruct& Struct);
	PURR_API FString CodeName(const UEnum& Enum);

	/** What a property is called there. A Blueprint's may have spaces, or any letter, and one of a struct made in the editor has its id at its end, which is left out. */
	PURR_API FString CodeName(const FProperty& Property);

	/**
	 * Whether a struct may have members the match has none of, a texture or a colour: a row of a Data Table, or one made in
	 * the editor.
	 */
	PURR_API bool IsLoose(const UStruct& Struct);
	/** Which those are, by game.fields' `left` lines, and whether one is. The game thread's. */
	void LearnLeft(TConstArrayView<FString> Lines);
	bool IsLeft(const UStruct& Of, const FProperty& Member);

	/** Any name as C++ takes one. */
	PURR_API FString CodeName(const FString& Name);

	/**
	 * An FName as the match has it: a text, empty for None. A map's key and a set's item are in small letters, as the match
	 * tells keys apart by their letters and Unreal doesn't.
	 */
	PURR_API FString NameText(const FNameProperty& Type, const void* Value);
	PURR_API FString NameText(FName Name, bool bKey = false);
	/** ...and back. What is longer than Unreal has names is cut, where Unreal would end the game. */
	PURR_API FName NameOf(FStringView Text);

	/** The hash the match's animators know a name by: Unity's Animator.StringToHash of it in small letters (compiler/unreal/animator.inc). The game thread's. */
	PURR_API int32 NameHash(const FString& Name);
	PURR_API int32 NameHash(FName Name);

	/** What a field of Copy Match Field that an Actor's place is holds, null for any other: "Actor Location", "Actor Rotation" and "Actor Transform". */
	PURR_API const UScriptStruct* FieldOfPlace(FName Field);
	constexpr const TCHAR* PlaceFields[] = { TEXT("Actor Location"), TEXT("Actor Rotation"), TEXT("Actor Transform") };

	/** Which streamed level of the match those say they're of (PurrStreamActor): Unreal loads what they're in as it does a streamed one. */
	constexpr int32 Instances = -3;
}
