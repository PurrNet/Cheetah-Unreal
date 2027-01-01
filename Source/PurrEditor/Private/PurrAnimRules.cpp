#include "PurrAnimReader.h"

#include "AlphaBlend.h"
#include "AnimGraphNode_AssetPlayerBase.h"
#include "AnimGraphNode_TransitionResult.h"
#include "AnimStateAliasNode.h"
#include "AnimStateConduitNode.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_AnimGetter.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallFunction.h"
#include "K2Node_EnumEquality.h"
#include "K2Node_EnumInequality.h"
#include "K2Node_EnumLiteral.h"
#include "K2Node_Knot.h"
#include "K2Node_TransitionRuleGetter.h"
#include "K2Node_VariableGet.h"
#include "Kismet/KismetMathLibrary.h"
#include "PurrBlueprints.h"

using EMode = FPurrAnimGraph::EMode;
using EMeasure = FPurrAnimGraph::EMeasure;
using EKind = FPurrAnimGraph::EKind;

namespace
{
	const FString OnlyVariables = TEXT("The match's rules compare the Animation Blueprint's own variables with numbers and each other");

	// What a wire comes from, past the reroute nodes on it. Null where there's none
	const UEdGraphPin* Through(const UEdGraphPin* Pin)
	{
		for (int32 i = 0; Pin && i < 256; i++)
		{
			Pin = Pin->LinkedTo.Num() ? Pin->LinkedTo[0] : nullptr;
			const UK2Node_Knot* Knot = Pin ? Cast<UK2Node_Knot>(Pin->GetOwningNode()) : nullptr;
			if (!Knot)
			{
				return Pin;
			}
			Pin = Knot->GetInputPin();
		}
		return nullptr;
	}

	TArray<const UEdGraphPin*> InputsOf(const UEdGraphNode* Node)
	{
		TArray<const UEdGraphPin*> Out;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction == EGPD_Input && !Pin->bHidden && Pin->PinName != UEdGraphSchema_K2::PN_Self && Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec)
			{
				Out.Add(Pin);
			}
		}
		return Out;
	}

	const FProperty* Member(const UStruct* In, const FString& Name)
	{
		for (TFieldIterator<FProperty> It(In); It; ++It)
		{
			if (It->GetName().Equals(Name, ESearchCase::IgnoreCase) || It->GetAuthoredName().Equals(Name, ESearchCase::IgnoreCase)) // A Blueprint struct's member has more to its name
			{
				return *It;
			}
		}
		return nullptr;
	}

	// Whether a property is a number, a bool or an enum, and what it is
	bool Number(const FProperty* Is, const void* At, EKind& Kind, double& Value)
	{
		if (const FBoolProperty* Bool = CastField<FBoolProperty>(Is))
		{
			Kind = EKind::Bool;
			Value = At && Bool->GetPropertyValue(At) ? 1 : 0;
			return true;
		}
		const FEnumProperty* Enum = CastField<FEnumProperty>(Is);
		const FNumericProperty* Numeric = Enum ? Enum->GetUnderlyingProperty() : CastField<FNumericProperty>(Is);
		if (!Numeric)
		{
			return false;
		}
		Kind = Numeric->IsFloatingPoint() ? EKind::Float : EKind::Int;
		Value = !At ? 0 : Numeric->IsFloatingPoint() ? Numeric->GetFloatingPointPropertyValue(At) : double(Numeric->GetSignedIntPropertyValue(At));
		return true;
	}

	EMode Not(EMode Mode)
	{
		switch (Mode)
		{
		case EMode::If: return EMode::IfNot;
		case EMode::IfNot: return EMode::If;
		case EMode::Greater: return EMode::LessOrEqual;
		case EMode::Less: return EMode::GreaterOrEqual;
		case EMode::Equals: return EMode::NotEqual;
		case EMode::NotEqual: return EMode::Equals;
		case EMode::GreaterOrEqual: return EMode::Less;
		default: return EMode::Greater;
		}
	}

	// As it is with its sides the other way around
	EMode Turned(EMode Mode)
	{
		switch (Mode)
		{
		case EMode::Greater: return EMode::Less;
		case EMode::Less: return EMode::Greater;
		case EMode::GreaterOrEqual: return EMode::LessOrEqual;
		case EMode::LessOrEqual: return EMode::GreaterOrEqual;
		default: return Mode;
		}
	}

	FString TitleOf(const UEdGraphNode* Node)
	{
		return Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" "));
	}

	const FAnimGraphNodePropertyBinding* BindingOf(const UAnimGraphNode_Base* Node, FName Name)
	{
		const FObjectPropertyBase* Is = FindFProperty<FObjectPropertyBase>(UAnimGraphNode_Base::StaticClass(), TEXT("Binding"));
		const UObject* By = Is ? Is->GetObjectPropertyValue_InContainer(Node) : nullptr;
		const FMapProperty* All = By ? FindFProperty<FMapProperty>(By->GetClass(), TEXT("PropertyBindings")) : nullptr;
		if (!All)
		{
			return nullptr;
		}
		FScriptMapHelper_InContainer Bindings(All, By);
		for (int32 i = 0; i < Bindings.GetMaxIndex(); i++)
		{
			if (Bindings.IsValidIndex(i) && *reinterpret_cast<const FName*>(Bindings.GetKeyPtr(i)) == Name)
			{
				const FAnimGraphNodePropertyBinding* One = reinterpret_cast<const FAnimGraphNodePropertyBinding*>(Bindings.GetValuePtr(i));
				return One->bIsBound && One->PropertyPath.Num() ? One : nullptr;
			}
		}
		return nullptr;
	}
}

void FPurrAnimReader::Fail(const UEdGraphNode* Node, const FString& Why)
{
	bRead = false;
	if (!Said.Contains(Node))
	{
		Said.Add(Node);
		FPurrBlueprints::SayOf(Node, Why, true);
	}
}

void FPurrAnimReader::Warn(const UEdGraphNode* Node, const FString& Why) const
{
	FPurrBlueprints::SayOf(Node, Why, false);
}

// Every variable of its own and its parents', as simulated code may set any
void FPurrAnimReader::AddParameters()
{
	const UClass* Class = Blueprint->GeneratedClass;
	const UObject* Defaults = Class ? Class->GetDefaultObject() : nullptr;
	TArray<const UClass*> Chain;
	for (const UClass* One = Class; One && One != UAnimInstance::StaticClass(); One = One->GetSuperClass())
	{
		Chain.Insert(One, 0);
	}
	for (const UClass* One : Chain)
	{
		for (TFieldIterator<FProperty> It(One, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			FPurrAnimGraph::FParameter Is;
			if (It->HasAnyPropertyFlags(CPF_BlueprintVisible) && It->ArrayDim == 1 && Number(*It, It->ContainerPtrToValuePtr<void>(Defaults), Is.Kind, Is.Value))
			{
				Is.Name = It->GetName();
				Into.Parameters.Add(Is);
			}
		}
	}
}

FPurrAnimReader::FValue FPurrAnimReader::Named(TConstArrayView<FString> Path, const UEdGraphNode* At)
{
	const UClass* Class = Blueprint->GeneratedClass;
	const UStruct* In = Class;
	const void* Where = Class ? Class->GetDefaultObject() : nullptr;
	const FProperty* Is = nullptr;
	FString Name;
	FValue Out;
	for (const FString& One : Path)
	{
		Is = In ? Member(In, One) : nullptr;
		if (!Is || (In == Class && Is->GetOwnerClass() && UAnimInstance::StaticClass()->IsChildOf(Is->GetOwnerClass())))
		{
			Is = nullptr;
			break;
		}
		Where = Is->ContainerPtrToValuePtr<void>(Where);
		Name += (Name.IsEmpty() ? TEXT("") : TEXT(".")) + (In == Class ? Is->GetName() : Is->GetAuthoredName());
		const FStructProperty* Struct = CastField<FStructProperty>(Is);
		In = Struct ? Struct->Struct : nullptr;
	}
	FPurrAnimGraph::FParameter New;
	if (!Is || !Number(Is, Where, New.Kind, New.Value))
	{
		const FString Whole = FString::Join(Path, TEXT("."));
		FString Plain = Path.Num() ? Path.Last() : FString();
		Plain.ReplaceInline(TEXT("()"), TEXT(""));
		Fail(At, FString::Printf(TEXT("%s, and %s isn't one: no Actor, function or Event Graph of this machine's is asked in a match. Add a variable to the Animation Blueprint for it, use that here, and set it in simulated code, as Animator->SetFloat(TEXT(\"%s\"), Speed)."),
			*OnlyVariables, *Whole, *Plain));
		Out.bFailed = true;
		return Out;
	}
	Out.Parameter = Into.Parameters.IndexOfByPredicate([&Name](const FPurrAnimGraph::FParameter& One) { return One.Name.Equals(Name, ESearchCase::IgnoreCase); });
	if (Out.Parameter == INDEX_NONE) // A member of a struct
	{
		New.Name = Name;
		Out.Parameter = Into.Parameters.Add(New);
	}
	return Out;
}

// The variable a pin gives, and the member of it: a Get, one of its split pins, a Break of it, or a Property Access
bool FPurrAnimReader::Path(const UEdGraphPin* From, TArray<FString>& Out) const
{
	const UEdGraphNode* Node = From->GetOwningNode();
	if (const UEdGraphPin* Whole = From->ParentPin)
	{
		FString Name = From->PinName.ToString();
		Name.RemoveFromStart(Whole->PinName.ToString() + TEXT("_"));
		if (!Path(Whole, Out))
		{
			return false;
		}
		Out.Add(Name);
		return true;
	}
	if (const UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(Node))
	{
		if (!Get->VariableReference.IsSelfContext() || Get->VariableReference.IsLocalScope())
		{
			return false;
		}
		Out.Add(Get->GetVarName().ToString());
		return true;
	}
	if (Node->GetClass()->GetFName() == TEXT("K2Node_PropertyAccess")) // Its class is its module's own
	{
		const FArrayProperty* Its = FindFProperty<FArrayProperty>(Node->GetClass(), TEXT("Path"));
		if (!Its || !Its->Inner->IsA<FStrProperty>())
		{
			return false;
		}
		Out.Append(*Its->ContainerPtrToValuePtr<TArray<FString>>(Node));
		return Out.Num() > 0;
	}
	const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
	const FString Name = Call ? Call->GetFunctionName().ToString() : FString();
	if (Node->IsA<UK2Node_BreakStruct>() || Name == TEXT("BreakVector") || Name == TEXT("BreakVector2D") || Name == TEXT("BreakRotator"))
	{
		const TArray<const UEdGraphPin*> Its = InputsOf(Node);
		const UEdGraphPin* Whole = Its.Num() ? Through(Its[0]) : nullptr;
		if (!Whole || !Path(Whole, Out))
		{
			return false;
		}
		Out.Add(From->PinName.ToString());
		return true;
	}
	return false;
}

FPurrAnimReader::FValue FPurrAnimReader::Literal(const UEdGraphPin* In)
{
	FValue Out;
	const FString Has = In->DefaultValue.IsEmpty() ? In->AutogeneratedDefaultValue : In->DefaultValue;
	const UEnum* Enum = Cast<UEnum>(In->PinType.PinSubCategoryObject.Get());
	if (In->PinType.PinCategory == UEdGraphSchema_K2::PC_Boolean)
	{
		Out.Is = Has.ToBool() ? 1 : 0;
	}
	else if (Enum && !Has.IsNumeric())
	{
		const int64 Is = Enum->GetValueByNameString(Has);
		Out.Is = double(Is == INDEX_NONE ? 0 : Is);
	}
	else
	{
		Out.Is = FCString::Atod(*Has);
	}
	return Out;
}

int32 FPurrAnimReader::AsParameter(const FValue& Is)
{
	if (Is.Parameter != INDEX_NONE)
	{
		return Is.Parameter;
	}
	const int32 Known = Into.Parameters.IndexOfByPredicate([&Is](const FPurrAnimGraph::FParameter& One) { return One.Name.IsEmpty() && One.Value == Is.Is; });
	if (Known != INDEX_NONE)
	{
		return Known;
	}
	FPurrAnimGraph::FParameter New;
	New.Value = Is.Is;
	return Into.Parameters.Add(New);
}

FPurrAnimReader::FValue FPurrAnimReader::Value(const UAnimGraphNode_Base* Node, const FString& Name)
{
	const UEdGraphPin* Pin = Node->FindPin(FName(*Name), EGPD_Input);
	if (Pin && Pin->LinkedTo.Num())
	{
		return Operand(Pin);
	}
	if (const FAnimGraphNodePropertyBinding* Is = BindingOf(Node, FName(*Name)))
	{
		return Named(Is->PropertyPath, Node);
	}
	if (Pin && !Pin->bHidden && !(Pin->DefaultValue.IsEmpty() && Pin->AutogeneratedDefaultValue.IsEmpty()))
	{
		return Literal(Pin);
	}
	FValue Out;
	const FStructProperty* Whole = Node->GetFNodeProperty();
	const void* At = Whole ? Whole->ContainerPtrToValuePtr<void>(Node) : nullptr;
	const FProperty* Its = Whole ? FindFProperty<FProperty>(Whole->Struct, *Name) : nullptr;
	EKind Kind;
	if (Its)
	{
		Number(Its, Its->ContainerPtrToValuePtr<void>(At), Kind, Out.Is);
		return Out;
	}
	FString Array, Index; // BlendWeights_1
	if (Whole && Name.Split(TEXT("_"), &Array, &Index, ESearchCase::CaseSensitive, ESearchDir::FromEnd) && Index.IsNumeric())
	{
		if (const FArrayProperty* Many = FindFProperty<FArrayProperty>(Whole->Struct, *Array))
		{
			FScriptArrayHelper Items(Many, Many->ContainerPtrToValuePtr<void>(At));
			const int32 i = FCString::Atoi(*Index);
			if (Items.IsValidIndex(i))
			{
				Number(Many->Inner, Items.GetRawPtr(i), Kind, Out.Is);
			}
		}
	}
	return Out;
}

// Whether all that a state plays has Ignore for Relevancy Test, so that a rule that asks how far it has played finds nothing
bool FPurrAnimReader::Unasked(const UAnimStateNodeBase* State) const
{
	const UEdGraph* Graph = State ? State->GetBoundGraph() : nullptr;
	TArray<const UEdGraphNode*> Ignoring;
	bool bAsked = false;
	for (const UEdGraphNode* One : Graph ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
	{
		const UAnimGraphNode_AssetPlayerBase* Player = Cast<UAnimGraphNode_AssetPlayerBase>(One);
		const FStructProperty* Whole = Player ? Player->GetFNodeProperty() : nullptr;
		if (!Whole)
		{
			continue;
		}
		const FBoolProperty* Ignores = FindFProperty<FBoolProperty>(Whole->Struct, TEXT("bIgnoreForRelevancyTest"));
		if (!Ignores || !Ignores->GetPropertyValue_InContainer(Whole->ContainerPtrToValuePtr<void>(Player)))
		{
			bAsked = true;
			continue;
		}
		Ignoring.Add(One);
	}
	for (const UEdGraphNode* One : bAsked ? Ignoring : TArray<const UEdGraphNode*>()) // The match plays all of a state by one time
	{
		Warn(One, TEXT("This has Ignore for Relevancy Test on, and the match times a state by all its animations. Turn it off."));
	}
	return !bAsked && Ignoring.Num();
}

// How far the state whose way out is read has played: the Time Remaining nodes
FPurrAnimReader::FValue FPurrAnimReader::Measured(const UEdGraphNode* Getter)
{
	FValue Out;
	FString What;
	const UEdGraphNode* Player = nullptr;
	const UAnimStateNodeBase* State = nullptr;
	if (const UK2Node_AnimGetter* Get = Cast<UK2Node_AnimGetter>(Getter))
	{
		What = Get->GetFunctionName().ToString();
		State = Get->SourceStateNode;
		Player = Cast<UAnimGraphNode_AssetPlayerBase>(Get->SourceNode.Get());
	}
	else if (const UK2Node_TransitionRuleGetter* Old = Cast<UK2Node_TransitionRuleGetter>(Getter))
	{
		switch (Old->GetterType)
		{
		case ETransitionGetter::AnimationAsset_GetCurrentTime: What = TEXT("GetInstanceAssetPlayerTime"); break;
		case ETransitionGetter::AnimationAsset_GetLength: What = TEXT("GetInstanceAssetPlayerLength"); break;
		case ETransitionGetter::AnimationAsset_GetCurrentTimeFraction: What = TEXT("GetInstanceAssetPlayerTimeFraction"); break;
		case ETransitionGetter::AnimationAsset_GetTimeFromEnd: What = TEXT("GetInstanceAssetPlayerTimeFromEnd"); break;
		case ETransitionGetter::AnimationAsset_GetTimeFromEndFraction: What = TEXT("GetInstanceAssetPlayerTimeFromEndFraction"); break;
		case ETransitionGetter::CurrentState_ElapsedTime: What = TEXT("GetInstanceCurrentStateElapsedTime"); break;
		case ETransitionGetter::CurrentTransitionDuration: What = TEXT("GetInstanceTransitionCrossfadeDuration"); break;
		default: break;
		}
		State = Old->AssociatedStateNode;
		Player = Old->AssociatedAnimAssetPlayerNode;
	}
	if (What == TEXT("GetInstanceTransitionCrossfadeDuration") && Way)
	{
		Out.Is = Way->CrossfadeDuration;
		return Out;
	}
	if (What == TEXT("GetInstanceAssetPlayerLength") && Player)
	{
		if (const UAnimSequenceBase* Of = Cast<UAnimSequenceBase>(AssetOf(Cast<UAnimGraphNode_Base>(Player), TEXT("Sequence"))))
		{
			Out.Is = Of->GetPlayLength();
			return Out;
		}
	}
	const TPair<const TCHAR*, EMeasure> Known[] = {
		{ TEXT("GetRelevantAnimTimeRemaining"), EMeasure::Left }, { TEXT("GetRelevantAnimTimeRemainingFraction"), EMeasure::PartLeft },
		{ TEXT("GetRelevantAnimTime"), EMeasure::Seconds }, { TEXT("GetRelevantAnimTimeFraction"), EMeasure::Part },
		{ TEXT("GetInstanceAssetPlayerTimeFromEnd"), EMeasure::Left }, { TEXT("GetInstanceAssetPlayerTimeFromEndFraction"), EMeasure::PartLeft },
		{ TEXT("GetInstanceAssetPlayerTime"), EMeasure::Seconds }, { TEXT("GetInstanceAssetPlayerTimeFraction"), EMeasure::Part },
		{ TEXT("GetInstanceCurrentStateElapsedTime"), EMeasure::InState },
	};
	const TPair<const TCHAR*, EMeasure>* Is = nullptr;
	for (const TPair<const TCHAR*, EMeasure>& One : Known)
	{
		Is = What == One.Key ? &One : Is;
	}
	// One in a conduit's rule, or an alias's way out, is of whichever state is asked
	const bool bAnother = (State && State != Asking && !State->IsA<UAnimStateAliasNode>() && !State->IsA<UAnimStateConduitNode>())
		|| (Player && Asking && Player->GetGraph() != Asking->GetBoundGraph());
	if (!Is || !Asking || bAnother)
	{
		Fail(Getter, bAnother ? FString(TEXT("A rule in a match asks how far the state it leaves has played, and this is another's. Use the one of that state here, or a variable that simulated code sets."))
			: FString::Printf(TEXT("The match doesn't have %s. A rule asks how far the state it leaves has played by Time Remaining, Current Time, either's ratio, or Current State Time."), *TitleOf(Getter)));
		Out.bFailed = true;
		return Out;
	}
	Out.Of = Is->Value;
	if (What.StartsWith(TEXT("GetRelevant")) && Unasked(Asking))
	{
		Out.Is = Out.Of == EMeasure::Left ? MAX_flt : Out.Of == EMeasure::PartLeft ? 1 : 0;
		Out.Of = EMeasure::Parameter;
		return Out;
	}
	const FPurrAnimGraph::FPlace* Its = Places ? Places->Find(Asking) : nullptr;
	if (Out.Of == EMeasure::InState && Its && Its->Machine != INDEX_NONE)
	{
		Fail(Getter, TEXT("The match counts the time in a state that plays an animation of its own, and this one has a state machine or a choice of poses in it. Count it in simulated code, and compare a variable it sets here."));
		Out.bFailed = true;
	}
	return Out;
}

FPurrAnimReader::FValue FPurrAnimReader::Operand(const UEdGraphPin* In)
{
	const UEdGraphPin* From = Through(In);
	if (!From)
	{
		return Literal(In);
	}
	const UEdGraphNode* Node = From->GetOwningNode();
	TArray<FString> Its;
	if (Path(From, Its))
	{
		return Named(Its, Node);
	}
	if (Node->IsA<UK2Node_AnimGetter>() || Node->IsA<UK2Node_TransitionRuleGetter>())
	{
		return Measured(Node);
	}
	const TArray<const UEdGraphPin*> Inputs = InputsOf(Node);
	if (const UK2Node_EnumLiteral* Enumerator = Cast<UK2Node_EnumLiteral>(Node))
	{
		FValue Out;
		const int64 Is = Enumerator->Enum && Inputs.Num() ? Enumerator->Enum->GetValueByNameString(Inputs[0]->DefaultValue) : 0;
		Out.Is = double(Is == INDEX_NONE ? 0 : Is);
		return Out;
	}
	const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
	const FString Name = Call ? Call->GetFunctionName().ToString() : FString();
	if (Name.StartsWith(TEXT("Conv_")) && Inputs.Num() == 1 && !Name.EndsWith(TEXT("ToString")))
	{
		return Operand(Inputs[0]); // A number as another kind of number
	}
	FValue Out;
	Out.bFailed = true;
	Fail(Node, FString::Printf(TEXT("%s, and don't work out %s. Work it out in simulated code, and set a variable for this to use, as Animator->SetFloat(TEXT(\"Speed\"), Speed)."), *OnlyVariables, *TitleOf(Node)));
	return Out;
}

FPurrAnimReader::FClauses FPurrAnimReader::And(const FClauses& A, const FClauses& B, const UEdGraphNode* At)
{
	FClauses Out;
	if (A.Num() * B.Num() > 64)
	{
		Fail(At, TEXT("This rule holds in too many ways for the match, more than 64 with its ORs taken apart. Work a part of it out in simulated code, and set a bool for it."));
		return Out;
	}
	for (const FClause& One : A)
	{
		for (const FClause& Other : B)
		{
			FClause Both = One;
			Both.Append(Other);
			Out.Add(Both);
		}
	}
	return Out;
}

FPurrAnimReader::FClauses FPurrAnimReader::Holds(FValue A, FValue B, EMode Mode, const UEdGraphNode* At)
{
	const FClauses Always = { FClause() }, Never;
	if (A.bFailed || B.bFailed)
	{
		return Never;
	}
	if (A.IsNumber() && B.IsNumber())
	{
		const bool bHolds = Mode == EMode::Greater ? A.Is > B.Is : Mode == EMode::Less ? A.Is < B.Is : Mode == EMode::GreaterOrEqual ? A.Is >= B.Is
			: Mode == EMode::LessOrEqual ? A.Is <= B.Is : Mode == EMode::Equals ? A.Is == B.Is : A.Is != B.Is;
		return bHolds ? Always : Never;
	}
	if (A.IsNumber() || (B.Of != EMeasure::Parameter && A.Of == EMeasure::Parameter))
	{
		Swap(A, B);
		Mode = Turned(Mode);
	}
	if (B.Of != EMeasure::Parameter)
	{
		Fail(At, TEXT("The match doesn't compare how far a state has played with how far one has. Compare each with a number or a variable."));
		return Never;
	}
	FPurrAnimGraph::FCondition Is;
	Is.Of = A.Of;
	Is.Mode = Mode;
	Is.Parameter = FMath::Max(A.Parameter, 0);
	Is.Threshold = B.Is;
	Is.Against = B.Parameter;
	return { FClause{ Is } };
}

FPurrAnimReader::FClauses FPurrAnimReader::Compare(const UEdGraphPin* A, const UEdGraphPin* B, EMode Mode)
{
	// |A| with a number is A with it, and with less than nothing of it
	const auto Sized = [](const UEdGraphPin* Pin) -> const UEdGraphPin*
	{
		const UEdGraphPin* From = Through(Pin);
		const UK2Node_CallFunction* Call = From ? Cast<UK2Node_CallFunction>(From->GetOwningNode()) : nullptr;
		const FString Name = Call ? Call->GetFunctionName().ToString() : FString();
		const TArray<const UEdGraphPin*> Its = Name == TEXT("Abs") || Name == TEXT("Abs_Int") || Name == TEXT("Abs_Int64") ? InputsOf(Call) : TArray<const UEdGraphPin*>();
		return Its.Num() ? Its[0] : nullptr;
	};
	if (!Sized(A) && Sized(B))
	{
		Swap(A, B);
		Mode = Turned(Mode);
	}
	const UEdGraphNode* At = A->GetOwningNode();
	const UEdGraphPin* Of = Sized(A);
	const FValue Right = Operand(B);
	if (!Of)
	{
		return Holds(Operand(A), Right, Mode, At);
	}
	const FValue Left = Operand(Of);
	if (Left.bFailed || Right.bFailed)
	{
		return {};
	}
	if (!Right.IsNumber())
	{
		Fail(At, TEXT("The match compares an Absolute value with a number only. Work it out in simulated code, and set a variable for it."));
		return {};
	}
	FValue Below = Right;
	Below.Is = -Right.Is;
	const FClauses Over = Holds(Left, Right, Mode, At), Under = Holds(Left, Below, Turned(Mode), At);
	const bool bEither = Mode == EMode::Greater || Mode == EMode::GreaterOrEqual || Mode == EMode::Equals;
	if (!bEither)
	{
		return And(Over, Under, At);
	}
	FClauses Out = Over;
	Out.Append(Under);
	return Out;
}

// When a rule's bool is as it's wanted
FPurrAnimReader::FClauses FPurrAnimReader::Ask(const UEdGraphPin* In, bool bWanted)
{
	const FClauses Always = { FClause() }, Never;
	const UEdGraphPin* From = Through(In);
	if (!From)
	{
		return (Literal(In).Is != 0) == bWanted ? Always : Never;
	}
	const UEdGraphNode* Node = From->GetOwningNode();
	TArray<FString> Its;
	if (Path(From, Its))
	{
		const FValue Is = Named(Its, Node);
		FPurrAnimGraph::FCondition One;
		One.Mode = bWanted ? EMode::If : EMode::IfNot;
		One.Parameter = FMath::Max(Is.Parameter, 0);
		return Is.bFailed ? Never : FClauses{ FClause{ One } };
	}
	if (const UK2Node_EnumEquality* Enums = Cast<UK2Node_EnumEquality>(Node))
	{
		const bool bSame = !Node->IsA<UK2Node_EnumInequality>();
		return Compare(Enums->GetInput1Pin(), Enums->GetInput2Pin(), bSame == bWanted ? EMode::Equals : EMode::NotEqual);
	}
	const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
	const UFunction* Function = Call ? Call->GetTargetFunction() : nullptr;
	const TArray<const UEdGraphPin*> Inputs = InputsOf(Node);
	const FString Name = Function && Function->GetOuterUClass() == UKismetMathLibrary::StaticClass() ? Function->GetName() : FString();
	if (Name == TEXT("Not_PreBool") && Inputs.Num())
	{
		return Ask(Inputs[0], !bWanted);
	}
	const bool bNand = Name == TEXT("BooleanNAND"), bNor = Name == TEXT("BooleanNOR"), bAnd = bNand || Name == TEXT("BooleanAND"), bOr = bNor || Name == TEXT("BooleanOR");
	if (bAnd || bOr)
	{
		const bool bEach = bWanted != (bNand || bNor), bAll = bAnd == bEach;
		FClauses Out = bAll ? Always : Never;
		for (const UEdGraphPin* One : Inputs)
		{
			const FClauses Is = Ask(One, bEach);
			if (bAll)
			{
				Out = And(Out, Is, Node);
			}
			else
			{
				Out.Append(Is);
			}
		}
		return Out;
	}
	const bool bDiffer = Name == TEXT("BooleanXOR") || Name == TEXT("NotEqual_BoolBool");
	if (Inputs.Num() == 2 && (bDiffer || Name == TEXT("EqualEqual_BoolBool")))
	{
		const bool bSame = bDiffer != bWanted;
		FClauses Out = And(Ask(Inputs[0], true), Ask(Inputs[1], bSame), Node);
		Out.Append(And(Ask(Inputs[0], false), Ask(Inputs[1], !bSame), Node));
		return Out;
	}
	const auto Pin = [Node](const TCHAR* Of) { return Node->FindPin(FName(Of), EGPD_Input); };
	if (Name.StartsWith(TEXT("InRange_")) && Pin(TEXT("Value")) && Pin(TEXT("Min")) && Pin(TEXT("Max")))
	{
		const bool bMin = Literal(Pin(TEXT("InclusiveMin"))).Is != 0, bMax = Literal(Pin(TEXT("InclusiveMax"))).Is != 0;
		const EMode Over = bMin ? EMode::GreaterOrEqual : EMode::Greater, Under = bMax ? EMode::LessOrEqual : EMode::Less;
		FClauses Low = Compare(Pin(TEXT("Value")), Pin(TEXT("Min")), bWanted ? Over : Not(Over));
		const FClauses High = Compare(Pin(TEXT("Value")), Pin(TEXT("Max")), bWanted ? Under : Not(Under));
		if (bWanted)
		{
			return And(Low, High, Node);
		}
		Low.Append(High);
		return Low;
	}
	if (Name.StartsWith(TEXT("NearlyEqual_")) && Pin(TEXT("A")) && Pin(TEXT("B")) && Pin(TEXT("ErrorTolerance")))
	{
		FValue A = Operand(Pin(TEXT("A"))), B = Operand(Pin(TEXT("B")));
		const FValue By = Operand(Pin(TEXT("ErrorTolerance")));
		if (A.IsNumber())
		{
			Swap(A, B);
		}
		if (A.bFailed || B.bFailed || By.bFailed || !B.IsNumber() || !By.IsNumber())
		{
			if (!A.bFailed && !B.bFailed && !By.bFailed)
			{
				Fail(Node, TEXT("The match compares nearly with a number only. Work it out in simulated code, and set a bool for it."));
			}
			return Never;
		}
		FValue Low = B, High = B;
		Low.Is -= By.Is;
		High.Is += By.Is;
		FClauses Over = Holds(A, Low, bWanted ? EMode::GreaterOrEqual : EMode::Less, Node);
		const FClauses Under = Holds(A, High, bWanted ? EMode::LessOrEqual : EMode::Greater, Node);
		if (bWanted)
		{
			return And(Over, Under, Node);
		}
		Over.Append(Under);
		return Over;
	}
	FString Kind, Types;
	const TPair<const TCHAR*, EMode> Known[] = { { TEXT("Greater"), EMode::Greater }, { TEXT("Less"), EMode::Less }, { TEXT("GreaterEqual"), EMode::GreaterOrEqual },
		{ TEXT("LessEqual"), EMode::LessOrEqual }, { TEXT("EqualEqual"), EMode::Equals }, { TEXT("NotEqual"), EMode::NotEqual } };
	const bool bNumbers = Name.Split(TEXT("_"), &Kind, &Types) && (Types == TEXT("DoubleDouble") || Types == TEXT("FloatFloat") || Types == TEXT("IntInt") || Types == TEXT("Int64Int64") || Types == TEXT("ByteByte"));
	for (const TPair<const TCHAR*, EMode>& One : Known)
	{
		if (bNumbers && Kind == One.Key && Pin(TEXT("A")) && Pin(TEXT("B")))
		{
			return Compare(Pin(TEXT("A")), Pin(TEXT("B")), bWanted ? One.Value : Not(One.Value));
		}
	}
	Fail(Node, FString::Printf(TEXT("%s, joined by AND, OR and NOT, and don't have %s. Work it out in simulated code, and set a bool for the rule to use, as Animator->SetBool(TEXT(\"Falling\"), bFalling)."),
		*OnlyVariables, *TitleOf(Node)));
	return Never;
}

// What a transition's or a conduit's own graph says
FPurrAnimReader::FClauses FPurrAnimReader::RuleIn(const UEdGraph* Graph)
{
	const FClauses Always = { FClause() }, Never;
	const UAnimGraphNode_TransitionResult* Result = nullptr;
	for (const UEdGraphNode* Node : Graph ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
	{
		Result = Result ? Result : Cast<UAnimGraphNode_TransitionResult>(Node);
	}
	if (!Result)
	{
		return Never;
	}
	const UEdGraphPin* Pin = Result->FindPin(TEXT("bCanEnterTransition"), EGPD_Input);
	if (Pin && Pin->LinkedTo.Num())
	{
		return Ask(Pin, true);
	}
	const FValue Is = Value(Result, TEXT("bCanEnterTransition"));
	if (Is.bFailed)
	{
		return Never;
	}
	if (Is.Parameter == INDEX_NONE)
	{
		return Is.Is != 0 ? Always : Never;
	}
	FPurrAnimGraph::FCondition One;
	One.Parameter = Is.Parameter;
	return { FClause{ One } };
}

int32 FPurrAnimReader::Ease(EAlphaBlendOption By, const UCurveFloat* Custom)
{
	if (By == EAlphaBlendOption::Linear || (By == EAlphaBlendOption::Custom && !Custom))
	{
		return INDEX_NONE;
	}
	TArray<float> Is;
	for (int32 i = 0; i < FPurrAnimGraph::EasePoints; i++)
	{
		Is.Add(FAlphaBlend::AlphaToBlendOption(float(i) / (FPurrAnimGraph::EasePoints - 1), By, const_cast<UCurveFloat*>(Custom)));
	}
	return Into.Eases.AddUnique(Is);
}
