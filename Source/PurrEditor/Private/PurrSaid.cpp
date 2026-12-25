#include "PurrSaid.h"

#include "Dom/JsonObject.h"
#include "PurrMessages.h"
#include "PurrModule.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FPurrSaid FPurrSaid::Of(const FString& Place, const TCHAR* Code, FString Why, bool bIsError)
{
	FPurrSaid Is(MoveTemp(Why), bIsError);
	FString Number;
	Is.Code = Code;
	Is.Column = 1;
	if (Place.Split(TEXT(":"), &Is.File, &Number, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
	{
		Is.Line = FCString::Atoi(*Number);
	}
	return Is;
}

FString FPurrSaid::ToString() const
{
	FString Is = Code.IsEmpty() ? Text : Code + TEXT(": ") + Text;
	for (const FString& Note : Notes)
	{
		Is += LINE_TERMINATOR + Note;
	}
	return Is;
}

void FPurrSaid::Log() const
{
	const TGuardValue<const FPurrSaid*> Linked(FPurrMessages::Said, this);
	const FString Whole = !Shown.IsEmpty() ? Shown : File.IsEmpty() ? ToString()
		: FString::Printf(TEXT("%s:%d:%d: %s: %s"), *File, Line, Column, bError ? TEXT("error") : TEXT("warning"), *ToString());
	if (bError)
	{
		UE_LOG(LogPurr, Error, TEXT("%s"), *Whole);
	}
	else
	{
		UE_LOG(LogPurr, Warning, TEXT("%s"), *Whole);
	}
}

FPurrHeard::FPurrHeard(const TArray<uint8>& Bytes)
{
	TArray<FString> Lines;
	FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num()).ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		TSharedPtr<FJsonObject> Is;
		FString Event;
		if (!Line.StartsWith(TEXT("{\"event\":")) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Line), Is) || !Is || !Is->TryGetStringField(TEXT("event"), Event))
		{
			Text += Line + LINE_TERMINATOR;
			continue;
		}
		FString Severity;
		if (Event == TEXT("message") && Is->TryGetStringField(TEXT("severity"), Severity) && Severity != TEXT("info"))
		{
			FPurrSaid& One = Messages.AddDefaulted_GetRef();
			One.bError = Severity == TEXT("error");
			Is->TryGetStringField(TEXT("code"), One.Code);
			Is->TryGetStringField(TEXT("file"), One.File);
			Is->TryGetNumberField(TEXT("line"), One.Line);
			Is->TryGetNumberField(TEXT("column"), One.Column);
			Is->TryGetStringField(TEXT("text"), One.Text);
			Is->TryGetStringField(TEXT("source"), One.Source);
			Is->TryGetStringArrayField(TEXT("notes"), One.Notes);
			Is->TryGetStringField(TEXT("shown"), One.Shown);
			Text += One.Shown + LINE_TERMINATOR;
		}
		const TArray<TSharedPtr<FJsonValue>>* Had = nullptr;
		if (Event == TEXT("end") && Is->TryGetArrayField(TEXT("reads"), Had))
		{
			for (const TSharedPtr<FJsonValue>& One : *Had)
			{
				const TSharedPtr<FJsonObject>* Read = nullptr;
				FString Ends;
				if (One->TryGetObject(Read) && (*Read)->TryGetStringField(TEXT("file"), Reads.AddDefaulted_GetRef().Path) && (*Read)->TryGetStringField(TEXT("kinds"), Ends))
				{
					Ends.ParseIntoArray(Reads.Last().Ends, TEXT(" "), false); // "" is every file's
				}
			}
		}
	}
}
