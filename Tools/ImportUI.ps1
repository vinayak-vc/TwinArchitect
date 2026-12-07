$ErrorActionPreference = 'Stop'

python "D:\GISProject\TwinArchitect\Tools\GenerateIcons.py"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$EditorCmd = 'C:\Program Files\Epic Games\UE_5.5\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$UProject = 'D:\GISProject\TwinArchitect\TwinArchitect.uproject'
$Script = 'D:\GISProject\TwinArchitect\Tools\ImportUI.py'

& $EditorCmd $UProject -run=pythonscript "-script=$Script" -unattended -nullrhi -nopause -nosplash
if ($LASTEXITCODE -ne 0) {
    Write-Error "ImportUI.py failed with exit code $LASTEXITCODE"
    exit $LASTEXITCODE
}

Write-Host 'ImportUI completed.'
exit 0
