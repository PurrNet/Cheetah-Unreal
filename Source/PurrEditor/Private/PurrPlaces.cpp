#include "PurrPlaces.h"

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
#include "PurrModule.h"
#include "PurrSaid.h"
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

// A Blueprint's code is a file of the editor's, whose first line says which asset it was written of
FPurrPlace FPurrPlaces::At(const FString& File, int32 Line, int32 Column)
{
	FPurrPlace Place;
	if (File.IsEmpty() || FPaths::IsRelative(File)) // The plugin's own, which no project has
	{
		return Place;
	}
	if (FPaths::GetCleanFilename(FPaths::GetPath(File)) == TEXT("PurrBlueprints"))
	{
		FString Text, First, Rest;
		FFileHelper::LoadFileToString(Text, *File, FFileHelper::EHashOptions::None, FILEREAD_Silent);
		if (!Text.Left(1024).Split(TEXT("Generated from the Blueprint "), nullptr, &Rest) || !Rest.Split(TEXT(" by the "), &First, nullptr))
		{
			return Place; // Gone since: what was written of it is nothing to open
		}
		Place.Blueprint = First;
	}
	Place.File = File;
	Place.Line = Line;
	Place.Column = Column;
	return Place;
}

// The C++ that a line of the lowered match came from, by the map beside it: its own entry, or the nearest before it, which
// has no file where the lowering's own code is
static void Unlowered(FString& File, int32& Line)
{
	FString Map;
	const FString Name = File + TEXT(".map");
	if (!FPaths::FileExists(Name) || !FFileHelper::LoadFileToString(Map, *Name))
	{
		return;
	}
	TArray<FString> Entries, Parts, Best;
	Map.ParseIntoArrayLines(Entries);
	int32 At = 0;
	for (const FString& One : Entries)
	{
		One.ParseIntoArray(Parts, TEXT("\t"), false);
		const int32 Its = Parts.Num() == 4 ? FCString::Atoi(*Parts[0]) : 0;
		if (Its >= FMath::Max(At, 1) && Its <= Line)
		{
			At = Its;
			Best = Parts;
		}
	}
	if (At && !Best[1].IsEmpty())
	{
		File = Best[1];
		Line = FCString::Atoi(*Best[2]);
	}
}

void FPurrPlaces::Say(const FString& Text, const FString& Lowered, int32 LoweredLine)
{
	FString File = Lowered;
	int32 Line = LoweredLine;
	Unlowered(File, Line);
	const FPurrPlace Place = At(File, Line, 1);
	const UEdGraphNode* Node = Place.Blueprint.IsEmpty() ? nullptr : FPurrBlueprints::NodeAt(FPaths::GetCleanFilename(File), Line);
	if (Node)
	{
		FPurrBlueprints::SayOf(Node, Text, true);
		return;
	}
	if (!Place.Blueprint.IsEmpty()) // Written before this editor opened
	{
		UE_LOG(LogPurr, Error, TEXT("%s: %s"), *Place.ToString(), *Text);
		return;
	}
	FPurrSaid Is(Text, true);
	Is.File = File;
	Is.Line = Line;
	Is.Column = 1;
	Is.Log();
}

// The list `Name` the JSON `Text` has at its top, as its text: empty where it has none. The rest is passed over unread
static FString ListOf(const FString& Text, const FStringView Name)
{
	const TCHAR* const At = *Text;
	const int32 End = Text.Len();
	int32 Depth = 0, From = INDEX_NONE;
	bool bNamed = false; // What comes next at the top is the list's
	for (int32 i = 0; i < End; i++)
	{
		if (At[i] == '"')
		{
			const int32 First = i + 1;
			for (i++; i < End && At[i] != '"'; i++)
			{
				i += At[i] == '\\'; // ...and what it escapes
			}
			bNamed |= Depth == 1 && FStringView(At + First, FMath::Min(i, End) - First).Equals(Name, ESearchCase::CaseSensitive);
		}
		else if (At[i] == '{' || At[i] == '[')
		{
			From = ++Depth == 2 && bNamed && At[i] == '[' ? i : From;
		}
		else if (At[i] == '}' || At[i] == ']')
		{
			if (--Depth == 1 && From != INDEX_NONE)
			{
				return Text.Mid(From, i + 1 - From);
			}
		}
		else if (At[i] == ',' && Depth == 1)
		{
			bNamed = false;
		}
	}
	return FString();
}

bool FPurrPlaces::Renew(const bool bHintsAlone)
{
	const FString File = FPaths::GetPath(UPurrMatch::LevelFile()) / TEXT("schedule.json");
	const FDateTime Now = IFileManager::Get().GetTimeStamp(*File);
	if (Now == Of)
	{
		return false;
	}
	FString Text;
	TSharedPtr<FJsonObject> Whole;
	const auto Read = [&Text, bHintsAlone](const TCHAR* From)
	{
		if (!FFileHelper::LoadFileToString(Text, From, FFileHelper::EHashOptions::None, FILEREAD_Silent))
		{
			return false;
		}
		if (const FString Its = bHintsAlone ? ListOf(Text, TEXTVIEW("hints")) : FString(); !Its.IsEmpty())
		{
			Text = TEXT("{\"hints\":") + Its + TEXT("}");
		}
		return true;
	};
	if (Now != FDateTime::MinValue() && (!Read(*File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Whole) || !Whole))
	{
		return false; // A build is writing it: whole the next time
	}
	Of = Now;
	Names.Reset();
	Lines.Reset();
	Hints.Reset();
	const auto Each = [&Whole](const TCHAR* Field, TFunctionRef<void(const FJsonObject&)> Do)
	{
		const TArray<TSharedPtr<FJsonValue>>* All = nullptr;
		if (Whole && Whole->TryGetArrayField(Field, All))
		{
			for (const TSharedPtr<FJsonValue>& One : *All)
			{
				Do(*One->AsObject());
			}
		}
	};
	TMap<FString, FPurrPlace> Known; // One a Blueprint's file is read for is asked for by many lines
	const auto PlaceOf = [&Known](const FJsonObject& Is)
	{
		FString Named;
		int32 Line = 0, Column = 0;
		if (!Is.TryGetStringField(TEXT("file"), Named) || !Is.TryGetNumberField(TEXT("line"), Line) || !Is.TryGetNumberField(TEXT("column"), Column))
		{
			return FPurrPlace();
		}
		const FPurrPlace* Its = Known.Find(Named);
		FPurrPlace Place = Its ? *Its : Known.Add(Named, At(Named, Line, Column));
		Place.Line = Line;
		Place.Column = Column;
		return Place;
	};
	Each(TEXT("systems"), [&](const FJsonObject& Is)
	{
		if (const FPurrPlace Place = PlaceOf(Is); Place.IsKnown())
		{
			Names.Add(Is.GetStringField(TEXT("name")), Place);
		}
	});
	Each(TEXT("lines"), [&](const FJsonObject& Is)
	{
		TArray<FPurrSpan>& Line = Lines.AddDefaulted_GetRef();
		for (const TSharedPtr<FJsonValue>& One : Is.GetArrayField(TEXT("spans")))
		{
			const FJsonObject& Span = *One->AsObject();
			FPurrSpan& To = Line.Add_GetRef({ Span.GetStringField(TEXT("text")), PlaceOf(Span) });
			Span.TryGetStringField(TEXT("tip"), To.Tip);
			if (To.Place.Blueprint.Len() && To.Text == FString::Printf(TEXT("%s:%d"), *FPaths::GetCleanFilename(To.Place.File), To.Place.Line))
			{
				To.Text = To.Place.ToString(); // No line of a file its author has
			}
		}
	});
	if (Lines.Num() && Lines[0].Num())
	{
		Lines[0][0].Text.RemoveFromStart(TEXT("PurrSource: ")); // The folder it was built of
	}
	Each(TEXT("hints"), [&](const FJsonObject& Is)
	{
		if (const FPurrPlace Place = PlaceOf(Is); Place.IsKnown())
		{
			Hints.Add({ Place, Is.GetStringField(TEXT("id")) + TEXT(": ") + Is.GetStringField(TEXT("message")) });
		}
	});
	return true;
}
