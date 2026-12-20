#include "PurrNodes.h"

DEFINE_FUNCTION(UPurrMatchNodes::execMatchSend)
{
	Stack.StepCompiledIn<FProperty>(nullptr);
	P_FINISH;
	Purr::OnlySimulated(TEXT("Match Send"));
}

DEFINE_FUNCTION(UPurrMatchNodes::execMatchSendTo)
{
	P_GET_OBJECT(ASimulatedActor, Target);
	Stack.StepCompiledIn<FProperty>(nullptr);
	P_FINISH;
	Purr::OnlySimulated(TEXT("Match Send To"));
}
