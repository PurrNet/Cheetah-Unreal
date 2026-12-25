#include "PurrResult.h"

#include "PurrGiven.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "Simulated.h"

void* FPurrResult::Get(const UPurrMatch* Match, const UScriptStruct& Struct, uint64 Frame)
{
	if (At == Frame && Shown.GetStruct() == &Struct)
	{
		return Shown.GetStructMemory();
	}
	Check();
	if (Shown.GetStruct() != &Struct)
	{
		Shown.Initialize(&Struct);
	}
	At = Frame;
	FString Why;
	if (Match && !Match->CopyResult(Struct, Shown.GetStructMemory(), Why))
	{
		Shown.Initialize(&Struct); // As one starts, not the last match's
	}
	if (Why != Said)
	{
		Said = Why;
		if (!Why.IsEmpty())
		{
			UE_LOG(LogPurr, Error, TEXT("Match::Result<%s>() gives one as it starts: %s."), *Purr::CodeName(Struct), *Why);
		}
	}
#if !UE_BUILD_SHIPPING
	Was.Initialize(&Struct);
	Struct.CopyScriptStruct(Was.GetStructMemory(), Shown.GetStructMemory());
#endif
	return Shown.GetStructMemory();
}

void FPurrResult::Check()
{
#if !UE_BUILD_SHIPPING
	const UScriptStruct* Struct = Cast<UScriptStruct>(Shown.GetStruct());
	if (Struct && Was.IsValid() && !Struct->CompareScriptStruct(Shown.GetStructMemory(), Was.GetStructMemory(), PPF_None))
	{
		const FString Name = Purr::CodeName(*Struct);
		Struct->CopyScriptStruct(Shown.GetStructMemory(), Was.GetStructMemory());
		UE_LOG(LogPurr, Error, TEXT("Code that isn't simulated changed Match::Result<%s>(), which is this machine's copy there, so the match doesn't have the change. Set it in a SIMULATE, ON or COMMAND method, or what they call. Tick, BeginPlay and widgets read it."), *Name);
	}
#endif
}

void* Purr::Result(const UScriptStruct& Struct)
{
	if (UPurrMatch* Match = RunningMatch(nullptr))
	{
		return Match->Result(Struct);
	}
	// No game runs: each as one starts, and never freed, as Unreal's own types go first when the program ends
	static TMap<const UScriptStruct*, TSharedPtr<FPurrResult>>& None = *new TMap<const UScriptStruct*, TSharedPtr<FPurrResult>>();
	TSharedPtr<FPurrResult>& Its = None.FindOrAdd(&Struct);
	Its = MakeShared<FPurrResult>();
	return Its->Get(nullptr, Struct, 1);
}
