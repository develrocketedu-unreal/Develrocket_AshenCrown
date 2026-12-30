#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "ACFlowField.h"
#include "Engine/DataTable.h"
#include "ACUnitPawn.generated.h"

class UBehaviorTree;
class UCapsuleComponent;
class UFloatingPawnMovement;
class UPawnMovementComponent;

// 유닛 소속 진영 (플레이어는 아군으로 취급)
UENUM(BlueprintType)
enum class EACUnitFaction : uint8
{
    Ally,
    Enemy
};

UCLASS()
class PROJECT_ASHENCROWN_API AACUnitPawn : public APawn
{
    GENERATED_BODY()

public:
    AACUnitPawn();
    
    // 발사 시점의 유닛 진영
    EACUnitFaction GetUnitFaction() const { return Faction; }

    // AI 경로 추적에 사용할 이동 컴포넌트 반환
    virtual UPawnMovementComponent* GetMovementComponent() const override;
    // 캡슐 하단을 NavMesh 경로 탐색의 기준점으로 사용
    virtual FVector GetNavAgentLocation() const override;

    // 대상 Pawn과의 적대 관계 판정
    bool IsHostileTo(const APawn* Target) const;
    // 현재 사거리와 벽 차단 여부를 함께 검사
    bool CanMeleeHit(const APawn* Target) const;
    
    // 근접 전투 테스트용 코드 (GAS 연동 전 임시 구현) ----------------------
    
    // 레벨에서 선택한 공격자만 시험 타격 허용
    bool IsTestMeleeEnabled() const { return bTestMelee; }
    // 서버에서 한 번의 시험 피격 처리
    void TakeTestHit();
    
    // ------------------------------------------------------------------
    
    bool IsAlive() const { return bIsAlive; }
    float GetAttackRange() const { return AttackRange; }
    UBehaviorTree* GetBehaviorTree() const { return BehaviorTree.Get(); }
    
    // 빙의 시 선택할 이동 방식과 레벨의 필드 참조
    bool UsesFlowField() const { return bUseFlowField; }
    // 이 유닛이 참조하는 방향장
    AACFlowField* GetFlowField() const { return FlowField.Get(); }

    // 디버그용 충돌 캡슐 및 전방 화살표 표시
    virtual void Tick(float DeltaSeconds) override;

protected:
    // AI가 사거리를 읽기 전 스탯 초기화
    virtual void PostInitializeComponents() override;
    bool LoadUnitStats();
    
    virtual void BeginPlay() override;

    // 유닛의 충돌 범위를 결정하는 루트 캡슐
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AC|Components")
    TObjectPtr<UCapsuleComponent> Capsule;

    // 루트 캡슐을 수평면에서 이동시키는 컴포넌트
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AC|Components")
    TObjectPtr<UFloatingPawnMovement> PawnMovement;

    // 자식 BP별로 지정하는 소속 진영
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Unit")
    EACUnitFaction Faction = EACUnitFaction::Enemy;

    // 사망한 유닛을 타겟 후보에서 제외하기 위한 생존 상태
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "AC|Unit")
    bool bIsAlive = true;

    // // 이동 컴포넌트에 적용할 최대 속도(cm/s)
    // UPROPERTY(EditDefaultsOnly, Category = "AC|Unit", meta = (ClampMin = "0.0"))
    // float MoveSpeed = 350.0f;
    //
    // // 타겟 추적을 멈추는 거리(cm)
    // UPROPERTY(EditDefaultsOnly, Category = "AC|Unit", meta = (ClampMin = "0.0"))
    // float AttackRange = 150.0f;
    
    // Mass와 같은 행을 선택하고 원본은 읽기만 함
    UPROPERTY(EditDefaultsOnly, Category = "AC|Stats", meta = (RowType = "/Script/Project_AshenCrown.ACMassStatRow"))
    FDataTableRowHandle StatRow;

    // 권한 월드에서 각 병사가 따로 갖는 현재 체력
    UPROPERTY(VisibleInstanceOnly, Transient, Category = "AC|Stats")
    float CurrentHealth = 0.f;

    // 행 미지정 PIE에서만 그대로 쓰는 Manny 예제 값
    float MaxHealth = 100.f;
    float AttackPower = 10.f;
    float Defense = 0.f;
    float MoveSpeed = 350.f;
    float AttackSpeed = 1.f;
    float AttackRange = 150.f;

    // 후속 처치 보상과 충돌 반경 비교용
    int32 ExpReward = 0;
    float StatCollisionRadius = 40.f;

    // AIController가 이 Pawn을 제어할 때 실행할 행동 트리
    UPROPERTY(EditDefaultsOnly, Category = "AC|AI")
    TObjectPtr<UBehaviorTree> BehaviorTree;

    // 디버그 도형 표시 및 Pawn Tick 활성화 여부
    UPROPERTY(EditAnywhere, Category = "AC|Debug")
    bool bShowDebugShape = true;

    // 플레이어 디버그 도형 표시 여부 (적군 한 개체에만 활성화)
    UPROPERTY(EditInstanceOnly, Category = "AC|Debug")
    bool bMarkPlayer = false;
    
    // 개별 유닛의 방향장 이동 사용 여부
    UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
    bool bUseFlowField = false;

    // 레벨에 배치한 공유 방향장
    UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
    TObjectPtr<AACFlowField> FlowField;
    
    // 근접 전투 테스트용 코드 (GAS 연동 전 임시 구현) ----------------------
    
    // 테스트용 공격 허용 여부와 남은 피격 횟수
    UPROPERTY(EditInstanceOnly, Category = "AC|Debug")
    bool bTestMelee = false;

    int32 HitsLeft = 2;
    
    // ------------------------------------------------------------------

};