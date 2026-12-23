#include "PurrResume.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "PurrEditorSettings.h"
#include "PurrMatch.h"
#include "Widgets/Notifications/SNotificationList.h"

FString FPurrResume::Said;

namespace
{
	FString File(const TCHAR* Name)
	{
		return FPaths::ProjectSavedDir() / TEXT("Purr/Resume") / Name;
	}

	// The level as the build wrote it: a world saved of another has Actors this one hasn't
	FString Placed(const FString& Level)
	{
		return Level + TEXT("\n") + LexToString(FMD5Hash::HashFile(*(FPaths::ProjectIntermediateDir() / TEXT("PurrSource/level.purr"))));
	}

	void Say(const FString& Words)
	{
		FPurrResume::Said = Words;
		if (FSlateApplication::IsInitialized())
		{
			FNotificationInfo Info(FText::FromString(Words));
			Info.ExpireDuration = 5.0f;
			Info.bUseThrobber = false;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	}

	void Afresh(const FString& Why)
	{
		FPurrResume::Forget();
		Say(TEXT("Play starts the match from its start: ") + Why);
	}

	// Why this match isn't one to go on with, empty where it is
	FString WhyNot(UPurrMatch* Match, const FString& Level)
	{
		if (Level.IsEmpty() || !Match || !Match->IsRunning())
		{
			return TEXT("the last Play ended with no match of the level it was pressed in.");
		}
		const FPurrStatus Is = Match->ReadStatus();
		if (!Is.bServer)
		{
			return TEXT("the last Play ended in a match that isn't this machine's.");
		}
		if (Is.bOpen)
		{
			return TEXT("the last Play's match was open to other players, who wouldn't be in it.");
		}
		TArray<uint8> Bytes;
		FString Told;
		if (!Match->SaveCheckpoint(Bytes, Told))
		{
			return Told + TEXT(".");
		}
		return FFileHelper::SaveArrayToFile(Bytes, *File(TEXT("play.checkpoint"))) && FFileHelper::SaveStringToFile(Placed(Level), *File(TEXT("play.with"))) ? FString()
			: FString::Printf(TEXT("%s can't be written."), *FPaths::ConvertRelativePathToFull(File(TEXT(""))));
	}
}

void UPurrEditorSettings::DiscardSavedMatch()
{
	FPurrResume::Forget();
}

bool FPurrResume::HasSaved()
{
	return FPaths::FileExists(File(TEXT("play.checkpoint")));
}

void FPurrResume::Forget()
{
	IFileManager::Get().DeleteDirectory(*File(TEXT("")), false, true);
}

void FPurrResume::Save(UPurrMatch* Match, const FString& Level)
{
	Forget();
	if (!GetDefault<UPurrEditorSettings>()->bResumeMatch)
	{
		return;
	}
	const FString Why = WhyNot(Match, Level);
	if (!Why.IsEmpty())
	{
		Forget();
		FFileHelper::SaveStringToFile(Why, *File(TEXT("play.without"))); // For the next Play to say
	}
}

FString FPurrResume::Losses(const FString& Told)
{
	FString Lost;
	if (!Told.Split(TEXT(", converted to this build; "), nullptr, &Lost))
	{
		return FString();
	}
	Lost.Split(TEXT(". New session ticks"), &Lost, nullptr);
	return Lost;
}

void FPurrResume::GoOn(UPurrMatch& Match, const FString& Level)
{
	Said.Reset();
	if (!GetDefault<UPurrEditorSettings>()->bResumeMatch)
	{
		Forget();
		return;
	}
	FString Why, With, Told;
	if (FFileHelper::LoadFileToString(Why, *File(TEXT("play.without")), FFileHelper::EHashOptions::None, FILEREAD_Silent))
	{
		Afresh(Why);
		return;
	}
	TArray<uint8> Bytes;
	if (!HasSaved() || !FFileHelper::LoadFileToString(With, *File(TEXT("play.with"))) || !FFileHelper::LoadFileToArray(Bytes, *File(TEXT("play.checkpoint"))))
	{
		return; // The first Play with it on, or one it was discarded for
	}
	FString Was;
	With.Split(TEXT("\n"), &Was, nullptr);
	if (With != Placed(Level))
	{
		Afresh(Was == Level ? TEXT("what's placed in the level has changed since.") : *FString::Printf(TEXT("the match saved is of the level %s."), *Was));
	}
	else if (!Match.LoadCheckpoint(Bytes, Told))
	{
		Afresh(Told + TEXT("."));
	}
	else
	{
		const FString Lost = Losses(Told);
		Say(TEXT("The match goes on from where Play was stopped") + (Lost.IsEmpty() ? FString() : TEXT(", without what your changed code couldn't keep: ") + Lost));
	}
}
