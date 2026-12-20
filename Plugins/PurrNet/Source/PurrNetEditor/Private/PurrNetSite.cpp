#include "PurrNetSite.h"

#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HttpModule.h"
#include "IPAddress.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

namespace
{
	constexpr float Patience = 60;

	FString Words(const TArray<uint8>& Body)
	{
		return FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Body.GetData()), Body.Num());
	}

	FString Said(const TArray<uint8>& Body, const TCHAR* Name)
	{
		TSharedPtr<FJsonObject> Is;
		FString Out;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Words(Body)), Is) && Is)
		{
			Is->TryGetStringField(Name, Out);
		}
		return Out;
	}

	FString KeyFile()
	{
		const FString Folder = FPlatformMisc::GetEnvironmentVariable(TEXT("PURRNET_CONFIG"));
		return (Folder.IsEmpty() ? FString(FPlatformProcess::UserSettingsDir()) / TEXT("PurrNet") : Folder) / TEXT("unreal-account.txt");
	}
}

FPurrNetSite::~FPurrNetSite()
{
	Cancel();
}

FString FPurrNetSite::Api()
{
	FString Other = FPlatformMisc::GetEnvironmentVariable(TEXT("PURRNET_API"));
	Other.RemoveFromEnd(TEXT("/"));
	return Other.IsEmpty() ? TEXT("https://purrnet.dev/api") : Other;
}

FString FPurrNetSite::Key()
{
	FString Key;
	FFileHelper::LoadFileToString(Key, *KeyFile(), FFileHelper::EHashOptions::None, FILEREAD_Silent);
	return Key.TrimStartAndEnd();
}

FString FPurrNetSite::Keep(const FString& Key)
{
	for (const TCHAR Letter : Key) // It goes into a header
	{
		if (Letter <= ' ' || Letter > 126)
		{
			return TEXT("That isn't a PurrNet API key: it has a space or a letter no key has. Copy it again from purrnet.dev/profile.");
		}
	}
	return FFileHelper::SaveStringToFile(Key, *KeyFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ? FString()
		: FString::Printf(TEXT("Couldn't save the sign-in to %s. Check that the folder can be written."), *KeyFile());
}

void FPurrNetSite::Forget()
{
	IFileManager::Get().Delete(*KeyFile(), false, true, true);
}

void FPurrNetSite::Ask(const FString& Url, TFunction<void(const TArray<uint8>&, const FString&)> Then)
{
	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetHeader(TEXT("User-Agent"), TEXT("PurrNet-Unreal"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetActivityTimeout(Patience);
	// The key is for purrnet.dev alone: a zip is on another host
	const FString Key = FPurrNetSite::Key();
	if (!Key.IsEmpty() && Url.StartsWith(Api() + TEXT("/"), ESearchCase::CaseSensitive))
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Key);
	}
	Request->OnProcessRequestComplete().BindLambda([Then = MoveTemp(Then), bKey = !Key.IsEmpty()](FHttpRequestPtr, FHttpResponsePtr Response, bool bDone)
	{
		static const TArray<uint8> None;
		if (!bDone || !Response)
		{
			Then(None, TEXT("Can't reach purrnet.dev. Check your connection, and try again."));
			return;
		}
		const int32 Code = Response->GetResponseCode();
		if (Code >= 200 && Code < 300)
		{
			Then(Response->GetContent(), FString());
			return;
		}
		FString Why = Said(Response->GetContent(), TEXT("error"));
		Why = Why.IsEmpty() ? FString::Printf(TEXT("(%d)"), Code) : FString::Printf(TEXT("%s (%d)"), *Why, Code);
		Then(None, Code == 401 ? (bKey ? TEXT("Your sign-in expired: ") + Why + TEXT(". Press Sign Out, then Sign In.") : TEXT("Press Sign In at the top of this window first: ") + Why + TEXT("."))
			: Code == 403 ? TEXT("Your account needs a membership for this package: ") + Why + TEXT(". See purrnet.dev/packages.")
			: Code == 404 ? TEXT("purrnet.dev doesn't have it: ") + Why + TEXT(". Press Refresh to update the list.")
			: Code == 429 ? FString(TEXT("Too many requests to purrnet.dev (429). Wait a minute and try again."))
			: TEXT("purrnet.dev answered ") + Why + TEXT(". Try again in a moment."));
	});
	Request->ProcessRequest();
}

void FPurrNetSite::Me(TFunction<void(const FString&, const FString&)> Then)
{
	Ask(Api() + TEXT("/me"), [Then = MoveTemp(Then)](const TArray<uint8>& Body, const FString& Why)
	{
		const FString Name = Said(Body, TEXT("username"));
		Then(Name, Why.IsEmpty() && Name.IsEmpty() ? TEXT("purrnet.dev didn't say who is signed in. Try again.") : Why);
	});
}

void FPurrNetSite::List(TFunction<void(TArray<FPurrNetPackage>&&, const FString&)> Then)
{
	Ask(Api() + TEXT("/packages?engine=unreal"), [Then = MoveTemp(Then)](const TArray<uint8>& Body, const FString& Why)
	{
		TArray<FPurrNetPackage> Packages;
		const FString Bad = Why.IsEmpty() ? FPurrNetCatalog::Parse(Words(Body), Packages) : TEXT("Couldn't list the packages. ") + Why;
		Then(MoveTemp(Packages), Bad);
	});
}

void FPurrNetSite::Install(const FPurrNetCatalog& Into, const FPurrNetPackage& Package, const FPurrNetVersion& Version, TFunction<void(const FString&)> Then)
{
	const FString What = Package.Name + TEXT(" v") + Version.Version;
	const FString Url = FString::Printf(TEXT("%s/packages/%s/download?versionId=%s"), *Api(), *FGenericPlatformHttp::UrlEncode(Package.Id), *FGenericPlatformHttp::UrlEncode(Version.Id));
	const TWeakPtr<FPurrNetSite> Weak = AsShared();
	Ask(Url, [Weak, Into, Package, What, Then = MoveTemp(Then)](const TArray<uint8>& Body, const FString& Why)
	{
		const FString Link = Said(Body, TEXT("url"));
		const TSharedPtr<FPurrNetSite> Self = Weak.Pin();
		if (!Self)
		{
			return;
		}
		if (Link.IsEmpty())
		{
			Then(FString::Printf(TEXT("Couldn't install %s. %s"), *What, Why.IsEmpty() ? TEXT("purrnet.dev gave no download link. Press Refresh and try again.") : *Why));
			return;
		}
		Self->Ask(Link, [Into, Package, What, Then](const TArray<uint8>& Zip, const FString& Bad)
		{
			if (!Bad.IsEmpty())
			{
				Then(FString::Printf(TEXT("Couldn't download %s. %s"), *What, *Bad));
				return;
			}
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("PurrNet") / FGuid::NewGuid().ToString() + TEXT(".zip"));
			FString Wrong = TEXT("Can't write to the project's Intermediate folder. Check that the disk has room.");
			if (FFileHelper::SaveArrayToFile(Zip, *File))
			{
				Wrong = Into.Install(File, Package);
				IFileManager::Get().Delete(*File, false, true, true);
			}
			Then(Wrong.IsEmpty() ? Wrong : FString::Printf(TEXT("Couldn't install %s. %s"), *What, *Wrong));
		});
	});
}

FString FPurrNetSite::SignIn(TFunction<void(const FString&)> Then, float Seconds)
{
	Cancel();
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	const TSharedRef<FInternetAddr> Own = Sockets->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
	bool bValid = false;
	Own->SetIp(TEXT("127.0.0.1"), bValid); // Nothing else can reach it, and no firewall asks
	Own->SetPort(0);
	Listener = Sockets->CreateSocket(NAME_Stream, TEXT("PurrNet sign-in"), Own->GetProtocolType());
	if (!Listener || !Listener->Bind(*Own) || !Listener->Listen(8) || !Listener->SetNonBlocking(true))
	{
		Cancel();
		Then(TEXT("Couldn't listen on 127.0.0.1 for the sign-in. Try again, or use Paste API Key."));
		return FString();
	}
	SignedIn = MoveTemp(Then);
	Wait = Seconds;
	Until = FPlatformTime::Seconds() + Seconds;
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FPurrNetSite::Listen), 0.05f);
	FString Site = Api();
	Site.RemoveFromEnd(TEXT("/api"));
	return FString::Printf(TEXT("%s/auth/unity?port=%d"), *Site, Listener->GetPortNo());
}

void FPurrNetSite::Cancel()
{
	FTSTicker::RemoveTicker(Ticker);
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	for (const FPeer& Peer : Peers)
	{
		Sockets->DestroySocket(Peer.Socket);
	}
	Peers.Reset();
	if (Listener)
	{
		Listener->Close();
		Sockets->DestroySocket(Listener);
		Listener = nullptr;
	}
	SignedIn.Reset();
}

// As Unity's window's listener answers the page: any origin, and Chrome asks first whether a page may reach this machine
bool FPurrNetSite::Answer(FSocket* Socket, int32 Code, const TCHAR* Reason, const TCHAR* Body)
{
	const FTCHARToUTF8 Text(*FString::Printf(TEXT("HTTP/1.1 %d %s\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, OPTIONS\r\n"
		"Access-Control-Allow-Private-Network: true\r\nContent-Type: text/plain\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s"), Code, Reason, FCString::Strlen(Body), Body));
	int32 Sent = 0;
	const bool bSent = Socket->Send(reinterpret_cast<const uint8*>(Text.Get()), Text.Length(), Sent) && Sent == Text.Length();
	Socket->Shutdown(ESocketShutdownMode::Write);
	ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
	return bSent;
}

bool FPurrNetSite::Listen(float)
{
	const TFunction<void(const FString&)> Then = SignedIn;
	if (FPlatformTime::Seconds() > Until)
	{
		Cancel();
		Then(FString::Printf(TEXT("The browser didn't finish the sign-in within %d seconds. Press Sign In again, or use Paste API Key."), FMath::CeilToInt(Wait)));
		return false;
	}
	while (FSocket* Come = Listener->Accept(TEXT("PurrNet sign-in page")))
	{
		Come->SetNonBlocking(true);
		Peers.Add({ Come, FString() });
	}
	for (int32 i = Peers.Num() - 1; i >= 0; i--)
	{
		uint8 Bytes[4096];
		int32 Got = 0;
		const bool bOpen = Peers[i].Socket->Recv(Bytes, sizeof Bytes, Got);
		Peers[i].Text += FString(Got, reinterpret_cast<const ANSICHAR*>(Bytes));
		if (!Peers[i].Text.Contains(TEXT("\r\n\r\n")))
		{
			if (!bOpen || Peers[i].Text.Len() > 16384)
			{
				ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Peers[i].Socket);
				Peers.RemoveAt(i);
			}
			continue;
		}
		const FPeer Peer = Peers[i];
		Peers.RemoveAt(i);
		TArray<FString> Line;
		Peer.Text.Left(Peer.Text.Find(TEXT("\r\n"))).ParseIntoArray(Line, TEXT(" "));
		FString Query, Key;
		if (Line.Num() > 1 && Line[1].Split(TEXT("?"), nullptr, &Query))
		{
			TArray<FString> Pairs;
			Query.ParseIntoArray(Pairs, TEXT("&"));
			for (FString& Pair : Pairs)
			{
				if (Pair.RemoveFromStart(TEXT("key=")))
				{
					Key = FGenericPlatformHttp::UrlDecode(Pair.Replace(TEXT("+"), TEXT(" "))).TrimStartAndEnd();
				}
			}
		}
		if (Line.Num() && Line[0] == TEXT("OPTIONS"))
		{
			Answer(Peer.Socket, 204, TEXT("No Content"), TEXT(""));
		}
		else if (Key.IsEmpty())
		{
			Answer(Peer.Socket, 400, TEXT("Bad Request"), TEXT("missing key"));
		}
		else
		{
			Answer(Peer.Socket, 200, TEXT("OK"), TEXT("ok"));
			Cancel();
			Then(Keep(Key));
			return false;
		}
	}
	return true;
}
