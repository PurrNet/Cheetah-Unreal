#include "PurrPlaces.h"

#include "Algo/BinarySearch.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraphNode.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "HAL/FileManager.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PurrBlueprints.h"
#include "PurrMatch.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SourceCodeNavigation.h"
#include "Subsystems/AssetEditorSubsystem.h"

FString FPurrPlace::ToString() const
{
	return Blueprint.IsEmpty() ? FString::Printf(TEXT("%s:%d"), *FPaths::GetCleanFilename(File), Line) : FPaths::GetBaseFilename(Blueprint);
}

void FPurrPlace::Open() const
{
	if (Blueprint.IsEmpty())
	{
		FSourceCodeNavigation::OpenSourceFile(File, Line, Column);
	}
	else if (const UEdGraphNode* Node = FPurrBlueprints::NodeAt(FPaths::GetCleanFilename(File), Line))
	{
		FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(Node);
	}
	else if (UBlueprint* Asset = LoadObject<UBlueprint>(nullptr, *Blueprint)) // Written before this editor opened
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
	}
}

FString FPurrPlaces::Built(const TCHAR* File)
{
	return FPaths::GetPath(UPurrMatch::LevelFile()) / File;
}

// A line of game.purr.map, by the file it names: a Blueprint's says in its first line which asset it was written of
FPurrPlace FPurrPlaces::Mapped(const FString& File, int32 Line, int32 Column, TMap<FString, FString>& Blueprints) const
{
	FPurrPlace Place;
	if (FPaths::IsRelative(File)) // The simulation's own, which no project has
	{
		return Place;
	}
	Place.File = File;
	Place.Line = Line;
	Place.Column = Column;
	if (FPaths::GetCleanFilename(FPaths::GetPath(File)) == TEXT("PurrBlueprints"))
	{
		const FString* Known = Blueprints.Find(File);
		if (!Known)
		{
			FString Text, First, Rest;
			FFileHelper::LoadFileToString(Text, *File, FFileHelper::EHashOptions::None, FILEREAD_Silent);
			First = Text.Left(1024);
			Known = &Blueprints.Add(File, First.Split(TEXT("Generated from the Blueprint "), nullptr, &Rest) && Rest.Split(TEXT(" by the "), &First, nullptr) ? First : FString());
		}
		Place.Blueprint = *Known;
		if (Place.Blueprint.IsEmpty()) // Gone since: what was written of it is nothing to open
		{
			return FPurrPlace();
		}
	}
	return Place;
}

bool FPurrPlaces::Renew()
{
	const FString Outline = Built(TEXT("outline.json"));
	const FDateTime Now = IFileManager::Get().GetTimeStamp(*Outline);
	if (Now == Of)
	{
		return false;
	}
	Of = Now;
	Names.Reset();
	Lowered.Reset();
	Lines.Reset();

	TMap<FString, FString> Blueprints;
	TArray<FString> Map;
	FFileHelper::LoadFileToStringArray(Map, *(FPaths::ProjectIntermediateDir() / TEXT("PurrSource/game.purr.map")));
	for (const FString& One : Map)
	{
		TArray<FString> Words; // game.purr's line, the file, its line and column
		if (One.ParseIntoArray(Words, TEXT("\t"), false) >= 4 && Words[0].IsNumeric())
		{
			Lines.Add({ FCString::Atoi(*Words[0]), Mapped(Words[1], FCString::Atoi(*Words[2]), FCString::Atoi(*Words[3]), Blueprints) });
		}
	}

	FString Text;
	TSharedPtr<FJsonObject> Whole;
	const TArray<TSharedPtr<FJsonValue>>* Declared = nullptr;
	if (!FFileHelper::LoadFileToString(Text, *Outline, FFileHelper::EHashOptions::None, FILEREAD_Silent) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Whole)
		|| !Whole->TryGetArrayField(TEXT("declarations"), Declared))
	{
		Of = FDateTime::MinValue(); // A build is writing it: whole the next time
		return true;
	}
	TMap<FString, FString> Classes; // By purr's name, as its author has it
	for (const TSharedPtr<FJsonValue>& One : *Declared)
	{
		const TSharedPtr<FJsonObject> Is = One->AsObject();
		const FString Name = Is->GetStringField(TEXT("name")), File = Is->GetStringField(TEXT("file"));
		const int32 Line = Is->GetIntegerField(TEXT("line"));
		FPurrPlace Place;
		if (FPaths::GetCleanFilename(File) == TEXT("game.purr"))
		{
			Lowered.Add(Name);
			const int32 At = Algo::BinarySearchBy(Lines, Line, &FMapped::Line);
			Place = At == INDEX_NONE ? Place : Lines[At].Place;
		}
		else if (FPaths::IsUnderDirectory(File, FPaths::ConvertRelativePathToFull(FPaths::GameSourceDir()))) // A .purr file of the project's own
		{
			Place.File = File;
			Place.Line = Line;
			Place.Column = Is->GetIntegerField(TEXT("column"));
		}
		if (!Place.IsKnown())
		{
			continue;
		}
		Place.Name = Place.Blueprint.IsEmpty() ? Name : Place.ToString();
		if (Is->GetStringField(TEXT("kind")) == TEXT("component"))
		{
			Classes.Add(Name, Place.Name);
		}
		else
		{
			Place.Name = Name;
		}
		Names.Add(Name, Place);
	}
	// A class's method is <class>_<method> in Purr: the longest class that begins it, as one's name may begin another's
	for (TPair<FString, FPurrPlace>& One : Names)
	{
		if (Classes.Contains(One.Key))
		{
			continue;
		}
		for (int32 At = One.Key.Len() - 1; At > 0; At--)
		{
			const FString* Class = One.Key[At] == '_' && At + 1 < One.Key.Len() ? Classes.Find(One.Key.Left(At)) : nullptr;
			if (Class)
			{
				One.Value.Name = *Class + TEXT("::") + One.Key.Mid(At + 1);
				break;
			}
		}
	}
	return true;
}

FPurrPlace FPurrPlaces::At(int32 Line) const
{
	const int32 Next = Algo::UpperBoundBy(Lines, Line, &FMapped::Line);
	return Next > 0 ? Lines[Next - 1].Place : FPurrPlace();
}

TArray<FPurrSpan> FPurrPlaces::Read(const FString& Line) const
{
	TArray<FPurrSpan> Out;
	FString Plain;
	const auto Put = [&](const FString& Text, const FPurrPlace& Place)
	{
		if (Plain.Len())
		{
			Out.Add({ Plain, FPurrPlace() });
			Plain.Reset();
		}
		Out.Add({ Text, Place });
	};
	const auto Number = [&Line](int32& From) // The digits there, past which From goes
	{
		int32 Value = 0;
		for (; From < Line.Len() && FChar::IsDigit(Line[From]); From++)
		{
			Value = FMath::Min(Value, 100000000) * 10 + (Line[From] - '0');
		}
		return Value;
	};
	bool bOfLowered = false; // It begins with a name of game.purr's, whose lines the ones it says are then
	bool bFirst = true;
	for (int32 i = 0; i < Line.Len();)
	{
		if (!FChar::IsAlpha(Line[i]) && Line[i] != '_')
		{
			Plain += Line[i++];
			continue;
		}
		int32 End = i;
		while (End < Line.Len() && (FChar::IsAlnum(Line[End]) || Line[End] == '_' || (Line[End] == '.' && End + 1 < Line.Len() && FChar::IsAlpha(Line[End + 1]))))
		{
			End++;
		}
		const FString Word = Line.Mid(i, End - i);
		bOfLowered = bFirst ? Lowered.Contains(Word) : bOfLowered;
		bFirst = false;
		int32 Past = End + 1;
		const bool bPlace = End < Line.Len() && ((Word == TEXT("game.purr") && Line[End] == ':') || (Word == TEXT("line") && bOfLowered && Line[End] == ' '));
		const int32 Said = bPlace ? Number(Past) : 0;
		const FPurrPlace There = Said ? At(Said) : FPurrPlace();
		if (There.IsKnown())
		{
			Put(There.ToString(), There);
			i = Past;
			continue;
		}
		if (const FPurrPlace* Known = Find(Word))
		{
			Put(Known->Name, *Known);
		}
		else
		{
			Plain += Word;
		}
		i = End;
	}
	if (Plain.Len())
	{
		Out.Add({ Plain, FPurrPlace() });
	}
	return Out;
}
