// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class Project_AshenCrown : ModuleRules
{
	public Project_AshenCrown(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		// 격자 생성기의 공개 기반 클래스가 MassSpawner 모듈에 있다.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "MassSpawner" });

		// 엔티티 쿼리와 접속자별 Fast Array 복제에 필요한 구현 의존성이다.
		PrivateDependencyModuleNames.AddRange(new string[] { "MassCore", "MassEntity", "MassCommon", "MassNetwork", "MassReplication", "NetCore" });

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
