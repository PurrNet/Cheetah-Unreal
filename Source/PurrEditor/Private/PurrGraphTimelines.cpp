// A Blueprint's Timelines in the match (notes/unreal/timelines.md). One a simulated graph plays, or reads, is a field of its
// class with methods beside it: Goes puts it at a time, Tick plays it, and each pin of its node with something wired to it is
// one of its own. What Unreal's FTimeline does of them is compiler/unreal/timelines.inc's

#include "PurrGraphWriter.h"

#include "Components/TimelineComponent.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/TimelineTemplate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_Timeline.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "PurrCurveRows.h"
#include "PurrCurves.h"
#include "PurrNames.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

namespace
{
	FString Seconds(float Value)
	{
		const FString Out = FString::Printf(TEXT("%.9g"), Value);
		return Out + (Out.Contains(TEXT(".")) || Out.Contains(TEXT("e")) ? TEXT("f") : TEXT(".0f"));
	}

	// Its last key's with Use Last Keyframe, which nothing changes once it's built
	float LengthOf(const UTimelineTemplate& Its)
	{
		if (Its.LengthMode != TL_LastKeyFrame)
		{
			return Its.TimelineLength;
		}
		float Last = 0;
		auto Reaches = [&Last](const UCurveBase* Curve)
		{
			float From = 0, To = 0;
			if (Curve)
			{
				Curve->GetTimeRange(From, To);
			}
			Last = FMath::Max(Last, To);
		};
		for (const FTTEventTrack& Track : Its.EventTracks) Reaches(Track.CurveKeys);
		for (const FTTFloatTrack& Track : Its.FloatTracks) Reaches(Track.CurveFloat);
		for (const FTTVectorTrack& Track : Its.VectorTracks) Reaches(Track.CurveVector);
		for (const FTTLinearColorTrack& Track : Its.LinearColorTracks) Reaches(Track.CurveLinearColor);
		return Last;
	}

	template <typename T>
	const T* TrackOf(const TArray<T>& Tracks, FName Name)
	{
		return Tracks.FindByPredicate([Name](const T& One) { return One.GetTrackName() == Name; });
	}

	// What a new time is kept within: the Length it's given, also where its last key is what ends it
	FString Longest(const UTimelineTemplate& Its, const FString& Is)
	{
		return Its.LengthMode == TL_LastKeyFrame ? Seconds(Its.TimelineLength) : Is + TEXT(".Length");
	}
}

const UTimelineTemplate* FPurrGraphWriter::TimelineOf(const UK2Node_Timeline* Node)
{
	return FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node)->FindTimelineTemplateByVariableName(Node->TimelineName);
}

// The Timeline a Get gives, as Get Timeline_0 is, and the class that has it. Null for none
const UTimelineTemplate* FPurrGraphWriter::TimelineGiven(const UEdGraphPin* Target, const UClass*& Class, const UK2Node_VariableGet*& Get)
{
	const UEdGraphPin* From = Past(Target);
	Get = From ? Cast<UK2Node_VariableGet>(From->GetOwningNode()) : nullptr;
	for (Class = Get && !Get->VariableReference.IsLocalScope() ? Get->GetVariableSourceClass() : nullptr; Class; Class = Class->GetSuperClass())
	{
		const UBlueprint* Blueprint = Cast<UBlueprint>(Class->ClassGeneratedBy);
		if (const UTimelineTemplate* Its = Blueprint ? Blueprint->FindTimelineTemplateByVariableName(Get->GetVarName()) : nullptr)
		{
			Class = Blueprint->GeneratedClass;
			return Its;
		}
	}
	return nullptr;
}

// Its field's name, once the match has it
FString FPurrGraphWriter::Timeline(const UClass* Class, const UTimelineTemplate* Its, const UEdGraphNode* By)
{
	Owner.NeedTimeline(Class, Its, By);
	return Purr::CodeName(Its->GetVariableName().ToString());
}

// A Timeline node a wire comes to. What's wired to its own pins runs as it plays, after its class's tick
void FPurrGraphWriter::RunTimeline(const UK2Node_Timeline* Node, const UEdGraphPin* By)
{
	const UTimelineTemplate* Its = TimelineOf(Node);
	if (!Its)
	{
		Fail(Node, TEXT("Its Timeline isn't there any more. Delete this node, and add a Timeline again."));
		return;
	}
	const FString Is = Timeline(FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node)->GeneratedClass, Its, Node);
	const FString Goes = TEXT("Timeline_") + Is + TEXT("_Goes(");
	if (By != Node->GetStopPin())
	{
		Owner.Played.Add(Its);
	}
	if (By == Node->GetPlayFromStartPin())
	{
		Put(Node, Goes + TEXT("0, false, true, true);"));
	}
	else if (By == Node->GetReverseFromEndPin())
	{
		Put(Node, Goes + Is + TEXT(".Length, false, true, true);"));
	}
	else if (By == Node->GetSetNewTimePin())
	{
		Put(Node, Goes + TEXT("FMath::Clamp(static_cast<float>(") + In(Node->GetNewTimePin()) + TEXT("), 0.0f, ") + Longest(*Its, Is) + TEXT("), false, true, false);"));
		return;
	}
	else if (By == Node->GetStopPin())
	{
		Put(Node, Is + TEXT(".bPlaying = false;"));
		return;
	}
	const bool bBack = By == Node->GetReversePin() || By == Node->GetReverseFromEndPin();
	Put(Node, Is + (bBack ? TEXT(".Reverse();") : TEXT(".Play();")));
}

FString FPurrGraphWriter::CurveNamed(const UCurveBase& Curve)
{
	Owner.Curves.Add(TStrongObjectPtr<const UCurveBase>(&Curve)); // Whose row the level's text has (FPurrCurveRows)
	return FString::Printf(TEXT("PurrAsset<%s>(TEXT(\"%s\"))"), *NameOf(Curve.GetClass()), *FPurrCurveRows::RowOf(FPurrCurve(&Curve)));
}

// One of its node's pins that something reads: a track's value where it is, or its Direction
FString FPurrGraphWriter::TimelineOut(const UK2Node_Timeline* Node, const UEdGraphPin* Pin)
{
	const UTimelineTemplate* Its = TimelineOf(Node);
	if (!Its)
	{
		return Fail(Node, TEXT("Its Timeline isn't there any more. Delete this node, and add a Timeline again."));
	}
	const FString Is = Timeline(FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node)->GeneratedClass, Its, Node);
	if (Pin == Node->GetDirectionPin())
	{
		return Is + TEXT(".GetDirection()");
	}
	const FTTVectorTrack* Vector = TrackOf(Its->VectorTracks, Pin->PinName);
	const FTTLinearColorTrack* Color = TrackOf(Its->LinearColorTracks, Pin->PinName);
	const FTTFloatTrack* Float = TrackOf(Its->FloatTracks, Pin->PinName);
	const UCurveBase* Curve = nullptr;
	if (Vector) Curve = Vector->CurveVector;
	else if (Color) Curve = Color->CurveLinearColor;
	else if (Float) Curve = Float->CurveFloat;
	Owner.TracksRead.Add(Its, Node);
	const TCHAR* const Nothing = Vector ? TEXT("FVector::ZeroVector") : Color ? TEXT("FLinearColor(0, 0, 0, 0)") : TEXT("0.0f");
	const TCHAR* const Asks = Vector ? TEXT("GetVectorValue") : Color ? TEXT("GetLinearColorValue") : TEXT("GetFloatValue");
	// Nothing until it was first put somewhere, as Unreal has it
	return !Curve ? FString(Nothing) : FString::Printf(TEXT("(%s.bBegan ? %s->%s(%s.Position) : %s)"), *Is, *CurveNamed(*Curve), Asks, *Is, Nothing);
}

// What a Timeline is told and asked by its component: Get Timeline_0, then Set Play Rate
FString FPurrGraphWriter::TimelineCall(const UK2Node_CallFunction* Node)
{
	const UClass* Class = nullptr;
	const UK2Node_VariableGet* Get = nullptr;
	const UTimelineTemplate* Its = TimelineGiven(Node->FindPin(S::PN_Self, EGPD_Input), Class, Get);
	if (!Its || !Purr::IsSimulated(Class))
	{
		return Fail(Node, TEXT("Wire its Target straight from a Get of a Timeline, this Blueprint's or another simulated Actor's: the match's build reads which one it is."));
	}
	const FString Of = On(Get), Name = Timeline(Class, Its, Node), Is = Of + Name, Goes = Of + TEXT("Timeline_") + Name + TEXT("_Goes(");
	const FName Does = Node->FunctionReference.GetMemberName();
	static const TMap<FName, const TCHAR*> Plain = {
		{ "Play", TEXT("{0}.Play()") }, { "Reverse", TEXT("{0}.Reverse()") }, { "Stop", TEXT("{0}.bPlaying = false") },
		{ "IsPlaying", TEXT("{0}.bPlaying") }, { "IsReversing", TEXT("{0}.IsReversing()") }, { "IsLooping", TEXT("{0}.bLooping") },
		{ "GetPlaybackPosition", TEXT("{0}.Position") }, { "GetPlayRate", TEXT("{0}.PlayRate") }, { "GetTimelineLength", TEXT("{0}.Length") },
		{ "GetScaledTimelineLength", TEXT("{0}.GetScaledTimelineLength()") }, { "GetIgnoreTimeDilation", TEXT("{0}.bIgnoreTimeDilation") },
	};
	struct FSet { const TCHAR* Field; const TCHAR* Pin; };
	static const TMap<FName, FSet> Sets = {
		{ "SetLooping", { TEXT("bLooping"), TEXT("bNewLooping") } }, { "SetPlayRate", { TEXT("PlayRate"), TEXT("NewRate") } },
		{ "SetIgnoreTimeDilation", { TEXT("bIgnoreTimeDilation"), TEXT("bNewIgnoreTimeDilation") } },
	};
	static const TSet<FName> Puts = { "Play", "Reverse", "PlayFromStart", "ReverseFromEnd", "SetNewTime", "SetPlaybackPosition" };
	if (Puts.Contains(Does))
	{
		Owner.Played.Add(Its);
	}
	if (const TCHAR* const* Form = Plain.Find(Does))
	{
		return FString(*Form).Replace(TEXT("{0}"), *Is);
	}
	if (const FSet* Set = Sets.Find(Does))
	{
		return Is + TEXT(".") + Set->Field + TEXT(" = ") + In(Node, Set->Pin);
	}
	if (Does == TEXT("PlayFromStart"))
	{
		Put(Node, Goes + TEXT("0, false, true, true);"));
		return Is + TEXT(".Play()");
	}
	if (Does == TEXT("ReverseFromEnd"))
	{
		Put(Node, Goes + Is + TEXT(".Length, false, true, true);"));
		return Is + TEXT(".Reverse()");
	}
	if (Does == TEXT("SetNewTime"))
	{
		return Goes + TEXT("FMath::Clamp(static_cast<float>(") + In(Node, TEXT("NewTime")) + TEXT("), 0.0f, ") + Longest(*Its, Is) + TEXT("), false, true, false)");
	}
	if (Does == TEXT("SetPlaybackPosition"))
	{
		return Goes + In(Node, TEXT("NewPosition")) + TEXT(", ") + In(Node, TEXT("bFireEvents")) + TEXT(", ") + In(Node, TEXT("bFireUpdate")) + TEXT(", false)");
	}
	if (Does == TEXT("SetTimelineLength") && Its->LengthMode != TL_LastKeyFrame)
	{
		Put(Node, Is + TEXT(".Length = ") + In(Node, TEXT("NewLength")) + TEXT(";"));
		return TEXT("if (") + Is + TEXT(".Position > ") + Is + TEXT(".Length) ") + Goes + TEXT("FMath::Clamp(") + Is + TEXT(".Length - 0.0001f, 0.0f, ") + Is + TEXT(".Length), false, true, false)");
	}
	return Fail(Node, Does == TEXT("SetTimelineLength") ? FString::Printf(TEXT("%s is as long as its last key (Use Last Keyframe), whatever this sets. Turn that off in the Timeline, and set its Length."), *Its->GetVariableName().ToString())
		: Does == TEXT("SetTimelineLengthMode") ? FString(TEXT("The match's build reads what a Timeline's length goes by. Choose Use Last Keyframe in the Timeline itself, or turn it off there and use Set Timeline Length."))
		: FString(TEXT("The match plays a Timeline by the curves it was built with. For another curve, keep that in a variable and ask it Get Float Value at the Timeline's Get Playback Position.")));
}

// The node that has its Update run again at once, come to from there whatever the match holds: it would never end. After a Branch
// it may, and after a Delay it does. Null for none
const UEdGraphNode* FPurrGraphWriter::RunsAgain(const UTimelineTemplate* Its, const UEdGraphPin* From, TSet<const UEdGraphNode*>& Been)
{
	const UEdGraphPin* To = Next(From);
	const UEdGraphNode* Node = To ? To->GetOwningNode() : nullptr;
	bool bHad = false;
	Been.Add(Node, &bHad);
	if (!Node || bHad || IsDelay(Node))
	{
		return nullptr;
	}
	if (const UK2Node_Timeline* Plays = Cast<UK2Node_Timeline>(Node))
	{
		return TimelineOf(Plays) == Its && (To == Plays->GetPlayFromStartPin() || To == Plays->GetReverseFromEndPin() || To == Plays->GetSetNewTimePin()) ? Node : nullptr;
	}
	const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
	const FName Does = Call ? Call->FunctionReference.GetMemberName() : NAME_None;
	if (Does == TEXT("PlayFromStart") || Does == TEXT("ReverseFromEnd") || Does == TEXT("SetNewTime"))
	{
		const UClass* Class = nullptr;
		const UK2Node_VariableGet* Get = nullptr;
		const UEdGraphPin* Target = Node->FindPin(S::PN_Self, EGPD_Input);
		if (Target && TimelineGiven(Target, Class, Get) == Its && Get->VariableReference.IsSelfContext())
		{
			return Node;
		}
	}
	TArray<const UEdGraphPin*> Ways;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction == EGPD_Output && IsExec(Pin))
		{
			Ways.Add(Pin);
		}
	}
	const UEdGraphNode* Again = nullptr;
	for (int32 i = 0; !Again && i < Ways.Num() && (Ways.Num() == 1 || Node->IsA<UK2Node_ExecutionSequence>()); i++)
	{
		Again = RunsAgain(Its, Ways[i], Been);
	}
	return Again;
}

// A Timeline's field and methods. compiler/unreal/tests/timelines has this for two
void FPurrGraphWriter::WriteTimeline(FPurrBlueprints& Owner, const UClass* Class, const UTimelineTemplate* Its)
{
	const FString Is = Purr::CodeName(Its->GetVariableName().ToString()), Method = TEXT("Timeline_") + Is;
	const UK2Node_Timeline* Node = FBlueprintEditorUtils::FindNodeForTimeline(Owner.Classes[Class].Blueprint, const_cast<UTimelineTemplate*>(Its));
	if (Node && !Node->IsNodeEnabled())
	{
		Node = nullptr; // Unreal's plays then too, and runs nothing
	}
	TArray<FLine> Parts, Lines;
	auto Runs = [&](const UEdGraphPin* Pin, const FString& Name) -> FString // The call of what's wired to it, empty for nothing
	{
		if (!Pin || !Next(Pin))
		{
			return FString();
		}
		Parts.Append(FPurrGraphWriter(Owner).Part(Node, Pin, TEXT("void ") + Name));
		return Name + TEXT("();");
	};
	auto Line = [&](const FString& Text) { Lines.Add({ Text, Node }); };
	TSet<const UEdGraphNode*> Been;
	if (const UEdGraphNode* Again = Node ? RunsAgain(Its, Node->GetUpdatePin(), Been) : nullptr)
	{
		Owner.Fail(Again, FString::Printf(TEXT("This runs %s's Update, which comes to it again, without end. Put a Branch between them that stops it, or run it from Finished."), *Its->GetVariableName().ToString()));
	}
	const FString Updates = Runs(Node ? Node->GetUpdatePin() : nullptr, Method + TEXT("_Update"));
	const FString Finishes = Runs(Node ? Node->GetFinishedPin() : nullptr, Method + TEXT("_Finished"));
	Line(TEXT("UPROPERTY() FPurrTimeline ") + Is + TEXT(" = { .Length = ") + Seconds(LengthOf(*Its)) + (Its->bLoop ? TEXT(", .bLooping = true") : TEXT(""))
		+ (Its->bIgnoreTimeDilation ? TEXT(", .bIgnoreTimeDilation = true") : TEXT("")) + TEXT(" };"));
	Line(TEXT("void ") + Method + TEXT("_Goes(float To, bool bEvents, bool bUpdate, bool bJumps)"));
	Line(TEXT("{"));
	Line(TEXT("	float First, Last;"));
	Line(TEXT("	") + Is + TEXT(".Go(To, First, Last);"));
	Line(TEXT("	if (bJumps) ") + Is + TEXT(".Snap();")); // From its end to its start, or back: no frame shows it on its way there
	for (const FTTEventTrack& Track : Its->EventTracks)
	{
		const FString Does = Node && Track.CurveKeys ? Runs(Node->FindPin(Track.GetTrackName(), EGPD_Output), Method + TEXT("_On_") + Purr::CodeName(Track.GetTrackName().ToString())) : FString();
		if (Does.IsEmpty())
		{
			continue;
		}
		for (const FRichCurveKey& Key : Track.CurveKeys->FloatCurve.GetConstRefOfKeys())
		{
			Line(FString::Printf(TEXT("	if (bEvents && %s.Passes(First, Last, %s)) %s"), *Is, *Seconds(Key.Time), *Does));
		}
	}
	if (!Updates.IsEmpty())
	{
		Line(TEXT("	if (bUpdate) ") + Updates);
	}
	Line(TEXT("}"));
	const int32 Head = Lines.Num();
	Line(FString()); // Once which others the class has is known (FPurrBlueprints::OrderTimelines)
	const TCHAR* const Plays[] = {
		TEXT("{"),
		TEXT("	const float Seconds = {0}.bIgnoreTimeDilation ? Match::UnscaledDeltaTime() : Match::DeltaTime();"),
		TEXT("	if (!{0}.bPlaying || Seconds <= 0) return;"),
		TEXT("	const float Length = {0}.Length;"),
		TEXT("	float To = {0}.After(Seconds);"),
		TEXT("	bool bEnds = false;"),
		TEXT("	if (To > Length || To < 0)"),
		TEXT("	{"),
		TEXT("		const bool bPast = To > Length;"),
		TEXT("		if ({0}.bLooping)"),
		TEXT("		{"),
		TEXT("			{1}_Goes(bPast ? Length : 0.0f, true, false, false);"),
		TEXT("			{1}_Goes(bPast ? 0.0f : Length, false, false, true);"),
		TEXT("			To = {0}.Round(To);"),
		TEXT("		}"),
		TEXT("		else"),
		TEXT("		{"),
		TEXT("			To = bPast ? Length : 0.0f;"),
		TEXT("			{0}.bPlaying = false;"),
		TEXT("			bEnds = true;"),
		TEXT("		}"),
		TEXT("	}"),
		TEXT("	{1}_Goes(To, true, true, false);"),
	};
	for (const TCHAR* One : Plays)
	{
		Line(FString(One).Replace(TEXT("{0}"), *Is).Replace(TEXT("{1}"), *Method));
	}
	if (!Finishes.IsEmpty())
	{
		Line(TEXT("	if (bEnds) ") + Finishes);
	}
	Line(TEXT("}"));
	Lines.Append(Parts);
	FPurrBlueprints::FWritten& Of = Owner.Classes[Class]; // Which writing the parts may have moved
	Of.Timelines.Add({ Its, Method + TEXT("_Tick"), Of.Methods.Num(), Head });
	Of.Methods.Add({ *Method, MoveTemp(Lines) });
}
