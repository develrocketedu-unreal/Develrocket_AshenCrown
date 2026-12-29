#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ACFlowField.generated.h"

UCLASS()
class PROJECT_ASHENCROWN_API AACFlowField : public AActor
{
	GENERATED_BODY()

public:
	AACFlowField();

	// 한 칸의 가로·세로 길이(cm)
	static constexpr int32 CellSize = 100;

	// 반환값은 경로 유효 여부, 방향은 월드 XY 단위 벡터
	// 목표 칸에서는 유효한 경로와 영벡터 반환
	bool Sample(const FVector& Feet, FVector& OutDirection, FVector& OutCenter) const;

protected:
	virtual void BeginPlay() override;

private:
	// 레벨에 배치한 고정 목표와 디버그 표시 옵션
	UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
	TObjectPtr<AActor> Goal;

	UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
	bool bDrawField = true;

	// 평지 테스트 구간의 열과 행
	static constexpr int32 Width = 6;
	static constexpr int32 Height = 13;
	static constexpr int32 Count = Width * Height;

	// 빌드 시 고정한 격자 최소 모서리와 준비 상태
	FVector Origin = FVector::ZeroVector;
	bool bReady = false;

	// 정적 지형의 통과 여부(0 차단, 1 통과)
	TArray<uint8> Cost;

	// 목표까지의 최소 누적 비용(-1 미도달), PIE에서 읽기 전용 표시
	UPROPERTY(VisibleInstanceOnly, Transient, Category = "AC|Flow|Debug")
	TArray<int32> Integration;

	// 다음 칸으로 향하는 XY 단위 벡터
	TArray<FVector> Direction;

	// 정수 좌표·선형 인덱스·월드 좌표 변환
	int32 Index(int32 X, int32 Y) const;
	int32 WorldToIndex(const FVector& Location) const;
	FVector Center(int32 I) const;

	// 정적 장애물 기준으로 서버에서 한 번 생성
	void Build();
	void DrawField() const;
};