#include "PurrStarts.h"

#include "Misc/App.h"
#include "PurrSettings.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

bool FPurrStarts::Has(int32 Flags)
{
	if (IsRunningCommandlet())
	{
		return false;
	}
	EPurrStartFlags Here;
	if (FPlatformProperties::RequiresCookedData())
	{
		Here = FApp::CanEverRender() ? EPurrStartFlags::ClientBuild : EPurrStartFlags::ServerBuild;
	}
	else
	{
		Here = GIsEditor ? EPurrStartFlags::Editor : EPurrStartFlags::StandaloneGame;
	}
	return (Flags & int32(Here)) != 0;
}

bool FPurrStarts::Meets()
{
	const UPurrSettings* Settings = GetDefault<UPurrSettings>();
	return (Settings->HostingMode == EPurrHostingMode::PlayerHosted || Settings->HostingMode == EPurrHostingMode::Consensus)
		&& Has(Settings->StartServerFlags | Settings->StartClientFlags);
}

bool FPurrStarts::OpensRoom()
{
	const UPurrSettings* Settings = GetDefault<UPurrSettings>();
	return Meets() && (GIsEditor || Settings->HostingMode == EPurrHostingMode::Consensus || Has(Settings->StartServerFlags));
}

bool FPurrStarts::IsServerBuild()
{
	return FPlatformProperties::RequiresCookedData() && !FApp::CanEverRender();
}

FString FPurrStarts::Room()
{
	// FNV-1a over the project and the login, mixed so that two a letter apart have codes nothing alike. PurrRunner's TestRoom
	const FTCHARToUTF8 Of(*(FString(FApp::GetProjectName()) + TEXT("\n") + FPlatformMisc::GetLoginId()));
	uint64 Hash = 14695981039346656037ull;
	for (int32 I = 0; I < Of.Length(); I++)
	{
		Hash = (Hash ^ uint8(Of.Get()[I])) * 1099511628211ull;
	}
	Hash = (Hash ^ (Hash >> 33)) * 0xff51afd7ed558ccdull;
	Hash ^= Hash >> 33;
	const TCHAR* const Letters = TEXT("23456789ABCDEFGHJKLMNPQRSTUVWXYZ"); // PURR_ROOM_CODE_LETTERS
	FString Code;
	for (int32 I = 0; I < 6; I++, Hash >>= 5)
	{
		Code += Letters[Hash & 31];
	}
	return Code;
}

// A port nobody has answers a byte with an error
bool FPurrStarts::HostsHere(int32 At)
{
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	const FUniqueSocket Socket = Sockets ? Sockets->CreateUniqueSocket(NAME_DGram, TEXT("Purr"), FNetworkProtocolTypes::IPv4) : nullptr;
	if (!Socket)
	{
		return false;
	}
	const TSharedRef<FInternetAddr> Here = Sockets->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
	Here->SetLoopbackAddress();
	Here->SetPort(At);
	uint8 Bytes[16] = {};
	int32 Count = 0;
	if (!Socket->SetNonBlocking(true) || !Socket->Connect(*Here) || !Socket->Send(Bytes, 1, Count))
	{
		return false;
	}
	// Until there's an answer or an error. What it returns isn't asked: on Linux it says no to an error
	Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(100));
	return Socket->Recv(Bytes, sizeof Bytes, Count) || Sockets->GetLastErrorCode() == SE_EWOULDBLOCK; // It took the byte and says nothing
}
