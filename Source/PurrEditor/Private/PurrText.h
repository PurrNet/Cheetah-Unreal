#pragma once

#include "CoreMinimal.h"

/** Values as Purr writes them. */
namespace PurrText
{
	inline FString Number(double Value)
	{
		return FMath::IsFinite(Value) ? FString::Printf(TEXT("%.9g"), Value) : FString(TEXT("0"));
	}

	inline const TCHAR* Said(bool bIs)
	{
		return bIs ? TEXT("true") : TEXT("false");
	}

	/** One of a list of floats has a point. */
	inline FString Float(double Value)
	{
		const FString Is = Number(Value);
		return Is.Contains(TEXT(".")) || Is.Contains(TEXT("e")) ? Is : Is + TEXT(".0");
	}

	inline FString Vector(const FVector& V)
	{
		return FString::Printf(TEXT("float3(%s, %s, %s)"), *Number(V.X), *Number(V.Y), *Number(V.Z));
	}

	inline FString Turn(const FQuat& Q)
	{
		return FString::Printf(TEXT("quaternion(%s, %s, %s, %s)"), *Number(Q.X), *Number(Q.Y), *Number(Q.Z), *Number(Q.W));
	}
}
