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
		{ "Exp", TEXT("FMath::Exp({0})") }, { "Loge", TEXT("FMath::Loge({0})") }, { "Sqrt", TEXT("UKismetMathLibrary::Sqrt({0})") }, { "Square", TEXT("FMath::Square({0})") },
		{ "MultiplyMultiply_FloatFloat", TEXT("FMath::Pow({0}, {1})") }, { "Lerp", TEXT("FMath::Lerp({0}, {1}, {2})") }, { "VLerp", TEXT("FMath::Lerp({0}, {1}, {2})") },
		{ "Round", TEXT("FMath::RoundToInt({0})") }, { "FFloor", TEXT("FMath::FloorToInt({0})") }, { "FCeil", TEXT("FMath::CeilToInt({0})") },
		{ "FTrunc", TEXT("static_cast<int32>({0})") }, { "GetPI", TEXT("UE_DOUBLE_PI") }, { "GetTAU", TEXT("UE_DOUBLE_TWO_PI") },
		{ "MultiplyByPi", TEXT("({0} * UE_DOUBLE_PI)") }, { "GetRuntimeFloatCurveValue", TEXT("({0}).GetRichCurveConst()->Eval({1}, {2})") },
		{ "FInterpTo", TEXT("FMath::FInterpTo({0}, {1}, {2}, {3})") }, { "FInterpTo_Constant", TEXT("FMath::FInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "VInterpTo", TEXT("FMath::VInterpTo({0}, {1}, {2}, {3})") }, { "VInterpTo_Constant", TEXT("FMath::VInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "Vector2DInterpTo", TEXT("FMath::Vector2DInterpTo({0}, {1}, {2}, {3})") }, { "Vector2DInterpTo_Constant", TEXT("FMath::Vector2DInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "RInterpTo", TEXT("FMath::RInterpTo({0}, {1}, {2}, {3})") }, { "RInterpTo_Constant", TEXT("FMath::RInterpConstantTo({0}, {1}, {2}, {3})") },
		{ "NormalizeToRange", TEXT("FMath::GetRangePct(FMath::Min({1}, {2}), FMath::Max({1}, {2}), {0})") },
		{ "MapRangeClamped", TEXT("FMath::GetMappedRangeValueClamped(FVector2D({1}, {2}), FVector2D({3}, {4}), {0})") },
		{ "MapRangeUnclamped", TEXT("FMath::GetMappedRangeValueUnclamped(FVector2D({1}, {2}), FVector2D({3}, {4}), {0})") },
		{ "NearlyEqual_FloatFloat", TEXT("FMath::IsNearlyEqual({0}, {1}, {2})") }, { "SignOfFloat", TEXT("FMath::Sign({0})") }, { "SignOfInteger", TEXT("FMath::Sign({0})") },
		{ "Fraction", TEXT("FMath::Fractional({0})") }, { "GridSnap_Float", TEXT("FMath::GridSnap({0}, {1})") }, { "ClampAngle", TEXT("FMath::ClampAngle({0}, {1}, {2})") }, { "NormalizeAxis", TEXT("FRotator::NormalizeAxis({0})") }, { "ClampAxis", TEXT("FRotator::ClampAxis({0})") },
		{ "InRange_FloatFloat", TEXT("(({3} ? {0} >= {1} : {0} > {1}) && ({4} ? {0} <= {2} : {0} < {2}))") }, { "InRange_IntInt", TEXT("(({3} ? {0} >= {1} : {0} > {1}) && ({4} ? {0} <= {2} : {0} < {2}))") },
		{ "SelectFloat", TEXT("({2} ? {0} : {1})") }, { "SelectInt", TEXT("({2} ? {0} : {1})") }, { "SelectVector", TEXT("({2} ? {0} : {1})") }, { "SelectString", TEXT("({2} ? {0} : {1})") },
		{ "ClampVectorSize", TEXT("({0}).GetClampedToSize({1}, {2})") }, { "Vector_ClampSizeMax", TEXT("({0}).GetClampedToMaxSize({1})") }, { "Vector_ClampSizeMax2D", TEXT("({0}).GetClampedToMaxSize2D({1})") },
		{ "ProjectVectorOnToVector", TEXT("UKismetMathLibrary::ProjectVectorOnToVector({0}, {1})") }, { "ProjectVectorOnToPlane", TEXT("FVector::VectorPlaneProject({0}, {1})") }, { "RotateAngleAxis", TEXT("({0}).RotateAngleAxis({1}, ({2}).GetSafeNormal())") },
		{ "Vector_Distance2D", TEXT("FVector::Dist2D({0}, {1})") }, { "Vector_Distance2DSquared", TEXT("FVector::DistSquared2D({0}, {1})") }, { "VSizeXYSquared", TEXT("({0}).SizeSquared2D()") },
		{ "EqualEqual_VectorVector", TEXT("({0}).Equals({1}, {2})") }, { "NotEqual_VectorVector", TEXT("!({0}).Equals({1}, {2})") }, { "Vector_IsNearlyZero", TEXT("({0}).IsNearlyZero({1})") }, { "Vector_GetAbs", TEXT("({0}).GetAbs()") },
		{ "FindLookAtRotation", TEXT("({1} - {0}).Rotation()") }, { "MakeRotFromX", TEXT("({0}).Rotation()") }, { "Conv_VectorToRotator", TEXT("({0}).Rotation()") },
		{ "MakeVector", TEXT("FVector({0}, {1}, {2})") }, { "MakeVector2D", TEXT("FVector2D({0}, {1})") },
		{ "MakeRotator", TEXT("FRotator({1}, {2}, {0})") }, // Roll, Pitch, Yaw there
		{ "MakeTransform", TEXT("FTransform({1}, {0}, {2})") },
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
		{ "Normal", TEXT("({0}).GetSafeNormal({1})") }, { "NormalSafe2D", TEXT("({0}).GetSafeNormal({1})") }, { "Vector_Normal2D", TEXT("({0}).GetSafeNormal2D({1})") },
		{ "GetDirectionUnitVector", TEXT("({1} - {0}).GetSafeNormal()") }, { "Vector_IsZero", TEXT("({0}).IsZero()") },
		{ "GreaterGreater_VectorRotator", TEXT("({1}).Quaternion().RotateVector({0})") }, { "LessLess_VectorRotator", TEXT("({1}).Quaternion().Inverse().RotateVector({0})") },
		{ "GetForwardVector", TEXT("({0}).Vector()") }, { "Conv_RotatorToVector", TEXT("({0}).Vector()") },
		{ "GetRightVector", TEXT("({0}).Quaternion().GetRightVector()") }, { "GetUpVector", TEXT("({0}).Quaternion().GetUpVector()") },
		{ "ComposeRotators", TEXT("(({1}).Quaternion() * ({0}).Quaternion()).Rotator()") },
		{ "Multiply_RotatorFloat", TEXT("({0} * {1})") }, { "Multiply_RotatorInt", TEXT("({0} * {1})") }, { "NegateRotator", TEXT("({0}).GetInverse()") },
		{ "EqualEqual_RotatorRotator", TEXT("({0}).Equals({1}, {2})") }, { "NotEqual_RotatorRotator", TEXT("!({0}).Equals({1}, {2})") },
		{ "NormalizedDeltaRotator", TEXT("({0} - {1}).GetNormalized()") }, { "SelectRotator", TEXT("({2} ? {0} : {1})") },
		{ "RLerp", TEXT("UKismetMathLibrary::RLerp({0}, {1}, {2}, {3})") },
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
		// ...of its transforms, quaternions and vectors, and those the match has as Unreal has them (compiler/unreal/math_library.inc)
		{ "DegAsin", TEXT("FMath::RadiansToDegrees(FMath::Asin({0}))") }, { "DegAcos", TEXT("FMath::RadiansToDegrees(FMath::Acos({0}))") }, { "DegAtan", TEXT("FMath::RadiansToDegrees(FMath::Atan({0}))") },
		{ "FTrunc64", TEXT("static_cast<int64>({0})") }, { "FWrap", TEXT("FMath::Wrap({0}, {1}, {2})") }, { "FInterpEaseInOut", TEXT("FMath::InterpEaseInOut({0}, {1}, {2}, {3})") },
		{ "MakePulsatingValue", TEXT("FMath::MakePulsatingValue({0}, {1}, {2})") }, { "FixedTurn", TEXT("FMath::FixedTurn({0}, {1}, {2})") },
		{ "InRange_Int64Int64", TEXT("(({3} ? {0} >= {1} : {0} > {1}) && ({4} ? {0} <= {2} : {0} < {2}))") }, { "BMin", TEXT("FMath::Min({0}, {1})") }, { "BMax", TEXT("FMath::Max({0}, {1})") },
		{ "MinInt64", TEXT("FMath::Min({0}, {1})") }, { "MaxInt64", TEXT("FMath::Max({0}, {1})") }, { "ClampInt64", TEXT("FMath::Clamp({0}, {1}, {2})") }, { "Abs_Int64", TEXT("FMath::Abs({0})") },
		{ "SignOfInteger64", TEXT("FMath::Sign({0})") }, { "And_Int64Int64", TEXT("({0} & {1})") }, { "Or_Int64Int64", TEXT("({0} | {1})") }, { "Xor_Int64Int64", TEXT("({0} ^ {1})") }, { "Not_Int", TEXT("(~{0})") },
		{ "Not_Int64", TEXT("(~{0})") }, { "Conv_BoolToByte", TEXT("static_cast<uint8>({0} ? 1 : 0)") }, { "Conv_ByteToInt64", TEXT("static_cast<int64>({0})") }, { "Conv_Int64ToByte", TEXT("static_cast<uint8>({0})") },
		{ "Conv_DoubleToVector", TEXT("FVector({0})") }, { "Conv_DoubleToVector2D", TEXT("FVector2D({0}, {0})") }, { "Conv_VectorToTransform", TEXT("FTransform({0})") }, { "Conv_RotatorToTransform", TEXT("FTransform({0})") },
		{ "Conv_VectorToQuaternion", TEXT("({0}).ToOrientationQuat()") }, { "SelectTransform", TEXT("({2} ? {0} : {1})") }, { "SelectName", TEXT("({2} ? {0} : {1})") }, { "TransformLocation", TEXT("({0}).TransformPosition({1})") },
		{ "TransformDirection", TEXT("({0}).TransformVectorNoScale({1})") }, { "InverseTransformLocation", TEXT("({0}).InverseTransformPosition({1})") },
		{ "InverseTransformDirection", TEXT("({0}).InverseTransformVectorNoScale({1})") }, { "ComposeTransforms", TEXT("({0} * {1})") }, { "MakeRelativeTransform", TEXT("({0}).GetRelativeTransform({1})") },
		{ "InvertTransform", TEXT("({0}).Inverse()") }, { "Transform_Determinant", TEXT("({0}).GetDeterminant()") }, { "Vector2D_One", TEXT("FVector2D(1, 1)") }, { "Vector2D_Zero", TEXT("FVector2D(0, 0)") },
		{ "Vector2D_Unit45Deg", TEXT("FVector2D(0.70710678, 0.70710678)") }, { "Add_Vector2DFloat", TEXT("({0} + FVector2D({1}, {1}))") }, { "Subtract_Vector2DFloat", TEXT("({0} - FVector2D({1}, {1}))") },
		{ "EqualEqual_Vector2DVector2D", TEXT("({0}).Equals({1}, {2})") }, { "NotEqual_Vector2DVector2D", TEXT("!({0}).Equals({1}, {2})") }, { "Set2D", TEXT("{0} = FVector2D({1}, {2})") },
		{ "ClampAxes2D", TEXT("({0}).ClampAxes({1}, {2})") }, { "CrossProduct2D", TEXT("FVector2D::CrossProduct({0}, {1})") }, { "DistanceSquared2D", TEXT("FVector2D::DistSquared({0}, {1})") }, { "GetAbs2D", TEXT("({0}).GetAbs()") },
		{ "GetAbsMax2D", TEXT("({0}).GetAbsMax()") }, { "GetMax2D", TEXT("({0}).GetMax()") }, { "GetMin2D", TEXT("({0}).GetMin()") }, { "GetRotated2D", TEXT("({0}).GetRotated({1})") },
		{ "IsNearlyZero2D", TEXT("({0}).IsNearlyZero({1})") }, { "IsZero2D", TEXT("({0}).IsZero()") }, { "Normal2D", TEXT("({0}).GetSafeNormal()") }, { "Normalize2D", TEXT("{0} = ({0}).GetSafeNormal({1})") },
		{ "Spherical2DToUnitCartesian", TEXT("({0}).SphericalToUnitCartesian()") }, { "ToRounded2D", TEXT("({0}).RoundToVector()") }, { "ToSign2D", TEXT("({0}).GetSignVector()") }, { "Vector_Assign", TEXT("{0} = {1}") },
		{ "Vector_Set", TEXT("{0} = FVector({1}, {2}, {3})") }, { "Vector_SlerpVectorToDirection", TEXT("FVector::SlerpVectorToDirection({0}, {1}, {2})") }, { "Vector_SlerpNormals", TEXT("FVector::SlerpNormals({0}, {1}, {2})") },
		{ "Add_VectorInt", TEXT("({0} + FVector({1}))") }, { "Subtract_VectorInt", TEXT("({0} - FVector({1}))") }, { "Vector_IsUniform", TEXT("({0}).IsUniform({1})") }, { "Vector_IsUnit", TEXT("({0}).IsUnit({1})") },
		{ "Vector_IsNormal", TEXT("({0}).IsNormalized()") }, { "Vector_NormalUnsafe", TEXT("({0}).GetUnsafeNormal()") }, { "Vector_Normalize", TEXT("({0}).Normalize({1})") }, { "Vector_Reciprocal", TEXT("({0}).Reciprocal()") },
		{ "GetReflectionVector", TEXT("FMath::GetReflectionVector({0}, {1})") }, { "MirrorVectorByNormal", TEXT("FMath::GetReflectionVector({0}, {1})") }, { "Vector_SnappedToGrid", TEXT("({0}).GridSnap({1})") },
		{ "Vector_BoundedToCube", TEXT("({0}).BoundToCube({1})") }, { "Vector_AddBounded", TEXT("{0} = ({0} + {1}).BoundToCube({2})") }, { "Vector_BoundedToBox", TEXT("({0}).BoundToBox({1}, {2})") },
		{ "Vector_ProjectOnToNormal", TEXT("({0}).ProjectOnToNormal({1})") }, { "FindClosestPointOnSegment", TEXT("FMath::ClosestPointOnSegment({0}, {1}, {2})") },
		{ "GetPointDistanceToSegment", TEXT("FMath::PointDistToSegment({0}, {1}, {2})") }, { "GetPointDistanceToLine", TEXT("FMath::PointDistToLine({0}, {2}, {1})") },
		{ "Vector_UnwindEuler", TEXT("{0} = FVector(FMath::UnwindDegrees(({0}).X), FMath::UnwindDegrees(({0}).Y), FMath::UnwindDegrees(({0}).Z))") }, { "Vector_ClampSize2D", TEXT("({0}).GetClampedToSize2D({1}, {2})") },
		{ "GetMinElement", TEXT("({0}).GetMin()") }, { "GetMaxElement", TEXT("({0}).GetMax()") }, { "Vector_GetAbsMax", TEXT("({0}).GetAbsMax()") }, { "Vector_GetAbsMin", TEXT("({0}).GetAbsMin()") },
		{ "Vector_ComponentMin", TEXT("({0}).ComponentMin({1})") }, { "Vector_ComponentMax", TEXT("({0}).ComponentMax({1})") }, { "Vector_GetSignVector", TEXT("({0}).GetSignVector()") },
		{ "Vector_GetProjection", TEXT("({0}).Projection()") }, { "Vector_HeadingAngle", TEXT("({0}).HeadingAngle()") }, { "Vector_CosineAngle2D", TEXT("({0}).CosineAngle2D({1})") },
		{ "Vector_ToRadians", TEXT("FVector::DegreesToRadians({0})") }, { "Vector_ToDegrees", TEXT("FVector::RadiansToDegrees({0})") }, { "Vector_UnitCartesianToSpherical", TEXT("({0}).UnitCartesianToSpherical()") },
		{ "Vector4_Assign", TEXT("{0} = {1}") }, { "Vector4_Set", TEXT("{0} = FVector4({1}, {2}, {3}, {4})") }, { "Vector4_CrossProduct3", TEXT("FVector4(FVector({0}) ^ FVector({1}), 0)") },
		{ "Vector4_DotProduct", TEXT("((FVector({0}) | FVector({1})) + ({0}).W * ({1}).W)") }, { "Vector4_DotProduct3", TEXT("(FVector({0}) | FVector({1}))") }, { "Vector4_IsZero", TEXT("({0} == FVector4(0, 0, 0, 0))") },
		{ "Vector4_SizeSquared3", TEXT("({0}).SizeSquared3()") }, { "Vector4_IsUnit3", TEXT("({0}).IsUnit3({1})") }, { "Vector4_IsNormal3", TEXT("FVector({0}).IsNormalized()") },
		{ "Vector4_Normal3", TEXT("({0}).GetSafeNormal({1})") }, { "Vector4_NormalUnsafe3", TEXT("({0}).GetUnsafeNormal3()") },
		{ "Vector4_Normalize3", TEXT("{0} = ({0}).GetSafeNormal({1})") }, { "Vector4_MirrorByVector3", TEXT("({0}).Reflect3({1})") },
		{ "Conv_Vector4ToRotator", TEXT("FVector({0}).Rotation()") }, { "Conv_Vector4ToQuaternion", TEXT("FVector({0}).ToOrientationQuat()") }, { "Quat_Identity", TEXT("FQuat::Identity") },
		{ "EqualEqual_QuatQuat", TEXT("({0}).Equals({1}, {2})") }, { "NotEqual_QuatQuat", TEXT("!({0}).Equals({1}, {2})") }, { "Add_QuatQuat", TEXT("({0} + {1})") }, { "Subtract_QuatQuat", TEXT("({0} - {1})") },
		{ "Multiply_QuatQuat", TEXT("({0} * {1})") }, { "MakeQuat", TEXT("FQuat({0}, {1}, {2}, {3})") }, { "Quat_IsIdentity", TEXT("({0}).IsIdentity({1})") }, { "Quat_IsNormalized", TEXT("({0}).IsNormalized()") },
		{ "Quat_AngularDistance", TEXT("({0}).AngularDistance({1})") }, { "Quat_EnforceShortestArcWith", TEXT("{0} = ({0}).GetShortestArcWith({1})") }, { "Quat_GetShortestArcWith", TEXT("({0}).GetShortestArcWith({1})") },
		{ "Quat_Euler", TEXT("({0}).Euler()") }, { "Quat_Exp", TEXT("({0}).Exp()") }, { "Quat_Log", TEXT("({0}).Log()") }, { "Quat_GetAngle", TEXT("({0}).GetAngle()") }, { "Quat_GetAxisX", TEXT("({0}).GetAxisX()") },
		{ "Quat_GetAxisY", TEXT("({0}).GetAxisY()") }, { "Quat_GetAxisZ", TEXT("({0}).GetAxisZ()") }, { "Quat_VectorForward", TEXT("({0}).GetAxisX()") }, { "Quat_VectorRight", TEXT("({0}).GetAxisY()") },
		{ "Quat_VectorUp", TEXT("({0}).GetAxisZ()") }, { "Quat_Normalize", TEXT("({0}).Normalize({1})") }, { "Quat_Normalized", TEXT("({0}).GetNormalized({1})") }, { "Quat_GetRotationAxis", TEXT("({0}).GetRotationAxis()") },
		{ "Quat_Inversed", TEXT("({0}).Inverse()") }, { "Quat_SetComponents", TEXT("{0} = FQuat({1}, {2}, {3}, {4})") }, { "Quat_SetFromEuler", TEXT("{0} = FQuat::MakeFromEuler({1})") },
		{ "Quat_MakeFromEuler", TEXT("FQuat::MakeFromEuler({0})") }, { "Quat_Rotator", TEXT("({0}).Rotator()") }, { "Quat_ToRotationVector", TEXT("FVector::RadiansToDegrees(({0}).ToRotationVector())") },
		{ "Quat_MakeFromRotationVector", TEXT("FQuat::MakeFromRotationVector(FVector::DegreesToRadians({0}))") }, { "Quat_Size", TEXT("({0}).Size()") }, { "Quat_SizeSquared", TEXT("({0}).SizeSquared()") },
		{ "Quat_RotateVector", TEXT("({0}).RotateVector({1})") }, { "Quat_UnrotateVector", TEXT("({0}).UnrotateVector({1})") }, { "Quat_Slerp", TEXT("FQuat::Slerp({0}, {1}, {2})") },
		{ "Quat_FindBetweenVectors", TEXT("FQuat::FindBetweenVectors({0}, {1})") }, { "Quat_FindBetweenNormals", TEXT("FQuat::FindBetweenNormals({0}, {1})") },
		{ "Conv_TransformToString", TEXT("FString::Printf(TEXT(\"Translation: %s Rotation: %s Scale: %s\"), *({0}).GetTranslation().ToString(), *({0}).Rotator().ToString(), *({0}).GetScale3D().ToString())") },
		{ "Percent_FloatFloat", TEXT("UKismetMathLibrary::GenericPercent_FloatFloat({0}, {1})") }, { "SafeDivide", TEXT("UKismetMathLibrary::SafeDivide({0}, {1})") }, { "Hypotenuse", TEXT("UKismetMathLibrary::Hypotenuse({0}, {1})") },
		{ "Log", TEXT("UKismetMathLibrary::Log({0}, {1})") }, { "Convert1DTo2D", TEXT("UKismetMathLibrary::Convert1DTo2D({0}, {1})") }, { "Convert2DTo1D", TEXT("UKismetMathLibrary::Convert2DTo1D({0}, {1})") },
		{ "FFloor64", TEXT("UKismetMathLibrary::FFloor64({0})") }, { "FCeil64", TEXT("UKismetMathLibrary::FCeil64({0})") }, { "Round64", TEXT("UKismetMathLibrary::Round64({0})") },
		{ "GetVectorArrayAverage", TEXT("UKismetMathLibrary::GetVectorArrayAverage({0})") }, { "FMod", TEXT("UKismetMathLibrary::FMod({0}, {1}, {Remainder})") }, { "FMod64", TEXT("UKismetMathLibrary::FMod64({0}, {1}, {Remainder})") },
		{ "Wrap", TEXT("UKismetMathLibrary::Wrap({0}, {1}, {2})") }, { "WeightedMovingAverage_Float", TEXT("UKismetMathLibrary::WeightedMovingAverage_Float({0}, {1}, {2})") },
		{ "WeightedMovingAverage_FVector", TEXT("UKismetMathLibrary::WeightedMovingAverage_FVector({0}, {1}, {2})") }, { "WeightedMovingAverage_FRotator", TEXT("UKismetMathLibrary::WeightedMovingAverage_FRotator({0}, {1}, {2})") },
		{ "FindClosestPointOnLine", TEXT("UKismetMathLibrary::FindClosestPointOnLine({0}, {1}, {2})") }, { "IsPointInBox", TEXT("UKismetMathLibrary::IsPointInBox({0}, {1}, {2})") },
		{ "IsPointInBoxWithTransform", TEXT("UKismetMathLibrary::IsPointInBoxWithTransform({0}, {1}, {2})") }, { "Convert1DTo3D", TEXT("UKismetMathLibrary::Convert1DTo3D({0}, {1}, {2})") },
		{ "Convert3DTo1D", TEXT("UKismetMathLibrary::Convert3DTo1D({0}, {1}, {2})") }, { "CreateVectorFromYawPitch", TEXT("UKismetMathLibrary::CreateVectorFromYawPitch({0}, {1}, {2})") },
		{ "Ease", TEXT("UKismetMathLibrary::Ease({0}, {1}, {2}, {3}, {4}, {5})") }, { "VEase", TEXT("UKismetMathLibrary::VEase({0}, {1}, {2}, {3}, {4}, {5})") },
		{ "TEase", TEXT("UKismetMathLibrary::TEase({0}, {1}, {2}, {3}, {4}, {5})") }, { "REase", TEXT("UKismetMathLibrary::REase({0}, {1}, {2}, {3}, {4}, {5}, {6})") },
		{ "DynamicWeightedMovingAverage_Float", TEXT("UKismetMathLibrary::DynamicWeightedMovingAverage_Float({0}, {1}, {2}, {3}, {4})") },
		{ "DynamicWeightedMovingAverage_FVector", TEXT("UKismetMathLibrary::DynamicWeightedMovingAverage_FVector({0}, {1}, {2}, {3}, {4})") },
		{ "DynamicWeightedMovingAverage_FRotator", TEXT("UKismetMathLibrary::DynamicWeightedMovingAverage_FRotator({0}, {1}, {2}, {3}, {4})") },
		{ "MedianOfIntArray", TEXT("UKismetMathLibrary::MedianOfIntArray({0}, {MedianValue})") }, { "AverageOfIntArray", TEXT("UKismetMathLibrary::AverageOfIntArray({0}, {AverageValue})") },
		{ "PointsAreCoplanar", TEXT("UKismetMathLibrary::PointsAreCoplanar({0}, {1})") }, { "GetYawPitchFromVector", TEXT("UKismetMathLibrary::GetYawPitchFromVector({0}, {Yaw}, {Pitch})") },
		{ "GetAzimuthAndElevation", TEXT("UKismetMathLibrary::GetAzimuthAndElevation({0}, {1}, {Azimuth}, {Elevation})") }, { "GetAxes", TEXT("UKismetMathLibrary::GetAxes({0}, {X}, {Y}, {Z})") },
		{ "BreakRotIntoAxes", TEXT("UKismetMathLibrary::BreakRotIntoAxes({0}, {X}, {Y}, {Z})") },
		{ "GetSlopeDegreeAngles", TEXT("UKismetMathLibrary::GetSlopeDegreeAngles({0}, {1}, {2}, {OutSlopePitchDegreeAngle}, {OutSlopeRollDegreeAngle})") },
		{ "LinePlaneIntersection_OriginNormal", TEXT("UKismetMathLibrary::LinePlaneIntersection_OriginNormal({0}, {1}, {2}, {3}, {T}, {Intersection})") },
		{ "FindNearestPointsOnLineSegments", TEXT("UKismetMathLibrary::FindNearestPointsOnLineSegments({0}, {1}, {2}, {3}, {Segment1Point}, {Segment2Point})") },
		{ "ToDirectionAndLength2D", TEXT("UKismetMathLibrary::ToDirectionAndLength2D({0}, {OutDir}, {OutLength})") }, { "TransformRotation", TEXT("UKismetMathLibrary::TransformRotation({0}, {1})") },
		{ "InverseTransformRotation", TEXT("UKismetMathLibrary::InverseTransformRotation({0}, {1})") }, { "MakeRotFromXY", TEXT("UKismetMathLibrary::MakeRotFromXY({0}, {1})") },
		{ "MakeRotFromXZ", TEXT("UKismetMathLibrary::MakeRotFromXZ({0}, {1})") }, { "MakeRotFromYX", TEXT("UKismetMathLibrary::MakeRotFromYX({0}, {1})") }, { "MakeRotFromYZ", TEXT("UKismetMathLibrary::MakeRotFromYZ({0}, {1})") },
		{ "MakeRotFromZX", TEXT("UKismetMathLibrary::MakeRotFromZX({0}, {1})") }, { "MakeRotFromZY", TEXT("UKismetMathLibrary::MakeRotFromZY({0}, {1})") },
		{ "FindRelativeLookAtRotation", TEXT("UKismetMathLibrary::FindRelativeLookAtRotation({0}, {1})") }, { "RotatorFromAxisAndAngle", TEXT("UKismetMathLibrary::RotatorFromAxisAndAngle({0}, {1})") },
		{ "MakeRotFromY", TEXT("UKismetMathLibrary::MakeRotFromY({0})") }, { "MakeRotFromZ", TEXT("UKismetMathLibrary::MakeRotFromZ({0})") }, { "MakeRotationFromAxes", TEXT("UKismetMathLibrary::MakeRotationFromAxes({0}, {1}, {2})") },
		{ "TLerp", TEXT("UKismetMathLibrary::TLerp({0}, {1}, {2}, {3})") }, { "TInterpTo", TEXT("UKismetMathLibrary::TInterpTo({0}, {1}, {2}, {3})") },
		{ "NearlyEqual_TransformTransform", TEXT("UKismetMathLibrary::NearlyEqual_TransformTransform({0}, {1}, {2}, {3}, {4})") },
		{ "EqualEqual_TransformTransform", TEXT("UKismetMathLibrary::EqualEqual_TransformTransform({0}, {1})") },
		{ "Conv_VectorToLinearColor", TEXT("UKismetMathLibrary::Conv_VectorToLinearColor({0})") }, { "Conv_DoubleToLinearColor", TEXT("UKismetMathLibrary::Conv_DoubleToLinearColor({0})") },
		{ "Conv_ColorToLinearColor", TEXT("UKismetMathLibrary::Conv_ColorToLinearColor({0})") }, { "Conv_LinearColorToVector", TEXT("UKismetMathLibrary::Conv_LinearColorToVector({0})") },
		{ "Conv_LinearColorToColor", TEXT("UKismetMathLibrary::Conv_LinearColorToColor({0}, {1})") }, { "LinearColor_White", TEXT("FLinearColor::White") }, { "LinearColor_Gray", TEXT("FLinearColor::Gray") },
		{ "LinearColor_Black", TEXT("FLinearColor::Black") }, { "LinearColor_Red", TEXT("FLinearColor::Red") }, { "LinearColor_Green", TEXT("FLinearColor::Green") },
		{ "LinearColor_Blue", TEXT("FLinearColor::Blue") }, { "LinearColor_Yellow", TEXT("FLinearColor::Yellow") }, { "LinearColor_Transparent", TEXT("FLinearColor::Transparent") },
		{ "MakeColor", TEXT("FLinearColor({0}, {1}, {2}, {3})") }, { "BreakColor", TEXT("UKismetMathLibrary::BreakColor({0}, {R}, {G}, {B}, {A})") },
		{ "RGBToHSV", TEXT("UKismetMathLibrary::RGBToHSV({0}, {H}, {S}, {V}, {A})") }, { "LinearColor_Set", TEXT("{0} = {1}") }, { "LinearColor_SetRGBA", TEXT("{0} = FLinearColor({1}, {2}, {3}, {4})") },
		{ "LinearColor_SetFromHSV", TEXT("UKismetMathLibrary::LinearColor_SetFromHSV({0}, {1}, {2}, {3}, {4})") }, { "LinearColor_SetFromSRGB", TEXT("UKismetMathLibrary::LinearColor_SetFromSRGB({0}, {1})") },
		{ "LinearColor_SetFromPow22", TEXT("UKismetMathLibrary::LinearColor_SetFromPow22({0}, {1})") }, { "LinearColor_SetTemperature", TEXT("UKismetMathLibrary::LinearColor_SetTemperature({0}, {1})") },
		{ "HSVToRGB", TEXT("UKismetMathLibrary::HSVToRGB({0}, {1}, {2}, {3})") }, { "HSVToRGB_Vector", TEXT("UKismetMathLibrary::HSVToRGB_Vector({0}, {RGB})") },
		{ "RGBToHSV_Vector", TEXT("UKismetMathLibrary::RGBToHSV_Vector({0}, {HSV})") }, { "HSVToRGBLinear", TEXT("UKismetMathLibrary::HSVToRGBLinear({0})") },
		{ "RGBLinearToHSV", TEXT("UKismetMathLibrary::RGBLinearToHSV({0})") }, { "LinearColor_Quantize", TEXT("UKismetMathLibrary::LinearColor_Quantize({0})") },
		{ "LinearColor_QuantizeRound", TEXT("UKismetMathLibrary::LinearColor_QuantizeRound({0})") }, { "LinearColor_GetLuminance", TEXT("UKismetMathLibrary::LinearColor_GetLuminance({0})") },
		{ "LinearColor_GetMax", TEXT("UKismetMathLibrary::LinearColor_GetMax({0})") }, { "LinearColor_GetMin", TEXT("UKismetMathLibrary::LinearColor_GetMin({0})") },
		{ "ToHex_LinearColor", TEXT("UKismetMathLibrary::ToHex_LinearColor({0})") }, { "LinearColor_Desaturated", TEXT("UKismetMathLibrary::LinearColor_Desaturated({0}, {1})") },
		{ "LinearColor_Distance", TEXT("UKismetMathLibrary::LinearColor_Distance({0}, {1})") }, { "LinearColor_ToNewOpacity", TEXT("UKismetMathLibrary::LinearColor_ToNewOpacity({0}, {1})") },
		{ "CInterpTo", TEXT("UKismetMathLibrary::CInterpTo({0}, {1}, {2}, {3})") }, { "LinearColorLerp", TEXT("UKismetMathLibrary::LinearColorLerp({0}, {1}, {2})") },
		{ "LinearColorLerpUsingHSV", TEXT("UKismetMathLibrary::LinearColorLerpUsingHSV({0}, {1}, {2})") }, { "LinearColor_IsNearEqual", TEXT("UKismetMathLibrary::LinearColor_IsNearEqual({0}, {1}, {2})") },
		{ "EqualEqual_LinearColorLinearColor", TEXT("(({0}) == ({1}))") }, { "NotEqual_LinearColorLinearColor", TEXT("(({0}) != ({1}))") }, { "Add_LinearColorLinearColor", TEXT("(({0}) + ({1}))") },
		{ "Subtract_LinearColorLinearColor", TEXT("(({0}) - ({1}))") }, { "Multiply_LinearColorLinearColor", TEXT("(({0}) * ({1}))") }, { "Divide_LinearColorLinearColor", TEXT("(({0}) / ({1}))") },
		{ "Multiply_LinearColorFloat", TEXT("(({0}) * ({1}))") }, { "SelectColor", TEXT("({2} ? {0} : {1})") },
		// KismetStringLibrary
		{ "Concat_StrStr", TEXT("({0} + {1})") }, { "Conv_IntToString", TEXT("FString::Printf(TEXT(\"%d\"), {0})") },
		{ "Conv_Int64ToString", TEXT("FString::Printf(TEXT(\"%lld\"), {0})") }, { "Conv_ByteToString", TEXT("FString::Printf(TEXT(\"%d\"), {0})") },
		{ "Conv_VectorToString", TEXT("({0}).ToString()") }, { "Conv_Vector2dToString", TEXT("({0}).ToString()") }, { "Conv_RotatorToString", TEXT("({0}).ToString()") }, { "Conv_ColorToString", TEXT("({0}).ToString()") },
		{ "BuildString_Color", TEXT("({0} + {1} + ({2}).ToString() + {3})") },
		{ "Conv_IntPointToString", TEXT("({0}).ToString()") }, { "Conv_IntVectorToString", TEXT("({0}).ToString()") },
		{ "Conv_BoolToString", TEXT("({0} ? TEXT(\"true\") : TEXT(\"false\"))") },
		{ "Conv_NameToString", TEXT("FName({0}).ToString()") }, { "BuildString_Name", TEXT("({0} + {1} + FName({2}).ToString() + {3})") },
		{ "Conv_StringToName", TEXT("FName(*({0}))") }, { "EqualEqual_NameName", TEXT("(FName({0}) == {1})") }, { "NotEqual_NameName", TEXT("(FName({0}) != {1})") },
		{ "Len", TEXT("({0}).Len()") }, { "IsEmpty", TEXT("({0}).IsEmpty()") }, { "EqualEqual_StrStr", TEXT("({0}).Equals({1})") }, { "NotEqual_StrStr", TEXT("!({0}).Equals({1})") },
		{ "EqualEqual_StriStri", TEXT("({0} == {1})") }, { "NotEqual_StriStri", TEXT("({0} != {1})") }, { "Conv_DoubleToString", TEXT("FString::SanitizeFloat({0})") },
		{ "Conv_StringToInt", TEXT("FCString::Atoi(*({0}))") }, { "Conv_StringToInt64", TEXT("FCString::Atoi64(*({0}))") }, { "Conv_StringToDouble", TEXT("FCString::Atod(*({0}))") },
		{ "BuildString_Double", TEXT("({0} + {1} + FString::SanitizeFloat({2}) + {3})") }, { "BuildString_Int", TEXT("({0} + {1} + FString::FromInt({2}) + {3})") },
		{ "BuildString_Bool", TEXT("({0} + {1} + ({2} ? TEXT(\"true\") : TEXT(\"false\")) + {3})") }, { "BuildString_Vector", TEXT("({0} + {1} + ({2}).ToString() + {3})") },
		{ "BuildString_Vector2d", TEXT("({0} + {1} + ({2}).ToString() + {3})") }, { "BuildString_IntVector", TEXT("({0} + {1} + ({2}).ToString() + {3})") },
		{ "BuildString_Rotator", TEXT("({0} + {1} + ({2}).ToString() + {3})") },
		{ "GetSubstring", TEXT("({0}).Mid({1}, {2})") }, { "FindSubstring", TEXT("UKismetStringLibrary::FindSubstring({0}, {1}, {2}, {3}, {4})") },
		{ "Contains", TEXT("UKismetStringLibrary::Contains({0}, {1}, {2}, {3})") }, { "GetCharacterAsNumber", TEXT("static_cast<int32>(({0})[{1}])") },
		{ "ParseIntoArray", TEXT("UKismetStringLibrary::ParseIntoArray({0}, {1}, {2})") }, { "JoinStringArray", TEXT("FString::Join({0}, *({1}))") },
		{ "GetCharacterArrayFromString", TEXT("UKismetStringLibrary::GetCharacterArrayFromString({0})") }, { "TimeSecondsToString", TEXT("UKismetStringLibrary::TimeSecondsToString({0})") },
		{ "ToUpper", TEXT("({0}).ToUpper()") }, { "ToLower", TEXT("({0}).ToLower()") }, { "LeftPad", TEXT("({0}).LeftPad({1})") }, { "RightPad", TEXT("({0}).RightPad({1})") },
		{ "IsNumeric", TEXT("({0}).IsNumeric()") }, { "StartsWith", TEXT("({0}).StartsWith({1}, {2})") }, { "EndsWith", TEXT("({0}).EndsWith({1}, {2})") },
		{ "MatchesWildcard", TEXT("({0}).MatchesWildcard({1}, {2})") }, { "Trim", TEXT("({0}).TrimStart()") }, { "TrimTrailing", TEXT("({0}).TrimEnd()") },
		{ "Reverse", TEXT("({0}).Reverse()") }, { "Replace", TEXT("({0}).Replace(*({1}), *({2}), {3})") }, { "ReplaceInline", TEXT("({0}).ReplaceInline(*({1}), *({2}), {3})") },
		{ "Split", TEXT("({0}).Split({1}, &{LeftS}, &{RightS}, {2}, {3})") }, { "Left", TEXT("({0}).Left({1})") }, { "LeftChop", TEXT("({0}).LeftChop({1})") },
		{ "Right", TEXT("({0}).Right({1})") }, { "RightChop", TEXT("({0}).RightChop({1})") }, { "Mid", TEXT("({0}).Mid({1}, {2})") },
		// KismetSystemLibrary
		{ "IsValid", TEXT("IsValid({0})") }, { "IsValidInterface", TEXT("IsValid(({0}).GetObject())") }, { "Conv_InterfaceToObject", TEXT("({0}).GetObject()") },
		{ "DoesImplementInterface", TEXT("UKismetSystemLibrary::DoesImplementInterface({0}, {1})") }, { "GetObjectName", TEXT("GetNameSafe({0})") }, { "GetDisplayName", TEXT("({0})->GetName()") },
		{ "MakeLiteralInt", TEXT("{0}") }, { "MakeLiteralInt64", TEXT("static_cast<int64>({0})") }, { "MakeLiteralFloat", TEXT("static_cast<float>({0})") }, { "MakeLiteralDouble", TEXT("static_cast<double>({0})") },
		{ "MakeLiteralBool", TEXT("{0}") }, { "MakeLiteralByte", TEXT("static_cast<uint8>({0})") }, { "MakeLiteralString", TEXT("FString({0})") }, { "MakeLiteralName", TEXT("FName({0})") },
		// KismetArrayLibrary
		{ "Array_Length", TEXT("({0}).Num()") }, { "Array_IsEmpty", TEXT("({0}).IsEmpty()") }, { "Array_IsNotEmpty", TEXT("!({0}).IsEmpty()") },
		{ "Array_LastIndex", TEXT("(({0}).Num() - 1)") }, { "Array_Contains", TEXT("({0}).Contains({1})") }, { "Array_IsValidIndex", TEXT("({0}).IsValidIndex({1})") },
		{ "Array_Find", TEXT("({0}).Find({1})") }, { "Array_Identical", TEXT("({0} == {1})") },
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
		{ "MatchTimeSinceLevelLoad", TEXT("Match::TimeSinceLevelLoad()") },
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
		{ "MatchNavMeshTriangleCount", TEXT("{0}.TriangleCount()") }, { "MatchNavigationAreaMask", TEXT("FMatchNavigation::MaskOf({0})") },
		{ "MatchNavigationSetGround", TEXT("FMatchNavigation::SetGround({0}, {1}, {2})") },
		{ "MatchNavigationSetObstacle", TEXT("FMatchNavigation::SetObstacle({0}, {1})") }, { "MatchNavigationRemoveObstacle", TEXT("FMatchNavigation::RemoveObstacle({0})") },
		{ "MatchNavigationSetLinks", TEXT("FMatchNavigation::SetLinks({0}, {1})") },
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
		{ "MatchNavigationFindPath", TEXT("FMatchNavigation::For({Agent}).FindPath({From}, {To}, {Corners}, {AreaMask})") },
		{ "MatchNavigationNearest", TEXT("FMatchNavigation::For({Agent}).Nearest({Point}, {OnGround}, {AreaMask})") },
		{ "MatchNavigationRaycast", TEXT("FMatchNavigation::For({Agent}).Raycast({From}, {To}, {Stop}, {AreaMask})") },
		{ "MatchGetPlayerViewPoint", TEXT("Input::GetPlayerViewPoint({Location}, {Rotation})") },
		{ "MatchDeprojectMousePositionToWorld", TEXT("Input::DeprojectMousePositionToWorld({WorldLocation}, {WorldDirection})") },
		{ "MatchDeprojectScreenPositionToWorld", TEXT("Input::DeprojectScreenPositionToWorld({ScreenX}, {ScreenY}, {WorldLocation}, {WorldDirection})") },
		{ "MatchProjectWorldLocationToScreen", TEXT("Input::ProjectWorldLocationToScreen({WorldLocation}, {ScreenLocation})") },
		{ "MatchGetHitResultUnderCursor", TEXT("Input::GetHitResultUnderCursor({Channel}, false, {HitResult})") },
		{ "MatchGetHitResultAtScreenPosition", TEXT("Input::GetHitResultAtScreenPosition({ScreenPosition}, {Channel}, false, {HitResult})") },
		{ "MatchGetMousePosition", TEXT("Input::GetMousePosition({LocationX}, {LocationY})") },
		{ "MatchGetViewportSize", TEXT("Input::GetViewportSize({SizeX}, {SizeY})") },
		{ "MatchGetInputTouchState", TEXT("Input::GetInputTouchState({FingerIndex}, {LocationX}, {LocationY}, {bIsCurrentlyPressed})") },
		{ "MatchGetHitResultUnderFinger", TEXT("Input::GetHitResultUnderFinger({FingerIndex}, {Channel}, false, {HitResult})") },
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
		{ "GetTransform", TEXT("GetActorTransform()") }, { "K2_SetActorTransform", TEXT("SetActorTransform({0})") }, { "K2_TeleportTo", TEXT("TeleportTo({0}, {1})") },
		{ "K2_SetActorRelativeLocation", TEXT("SetActorRelativeLocation({0})") }, { "K2_SetActorRelativeRotation", TEXT("SetActorRelativeRotation({0})") },
		{ "K2_SetActorRelativeTransform", TEXT("SetActorRelativeTransform({0})") }, { "SetActorRelativeScale3D", TEXT("SetActorRelativeScale3D({0})") },
		{ "K2_AttachToActor", TEXT("AttachToActor({0}, FAttachmentTransformRules({2}, {3}, {4}, false))") }, { "K2_DetachFromActor", TEXT("DetachFromActor(FDetachmentTransformRules({0}, {1}, {2}, false))") },
		{ "GetAttachParentActor", TEXT("GetAttachParentActor()") },
		{ "SetActorEnableCollision", TEXT("SetActorEnableCollision({0})") }, { "GetActorEnableCollision", TEXT("GetActorEnableCollision()") },
		{ "K2_DestroyActor", TEXT("Destroy()") }, { "GiveOwnership", TEXT("GiveOwnership({0})") }, { "RemoveOwnership", TEXT("RemoveOwnership()") },
		{ "SetLifeSpan", TEXT("SetLifeSpan({0})") }, { "GetLifeSpan", TEXT("GetLifeSpan()") },
		{ "ActorHasTag", TEXT("ActorHasTag({0})") }, { "IsOwner", TEXT("IsOwner()") }, { "K2_TryGetComponent", TEXT("TryGetComponent<{0}>()") },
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

const TCHAR* Purr::RollsArray(FName Function)
{
	const FString Name = Function.ToString();
	return Name.StartsWith(TEXT("Array_Random")) || Name == TEXT("Array_ShuffleFromStream")
		? TEXT("Each machine would roll its own. Use Match Random Integer from 0 to the array's Last Index, and Get with it. Shuffle works, and rolls the match's.") : nullptr;
}

FString Purr::Quoted(const FString& Said)
{
	FString Out = Said;
	Out.ReplaceInline(TEXT("\\"), TEXT("\\\\"), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("\""), TEXT("\\\""), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("\r"), TEXT(""), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("\n"), TEXT("\\n"), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("\t"), TEXT("\\t"), ESearchCase::CaseSensitive);
	return TEXT("TEXT(\"") + Out + TEXT("\")");
}
