// Put this file in Assets/Editor, then use the menu Kalagas > Build Web.
// Command line: Unity -batchmode -quit -projectPath . -buildTarget WebGL -executeMethod KalagasWebBuild.Build
using System.IO;
using System.Linq;
using UnityEditor;
using UnityEditor.Build.Reporting;
using UnityEngine;

public static class KalagasWebBuild
{
    const string Output = "Build/Web";

    [MenuItem("Kalagas/Build Web")]
    public static void Build()
    {
        var scenes = EditorBuildSettings.scenes.Where(s => s.enabled).Select(s => s.path).ToArray();
        if (scenes.Length == 0)
        {
            scenes = AssetDatabase.FindAssets("t:Scene", new[] { "Assets" }).Select(AssetDatabase.GUIDToAssetPath).OrderBy(p => p).ToArray();
            Debug.LogWarning("Kalagas: no scenes in Build Settings, so every scene is included. Check the order:\n" + string.Join("\n", scenes));
        }

        // The fallback unpacks in JavaScript, so hosts that cannot set Content-Encoding (GitHub Pages) still work.
        PlayerSettings.WebGL.compressionFormat = WebGLCompressionFormat.Gzip;
        PlayerSettings.WebGL.decompressionFallback = true;
        PlayerSettings.WebGL.dataCaching = true;
        PlayerSettings.WebGL.exceptionSupport = WebGLExceptionSupport.ExplicitlyThrownExceptionsOnly;
        PlayerSettings.WebGL.threadsSupport = false;
        PlayerSettings.runInBackground = true;

        Directory.CreateDirectory(Output);
        var report = BuildPipeline.BuildPlayer(new BuildPlayerOptions
        {
            scenes = scenes, locationPathName = Output, target = BuildTarget.WebGL, options = BuildOptions.None
        });
        if (report.summary.result != BuildResult.Succeeded)
        {
            Debug.LogError("Kalagas: web build failed with " + report.summary.totalErrors + " errors");
            if (Application.isBatchMode) EditorApplication.Exit(1);
            return;
        }
        Debug.Log("Kalagas: web build ready in " + Output);
    }
}
