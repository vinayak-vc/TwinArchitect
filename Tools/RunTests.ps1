param(
    [string]$Filter = 'TwinArchitect'
)

$ErrorActionPreference = 'Stop'

$EditorCmd = 'C:\Program Files\Epic Games\UE_5.5\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$UProject = 'D:\GISProject\TwinArchitect\TwinArchitect.uproject'
$LogFile = 'D:\GISProject\TwinArchitect\Saved\Logs\TwinArchitectTests.log'

& $EditorCmd $UProject "-ExecCmds=Automation RunTests $Filter;Quit" -unattended -nullrhi -nopause -nosplash
$exitCode = $LASTEXITCODE

if ($exitCode -ne 0) {
    Write-Error "Automation tests failed with exit code $exitCode"
    exit $exitCode
}

Write-Host "Automation tests ($Filter) passed."
exit 0
