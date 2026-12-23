#pragma once

#include "CoreMinimal.h"
#include "PurrAnimGraph.h"

/** An animation as the match plays it: its poses on a mesh at even times, as PURRCLIP (packages/animator/animator_bridge.c). */
struct FPurrAnimClip
{
	double Length = 1, Rate = 1;
	int32 Frames = 1, Tracks = 0;
	TArray<int32> TrackOf; // Each bone's. None where it stays as it rests
	bool bRooted = false;
	TArray<uint8> Samples;

	FPurrAnimClip(const FPurrAnimGraph& Graph, const FPurrAnimGraph::FClip& Clip, const USkeletalMesh* Mesh);
};
