$ErrorActionPreference = "Stop"
$clientPath = Join-Path (Split-Path -Parent $PSScriptRoot) "bin\RobRun.exe"
if (-not (Test-Path -LiteralPath $clientPath -PathType Leaf)) {
    Write-Error "bin\RobRun.exe is missing. Run BUILD.bat first."
    exit 1
}
try {
    Start-Process -FilePath $clientPath -WorkingDirectory (Split-Path -Parent $clientPath) -Verb RunAs -WindowStyle Hidden
} catch {
    Write-Error $_
    exit 1
}
