using UnrealBuildTool;
public class Riftbound : ModuleRules
{
    public Riftbound(ReadOnlyTargetRules Target) : base(Target)
    {
        // Procedural generators intentionally keep local helpers in separate translation units.
        bUseUnity = false;
        if (Target.Platform == UnrealTargetPlatform.Win64)
            PublicSystemLibraries.AddRange(new[] { "winmm.lib", "winhttp.lib" });
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "UMG", "Slate", "SlateCore", "ProceduralMeshComponent" });
        PrivateDependencyModuleNames.AddRange(new string[] { "HTTP", "Json", "RiftboundACE", "LivingCitySim", "RHI", "RenderCore", "PhysicsCore" });
    }
}
