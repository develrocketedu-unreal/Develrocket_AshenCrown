#include "ACFlowField.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/SceneComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

AACFlowField::AACFlowField()
{
    // 액터의 위치를 격자 원점으로 사용
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    PrimaryActorTick.bCanEverTick = true;
}

void AACFlowField::BeginPlay()
{
    Super::BeginPlay();
    if (HasAuthority() && GetNetMode() != NM_Client)
    {
        Build();
    }
}

int32 AACFlowField::ReadGoalCell() const
{
    // 목표의 월드 위치를 기존 격자의 칸 번호로 변환
    return IsValid(Goal.Get()) ? WorldToIndex(Goal->GetActorLocation()) : INDEX_NONE;
}

void AACFlowField::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!HasAuthority() || GetNetMode() == NM_Client)
    {
        return;
    }

    // 같은 칸 안의 위치 변화는 무시
    if (ReadGoalCell() != BuiltGoal)
    {
        Build();
    }

    // 현재 필드만 한 프레임 표시
    DrawField();
}

int32 AACFlowField::Index(int32 X, int32 Y) const
{
    // 행을 넘어가는 이웃과 음수 좌표 차단
    if (X < 0 || X >= Width || Y < 0 || Y >= Height)
    {
        return INDEX_NONE;
    }
    return X + Y * Width;
}

int32 AACFlowField::WorldToIndex(const FVector& Location) const
{
    // 음수도 아래 칸으로 내림 처리
    const FVector Local = Location - Origin;
    return Index(FMath::FloorToInt32(Local.X / CellSize),
                 FMath::FloorToInt32(Local.Y / CellSize));
}

FVector AACFlowField::Center(int32 I) const
{
    // 셀 중앙의 바닥 위치
    return Origin + FVector((I % Width + 0.5) * CellSize,
                            (I / Width + 0.5) * CellSize, 0.0);
}

void AACFlowField::Build()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_Flow_Build);

    bReady = false;
    Origin = GetActorLocation();
    // 실패한 칸도 기록해 같은 목표로 매 프레임 재시도하는 현상 방지
    BuiltGoal = ReadGoalCell();
    ++Revision;
    Cost.Init(0, Count);
    Integration.Init(INDEX_NONE, Count);
    Direction.Init(FVector::ZeroVector, Count);

    UWorld* World = GetWorld();
    FCollisionQueryParams Params;
    Params.MobilityType = EQueryMobilityType::Static;
    Params.AddIgnoredActor(this);

    // 필드 생성 시 플레이어와 유닛을 바닥·공간·이동 구간 검사에서 제외
    for (TActorIterator<APawn> It(World); It; ++It)
    {
        Params.AddIgnoredActor(*It);
    }

    const FCollisionShape Shape = FCollisionShape::MakeCapsule(44.0f, 96.0f);
    const FVector Lift(0.0, 0.0, 97.0);
    const FVector Probe(0.0, 0.0, 20.0);

    {
        TRACE_CPUPROFILER_EVENT_SCOPE(AC_Flow_Cost);
        for (int32 I = 0; I < Count; ++I)
        {
            // 같은 높이의 바닥이 없는 칸과 경사면 제외
            const FVector P = Center(I);
            FHitResult Hit;
            if (!World->LineTraceSingleByChannel(Hit, P + Probe, P - Probe, ECC_Pawn, Params)
                || FMath::Abs(Hit.ImpactPoint.Z - P.Z) > 0.5
                || Hit.ImpactNormal.Z < 0.999)
            {
                continue;
            }

            // 바닥과의 접촉을 피하고 벽까지 여유 폭 확보
            if (!World->OverlapBlockingTestByChannel(
                P + Lift, FQuat::Identity, ECC_Pawn, Shape, Params))
            {
                Cost[I] = 1;
            }
        }
    }
    
    // 이번 계산에 사용한 목표 칸
    const int32 Target = BuiltGoal;

    if (Target == INDEX_NONE || Cost[Target] == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[AC Flow] Invalid goal on %s"), *GetName());
        // DrawField();
        return;
    }

    // 목표까지의 경로에서 각 칸 다음에 밟을 이웃
    TArray<int32> Next;
    Next.Init(INDEX_NONE, Count);
    int32 Reachable = 0;

    {
        TRACE_CPUPROFILER_EVENT_SCOPE(AC_Flow_Integration);

        // 힙에 넣은 시점의 비용을 보관해 오래된 후보 구분
        struct FOpenCell
        {
            int32 Cell;
            int32 Total;
        };

        // 최소 비용 우선, 동점이면 작은 셀 번호 우선
        const auto Less = [](const FOpenCell& A, const FOpenCell& B)
        {
            return A.Total == B.Total ? A.Cell < B.Cell : A.Total < B.Total;
        };

        const FIntPoint Offsets[] = {
            { 1,  0}, {-1,  0}, { 0,  1}, { 0, -1},
            { 1,  1}, { 1, -1}, {-1,  1}, {-1, -1}
        };

        // 목표에서 바깥으로 퍼지는 최소 힙
        TArray<FOpenCell> Open;
        Open.Reserve(Count);
        Integration[Target] = 0;
        Open.HeapPush(FOpenCell{Target, 0}, Less);

        while (!Open.IsEmpty())
        {
            FOpenCell Current;
            Open.HeapPop(Current, Less, EAllowShrinking::No);
            const int32 I = Current.Cell;
            if (Current.Total != Integration[I])
            {
                continue; // 더 싼 경로가 이미 등록된 후보
            }

            ++Reachable;
            const int32 X = I % Width;
            const int32 Y = I / Width;
            for (const FIntPoint& D : Offsets)
            {
                const int32 J = Index(X + D.X, Y + D.Y);
                if (J == INDEX_NONE || Cost[J] == 0)
                {
                    continue;
                }

                // 직선 한 칸 10, 대각선 한 칸 14
                const bool bDiagonal = D.X != 0 && D.Y != 0;
                const int32 Candidate = Current.Total + (bDiagonal ? 14 : 10);
                if (Integration[J] != INDEX_NONE && Candidate >= Integration[J])
                {
                    continue;
                }

                // 대각선 양옆 중 한 칸이라도 막히면 모서리 통과 금지
                if (bDiagonal)
                {
                    const int32 SideX = Index(X + D.X, Y);
                    const int32 SideY = Index(X, Y + D.Y);
                    if (SideX == INDEX_NONE || SideY == INDEX_NONE ||
                        Cost[SideX] == 0 || Cost[SideY] == 0)
                    {
                        continue;
                    }
                }

                // 병사가 실제로 이동할 J → I 구간의 캡슐 충돌 확인
                if (World->SweepTestByChannel(Center(J) + Lift, Center(I) + Lift,
                    FQuat::Identity, ECC_Pawn, Shape, Params))
                {
                    continue;
                }

                // 경로가 개선될 때 비용과 다음 칸을 함께 갱신
                Integration[J] = Candidate;
                Next[J] = I;
                Open.HeapPush(FOpenCell{J, Candidate}, Less);
            }
        }
    }

    {
        TRACE_CPUPROFILER_EVENT_SCOPE(AC_Flow_Direction);
        for (int32 I = 0; I < Count; ++I)
        {
            // 실제로 통과를 확인한 이웃만 방향으로 변환
            if (Next[I] != INDEX_NONE)
            {
                Direction[I] = (Center(Next[I]) - Center(I)).GetSafeNormal2D();
            }
        }
    }

    bReady = true;
    UE_LOG(LogTemp, Display, TEXT("[AC Flow] %s Goal=%d Reachable=%d/%d"), *GetName(), Target, Reachable, Count);
    // DrawField();
}

bool AACFlowField::Sample(const FVector& Feet, FVector& OutDirection, FVector& OutCenter) const
{
    // 실패 시 이전 프레임의 방향 재사용 방지
    OutDirection = FVector::ZeroVector;
    OutCenter = FVector::ZeroVector;
    const int32 I = WorldToIndex(Feet);
    if (!bReady || I == INDEX_NONE || Integration[I] == INDEX_NONE)
    {
        return false;
    }
    OutDirection = Direction[I];
    OutCenter = Center(I);
    return true;
}

void AACFlowField::DrawField() const
{
#if ENABLE_DRAW_DEBUG
    if (!bDrawField || GetNetMode() == NM_DedicatedServer)
    {
        return;
    }
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_Flow_DebugDraw);
    for (int32 I = 0; I < Count; ++I)
    {
        // 빨강은 장애물, 주황은 단절, 초록은 목표, 청록은 이동 가능
        const FVector P = Center(I) + FVector(0.0, 0.0, 8.0);
        const FColor Color = Cost[I] == 0 ? FColor::Red
            : Integration[I] == INDEX_NONE ? FColor::Orange
            : Integration[I] == 0 ? FColor::Green : FColor::Cyan;
        DrawDebugBox(GetWorld(), P, FVector(47.0, 47.0, 1.0), Color, false, 0.0f, 0, 1.0f);
        if (!Direction[I].IsNearlyZero())
        {
            DrawDebugDirectionalArrow(GetWorld(), P, P + Direction[I] * 38.0,18.0f, Color, false, 0.0f, 0, 2.0f);
        }
    }
#endif
}
