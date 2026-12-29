#include "PurrGiven.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "PurrAssets.h"
#include "PurrCurves.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "UObject/UnrealType.h"

bool FPurrGiven::Refuse(const FString& Why)
{
	if (Why != Said)
	{
		Said = Why;
		UE_LOG(LogPurr, Error, TEXT("%s."), *Why);
	}
	return false;
}

// What a pointer in it holds that is no Actor, data asset or curve of the match's: the match would have nothing there. Empty
// for none. Instead: what it could be
static FString Stray(const FProperty& Type, const void* Value, const TCHAR*& Instead)
{
	if (const FObjectPropertyBase* Pointer = CastField<FObjectPropertyBase>(&Type))
	{
		const UObject* Held = Pointer->GetObjectPropertyValue(Value);
		Purr::FArgument One;
		if (int32 Number; Purr::IsAsset(Pointer->PropertyClass))
		{
			Instead = Pointer->PropertyClass->IsChildOf(UCurveBase::StaticClass()) ? TEXT("a curve saved in the project's Content") : TEXT("a data asset saved in the project's Content");
			return FPurrAssets::Number(Held, Number) ? FString() : Held->GetName();
		}
		Purr::PackObject(One, Pointer->PropertyClass, Held);
		Instead = TEXT("an Actor of the match");
		return Held && !One.Bytes.ContainsByPredicate([](uint8 Byte) { return Byte != 0; }) ? Held->GetName() : FString();
	}
	if (const FInterfaceProperty* Interface = CastField<FInterfaceProperty>(&Type))
	{
		const UObject* Held = Interface->GetPropertyValue(Value).GetObject();
		Purr::FArgument One;
		Purr::PackInterface(One, Held);
		Instead = TEXT("an Actor of the match");
		return Held && !One.Bytes.ContainsByPredicate([](uint8 Byte) { return Byte != 0; }) ? Held->GetName() : FString();
	}
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Type))
	{
		if (int32 Number; FPurrCurve::IsOne(Struct->Struct))
		{
			Instead = TEXT("one of the project's curves, as Details had it when the match was built");
			return FPurrAssets::Number(*Struct->Struct, Value, Number) ? FString() : FString(TEXT("a curve"));
		}
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
		{
			if (const FString Held = Stray(**It, It->ContainerPtrToValuePtr<void>(Value), Instead); !Held.IsEmpty())
			{
				return Held;
			}
		}
	}
	return FString();
}

// Whether each tick's can have it: nothing of any length in it
static bool IsPlain(const Purr::FArgument& Value)
{
	return Value.Kind == Purr::FArgument::Plain || (Value.Kind == Purr::FArgument::Struct && !Value.Parts.ContainsByPredicate([](const Purr::FArgument& One) { return !IsPlain(One); }));
}

bool FPurrGiven::Set(const UScriptStruct& Struct, const FString& Called, const void* Value)
{
	if (Struct.IsNative() && (!Struct.IsChildOf(FMatchInput::StaticStruct()) || &Struct == FMatchInput::StaticStruct())) // One made in the editor derives from nothing
	{
		return Refuse(FString::Printf(TEXT("%s can't be the player's input. Set a USTRUCT of your own that derives from FMatchInput: struct FAim : public FMatchInput"), *Called));
	}
	// Set every frame, so its names and their memory are kept
	const bool bKnown = Of == &Struct && Name == Called;
	int32 At = 0;
	for (TFieldIterator<FProperty> It(&Struct); It; ++It, ++At)
	{
		if (!bKnown || !Fields.IsValidIndex(At))
		{
			const FTCHARToUTF8 Letters(*Purr::CodeName(**It));
			Fields.SetNum(At + 1);
			Fields[At].Name.Reset();
			Fields[At].Name.Append(Letters.Get(), Letters.Length());
			Fields[At].Name.Add('\0');
		}
		const void* From = It->ContainerPtrToValuePtr<void>(Value);
		Purr::FArgument& To = Fields[At].Value;
		To.Kind = Purr::FArgument::Plain;
		To.Size = To.Count = 0;
		To.Bytes.Reset();
		To.Parts.Reset();
		if (It->ArrayDim != 1 || !Purr::PackValue(To, **It, From, false) || !IsPlain(To))
		{
			Name.Reset(); // Half of it is no input
			return Refuse(FString::Printf(TEXT("%s can't hold %s, a %s: each tick's is sent. It holds numbers, bool, enums, vectors, rotators, players, pointers to simulated Actors and to data assets, curves, and structs of those. For the rest send a COMMAND when it changes"),
				Struct.IsNative() ? *Called : *Struct.GetName(), *Struct.GetAuthoredNameForField(*It), *It->GetCPPType()));
		}
		const TCHAR* Instead = TEXT("");
		if (const FString Held = Stray(**It, From, Instead); !Held.IsEmpty())
		{
			Name.Reset();
			return Refuse(FString::Printf(TEXT("%s's %s has %s, which the match doesn't have. Point it at %s, or at nothing"),
				Struct.IsNative() ? *Called : *Struct.GetName(), *Struct.GetAuthoredNameForField(*It), *Held, Instead));
		}
	}
	Fields.SetNum(At);
	Of = &Struct;
	Name = Called;
	bWaits = true;
	return true;
}

bool FPurrGiven::Give(const purr_unreal_api& Api, purr_unreal_match* Match, bool bWaited)
{
	TArray<purr_unreal_named, TInlineAllocator<16>> All;
	FPurrParts Parts;
	for (const FHeld& Field : Fields)
	{
		All.Add({ Field.Name.GetData(), Parts.Of(Field.Value) });
	}
	char Why[1024] = "";
	const purr_unreal_input_set Is = Api.set_input(Match, TCHAR_TO_UTF8(*Name), All.GetData(), uint32(All.Num()), bWaited, Why, sizeof Why);
	bWaits = Is == PURR_UNREAL_INPUT_LATER;
	if (Is == PURR_UNREAL_INPUT_REFUSED)
	{
		FString Its = UTF8_TO_TCHAR(Why);
		Its.RemoveFromEnd(TEXT("."));
		return Refuse(Its);
	}
	Said.Reset();
	return true;
}

void FPurrGiven::Renew(const purr_unreal_api& Api, purr_unreal_match* Match)
{
	if (!Name.IsEmpty() && bWaits)
	{
		Give(Api, Match, true);
	}
}

void FPurrGiven::Again()
{
	bWaits = true;
	Said.Reset();
}

// The game this machine's code runs for: the one whose world ticks or, between ticks, the only one there is
static const UGameInstance* RunningGame(const UObject* In)
{
	const UWorld* World = GWorld;
	if (In)
	{
		World = GEngine ? GEngine->GetWorldFromContextObject(In, EGetWorldErrorMode::ReturnNull) : nullptr;
	}
	const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	if (Game || In || !GEngine)
	{
		return Game;
	}
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		const UGameInstance* One = Context.OwningGameInstance;
		if (Game && One && One != Game)
		{
			return nullptr;
		}
		Game = One ? One : Game;
	}
	return Game;
}

UPurrMatch* Purr::RunningMatch(const UObject* In)
{
	const UGameInstance* Game = RunningGame(In);
	return Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
}

bool Purr::SetInput(const UScriptStruct& Struct, const void* Value, const UObject* In)
{
	UPurrMatch* Match = RunningMatch(In);
	if (!Match)
	{
		UE_LOG(LogPurr, Error, TEXT("%s was set outside a running game, so no match has it. Call Session::SetInput from the game's own code: an Actor's Tick, a component's, a Player Controller's or a widget's."), *Struct.GetStructCPPName());
		return false;
	}
	return Match->SetInput(Struct, Value);
}
