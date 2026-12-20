#include "MatchAuthenticator.h"

#include "PurrMatch.h"
#include "PurrModule.h"

// What a player reads where the check itself is at fault, as in the other engines
static const TCHAR* const Broke = TEXT("The host couldn't check this player. Try again.");

void UMatchAuthenticator::GetClientPayload_Implementation()
{
	UE_LOG(LogPurr, Error, TEXT("%s has no GetClientPayload, so this machine can't join. Override it, and call SendPayload in it."), *GetClass()->GetName());
	FailPayload(TEXT("This game can't say who its player is."));
}

void UMatchAuthenticator::ValidateClientPayload_Implementation(const FString& Payload, FJoiningPlayer Player)
{
	UE_LOG(LogPurr, Error, TEXT("%s has no ValidateClientPayload, so nobody can join. Override it, and call Accept or Deny in it."), *GetClass()->GetName());
	Deny(Player, Broke);
}

void UMatchAuthenticator::SendPayload(const FString& Payload)
{
	if (UPurrMatch* Of = Match())
	{
		Of->Prove(&Payload, FString());
	}
}

void UMatchAuthenticator::FailPayload(const FString& Message)
{
	if (UPurrMatch* Of = Match())
	{
		Of->Prove(nullptr, Message);
	}
}

void UMatchAuthenticator::Accept(FJoiningPlayer Player, const FString& Account)
{
	if (Account.IsEmpty())
	{
		UE_LOG(LogPurr, Error, TEXT("%s: Accept needs the player's account, like a Steam ID. If the check found no one, call Deny with why."), *GetClass()->GetName());
		Deny(Player, Broke);
	}
	else if (UPurrMatch* Of = Match())
	{
		Of->Answer(Player.Id, Account, FString());
	}
}

void UMatchAuthenticator::Deny(FJoiningPlayer Player, const FString& Message)
{
	if (UPurrMatch* Of = Match())
	{
		Of->Answer(Player.Id, FString(), Message);
	}
}

UPurrMatch* UMatchAuthenticator::Match() const
{
	UPurrMatch* Of = Cast<UPurrMatch>(GetOuter());
	return Of && Of->IsCheckedBy(this) ? Of : nullptr;
}

UWorld* UMatchAuthenticator::GetWorld() const
{
	const UPurrMatch* Of = Cast<UPurrMatch>(GetOuter());
	return Of ? Of->GetTickableGameObjectWorld() : nullptr;
}
