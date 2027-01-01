#include "PurrPackets.h"

#include "Components/ActorComponent.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PurrModule.h"
#include "PurrPacketFields.h"
#include "PurrPacketNodes.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectHash.h"

static const purr_unreal_api& Native()
{
	FString Why;
	return *FPurrModule::Native(Why); // A match runs, so it was loaded
}

FString FPurrPackets::NameOf(const UScriptStruct& Struct)
{
	return Struct.IsNative() ? Struct.GetStructCPPName() : Struct.GetName();
}

FPurrPackets::FType& FPurrPackets::TypeOf(const UScriptStruct& Struct)
{
	for (const TUniquePtr<FType>& One : Types)
	{
		if (One->Struct == &Struct) return *One;
	}
	FType& Made = *Types.Add_GetRef(MakeUnique<FType>());
	Made.Struct = &Struct;
	return Made;
}

bool FPurrPackets::MaySay(FType& Type, ESaid What)
{
	double& Said = Type.Said[int32(What)];
	const double Now = FPlatformTime::Seconds();
	if (Said > 0 && Now - Said < 5) return false;
	Said = Now;
	return true;
}

// Whether the running game has a number for it
bool FPurrPackets::Numbered(FType& Type)
{
	const UScriptStruct& Struct = *Type.Struct;
	if (Type.Run == Run && Type.First == Struct.PropertyLink) return Type.Number != 0;
	Type.Run = Run;
	Type.First = Struct.PropertyLink;
	Type.Number = 0;
	FString Why;
	if (&Struct == FMatchPacket::StaticStruct())
	{
		Why = TEXT("it's what a packet derives from. Give it a struct of its own, with USTRUCT(BlueprintType) above it and GENERATED_BODY() in it");
	}
	else if (const FString Shape = FPurrPacketFields::ShapeOf(Struct, Why); !Shape.IsEmpty())
	{
		// Unreal's own name for it, which has its module or its asset. In small letters, as FPurrPacketFields has the fields'
		FString Name = Struct.GetPathName().ToLower();
		Name.RemoveFromStart(TEXT("/script/"));
		Type.Number = Native().packet_type(Match, TCHAR_TO_UTF8(*Name), TCHAR_TO_UTF8(*Shape));
		if (!Type.Number) Why = UTF8_TO_TCHAR(Native().refused(Match));
	}
	UE_CLOG(!Type.Number, LogPurr, Error, TEXT("Packets of %s can't be sent or heard: %s"), *NameOf(Struct), *Why);
	return Type.Number != 0;
}

void FPurrPackets::Hear(const UScriptStruct& Struct, const TSharedRef<Purr::FPacketHearer>& Hearer)
{
	if (!IsInGameThread())
	{
		UE_LOG(LogPurr, Error, TEXT("Subscribe to %s was called on another thread, so it hears nothing. Call it on the game's, as in BeginPlay."), *NameOf(Struct));
		return;
	}
	if (!Hearer->Of.IsValid())
	{
		UE_LOG(LogPurr, Error, TEXT("Subscribe to %s was given no object, so it hears nothing. Give it the one whose method hears it: Subscribe<%s>(this, &UVoice::Heard)."), *NameOf(Struct), *NameOf(Struct));
		return;
	}
	FType& Type = TypeOf(Struct);
	const bool bHad = Type.Hearers.ContainsByPredicate([&Hearer](const TSharedRef<Purr::FPacketHearer>& One) { return One->Of == Hearer->Of && One->Kind && Hearer->Kind && One->Is(Hearer->Kind, Hearer->Method()); });
	if (bHad)
	{
		UE_LOG(LogPurr, Error, TEXT("%s already hears %s with that method, which is called once for each. Subscribe once, as in BeginPlay, or Unsubscribe first."), *Hearer->Of->GetName(), *NameOf(Struct));
		return;
	}
	Type.Hearers.Add(Hearer);
}

void FPurrPackets::Forget(const UScriptStruct& Struct, const UObject* Of, const ANSICHAR* Kind, const void* Method)
{
	TypeOf(Struct).Hearers.RemoveAll([&](const TSharedRef<Purr::FPacketHearer>& One)
	{
		const bool bIts = One->Of.Get(true) == Of && (!Kind || (One->Kind && One->Is(Kind, Method)));
		One->bGone |= bIts; // One being handed a packet right now may be next
		return bIts;
	});
}

bool FPurrPackets::Send(const UScriptStruct& Struct, const void* Value, const TConstArrayView<FPlayerID>* Players)
{
	const FString Name = NameOf(Struct);
	if (!IsInGameThread())
	{
		UE_LOG(LogPurr, Error, TEXT("SendPacket was called on another thread, so this %s wasn't sent. Keep what another thread made, like a microphone's sound, and send it from the game's: AsyncTask(ENamedThreads::GameThread, ...)."), *Name);
		return false;
	}
	FType& Type = TypeOf(Struct);
	if (!Match)
	{
		UE_CLOG(MaySay(Type, ESaid::NoMatch), LogPurr, Warning, TEXT("SendPacket: this machine is in no match, so %s wasn't sent. Send it once GetState() says Connected."), *Name);
		return false;
	}
	if (!Numbered(Type)) return false; // Said as it was found out
	TArray<uint32, TInlineAllocator<16>> To;
	for (int32 i = 0; Players && i < Players->Num(); i++)
	{
		const int32 Player = (*Players)[i].Number;
		if (Player <= 0)
		{
			UE_CLOG(MaySay(Type, ESaid::Nobody), LogPurr, Warning, TEXT("SendPacket: the player is nobody (%d), so %s wasn't sent. Give one of GetPlayers(), or leave the player out to send it to everyone else."), Player, *Name);
			return false;
		}
		To.Add(uint32(Player));
	}
	TArray<uint8> Bytes;
	FString Why;
	if (!FPurrPacketFields::Write(Owner, Struct, Value, Bytes, Why))
	{
		UE_CLOG(MaySay(Type, ESaid::Value), LogPurr, Warning, TEXT("SendPacket: %s %s, so it wasn't sent."), *Name, *Why);
		return false;
	}
	const uint32 Nobody = 0; // An empty list is no one, where none at all is everyone
	return Native().send_packet(Match, Type.Number, !Players ? nullptr : To.Num() ? To.GetData() : &Nobody, uint32(To.Num()), Bytes.GetData(), uint32(Bytes.Num()));
}

// One that hears now: in the world of the game whose match this is, begun and not on its way out
bool FPurrPackets::IsHere(const UObject* Object) const
{
	if (!::IsValid(Object) || Object->IsTemplate()) return false;
	const AActor* Actor = Cast<AActor>(Object);
	const UActorComponent* Part = Cast<UActorComponent>(Object);
	if ((Actor && (!Actor->HasActorBegunPlay() || Actor->IsActorBeingDestroyed())) || (Part && (!Part->HasBegunPlay() || Part->IsBeingDestroyed()))) return false;
	const UWorld* World = Object->GetWorld();
	return World && World->GetGameInstance() == Owner.GetGameInstance();
}

template <typename TDo>
static void EachOf(const UClass* Class, const TDo& Do)
{
	TArray<UObject*> All; // First, as Do may make or destroy one
	GetObjectsOfClass(Class, All, true, RF_ClassDefaultObject | RF_ArchetypeObject, EInternalObjectFlags::Garbage);
	for (UObject* One : All)
	{
		if (!Do(One)) return;
	}
}

// The On Packet events of the Blueprints in memory, and which of them anything here hears. A look at each class that has one,
// and through its objects only until one is found
void FPurrPackets::FindDrawn()
{
	TArray<FDrawn> Was = MoveTemp(Drawn);
	Drawn.Reset();
	for (const TUniquePtr<FType>& One : Types) One->bDrawn = false;
	EachOf(UPurrPacketHandlers::StaticClass(), [&](UObject* One)
	{
		const UPurrPacketHandlers* Its = CastChecked<UPurrPacketHandlers>(One);
		UBlueprintGeneratedClass* Class = Cast<UBlueprintGeneratedClass>(One->GetOuter());
		if (!Class || Class->HasAnyClassFlags(CLASS_NewerVersionExists) || !Class->DynamicBindingObjects.Contains(Its)) return true; // A class compiled again has others
		for (const FPurrPacketHandler& Handler : Its->Handlers)
		{
			if (!Handler.Packet) continue;
			FDrawn New{ Class, Handler.Function, Handler.Packet };
			if (const FDrawn* Had = Was.FindByPredicate([&](const FDrawn& Old) { return Old.Class == Class && Old.Function == New.Function; }); Had && IsHere(Had->Here.Get()))
			{
				New.Here = Had->Here;
			}
			else EachOf(Class, [&](UObject* Object)
			{
				if (IsHere(Object)) New.Here = Object;
				return !New.Here.IsValid();
			});
			if (New.Here.IsValid()) TypeOf(*Handler.Packet).bDrawn = true;
			Drawn.Add(New);
		}
		return true;
	});
}

void FPurrPackets::Tell()
{
	TArray<uint32> Hears;
	for (int32 i = Types.Num() - 1; i >= 0; i--)
	{
		if (!Types[i]->Struct.IsValid()) Types.RemoveAt(i); // Its module or its asset went
	}
	for (const TUniquePtr<FType>& One : Types)
	{
		One->Hearers.RemoveAll([](const TSharedRef<Purr::FPacketHearer>& Its) { return !Its->Of.IsValid(); });
		if ((!One->Hearers.Num() && !One->bDrawn) || !Numbered(*One))
		{
			One->bLeftOut = false;
			continue;
		}
		if (Hears.Num() == PURR_UNREAL_PACKET_TYPES)
		{
			UE_CLOG(!One->bLeftOut, LogPurr, Error, TEXT("This machine hears %d types of packets at most, so it doesn't hear %s. Unsubscribe from another first, or make several one type with a UPROPERTY that says which it is."), int32(PURR_UNREAL_PACKET_TYPES), *NameOf(*One->Struct));
			One->bLeftOut = true;
			continue;
		}
		One->bLeftOut = false;
		Hears.Add(One->Number);
	}
	if (Told.IsSet() ? *Told == Hears : Hears.IsEmpty()) return;
	const bool bHeard = Native().hear_packets(Match, Hears.GetData(), uint32(Hears.Num()));
	UE_CLOG(!bHeard, LogPurr, Error, TEXT("This machine hears no other packets than before: %s"), UTF8_TO_TCHAR(Native().refused(Match)));
	Told = MoveTemp(Hears);
}

// Who hears it may subscribe, send, or end the game
void FPurrPackets::Hand(FType& Type, FPlayerID Sender, TConstArrayView<uint8> Bytes)
{
	const UScriptStruct* Struct = Type.Struct.Get();
	if (!Struct) return;
	const FStructOnScope Packet(Struct);
	if (!FPurrPacketFields::Read(Owner, *Struct, const_cast<uint8*>(Packet.GetStructMemory()), Bytes)) return; // Only a changed game sends one that can't be read
	const TArray<TSharedRef<Purr::FPacketHearer>> Hearers = Type.Hearers;
	for (const TSharedRef<Purr::FPacketHearer>& One : Hearers)
	{
		if (!One->bGone && One->Of.IsValid()) One->Call(Sender, Packet.GetStructMemory());
	}
	const TArray<FDrawn> Events = Drawn;
	for (const FDrawn& Event : Events)
	{
		if (Event.Struct != Struct || !Event.Class.IsValid()) continue;
		EachOf(Event.Class.Get(), [&](UObject* Object)
		{
			UFunction* Function = IsHere(Object) ? Object->FindFunction(Event.Function) : nullptr;
			const FStructProperty* Its = Function ? CastField<FStructProperty>(Function->FindPropertyByName(TEXT("Packet"))) : nullptr;
			if (!Its || Its->Struct != Struct) return true;
			const FStructOnScope Takes(Function);
			uint8* At = const_cast<uint8*>(Takes.GetStructMemory());
			if (const FStructProperty* From = CastField<FStructProperty>(Function->FindPropertyByName(TEXT("Sender")))) *From->ContainerPtrToValuePtr<FPlayerID>(At) = Sender;
			Its->CopyCompleteValue(Its->ContainerPtrToValuePtr<void>(At), Packet.GetStructMemory());
			Object->ProcessEvent(Function, At);
			return true;
		});
	}
}

void FPurrPackets::Frame()
{
	if (!Match) return;
	const int32 Now = Run;
	FindDrawn();
	Tell();
	uint32 Sender, Number, Size;
	while (Match && Run == Now && Told.IsSet() && Told->Num())
	{
		const uint8* Bytes = Native().packet_next(Match, &Sender, &Number, &Size);
		if (!Bytes) return;
		const TUniquePtr<FType>* Type = Types.FindByPredicate([this, Number](const TUniquePtr<FType>& One) { return One->Run == Run && One->Number == Number; });
		if (Type) Hand(**Type, FPlayerID{ int32(Sender) }, MakeArrayView(Bytes, int32(Size)));
	}
}
