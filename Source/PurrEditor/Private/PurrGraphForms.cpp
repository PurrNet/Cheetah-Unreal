#include "PurrGraphForms.h"

const TCHAR* Purr::LibraryForm(FName Function)
{
	static const TMap<FName, const TCHAR*> Known = {
		// KismetMathLibrary
		{ "Not_PreBool", TEXT("!({0})") }, { "BooleanAND", TEXT("({0} && {1})") }, { "BooleanOR", TEXT("({0} || {1})") },
		{ "BooleanXOR", TEXT("({0} != {1})") }, { "BooleanNAND", TEXT("!({0} && {1})") }, { "BooleanNOR", TEXT("!({0} || {1})") },
		{ "Multiply_IntFloat", TEXT("({0} * {1})") }, { "Percent_IntInt", TEXT("({0} % {1})") }, { "Percent_Int64Int64", TEXT("({0} % {1})") },
		{ "And_IntInt", TEXT("({0} & {1})") }, { "Or_IntInt", TEXT("({0} | {1})") }, { "Xor_IntInt", TEXT("({0} ^ {1})") },
		{ "Min", TEXT("FMath::Min({0}, {1})") }, { "Max", TEXT("FMath::Max({0}, {1})") }, { "Clamp", TEXT("FMath::Clamp({0}, {1}, {2})") },
		{ "Abs_Int", TEXT("FMath::Abs({0})") }, { "FMin", TEXT("FMath::Min({0}, {1})") }, { "FMax", TEXT("FMath::Max({0}, {1})") },
		{ "FClamp", TEXT("FMath::Clamp({0}, {1}, {2})") }, { "Abs", TEXT("FMath::Abs({0})") },
		{ "Sin", TEXT("FMath::Sin({0})") }, { "Cos", TEXT("FMath::Cos({0})") }, { "Tan", TEXT("FMath::Tan({0})") }, { "Asin", TEXT("FMath::Asin({0})") },
		{ "Acos", TEXT("FMath::Acos({0})") }, { "Atan", TEXT("FMath::Atan({0})") }, { "Atan2", TEXT("FMath::Atan2({0}, {1})") },
		{ "DegSin", TEXT("FMath::Sin(FMath::DegreesToRadians({0}))") }, { "DegCos", TEXT("FMath::Cos(FMath::DegreesToRadians({0}))") },
		{ "DegTan", TEXT("FMath::Tan(FMath::DegreesToRadians({0}))") }, { "DegAtan2", TEXT("FMath::RadiansToDegrees(FMath::Atan2({0}, {1}))") },
		{ "DegreesToRadians", TEXT("FMath::DegreesToRadians({0})") }, { "RadiansToDegrees", TEXT("FMath::RadiansToDegrees({0})") },
		{ "Exp", TEXT("FMath::Exp({0})") }, { "Loge", TEXT("FMath::Loge({0})") }, { "Sqrt", TEXT("FMath::Sqrt({0})") }, { "Square", TEXT("FMath::Square({0})") },
		{ "MultiplyMultiply_FloatFloat", TEXT("FMath::Pow({0}, {1})") }, { "Lerp", TEXT("FMath::Lerp({0}, {1}, {2})") }, { "VLerp", TEXT("FMath::Lerp({0}, {1}, {2})") },
		{ "Round", TEXT("FMath::RoundToInt({0})") }, { "FFloor", TEXT("FMath::FloorToInt({0})") }, { "FCeil", TEXT("FMath::CeilToInt({0})") },
		{ "FTrunc", TEXT("static_cast<int32>({0})") }, { "GetPI", TEXT("3.14159265358979") }, { "GetTAU", TEXT("6.28318530717959") },
		{ "MultiplyByPi", TEXT("({0} * 3.14159265358979)") },
		{ "FInterpTo", TEXT("FMath::FInterpTo({0}, {1}, {2}, {3})") }, { "FInterpTo_Constant", TEXT("FMath::FInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "VInterpTo", TEXT("FMath::VInterpTo({0}, {1}, {2}, {3})") }, { "VInterpTo_Constant", TEXT("FMath::VInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "Vector2DInterpTo", TEXT("FMath::Vector2DInterpTo({0}, {1}, {2}, {3})") }, { "Vector2DInterpTo_Constant", TEXT("FMath::Vector2DInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "RInterpTo", TEXT("FMath::RInterpTo({0}, {1}, {2}, {3})") }, { "RInterpTo_Constant", TEXT("FMath::RInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "NormalizeToRange", TEXT("FMath::GetRangePct(FMath::Min({1}, {2}), FMath::Max({1}, {2}), {0})") },
		{ "MapRangeClamped", TEXT("FMath::GetMappedRangeValueClamped(FVector2D({1}, {2}), FVector2D({3}, {4}), {0})") },
		{ "MapRangeUnclamped", TEXT("FMath::GetMappedRangeValueUnclamped(FVector2D({1}, {2}), FVector2D({3}, {4}), {0})") },
		{ "NearlyEqual_FloatFloat", TEXT("FMath::IsNearlyEqual({0}, {1}, {2})") }, { "SignOfFloat", TEXT("FMath::Sign({0})") }, { "SignOfInteger", TEXT("FMath::Sign({0})") },
		{ "Fraction", TEXT("FMath::Frac({0})") }, { "GridSnap_Float", TEXT("FMath::GridSnap({0}, {1})") }, { "ClampAngle", TEXT("FMath::ClampAngle({0}, {1}, {2})") }, { "NormalizeAxis", TEXT("FRotator::NormalizeAxis({0})") }, { "ClampAxis", TEXT("FRotator::ClampAxis({0})") },
		{ "InRange_FloatFloat", TEXT("(({3} ? {0} >= {1} : {0} > {1}) && ({4} ? {0} <= {2} : {0} < {2}))") }, { "InRange_IntInt", TEXT("(({3} ? {0} >= {1} : {0} > {1}) && ({4} ? {0} <= {2} : {0} < {2}))") },
		{ "SelectFloat", TEXT("({2} ? {0} : {1})") }, { "SelectInt", TEXT("({2} ? {0} : {1})") }, { "SelectVector", TEXT("({2} ? {0} : {1})") }, { "SelectString", TEXT("({2} ? {0} : {1})") },
		{ "ClampVectorSize", TEXT("({0}).GetClampedToSize({1}, {2})") }, { "Vector_ClampSizeMax", TEXT("({0}).GetClampedToMaxSize({1})") }, { "Vector_ClampSizeMax2D", TEXT("({0}).GetClampedToMaxSize2D({1})") },
		{ "ProjectVectorOnToVector", TEXT("({0}).ProjectOnTo({1})") }, { "ProjectVectorOnToPlane", TEXT("FVector::VectorPlaneProject({0}, {1})") }, { "RotateAngleAxis", TEXT("({0}).RotateAngleAxis({1}, {2})") },
		{ "Vector_Distance2D", TEXT("FVector::Dist2D({0}, {1})") }, { "Vector_Distance2DSquared", TEXT("FVector::DistSquared2D({0}, {1})") }, { "VSizeXYSquared", TEXT("({0}).SizeSquared2D()") },
		{ "EqualEqual_VectorVector", TEXT("({0}).Equals({1}, {2})") }, { "NotEqual_VectorVector", TEXT("!({0}).Equals({1}, {2})") }, { "Vector_IsNearlyZero", TEXT("({0}).IsNearlyZero({1})") }, { "Vector_GetAbs", TEXT("({0}).GetAbs()") },
		{ "FindLookAtRotation", TEXT("({1} - {0}).Rotation()") }, { "MakeRotFromX", TEXT("({0}).Rotation()") }, { "Conv_VectorToRotator", TEXT("({0}).Rotation()") },
		{ "MakeVector", TEXT("FVector({0}, {1}, {2})") }, { "MakeVector2D", TEXT("FVector2D({0}, {1})") },
		{ "MakeRotator", TEXT("FRotator({1}, {2}, {0})") }, // Roll, Pitch, Yaw there
		{ "Vector_Zero", TEXT("FVector(0, 0, 0)") }, { "Vector_One", TEXT("FVector(1, 1, 1)") }, { "Vector_Up", TEXT("FVector(0, 0, 1)") },
		{ "Vector_Down", TEXT("FVector(0, 0, -1)") }, { "Vector_Forward", TEXT("FVector(1, 0, 0)") }, { "Vector_Backward", TEXT("FVector(-1, 0, 0)") },
		{ "Vector_Right", TEXT("FVector(0, 1, 0)") }, { "Vector_Left", TEXT("FVector(0, -1, 0)") },
		{ "Add_VectorFloat", TEXT("({0} + FVector({1}))") }, { "Subtract_VectorFloat", TEXT("({0} - FVector({1}))") },
		{ "NegateVector", TEXT("({0} * -1)") }, { "Negated2D", TEXT("({0} * -1)") },
		{ "Dot_VectorVector", TEXT("FVector::DotProduct({0}, {1})") }, { "Cross_VectorVector", TEXT("FVector::CrossProduct({0}, {1})") },
		{ "DotProduct2D", TEXT("FVector2D::DotProduct({0}, {1})") }, { "Vector_Distance", TEXT("FVector::Dist({0}, {1})") },
		{ "Vector_DistanceSquared", TEXT("FVector::DistSquared({0}, {1})") }, { "Distance2D", TEXT("FVector2D::Distance({0}, {1})") },
		{ "VSize", TEXT("({0}).Size()") }, { "VSizeSquared", TEXT("({0}).SizeSquared()") }, { "VSizeXY", TEXT("({0}).Size2D()") },
		{ "VSize2D", TEXT("({0}).Size()") }, { "VSize2DSquared", TEXT("({0}).SizeSquared()") },
		{ "Normal", TEXT("({0}).GetSafeNormal()") }, { "NormalSafe2D", TEXT("({0}).GetSafeNormal()") }, { "Vector_Normal2D", TEXT("({0}).GetSafeNormal2D()") },
		{ "GetDirectionUnitVector", TEXT("({1} - {0}).GetSafeNormal()") }, { "Vector_IsZero", TEXT("({0}).IsZero()") },
		{ "GreaterGreater_VectorRotator", TEXT("({1}).Quaternion().RotateVector({0})") }, { "LessLess_VectorRotator", TEXT("({1}).Quaternion().Inverse().RotateVector({0})") },
		{ "GetForwardVector", TEXT("({0}).Vector()") }, { "Conv_RotatorToVector", TEXT("({0}).Vector()") },
		{ "GetRightVector", TEXT("({0}).Quaternion().GetRightVector()") }, { "GetUpVector", TEXT("({0}).Quaternion().GetUpVector()") },
		{ "ComposeRotators", TEXT("(({1}).Quaternion() * ({0}).Quaternion()).Rotator()") },
		{ "Multiply_RotatorFloat", TEXT("({0} * {1})") }, { "Multiply_RotatorInt", TEXT("({0} * {1})") }, { "NegateRotator", TEXT("({0} * -1)") },
		{ "EqualEqual_RotatorRotator", TEXT("({0}).Equals({1}, {2})") }, { "NotEqual_RotatorRotator", TEXT("!({0}).Equals({1}, {2})") },
		{ "NormalizedDeltaRotator", TEXT("({0} - {1}).GetNormalized()") }, { "SelectRotator", TEXT("({2} ? {0} : {1})") },
		{ "RLerp", TEXT("({3} ? FQuat::Slerp(({0}).Quaternion(), ({1}).Quaternion(), {2}).Rotator() : ({0} + ({1} - {0}) * {2}))") },
		 { "Conv_RotatorToQuaternion", TEXT("({0}).Quaternion()") },
		{ "Conv_IntToDouble", TEXT("static_cast<double>({0})") }, { "Conv_Int64ToDouble", TEXT("static_cast<double>({0})") }, { "Conv_ByteToDouble", TEXT("static_cast<double>({0})") },
		{ "Conv_FloatToDouble", TEXT("static_cast<double>({0})") }, { "Conv_DoubleToFloat", TEXT("static_cast<float>({0})") }, { "Conv_IntToInt64", TEXT("static_cast<int64>({0})") },
		{ "Conv_Int64ToInt", TEXT("static_cast<int32>({0})") }, { "Conv_DoubleToInt64", TEXT("static_cast<int64>({0})") }, { "Conv_IntToByte", TEXT("static_cast<uint8>({0})") },
		{ "Conv_ByteToInt", TEXT("static_cast<int32>({0})") }, { "Conv_BoolToInt", TEXT("({0} ? 1 : 0)") }, { "Conv_BoolToDouble", TEXT("({0} ? 1.0 : 0.0)") },
		{ "Conv_IntToBool", TEXT("({0} != 0)") }, { "Conv_Vector2DToVector", TEXT("FVector(({0}).X, ({0}).Y, {1})") },
		{ "Conv_VectorToVector2D", TEXT("FVector2D(({0}).X, ({0}).Y)") }, { "Conv_IntToVector", TEXT("FVector({0})") },
		{ "Add_IntPointInt", TEXT("({0} + FIntPoint({1}))") }, { "Subtract_IntPointInt", TEXT("({0} - FIntPoint({1}))") },
		{ "Conv_IntPointToVector2D", TEXT("FVector2D({0})") }, { "Conv_Vector2DToIntPoint", TEXT("({0}).IntPoint()") }, { "Conv_IntToIntVector", TEXT("FIntVector({0})") },
		{ "FTruncVector", TEXT("FIntVector({0})") }, { "Conv_IntVectorToVector", TEXT("FVector({0})") },
		{ "IntPoint_Zero", TEXT("FIntPoint(0, 0)") }, { "IntPoint_One", TEXT("FIntPoint(1, 1)") }, { "IntPoint_Up", TEXT("FIntPoint(0, -1)") },
		{ "IntPoint_Down", TEXT("FIntPoint(0, 1)") }, { "IntPoint_Left", TEXT("FIntPoint(-1, 0)") }, { "IntPoint_Right", TEXT("FIntPoint(1, 0)") },
		{ "MakeVector4", TEXT("FVector4({0}, {1}, {2}, {3})") }, { "Vector4_Zero", TEXT("FVector4(0, 0, 0, 0)") }, { "Conv_Vector4ToVector", TEXT("FVector({0})") },
		{ "EqualEqual_Vector4Vector4", TEXT("({0}).Equals({1}, {2})") }, { "NotEqual_Vector4Vector4", TEXT("!({0}).Equals({1}, {2})") }, { "Vector4_Negated", TEXT("({0} * -1)") },
		{ "Vector4_Size", TEXT("({0}).Size()") }, { "Vector4_SizeSquared", TEXT("({0}).SizeSquared()") }, { "Vector4_Size3", TEXT("({0}).Size3()") }, { "Vector4_IsNearlyZero3", TEXT("({0}).IsNearlyZero3({1})") },
		// KismetStringLibrary
		{ "Concat_StrStr", TEXT("({0} + {1})") }, { "Conv_IntToString", TEXT("FString::Printf(TEXT(\"%d\"), {0})") },
		{ "Conv_Int64ToString", TEXT("FString::Printf(TEXT(\"%lld\"), {0})") }, { "Conv_ByteToString", TEXT("FString::Printf(TEXT(\"%d\"), {0})") },
		{ "Conv_VectorToString", TEXT("({0}).ToString()") }, { "Conv_Vector2dToString", TEXT("({0}).ToString()") }, { "Conv_RotatorToString", TEXT("({0}).ToString()") },
		{ "Conv_IntPointToString", TEXT("({0}).ToString()") }, { "Conv_IntVectorToString", TEXT("({0}).ToString()") },
		{ "Conv_BoolToString", TEXT("({0} ? TEXT(\"true\") : TEXT(\"false\"))") },
		{ "Len", TEXT("({0}).Len()") }, { "IsEmpty", TEXT("({0}).IsEmpty()") }, { "EqualEqual_StrStr", TEXT("({0} == {1})") }, { "NotEqual_StrStr", TEXT("({0} != {1})") },
		// KismetSystemLibrary
		{ "IsValid", TEXT("IsValid({0})") },
		// KismetArrayLibrary
		{ "Array_Length", TEXT("({0}).Num()") }, { "Array_IsEmpty", TEXT("({0}).IsEmpty()") }, { "Array_IsNotEmpty", TEXT("!({0}).IsEmpty()") },
		{ "Array_LastIndex", TEXT("(({0}).Num() - 1)") }, { "Array_Contains", TEXT("({0}).Contains({1})") }, { "Array_IsValidIndex", TEXT("({0}).IsValidIndex({1})") },
		{ "Array_Find", TEXT("({0}).Find({1})") },
		// BlueprintMapLibrary, BlueprintSetLibrary
		{ "Map_Length", TEXT("({0}).Num()") }, { "Map_IsEmpty", TEXT("({0}).IsEmpty()") }, { "Map_IsNotEmpty", TEXT("!({0}).IsEmpty()") },
		{ "Map_Contains", TEXT("({0}).Contains({1})") }, { "Map_Find", TEXT("({0}).Contains({1})") }, // (Its Value: FPurrGraphWriter::Out)
		{ "Set_Length", TEXT("({0}).Num()") }, { "Set_IsEmpty", TEXT("({0}).IsEmpty()") }, { "Set_IsNotEmpty", TEXT("!({0}).IsEmpty()") },
		{ "Set_Contains", TEXT("({0}).Contains({1})") },
		// The match's own (PurrNodes.h)
		{ "MatchDeltaTime", TEXT("Match::DeltaTime()") }, { "MatchTime", TEXT("Match::Time()") }, { "MatchTick", TEXT("Match::Tick()") },
		{ "MatchSetTimeScale", TEXT("Match::SetTimeScale({0})") }, { "MatchTimeScale", TEXT("Match::TimeScale()") }, { "MatchFinish", TEXT("Match::Finish()") },
		{ "MatchFixedDeltaTime", TEXT("Match::FixedDeltaTime()") }, { "MatchFixedTime", TEXT("Match::FixedTime()") },
		{ "MatchUnscaledDeltaTime", TEXT("Match::UnscaledDeltaTime()") }, { "MatchUnscaledTime", TEXT("Match::UnscaledTime()") },
		{ "MatchRandomInteger", TEXT("Match::RandRange({0}, {1})") }, { "MatchRandomFloat", TEXT("Match::FRandRange({0}, {1})") },
		{ "MatchSpawn", TEXT("Match::Spawn({0}, {1}, {2})") }, { "MatchKeep", TEXT("Match::Keep({0})") }, { "MatchIsKeyDown", TEXT("Input::IsKeyDown({0})") },
		{ "MatchWasKeyJustPressed", TEXT("Input::WasKeyJustPressed({0})") }, { "MatchWasKeyJustReleased", TEXT("Input::WasKeyJustReleased({0})") },
		{ "MatchActionTriggered", TEXT("Input::Triggered({0})") }, { "MatchActionStarted", TEXT("Input::Started({0})") },
		{ "MatchActionCompleted", TEXT("Input::Completed({0})") }, { "MatchActionAxis", TEXT("Input::Axis({0})") },
		{ "MatchActionAxis2D", TEXT("Input::Axis2D({0})") }, { "MatchActionAxis3D", TEXT("Input::Axis3D({0})") },
		{ "MatchSend", TEXT("Match::Send({0})") }, { "MatchSendTo", TEXT("({0})->Send({1})") },
		{ "MatchInputAxis", TEXT("Input::Axis({0})") }, { "MatchInputAxis2D", TEXT("Input::Axis2D({0})") },
		{ "MatchGetPlayerCamera", TEXT("FPlayerCamera::Of({0})") }, { "MatchGetControlRotation", TEXT("Input::GetControlRotation()") },
		{ "AudienceAll", TEXT("FAudience::All()") }, { "AudienceNone", TEXT("FAudience::None()") }, { "AudienceOnly", TEXT("FAudience::Only({0})") },
		{ "AudienceFrom", TEXT("FAudience::From({0})") }, { "AudienceAdd", TEXT("{0}.Add({1})") }, { "AudienceRemove", TEXT("{0}.Remove({1})") },
		{ "AudienceContains", TEXT("{0}.Contains({1})") }, { "MatchSetVisibility", TEXT("Visibility::Set({0}, {1})") }, { "MatchSetVisibilityGroup", TEXT("Visibility::Set({0}, {1})") },
		{ "MatchSetComponentVisibility", TEXT("Visibility::Set<{1}>({0}, {2})") }, { "MatchSetComponentVisibilityGroup", TEXT("Visibility::Set<{1}>({0}, {2})") },
		{ "MatchResetComponentVisibility", TEXT("Visibility::Reset<{1}>({0})") }, { "MatchCreateVisibilityGroup", TEXT("Visibility::CreateGroup({0})") },
		{ "MatchSetGroupAudience", TEXT("Visibility::Set({0}, {1})") }, { "MatchDestroyVisibilityGroup", TEXT("Visibility::DestroyGroup({0})") },
		{ "MatchMeshAddBox", TEXT("{0}.AddBox({1}, {2})") }, { "MatchMeshAddGrid", TEXT("{0}.AddGrid({1}, {2}, {3}, {4})") }, { "MatchMeshAddSphere", TEXT("{0}.AddSphere({1}, {2}, {3}, {4})") },
		{ "MatchMeshAddCylinder", TEXT("{0}.AddCylinder({1}, {2}, {3}, {4})") }, { "MatchMeshAppend", TEXT("{0}.Append({1})") }, { "MatchMeshTransform", TEXT("{0}.Transform({1}, {2}, {3})") },
		{ "MatchMeshWeld", TEXT("{0}.Weld({1})") }, { "MatchMeshFlipWinding", TEXT("{0}.FlipWinding()") }, { "MatchMeshRecalculateNormals", TEXT("{0}.RecalculateNormals()") },
		{ "MatchMeshRecalculateTangents", TEXT("{0}.RecalculateTangents()") }, { "MatchMeshClear", TEXT("{0}.Clear()") }, { "MatchMeshTriangleCount", TEXT("{0}.TriangleCount()") },
		{ "MatchMeshIsValid", TEXT("{0}.IsValid()") }, { "MatchMeshGetBounds", TEXT("{0}.GetBounds()") }, { "MatchNavMeshFromMesh", TEXT("FMatchNavMesh::FromMesh({0})") },
		{ "MatchNavMeshTriangleCount", TEXT("{0}.TriangleCount()") },
		{ "MatchSetChunkSize", TEXT("Chunks::SetSize({0})") }, { "MatchChunkSize", TEXT("Chunks::Size()") }, { "MatchSetChunkLinger", TEXT("Chunks::SetLinger({0})") },
		{ "MatchChunkLinger", TEXT("Chunks::Linger()") }, { "MatchChunkAt", TEXT("Chunks::ChunkAt({0})") }, { "MatchAttachToChunk", TEXT("Chunks::Attach({0}, {1})") },
		{ "MatchChunkCenter", TEXT("{0}.Center()") }, { "MatchChunkKey", TEXT("{0}.Key()") },
	};
	const TCHAR* const* Found = Known.Find(Function);
	return Found ? *Found : nullptr;
}

const TCHAR* Purr::AskedForm(FName Function)
{
	static const TMap<FName, const TCHAR*> Known = {
		{ "MatchRewind", TEXT("Match::Rewind({Past})") },
		{ "MatchNavMeshFindPath", TEXT("{Nav}.FindPath({From}, {To}, {Corners}, {AreaMask})") }, { "MatchNavMeshNearest", TEXT("{Nav}.Nearest({Point}, {OnSurface}, {AreaMask})") },
		{ "MatchNavMeshRaycast", TEXT("{Nav}.Raycast({From}, {To}, {Stop}, {AreaMask})") },
		{ "MatchGetPlayerViewPoint", TEXT("Input::GetPlayerViewPoint({Location}, {Rotation})") },
		{ "MatchDeprojectMousePositionToWorld", TEXT("Input::DeprojectMousePositionToWorld({WorldLocation}, {WorldDirection})") },
		{ "MatchDeprojectScreenPositionToWorld", TEXT("Input::DeprojectScreenPositionToWorld({ScreenX}, {ScreenY}, {WorldLocation}, {WorldDirection})") },
		{ "MatchProjectWorldLocationToScreen", TEXT("Input::ProjectWorldLocationToScreen({WorldLocation}, {ScreenLocation})") },
		{ "MatchGetHitResultUnderCursor", TEXT("Input::GetHitResultUnderCursor({Channel}, false, {HitResult})") },
		{ "MatchGetHitResultAtScreenPosition", TEXT("Input::GetHitResultAtScreenPosition({ScreenPosition}, {Channel}, false, {HitResult})") },
		{ "MatchGetMousePosition", TEXT("Input::GetMousePosition({LocationX}, {LocationY})") },
		{ "MatchGetViewportSize", TEXT("Input::GetViewportSize({SizeX}, {SizeY})") },
	};
	const TCHAR* const* Found = Known.Find(Function);
	return Found ? *Found : nullptr;
}

const TCHAR* Purr::ActorForm(FName Function)
{
	static const TMap<FName, const TCHAR*> Known = {
		{ "K2_GetActorLocation", TEXT("GetActorLocation()") }, { "K2_GetActorRotation", TEXT("GetActorRotation()") }, { "GetActorScale3D", TEXT("GetActorScale3D()") },
		{ "GetActorForwardVector", TEXT("GetActorForwardVector()") }, { "GetActorRightVector", TEXT("GetActorRightVector()") }, { "GetActorUpVector", TEXT("GetActorUpVector()") },
		{ "K2_SetActorLocation", TEXT("SetActorLocation({0})") }, { "K2_SetActorRotation", TEXT("SetActorRotation({0})") }, { "SetActorScale3D", TEXT("SetActorScale3D({0})") },
		{ "K2_SetActorLocationAndRotation", TEXT("SetActorLocationAndRotation({0}, {1})") },
		{ "K2_AddActorWorldOffset", TEXT("AddActorWorldOffset({0})") }, { "K2_AddActorLocalOffset", TEXT("AddActorLocalOffset({0})") },
		{ "K2_AddActorWorldRotation", TEXT("AddActorWorldRotation({0})") }, { "K2_AddActorLocalRotation", TEXT("AddActorLocalRotation({0})") },
		{ "K2_DestroyActor", TEXT("Destroy()") }, { "GiveOwnership", TEXT("GiveOwnership({0})") }, { "RemoveOwnership", TEXT("RemoveOwnership()") },
		{ "IsOwner", TEXT("IsOwner()") }, { "K2_TryGetComponent", TEXT("TryGetComponent<{0}>()") },
	};
	const TCHAR* const* Found = Known.Find(Function);
	return Found ? *Found : nullptr;
}

const TCHAR* Purr::OperatorOf(const FString& Function)
{
	static const TMap<FString, const TCHAR*> Signs = {
		{ TEXT("Add"), TEXT("+") }, { TEXT("Subtract"), TEXT("-") }, { TEXT("Multiply"), TEXT("*") }, { TEXT("Divide"), TEXT("/") },
		{ TEXT("Less"), TEXT("<") }, { TEXT("Greater"), TEXT(">") }, { TEXT("LessEqual"), TEXT("<=") }, { TEXT("GreaterEqual"), TEXT(">=") },
		{ TEXT("EqualEqual"), TEXT("==") }, { TEXT("NotEqual"), TEXT("!=") }, { TEXT("Equal"), TEXT("==") }, { TEXT("EqualExactly"), TEXT("==") }, { TEXT("NotEqualExactly"), TEXT("!=") },
	};
	static const TSet<FString> Of = { TEXT("IntInt"), TEXT("Int64Int64"), TEXT("DoubleDouble"), TEXT("ByteByte"), TEXT("BoolBool"), TEXT("ObjectObject"), TEXT("ClassClass"),
		TEXT("VectorVector"), TEXT("VectorFloat"), TEXT("VectorInt"), TEXT("Vector2DVector2D"), TEXT("Vector2DFloat"), TEXT("Vector4Vector4"),
		TEXT("IntPointIntPoint"), TEXT("IntPointInt") };
	FString Sign, Types;
	if (!Function.Split(TEXT("_"), &Sign, &Types) || !Of.Contains(Types))
	{
		return nullptr;
	}
	// A vector's Equal and Not Equal have a tolerance, and adding a number to one isn't an operator of the match's
	const bool bVector = Types.StartsWith(TEXT("Vector"));
	if (bVector && (Sign == TEXT("EqualEqual") || Sign == TEXT("NotEqual") || (!Types.EndsWith(TEXT("Vector")) && !Types.EndsWith(TEXT("Vector2D")) && !Types.EndsWith(TEXT("Vector4")) && (Sign == TEXT("Add") || Sign == TEXT("Subtract")))))
	{
		return nullptr;
	}
	if (Types == TEXT("IntPointInt") && (Sign == TEXT("Add") || Sign == TEXT("Subtract")))
	{
		return nullptr; // LibraryForm has them: a number added to both
	}
	const TCHAR* const* Found = Signs.Find(Sign);
	return Found ? *Found : nullptr;
}
