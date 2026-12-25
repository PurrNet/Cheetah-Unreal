#include "PurrEdits.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "PurrModule.h"
#include "PurrSaid.h"
#include "PurrShared.h"
#include "PurrToolchain.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWindow.h"

namespace
{
	FString TextOf(const FString& Field)
	{
		return Field.Replace(TEXT("\v"), TEXT("\n"));
	}
}

// A `purr edits` under way
struct FPurrEdits::FTool
{
	FProcHandle Process;
	void* In = nullptr;       // Its input's end here...
	void* TheirIn = nullptr;
	void* Out = nullptr;      // ...and its output's
	void* TheirOut = nullptr;
	TArray<uint8> Had;        // Of a line whose end is still to come
	FString Why;              // What it said was wrong

	bool Start(const FString& Purr, const FString& Words)
	{
		FPlatformProcess::CreatePipe(TheirIn, In, true);
		FPlatformProcess::CreatePipe(Out, TheirOut);
		Process = FPlatformProcess::CreateProc(*Purr, *Words, false, true, true, nullptr, 0, nullptr, TheirOut, TheirIn);
		return Process.IsValid();
	}

	~FTool()
	{
		Tell(FString(TEXT("\tover")));
		FPlatformProcess::ClosePipe(TheirIn, In);
		FPlatformProcess::ClosePipe(Out, TheirOut);
		FPlatformProcess::CloseProc(Process); // It ends by itself
	}

	bool Runs() { return Process.IsValid() && FPlatformProcess::IsProcRunning(Process); }

	void Tell(FAnsiStringView Line)
	{
		TArray<uint8> Bytes(reinterpret_cast<const uint8*>(Line.GetData()), Line.Len());
		Bytes.Add('\n');
		for (int32 At = 0, Wrote = 0; Runs() && At < Bytes.Num() && FPlatformProcess::WritePipe(In, Bytes.GetData() + At, Bytes.Num() - At, &Wrote) && Wrote > 0;)
		{
			At += Wrote;
		}
	}
	void Tell(const FString& Line) { Tell(FAnsiStringView(TCHAR_TO_UTF8(*Line))); }

	/** The lines it said since. */
	TArray<FString> Said()
	{
		TArray<uint8> Some;
		while (FPlatformProcess::ReadPipeToArray(Out, Some) && Some.Num())
		{
			Had.Append(Some);
		}
		TArray<FString> Lines;
		int32 From = 0;
		for (int32 At = 0; At < Had.Num(); At++)
		{
			if (Had[At] != '\n')
			{
				continue;
			}
			const TArray<uint8> One(Had.GetData() + From, At - From);
			From = At + 1;
			if (One.Contains(uint8('\t')))
			{
				Lines.Add(FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(One.GetData()), One.Num()));
				continue;
			}
			const FPurrHeard Heard(One);
			if (const FString Wrong = Heard.Messages.Num() ? Heard.Messages[0].Text : Heard.Text.TrimStartAndEnd(); !Wrong.IsEmpty())
			{
				Why = Wrong;
				Why.RemoveFromEnd(TEXT("."));
			}
		}
		Had.RemoveAt(0, From);
		return Lines;
	}
};

FPurrEdits::FPurrEdits() = default;
FPurrEdits::~FPurrEdits() = default;

void FPurrEdits::Building()
{
	if (Tool)
	{
		Tool->Tell(FString(TEXT("\tbuilding")));
	}
}

void FPurrEdits::Built(const FString& From, const FString& To)
{
	if (!Tool)
	{
		const FString Purr = FPurrToolchain::FindPurr();
		// There once the person answered Always: this project's on this machine, and in no commit
		const FString Always = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Purr/TakeHostEdits.txt"));
		Tool = MakeUnique<FTool>();
		if (!Tool->Start(Purr, FString::Printf(TEXT("edits \"%s\" --unreal --always \"%s\" --messages json"), *FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("PurrPlay")), *Always)))
		{
			Tool.Reset();
			Warn(FString::Printf(TEXT("the edits of this match's players aren't shared: %s can't be started. Check that the file is there and can be run, stop Play and press it again."), *Purr));
			return;
		}
		Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPurrEdits::Follow), 0.02f);
	}
	FString Line = FString::Printf(TEXT("\tbuilt\t%s\t%s"), *FPaths::ConvertRelativePathToFull(From), *FPaths::ConvertRelativePathToFull(To));
	if (FPurrShared::HasPackages())
	{
		FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		FPaths::NormalizeDirectoryName(Project);
		Line += TEXT("\t--project-packages\t") + Project;
	}
	Tool->Tell(Line);
}

void FPurrEdits::Failed()
{
	if (Tool)
	{
		Tool->Tell(FString(TEXT("\tfailed")));
	}
}

void FPurrEdits::End()
{
	if (Match)
	{
		Ended(*Match);
	}
	FTSTicker::RemoveTicker(Ticker);
	Tool.Reset();
}

bool FPurrEdits::Began(UPurrMatch& Its, const FString& Folder)
{
	if (!Tool || Folder != FPaths::ConvertRelativePathToFull(FPaths::GetPath(UPurrMatch::LevelFile())))
	{
		return false; // Not Play's
	}
	Match = &Its;
	Number++;
	return true;
}

void FPurrEdits::Ended(UPurrMatch& Its)
{
	if (Match != &Its)
	{
		return;
	}
	Match = nullptr;
	Dismiss();
	if (Noted)
	{
		Noted->ExpireAndFadeout();
		Noted.Reset();
	}
	if (Tool)
	{
		Tool->Tell(FString::Printf(TEXT("%d\tover"), Number));
	}
}

void FPurrEdits::Told(UPurrMatch& Its, const char* Line)
{
	if (Tool && Match == &Its)
	{
		TAnsiStringBuilder<256> Named(InPlace, Number, '\t', Line);
		Tool->Tell(Named.ToView());
	}
}

bool FPurrEdits::Follow(float)
{
	const bool bRuns = Tool->Runs(); // Asked first, so its last words are read below
	for (const FString& Line : Tool->Said())
	{
		Hear(Line);
	}
	if (bRuns)
	{
		return true;
	}
	const FString Why = Tool->Why;
	Tool.Reset();
	Dismiss();
	Warn(FString::Printf(TEXT("the edits of this match's players aren't shared any more, as `purr edits` ended%s%s. Stop Play and press it again."), Why.IsEmpty() ? TEXT("") : TEXT(": "), *Why));
	return false;
}

void FPurrEdits::Hear(const FString& Line)
{
	TArray<FString> Said; // Whose it is, and what
	Line.ParseIntoArray(Said, TEXT("\t"), false);
	if (!Said[0].IsEmpty() && (!Match || Said[0] != FString::FromInt(Number)))
	{
		return; // Of one that's over
	}
	if (!Said[0].IsEmpty() && Match->EditsTake(TCHAR_TO_UTF8(*Line.Mid(Said[0].Len() + 1))))
	{
		return;
	}
	Said.SetNum(FMath::Max(Said.Num(), 3));
	if (Said[1] == TEXT("ask"))
	{
		Ask(Said);
	}
	else if (Said[1] == TEXT("dismiss"))
	{
		Dismiss();
	}
	else if (Said[1] == TEXT("note"))
	{
		Note(TextOf(Said[2]));
	}
	else if (Said[1] == TEXT("warn"))
	{
		Warn(TextOf(Said[2]));
	}
}

// A title, the question, what a yes means, the three answers, and what each of them is
void FPurrEdits::Ask(const TArray<FString>& Said)
{
	Dismiss();
	if (Said.Num() < 11 || !FSlateApplication::IsInitialized())
	{
		return;
	}
	FNotificationInfo Info(FText::FromString(TextOf(Said[3])));
	Info.SubText = FText::FromString(TextOf(Said[4]));
	Info.bFireAndForget = false;
	Info.bUseThrobber = false;
	Info.WidthOverride = 460.0f;
	const TCHAR* const Words[] = { TEXT("yes"), TEXT("always"), TEXT("no") };
	for (int32 One = 0; One < 3; One++)
	{
		Info.ButtonDetails.Add(FNotificationButtonInfo(FText::FromString(Said[5 + One]), FText::FromString(Said[8 + One]), FSimpleDelegate::CreateRaw(this, &FPurrEdits::Answer, Words[One]), SNotificationItem::CS_Pending));
	}
	Asking = FSlateNotificationManager::Get().AddNotification(Info);
	if (Asking)
	{
		Asking->SetCompletionState(SNotificationItem::CS_Pending);
	}
	if (const TSharedPtr<SWindow> Editor = FGlobalTabmanager::Get()->GetRootWindow()) // The one that plays may be in front of it
	{
		Editor->DrawAttention(FWindowDrawAttentionParameters());
	}
}

void FPurrEdits::Answer(const TCHAR* Word)
{
	Dismiss();
	if (Tool)
	{
		Tool->Tell(FString(TEXT("\tanswer\t")) + Word);
	}
}

void FPurrEdits::Dismiss()
{
	if (Asking)
	{
		Asking->SetCompletionState(SNotificationItem::CS_None);
		Asking->SetFadeOutDuration(0.2f);
		Asking->SetExpireDuration(0.0f);
		Asking->ExpireAndFadeout();
		Asking.Reset();
	}
}

// How an edit is going, in one line over the editor that the next takes the place of
void FPurrEdits::Note(const FString& Text)
{
	if (Noted)
	{
		Noted->SetFadeOutDuration(0.0f);
		Noted->SetExpireDuration(0.0f);
		Noted->ExpireAndFadeout();
		Noted.Reset();
	}
	if (!Text.IsEmpty() && FSlateApplication::IsInitialized())
	{
		FNotificationInfo Info(FText::FromString(Text.Left(1).ToUpper() + Text.Mid(1)));
		Info.ExpireDuration = 5.0f;
		Info.bUseThrobber = false;
		Noted = FSlateNotificationManager::Get().AddNotification(Info);
	}
}

void FPurrEdits::Warn(const FString& Text)
{
	Note(Text);
	UE_LOG(LogPurr, Warning, TEXT("%s"), *(Text.Left(1).ToUpper() + Text.Mid(1)));
}
