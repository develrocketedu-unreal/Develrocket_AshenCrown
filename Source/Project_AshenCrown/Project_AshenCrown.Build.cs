// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class Project_AshenCrown : ModuleRules
{
	public Project_AshenCrown(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		
		// 엔티티 쿼리와 접속자별 Fast Array 복제에 필요한 구현 의존성
		PrivateDependencyModuleNames.AddRange(new string[] { "MassCore", "MassEntity", "MassCommon", "MassNetwork", "MassReplication", "NetCore" });

		// 패키징 빌드의 애니메이션 프로세서에서 ISM 제출 데이터와 LOD 정보에 접근하기 위한 모듈
		PrivateDependencyModuleNames.AddRange(new string[] { "MassRepresentation", "MassLOD" });

		PublicDependencyModuleNames.AddRange(new string[]
		{
			// Core
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",

			// Enhanced Input
			"EnhancedInput",
			
			// 격자 생성기의 공개 기반 클래스가 MassSpawner 모듈에 존재
			"MassSpawner",

			// Gameplay Ability System
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			
			"AIModule",         // AIController, Blackboard, Behavior Tree
			"NavigationSystem", // NavMesh 경로 탐색
		});
		
		// 필드의 캡슐 겹침·이동 구간 검사에 사용하는 FCollisionShape
		PrivateDependencyModuleNames.Add("PhysicsCore");

		// Module-relative include paths
		PrivateIncludePaths.Add(ModuleDirectory);
	}
}