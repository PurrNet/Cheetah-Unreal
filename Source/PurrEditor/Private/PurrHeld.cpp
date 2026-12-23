#include "PurrHeld.h"

#include "Internationalization/Regex.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PurrMessages.h"

namespace
{
	// The match's Purr, as far as who calls whom
	struct FPurrText
	{
		TArray<FString> Lines;
		TMap<FString, TPair<int32, int32>> Bodies; // By name, from the line it's declared on to the one it ends on

		FPurrText()
		{
			FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectIntermediateDir() / TEXT("PurrSource/game.purr")));
			FString Open;
			int32 From = 0;
			for (int32 i = 0; i < Lines.Num(); i++)
			{
				const FString& Line = Lines[i];
				int32 End = INDEX_NONE;
				if (Line.StartsWith(TEXT("}")) && Open.Len())
				{
					Bodies.Add(Open, { From, i });
					Open.Reset();
				}
				else if (Line.Len() && (FChar::IsAlpha(Line[0]) || Line[0] == '_'))
				{
					// "event(FPoke P) AMark_Take(mut AMark self)" is AMark_Take: the last name before a bracket at the outside
					Open.Reset();
					for (int32 At = 0, Deep = 0; At < Line.Len(); At++)
					{
						Deep -= Line[At] == ')';
						End = Line[At] == '(' && Deep == 0 ? At : End;
						Deep += Line[At] == '(';
					}
					int32 Begin = End;
					while (Begin > 0 && (FChar::IsAlnum(Line[Begin - 1]) || Line[Begin - 1] == '_'))
					{
						Begin--;
					}
					Open = End > 0 ? Line.Mid(Begin, End - Begin) : FString();
					From = i;
				}
			}
		}

		// The line that changes another entity's component, in this one's code or in what it calls. 0 for none
		int32 Edit(const FString& Name, const FString& Type, TSet<FString>& Seen) const
		{
			const TPair<int32, int32>* Its = Bodies.Find(Name);
			bool bSeen = false;
			Seen.Add(Name, &bSeen);
			if (!Its || bSeen)
			{
				return 0;
			}
			const FString Edits = TEXT(".Edit<") + Type + TEXT(">(");
			TArray<FString> Calls;
			for (int32 i = Its->Key + 1; i < Its->Value; i++)
			{
				const FString& Line = Lines[i];
				for (int32 At = Line.Find(Edits, ESearchCase::CaseSensitive); At != INDEX_NONE; At = Line.Find(Edits, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
				{
					if (!Line.Mid(At + Edits.Len()).StartsWith(TEXT("purrMe,"), ESearchCase::CaseSensitive)) // Its own, by a virtual method
					{
						return i + 1;
					}
				}
				for (int32 At = 0; At < Line.Len(); At++)
				{
					const int32 Begin = At;
					while (At < Line.Len() && (FChar::IsAlnum(Line[At]) || Line[At] == '_'))
					{
						At++;
					}
					if (At > Begin && At < Line.Len() && Line[At] == '(')
					{
						Calls.Add(Line.Mid(Begin, At - Begin));
					}
				}
			}
			for (const FString& Call : Calls)
			{
				if (const int32 Found = Edit(Call, Type, Seen))
				{
					return Found;
				}
			}
			return 0;
		}
	};
}

FString FPurrHeld::Method(const FString& Line)
{
	FRegexMatcher Head(FRegexPattern(TEXT("^stage \\d+ +(\\w+)  \\(")), Line);
	return Head.FindNext() ? Head.GetCaptureGroup(1) : FString();
}

TMap<FString, FPurrHeld> FPurrHeld::Of(const TArray<FString>& Schedule, const FPurrPlaces& Places)
{
	TMap<FString, FPurrHeld> Out;
	TUniquePtr<FPurrText> Text;
	const FRegexPattern Why(TEXT("^ +on one thread: it edits (\\w+) through its World, on "));
	FString Name;
	for (const FString& Line : Schedule)
	{
		if (Line.StartsWith(TEXT("stage ")))
		{
			Name = Method(Line);
			continue;
		}
		const FPurrPlace* Its = Line.Contains(TEXT("on one thread: "), ESearchCase::CaseSensitive) ? Places.Find(Name) : nullptr;
		if (!Its)
		{
			continue;
		}
		FRegexMatcher Edits(Why, Line);
		const FPurrPlace* Type = Edits.FindNext() ? Places.Find(Edits.GetCaptureGroup(1)) : nullptr;
		if (!Type) // Of Unreal's or a package's: the project has no handler to change it in
		{
			continue;
		}
		if (!Text)
		{
			Text = MakeUnique<FPurrText>();
		}
		TSet<FString> Seen;
		const int32 At = Text->Edit(Name, Edits.GetCaptureGroup(1), Seen);
		const FPurrPlace Place = At ? Places.At(At) : FPurrPlace();
		if (Place.IsKnown())
		{
			const FString& Class = Type->Name;
			Out.Add(Name, { Place, FString::Printf(TEXT("This changes another Actor's %s, which keeps %s on one thread. If many Actors do it in a tick, send that Actor an event instead, and change it in %s's own %s."),
				*Class, *Its->Name, *Class, Type->Blueprint.IsEmpty() ? TEXT("ON(...) method") : TEXT("graph of the event")) });
		}
	}
	return Out;
}

void FPurrHeld::Say()
{
	TArray<FString> Schedule;
	if (!FPurrMessages::Page() || !FFileHelper::LoadFileToStringArray(Schedule, *FPurrPlaces::Built(TEXT("schedule.txt"))))
	{
		return;
	}
	FPurrPlaces Places;
	Places.Renew();
	for (const TPair<FString, FPurrHeld>& One : Of(Schedule, Places))
	{
		FPurrMessages::Hint(One.Value.Place, One.Value.Says);
	}
}
