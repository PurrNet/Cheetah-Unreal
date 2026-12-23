// Get Data Table Row and the nodes beside it, as what simulated C++ asks of a table (notes/unreal/data-tables.md)

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_CallFunction.h"
#include "K2Node_GetDataTableRow.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "PurrBlueprints.h"
#include "PurrGraphForms.h"

using S = UEdGraphSchema_K2;

// Its Out Row is the table's own row, by a pointer: what's read of it later is read there, and no whole row is copied for it
const UEdGraphPin* FPurrGraphWriter::RunRow(const UK2Node_GetDataTableRow* Node, const FStops& Stops)
{
	const UEdGraphPin* Gives = Node->GetResultPin();
	const UScriptStruct* Row = Cast<UScriptStruct>(Gives->PinType.PinSubCategoryObject.Get());
	if (!Row)
	{
		Fail(Node, TEXT("Choose the table in 'Data Table', or wire Out Row to what takes one of its rows: the match's build has to know which struct a row is."));
		return nullptr;
	}
	Owner.AddRows(*Row);
	const FString Local = FString::Printf(TEXT("Row%d"), ++Made), Whole = TEXT("(*") + Local + TEXT(")");
	const FString Context = Purr::Quoted(FString::Printf(TEXT("Get Data Table Row in %s"), *GetNameSafe(FBlueprintEditorUtils::FindBlueprintForNode(Real(Node)))));
	const FString Table = In(Node->GetDataTablePin()), Name = In(Node->GetRowNamePin());
	Held.Add(Local);
	Kept.Add(Gives, Whole);
	Use(Whole, Gives);
	Put(Node, FString::Printf(TEXT("%s = (%s)->FindRow<%s>(%s, %s, false);"), *Local, *Table, *NameOf(*Row), *Name, *Context));
	if (Owner.Reads.Contains(Gives)) // By another event, which reads the last one found
	{
		const FString Type = KeptType(Gives);
		if (!Type.IsEmpty())
		{
			Put(Node, FString::Printf(TEXT("if (%s) %s = *%s;"), *Local, *Stored(Gives, Type), *Local));
			Owner.Gave.Add(Gives);
		}
	}
	return RunChoice(Node, Local, Node->FindPin(S::PN_Then), Node->GetRowNotFoundPin(), Stops);
}

FString FPurrGraphWriter::TableCall(const UK2Node_CallFunction* Node)
{
	const FName Name = Node->FunctionReference.GetMemberName();
	if (Name == TEXT("DoesDataTableRowExist"))
	{
		return FString::Printf(TEXT("UDataTableFunctionLibrary::DoesDataTableRowExist(%s, %s)"), *In(Node, TEXT("Table")), *In(Node, TEXT("RowName")));
	}
	const UEdGraphPin* Gives = Node->FindPin(TEXT("OutRowNames"), EGPD_Output);
	if (Name == TEXT("GetDataTableRowNames") && Gives)
	{
		return FString::Printf(TEXT("UDataTableFunctionLibrary::GetDataTableRowNames(%s, %s)"), *In(Node, TEXT("Table")), *Keep(Gives));
	}
	const FString Said = Name.ToString();
	return Fail(Node, Said.StartsWith(TEXT("GetDataTableColumn")) ? TEXT("A table's column is text only Unreal has. Go through Get Data Table Row Names with For Each Loop, and read each row with Get Data Table Row.")
		: Said.Contains(TEXT("CurveTable")) ? TEXT("The match has no Curve Tables. Make each curve an asset of its own, a Curve Float, and read it with Get Float Value.")
		: Said.StartsWith(TEXT("Fill")) || Said.StartsWith(TEXT("Add")) || Said.StartsWith(TEXT("Remove")) ? TEXT("A Data Table is the same the whole match, on every machine. Keep what changes in a variable of the Actor's: an array of the row's struct.")
		: TEXT("The match reads a table's rows alone: Get Data Table Row, Get Data Table Row Names and Does Data Table Row Exist."));
}
