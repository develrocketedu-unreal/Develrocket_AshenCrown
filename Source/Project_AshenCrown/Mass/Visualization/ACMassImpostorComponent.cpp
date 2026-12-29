#include "ACMassImpostorComponent.h"

UACMassImpostorComponent::UACMassImpostorComponent()
{
	// 시점에 따라 달라지는 평면이 반사와 간접광을 잘못 가리지 않도록 캡처와 차폐에서 제외
	// 매 프레임 발생하는 레이 트레이싱 인스턴스 갱신 비용 절감
	bVisibleInRayTracing = false;
	bVisibleInReflectionCaptures = false;
	bVisibleInRealTimeSkyCaptures = false;
	bAffectDynamicIndirectLighting = false;
	bAffectDistanceFieldLighting = false;
}
