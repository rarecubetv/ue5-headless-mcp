#pragma once

#include "Templates/SharedPointer.h"
#include "Containers/Array.h"

struct IModelContextProtocolTool;

namespace UE::UnrealHeadlessMCP
{
	TArray<TSharedRef<IModelContextProtocolTool>> CreateHeadlessTools();
}
