#if WITH_EDITOR
#include "Combat/ACProjectile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

namespace ACShotTest
{
	// PIE에서만 사용. Player는 현재 플레이어, 나머지는 Outliner 이름
	static APawn* FindPawn(UWorld* World, const FString& Name)
	{
		if (Name == TEXT("Player"))
		{
			return UGameplayStatics::GetPlayerPawn(World, 0);
		}
		for (TActorIterator<AACUnitPawn> It(World); It; ++It)
		{
			if (It->GetActorLabel() == Name)
			{
				return *It;
			}
		}
		return nullptr;
	}

	static void Run(const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->WorldType != EWorldType::PIE ||
			World->GetNetMode() != NM_Standalone || Args.Num() != 2)
		{
			UE_LOG(LogTemp, Warning, TEXT("[AC Shot] Standalone PIE: ac.Shoot Player Flow_A"));
			return;
		}
		APawn* From = FindPawn(World, Args[0]);
		const bool bUp = Args[1] == TEXT("Up");
		APawn* To = bUp ? nullptr : FindPawn(World, Args[1]);
		if (!IsValid(From) || (!bUp && !IsValid(To)))
		{
			UE_LOG(LogTemp, Warning, TEXT("[AC Shot] Check actor labels"));
			return;
		}

		// 방향만 발사 순간에 계산. 목표가 움직여도 유도하지 않는 시험탄
		const FVector Start = From->GetActorLocation();
		const FVector Aim = bUp ? FVector::UpVector : To->GetActorLocation() - Start;
		if (!AACProjectile::Fire(AACProjectile::StaticClass(), From, Start,
			Aim, 600.f, 0.f, 50.f, FACProjectileImpact()))
		{
			UE_LOG(LogTemp, Warning, TEXT("[AC Shot] Launch rejected"));
		}
	}

	static FAutoConsoleCommandWithWorldAndArgs Shoot(
		TEXT("ac.Shoot"), TEXT("ac.Shoot Player Flow_A | ac.Shoot Player Up"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif