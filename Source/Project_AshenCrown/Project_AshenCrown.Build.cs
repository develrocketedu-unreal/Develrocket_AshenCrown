// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class Project_AshenCrown : ModuleRules
{
	public Project_AshenCrown(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		// 격자 생성기의 공개 헤더에서 상속하는 MassSpawner 모듈 의존성
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "MassSpawner" });

		// 엔티티 쿼리와 접속자별 Fast Array 복제에 필요한 내부 모듈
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

			// Gameplay Ability System
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks"
		});

		// Module-relative include paths
		PrivateIncludePaths.Add(ModuleDirectory);
	}
}