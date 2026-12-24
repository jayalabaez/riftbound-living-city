using UnrealBuildTool;
using System.IO;

public class RiftboundACE : ModuleRules
{
    public RiftboundACE(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUseUnity = false;
        bEnableExceptions = true; // SDK tokenizer uses std::regex.
        PublicDependencyModuleNames.Add("Core");
        string Sdk = Path.Combine(PluginDirectory, "ThirdParty", "GameAgentSDK");
        PrivateIncludePaths.Add(Sdk);
        foreach (string Notice in new[] { "LICENSE.txt", "NOTICE.txt", "ORIGIN.md" })
            RuntimeDependencies.Add(Path.Combine(Sdk, Notice), StagedFileType.NonUFS);
    }
}
