#include "PurrAuthenticatorCommandlet.h"

#include <cstdio>

#include "Containers/Queue.h"
#include "Engine/GameEngine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameMapsSettings.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/Base64.h"
#include "PurrMatch.h"
#include "PurrSettings.h"

namespace
{
	// The server's lines, on a thread of their own, as reading one waits for it
	class FServerLines : public FRunnable
	{
	public:
		FServerLines() { FRunnableThread::Create(this, TEXT("PurrAuthenticator")); }

		virtual uint32 Run() override
		{
			TArray<ANSICHAR> Line;
			for (int Next; (Next = fgetc(stdin)) != EOF;)
			{
				if (Next != '\n')
				{
					Line.Add(ANSICHAR(Next));
					continue;
				}
				Lines.Enqueue(FString::ConstructFromPtrSize(Line.GetData(), Line.Num()));
				Line.Reset();
			}
			bOver = true;
			return 0;
		}

		TQueue<FString, EQueueMode::Spsc> Lines;
		std::atomic<bool> bOver = false;
	};

	void Say(const FString& Line)
	{
		const FTCHARToUTF8 Out(*(Line + TEXT("\n")));
		fwrite(Out.Get(), 1, Out.Length(), stdout); // Whole, as Unreal's log is written there too
		fflush(stdout);
	}

	void Answer(uint64 Player, const FString& Account, const FString* Message)
	{
		const bool bIn = !Account.IsEmpty();
		const FTCHARToUTF8 Text(bIn ? *Account : Message ? **Message : TEXT(""));
		Say(FString::Printf(TEXT("purr-auth %s %llu %s"), bIn ? TEXT("accept") : Message ? TEXT("deny") : TEXT("fail"), Player,
			*FBase64::Encode(reinterpret_cast<const uint8*>(Text.Get()), uint32(Text.Length()))));
	}
}

UPurrAuthenticatorCommandlet::UPurrAuthenticatorCommandlet()
{
	IsClient = false;
	IsEditor = WITH_EDITOR; // Plugins of Unreal's own stop the editor's program where it has no editor in it
	IsServer = true;
	ShowErrorCount = false;
}

int32 UPurrAuthenticatorCommandlet::Main(const FString&)
{
	// The game's own instance, in a world with no level: its subsystems, HTTP and timers work as in the game
	const UGameEngine* Engine = Cast<UGameEngine>(GEngine);
	UGameInstance* Game = Engine ? Engine->GameInstance : nullptr;
	if (!Engine) // The editor's program, which makes one as it plays
	{
		UClass* Class = GetDefault<UGameMapsSettings>()->GameInstanceClass.TryLoadClass<UGameInstance>();
		Game = NewObject<UGameInstance>(GEngine, Class ? Class : UGameInstance::StaticClass());
		Game->AddToRoot();
		Game->InitializeStandalone();
	}
	UPurrMatch* Checks = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	if (!Checks || !Checks->CheckFor(&Answer))
	{
#if NO_LOGGING
		puts("purr: this package can't load the project's authenticator, so nobody can join. Build the server again");
#endif
		return 1;
	}
	FServerLines& Asked = *new FServerLines; // Reads until the program is over
	Say(TEXT("purr-auth ready"));
	for (double Last = FPlatformTime::Seconds(); !Asked.bOver && !IsEngineExitRequested();)
	{
		FString Line;
		while (Asked.Lines.Dequeue(Line))
		{
			TArray<FString> Words;
			Line.TrimStartAndEndInline();
			Line.ParseIntoArray(Words, TEXT(" "));
			TArray<uint8> Proof;
			if (Words.Num() >= 2 && Words[0] == TEXT("check") && (Words.Num() == 2 || FBase64::Decode(Words[2], Proof)))
			{
				Checks->CheckPlayer(FCString::Strtoui64(*Words[1], nullptr, 10), Proof);
			}
		}
		const double Now = FPlatformTime::Seconds(), Delta = FMath::Min(Now - Last, 0.25);
		if (!Engine && Game->GetWorld())
		{
			Game->GetWorld()->Tick(LEVELTICK_All, Delta); // With its timers, as a game's engine does by itself
		}
		CommandletHelpers::TickEngine(nullptr, Delta);
		Last = Now;
		FPlatformProcess::Sleep(0.01f);
	}
	// At once: the server waits for it to end, and its last player is answered or gone
	FPlatformMisc::RequestExitWithStatus(true, 0);
	return 0;
}
