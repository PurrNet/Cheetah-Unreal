#include "PurrTelemetry.h"

#include "GeneralProjectSettings.h"
#include "HAL/PlatformMisc.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "PurrModule.h"
#include "PurrSettings.h"
#include "Serialization/JsonWriter.h"

FString FPurrTelemetry::Endpoint = TEXT("https://purrnet.dev/api/telemetry/event");

TFunction<bool()> FPurrTelemetry::Allowed = []
{
	return MaySend(FApp::CanEverRender() && !FApp::IsUnattended() && !IsRunningCommandlet() && !IsRunningDedicatedServer(),
		FPlatformMisc::GetEnvironmentVariable(TEXT("CI")));
};

// The game never hears of it failing
TFunction<void(const FString&)> FPurrTelemetry::Send = [](const FString& Json)
{
	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Endpoint);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetContentAsString(Json);
	Request->SetTimeout(10);
	Request->ProcessRequest();
};

// One for this machine's user, whatever the game
static FString Installation()
{
	const TCHAR* const Store = TEXT("PurrNet");
	const TCHAR* const Section = TEXT("Telemetry");
	const TCHAR* const Key = TEXT("Installation");
	FString Id;
	if (!FPlatformMisc::GetStoredValue(Store, Section, Key, Id) || Id.IsEmpty())
	{
		Id = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
		FPlatformMisc::SetStoredValue(Store, Section, Key, Id);
	}
	return Id;
}

static void Say(const TCHAR* Type, TFunctionRef<void(TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>&)> Metadata)
{
	if (!FPurrTelemetry::IsOn())
	{
		return;
	}
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Purr"));
	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("installation_id"), Installation());
	Writer->WriteValue(TEXT("event_type"), FString(Type));
	Writer->WriteValue(TEXT("source"), FString(GIsEditor ? TEXT("editor") : TEXT("build")));
	Writer->WriteValue(TEXT("project_id"), FPurrTelemetry::ProjectOf(GetDefault<UGeneralProjectSettings>()->ProjectID));
	Writer->WriteObjectStart(TEXT("metadata"));
	Writer->WriteValue(TEXT("cheetah_version"), Plugin ? Plugin->GetDescriptor().VersionName : FString());
	Writer->WriteValue(TEXT("unreal_version"), FEngineVersion::Current().ToString(EVersionComponent::Patch));
	Metadata(*Writer);
	Writer->WriteObjectEnd();
	Writer->WriteObjectEnd();
	Writer->Close();
	FPurrTelemetry::Send(Json);
}

void FPurrTelemetry::Started()
{
	Say(TEXT("cheetah_project_start"), [](auto& Writer)
	{
		Writer.WriteValue(TEXT("os"), (FString(FPlatformProperties::IniPlatformName()) + TEXT(" ") + FPlatformMisc::GetOSVersion()).TrimEnd());
	});
}

void FPurrTelemetry::Connection(const FString& Transport, int32 Players)
{
	Say(TEXT("cheetah_connection"), [&](auto& Writer)
	{
		Writer.WriteValue(TEXT("transport"), Transport);
		Writer.WriteValue(TEXT("player_count"), Players);
	});
}

FString FPurrTelemetry::TransportOf(int32 Consensus, bool bServer, int32 Players, const FString& Room)
{
	if (Players < 1)
	{
		return FString(); // One just left, whose room is told as gone
	}
	if (Consensus == 2)
	{
		return TEXT("Consensus");
	}
	if (bServer && Players < 2 && Room.IsEmpty())
	{
		return FString();
	}
	// A dedicated server's match has its address and number for a code ("play.example.com:5001/1")
	return !Room.IsEmpty() && !Room.Contains(TEXT("/")) ? TEXT("PurrLay") : TEXT("Direct");
}

bool FPurrTelemetry::MaySend(bool bWindow, const FString& Ci)
{
	return bWindow && !Ci.Equals(TEXT("true"), ESearchCase::IgnoreCase);
}

bool FPurrTelemetry::IsOn()
{
	return GetDefault<UPurrSettings>()->bSendTelemetry && Allowed();
}

FString FPurrTelemetry::ProjectOf(const FGuid& Id)
{
	FString Why;
	const purr_unreal_api* const Api = Id.IsValid() ? FPurrModule::Native(Why) : nullptr;
	if (!Api)
	{
		return FString();
	}
	const FTCHARToUTF8 Text(*Id.ToString(EGuidFormats::DigitsWithHyphensLower));
	uint8 Hash[32];
	Api->sha256(Text.Get(), uint64(Text.Length()), Hash);
	return BytesToHexLower(Hash, sizeof Hash);
}
