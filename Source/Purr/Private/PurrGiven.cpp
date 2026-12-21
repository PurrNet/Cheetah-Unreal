#include "PurrGiven.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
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

// What a pointer in it holds that is no Actor of the match's: the match would have nothing there
static const UObject* Stray(const FProperty& Type, const void* Value)
{
	if (const FObjectPropertyBase* Pointer = CastField<FObjectPropertyBase>(&Type))
	{
		const UObject* Held = Pointer->GetObjectPropertyValue(Value);
		Purr::FArgument One;
		Purr::PackActor(One, Purr::ActorOf(Held));
		return Held && !One.Bytes.ContainsByPredicate([](uint8 Byte) { return Byte != 0; }) ? Held : nullptr;
	}
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Type))
	{
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
		{
			if (const UObject* Held = Stray(**It, It->ContainerPtrToValuePtr<void>(Value)))
			{
				return Held;
			}
		}
	}
	return nullptr;
}

bool FPurrGiven::Set(const UScriptStruct& Struct, const void* Value)
{
	const FString Called = Struct.GetStructCPPName();
	if (!Struct.IsChildOf(FMatchInput::StaticStruct()) || &Struct == FMatchInput::StaticStruct())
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
		if (It->ArrayDim != 1 || !Purr::PackValue(To, **It, From, false) || (To.Kind != Purr::FArgument::Plain && To.Kind != Purr::FArgument::Struct))
		{
			Name.Reset(); // Half of it is no input
			return Refuse(FString::Printf(TEXT("%s can't hold %s, a %s: each tick's is sent. It holds numbers, bool, enums, vectors, rotators, players, pointers to simulated Actors and structs of those. For the rest send a COMMAND when it changes"),
				*Called, *It->GetName(), *It->GetCPPType()));
		}
		if (const UObject* Held = Stray(**It, From))
		{
			Name.Reset();
			return Refuse(FString::Printf(TEXT("%s's %s has %s, which the match doesn't have. Point it at an Actor of the match, or at nothing"), *Called, *It->GetName(), *Held->GetName()));
		}
	}
	Fields.SetNum(At);
	Of = &Struct;
	Name = Called;
	bWaits = true;
	return true;
}

bool FPurrGiven::Give(const purr_unreal_api& Api, purr_unreal_match* Match)
{
	TArray<purr_unreal_named, TInlineAllocator<16>> All;
	for (const FHeld& Field : Fields)
	{
		purr_unreal_named& One = All.AddZeroed_GetRef();
		One.name = Field.Name.GetData();
		One.value.kind = Field.Value.Kind == Purr::FArgument::Struct ? PURR_UNREAL_STRUCT : PURR_UNREAL_PLAIN;
		One.value.data = Field.Value.Bytes.GetData();
		One.value.size = Field.Value.Size;
		One.value.count = Field.Value.Count;
		One.value.parts = Field.Value.Parts.GetData();
	}
	char Why[1024] = "";
	const purr_unreal_input_set Is = Api.set_input(Match, TCHAR_TO_UTF8(*Name), All.GetData(), uint32(All.Num()), Why, sizeof Why);
	bWaits = Is == PURR_UNREAL_INPUT_LATER;
	Build = Api.build(Match);
	if (Is == PURR_UNREAL_INPUT_REFUSED)
	{
		return Refuse(UTF8_TO_TCHAR(Why));
	}
	Said.Reset();
	return true;
}

void FPurrGiven::Renew(const purr_unreal_api& Api, purr_unreal_match* Match)
{
	if (!Name.IsEmpty() && (bWaits || Api.build(Match) != Build))
	{
		Give(Api, Match);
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

bool Purr::SetInput(const UScriptStruct& Struct, const void* Value, const UObject* In)
{
	const UGameInstance* Game = RunningGame(In);
	UPurrMatch* Match = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	if (!Match)
	{
		UE_LOG(LogPurr, Error, TEXT("%s was set outside a running game, so no match has it. Call Session::SetInput from the game's own code: an Actor's Tick, a component's, a Player Controller's or a widget's."), *Struct.GetStructCPPName());
		return false;
	}
	return Match->SetInput(Struct, Value);
}
