$ErrorActionPreference = 'Stop'

$BuildBat = 'C:\Program Files\Epic Games\UE_5.5\Engine\Build\BatchFiles\Build.bat'
$UProject = 'D:\GISProject\TwinArchitect\TwinArchitect.uproject'

& $BuildBat TwinArchitectEditor Win64 Development "-Project=$UProject" -WaitMutex -NoHotReload
if ($LASTEXITCODE -ne 0) {
    Write-Error "Build failed with exit code $LASTEXITCODE"
    exit $LASTEXITCODE
}

Write-Host 'Build succeeded.'
exit 0
