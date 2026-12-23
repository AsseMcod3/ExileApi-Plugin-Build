param(
    [ValidateSet("All", "Client", "Backend")]
    [string]$Target = "All"
)
$ErrorActionPreference = "Stop"
$sourceRoot = Split-Path -Parent $PSScriptRoot
$locator = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path -LiteralPath $locator -PathType Leaf)) {
    throw "Visual Studio Installer / vswhere.exe is missing. Install the C++ desktop workload and MSVC v143."
}
$installation = & $locator -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $installation) { throw "Visual Studio with the C++ desktop workload was not found." }
$buildTool = Join-Path $installation "MSBuild\Current\Bin\MSBuild.exe"
if (-not (Test-Path -LiteralPath $buildTool -PathType Leaf)) { throw "MSBuild.exe is missing: $buildTool" }
$buildArgs = @("/m", "/nologo", "/verbosity:minimal", "/p:Configuration=Release", "/p:Platform=x64", "/p:VcpkgEnabled=false", "/p:VcpkgApplocalDeps=false")
if ($Target -ne "Client") {
    $kitsPath = Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10"
    $includeRoot = Join-Path $kitsPath "Include"
    $versions = @([IO.Directory]::EnumerateDirectories($includeRoot) |
        Where-Object { (Test-Path -LiteralPath (Join-Path $_ "km\ntddk.h")) -and
            (Test-Path -LiteralPath (Join-Path $kitsPath ("Lib\" + [IO.Path]::GetFileName($_) + "\km\x64\ntoskrnl.lib"))) } |
        ForEach-Object { [version][IO.Path]::GetFileName($_) } | Sort-Object -Descending)
    if (-not $versions.Count) { throw "The x64 Windows Driver Kit headers and libraries are missing. Use BUILD.bat -Target Client to build only the client." }
    $buildArgs += "/p:WindowsTargetPlatformVersion=$($versions[0])"
}
$projects = switch ($Target) {
    "Client" { "RobRun.vcxproj" }
    "Backend" { "projects\RobRunDriver.vcxproj"; "projects\RobRunMapper.vcxproj" }
    "All" { "RobRun.sln" }
}
foreach ($project in $projects) {
    & $buildTool (Join-Path $sourceRoot $project) @buildArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
Write-Output "BUILD_OK - $sourceRoot\bin"
exit 0
