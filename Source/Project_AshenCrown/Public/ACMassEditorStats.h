#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR && !UE_BUILD_SHIPPING
class UWorld;

namespace AC::Mass::Debug
{
	/** 에디터 전용 월드별 엔티티·복제·렌더링 현황 한 줄 요약 */
	PROJECT_ASHENCROWN_API FString GetEditorStats(UWorld* World);
}
#endif
