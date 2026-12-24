#include "PurrConsensus.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PurrBuildRun.h"
#include "PurrModule.h"
#include "PurrToolchain.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* PublisherVariable = TEXT("PURR_CONSENSUS_PUBLISHER_TOKEN"); // From the project's Relay page, for a build machine
	constexpr float Patience = 15, UploadPatience = 90; // purrnet.dev waits as long for a replay file

	FString SiteApi()
	{
		FString Other = FPlatformMisc::GetEnvironmentVariable(TEXT("PURRNET_API"));
		Other.RemoveFromEnd(TEXT("/"));
		return Other.IsEmpty() ? TEXT("https://purrnet.dev/api") : Other;
	}

	// The key of the account the PurrNet plugin keeps (PurrNetSite.cpp), empty when signed out
	FString AccountKey()
	{
		const FString Folder = FPlatformMisc::GetEnvironmentVariable(TEXT("PURRNET_CONFIG"));
		FString Key;
		FFileHelper::LoadFileToString(Key, *((Folder.IsEmpty() ? FString(FPlatformProcess::UserSettingsDir()) / TEXT("PurrNet") : Folder) / TEXT("unreal-account.txt")),
			FFileHelper::EHashOptions::None, FILEREAD_Silent);
		return Key.TrimStartAndEnd();
	}

	FString HowToSignIn()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("PurrNet"));
		return Plugin && Plugin->IsEnabled()
			? TEXT("Sign in with Tools > PurrNet > PurrNet Packages as a member of this project, and try again.")
			: TEXT("The PurrNet plugin, which signs in to purrnet.dev, isn't on in this project. Get it from purrnet.dev/packages into the project's Plugins folder, sign in with Tools > PurrNet > PurrNet Packages, and try again.");
	}

	// Prefix, then 64 hex digits: what goes into a header and into JSON
	bool IsKey(const FString& Key, const FString& Prefix)
	{
		if (Key.Len() != Prefix.Len() + 64 || !Key.Left(Prefix.Len()).Equals(Prefix, ESearchCase::CaseSensitive))
		{
			return false;
		}
		for (const TCHAR Digit : Key.Mid(Prefix.Len()))
		{
			if ((Digit < '0' || Digit > '9') && (Digit < 'a' || Digit > 'f'))
			{
				return false;
			}
		}
		return true;
	}

	// Whether purrnet.dev says it has this build, for as many players, and wants its replay file (Offer's token)
	bool IsRegistered(const FString& Answer, const FString& Build, int32 Players, FPurrReplayOffer* Offer)
	{
		TSharedPtr<FJsonObject> Is;
		FString Its;
		int32 Most = 0;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Answer), Is) || !Is || !Is->TryGetStringField(TEXT("build"), Its)
			|| !Is->TryGetNumberField(TEXT("maxPlayers"), Most) || Its != Build || Most != Players)
		{
			return false;
		}
		FString Format, Platform, Token;
		if (Offer && Is->TryGetStringField(TEXT("format"), Format) && Format == TEXT("wasm-v1") && Is->TryGetStringField(TEXT("platform"), Platform)
			&& Platform == Offer->Platform && Is->TryGetStringField(TEXT("uploadToken"), Token) && IsKey(Token, FString()))
		{
			Is->TryGetNumberField(TEXT("uploadLimit"), Offer->Limit);
			Offer->Token = Token;
		}
		return true;
	}

	// The editor packages on the game thread, which the answer comes on too
	template <typename T>
	bool Wait(const TOptional<T>& Said, float Seconds)
	{
		for (const double Until = FPlatformTime::Seconds() + Seconds; !Said.IsSet() && FPlatformTime::Seconds() < Until; )
		{
			FHttpModule::Get().GetHttpManager().Tick(0.01f);
			FPlatformProcess::Sleep(0.01f);
		}
		return Said.IsSet();
	}

	FString Sent(const FPurrReplayOffer& Offer, TArray<uint8>&& Bytes)
	{
		uint8 Digest[32];
		FString Why;
		FPurrModule::Native(Why)->sha256(Bytes.GetData(), uint64(Bytes.Num()), Digest);
		const FString Hash = BytesToHexLower(Digest, sizeof Digest);
		const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(SiteApi() + TEXT("/editor/consensus/player"));
		Request->SetVerb(TEXT("POST"));
		for (const TPair<const TCHAR*, FString>& Header : TArray<TPair<const TCHAR*, FString>>{ { TEXT("User-Agent"), TEXT("PurrNet-Unreal") },
			{ TEXT("Authorization"), TEXT("Bearer ") + Offer.Key }, { TEXT("Content-Type"), TEXT("application/octet-stream") }, { TEXT("project_key"), Offer.Project },
			{ TEXT("build"), Offer.Build }, { TEXT("x-purr-platform"), Offer.Platform }, { TEXT("x-purr-format"), TEXT("wasm-v1") },
			{ TEXT("x-purr-upload"), Offer.Token }, { TEXT("x-purr-sha256"), Hash } })
		{
			Request->SetHeader(Header.Key, Header.Value);
		}
		Request->SetContent(MoveTemp(Bytes));
		Request->SetTimeout(UploadPatience);
		const TSharedRef<TOptional<FString>> Said = MakeShared<TOptional<FString>>();
		Request->OnProcessRequestComplete().BindLambda([Said, Hash](FHttpRequestPtr, FHttpResponsePtr Response, bool bDone)
		{
			*Said = !bDone || !Response ? FString(TEXT("Couldn't reach purrnet.dev to send the replay file. Check the connection."))
				: Response->GetResponseCode() == 201 && Response->GetContentAsString() == Hash ? FString()
				: FString::Printf(TEXT("purrnet.dev didn't take the replay file (HTTP %d)."), Response->GetResponseCode());
		});
		Request->ProcessRequest();
		return Wait(*Said, UploadPatience * 1.5f) ? Said->GetValue() : FString(TEXT("purrnet.dev didn't answer in time as the replay file was sent. Check the connection."));
	}
}

void FPurrConsensus::Register(const FString& Project, const FString& Build, int32 Players, const FString& Platform, const FString& Publisher, TFunction<void(const FString&)> Then, TSharedPtr<FPurrReplayOffer> Offer)
{
	if (!IsKey(Project, TEXT("pk_pub_")))
	{
		Then(TEXT("Put the public key of your purrnet.dev project in Project Settings > Plugins > PurrNet Cheetah > Project Key. It starts with pk_pub_."));
		return;
	}
	if (!IsKey(Build, FString()) || Players < 2 || Players > 64)
	{
		Then(TEXT("purr didn't say which build this is. Install the Cheetah plugin again, and build the game again."));
		return;
	}
	const bool bPublishes = !Publisher.IsEmpty();
	if (bPublishes && !IsKey(Publisher, TEXT("pcp_")))
	{
		Then(FString::Printf(TEXT("%s isn't a publisher token. Copy it from the project's Relay page on purrnet.dev again."), PublisherVariable));
		return;
	}
	const FString Token = bPublishes ? Publisher : AccountKey();
	if (Token.IsEmpty())
	{
		Then(HowToSignIn());
		return;
	}
	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(SiteApi() + TEXT("/editor/consensus/builds"));
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("User-Agent"), TEXT("PurrNet-Unreal"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	if (!Platform.IsEmpty())
	{
		Request->SetHeader(TEXT("x-purr-platform"), Platform);
	}
	if (Offer)
	{
		Request->SetHeader(TEXT("x-purr-replay-accept"), TEXT("wasm-v1"));
		*Offer = { Project, Build, Platform, Token };
	}
	Request->SetContentAsString(FString::Printf(TEXT("{\"projectKey\":\"%s\",\"build\":\"%s\",\"maxPlayers\":%d}"), *Project, *Build, Players));
	Request->SetTimeout(Patience);
	Request->OnProcessRequestComplete().BindLambda([Then = MoveTemp(Then), Build, Players, bPublishes, Offer](FHttpRequestPtr, FHttpResponsePtr Response, bool bDone)
	{
		switch (const int32 Code = bDone && Response ? Response->GetResponseCode() : 0)
		{
		case 0: Then(TEXT("Couldn't reach purrnet.dev to register the build. Check the connection and try again.")); break;
		case 200: Then(IsRegistered(Response->GetContentAsString(), Build, Players, Offer.Get()) ? TEXT("") : TEXT("purrnet.dev answered without the registered build. Try again in a moment.")); break;
		case 401: Then(bPublishes ? FString::Printf(TEXT("purrnet.dev didn't accept %s. Check that the token wasn't revoked."), PublisherVariable) : HowToSignIn()); break;
		case 403: Then(FString::Printf(TEXT("Check that %s can register builds for this project and that the project has relay access."), bPublishes ? TEXT("the publisher token") : TEXT("the signed-in account"))); break;
		case 409: Then(TEXT("This build was registered with another player limit. Change something the match simulates and build it again.")); break;
		case 429: Then(TEXT("Too many builds were registered in a short time. Wait a minute and try again.")); break;
		default: Then(FString::Printf(TEXT("purrnet.dev answered HTTP %d. Try again in a moment."), Code)); break;
		}
	});
	Request->ProcessRequest();
}

FString FPurrConsensus::RegisterPackaged(const FString& Project, const FString& Built, const FString& System, FPurrReplayOffer& Offer)
{
	// What purr wrote of a release build: its simulation's ID, its most players, and which purr, as an older one leaves the last one's
	FString Of, By;
	TArray<FString> Lines;
	FFileHelper::LoadFileToString(Of, *(Built / TEXT("player.simulation")), FFileHelper::EHashOptions::None, FILEREAD_Silent);
	FFileHelper::LoadFileToString(By, *(Built / TEXT("made-by")), FFileHelper::EHashOptions::None, FILEREAD_Silent);
	Of.ParseIntoArray(Lines, TEXT("\n"));
	if (Lines.Num() != 3 || !Lines[2].Equals(By, ESearchCase::CaseSensitive))
	{
		return TEXT("purr didn't say which build this is. Install the Cheetah plugin again, and package the game again.");
	}
	const FString Publisher = IsRunningCommandlet() ? FPlatformMisc::GetEnvironmentVariable(PublisherVariable).TrimStartAndEnd() : FString();
	const TSharedRef<TOptional<FString>> Said = MakeShared<TOptional<FString>>();
	const TSharedRef<FPurrReplayOffer> Wants = MakeShared<FPurrReplayOffer>();
	Register(Project, Lines[0], FCString::Atoi(*Lines[1]), System == TEXT("Mac") ? TEXT("macos") : System.ToLower(), Publisher, [Said](const FString& Why) { *Said = Why; }, Wants);
	if (!Wait(*Said, Patience * 2))
	{
		return TEXT("purrnet.dev didn't answer in time. Check the connection and package the game again.");
	}
	Offer = *Wants;
	return Said->GetValue();
}

FString FPurrConsensus::SendReplay(const FPurrReplayOffer& Offer, const FString& Source, const FString& File)
{
	const FString Whole = FPaths::ConvertRelativePathToFull(File);
	FPurrProgram Program;
	if (!Program.Start(FPurrToolchain::FindPurr(), FString::Printf(TEXT("replay \"%s\" --simulation %s -o \"%s\""), *FPaths::ConvertRelativePathToFull(Source), *Offer.Build, *Whole)))
	{
		return TEXT("purr couldn't be started.");
	}
	while (Program.Runs())
	{
		FPlatformProcess::Sleep(0.01f);
	}
	FString Output;
	if (!Program.End(Output))
	{
		return FString::Printf(TEXT("purr couldn't build it:\n%s\n"), *Output.TrimStartAndEnd());
	}
	TArray<uint8> Bytes;
	const bool bRead = FFileHelper::LoadFileToArray(Bytes, *Whole);
	IFileManager::Get().Delete(*Whole, false, true, true);
	if (!bRead)
	{
		return FString::Printf(TEXT("Can't read %s."), *Whole);
	}
	if (Bytes.Num() > Offer.Limit)
	{
		return FString::Printf(TEXT("The replay file, the match with the assets it reads, is %.1f MB, and purrnet.dev takes %.1f MB. Read smaller assets in simulated code."),
			Bytes.Num() / 1048576.0, Offer.Limit / 1048576.0);
	}
	return Sent(Offer, MoveTemp(Bytes));
}
