param([ValidateSet('x64','Win32','All')][string]$Platform='All')
$ErrorActionPreference='Stop'
$weaselBuildRoot=$PSScriptRoot
$weaselVs=$env:LX_VS
if(-not $weaselVs){$weaselVs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath}
if(-not $weaselVs){throw 'Visual Studio C++ Build Tools required'}
Push-Location -LiteralPath $weaselBuildRoot
try {
New-Item -ItemType Directory -Force -Path build-logs | Out-Null
$weaselPlatforms=if($Platform -eq 'All'){@('x64','Win32')}else{@($Platform)}
foreach($weaselPlatform in $weaselPlatforms){
    $weaselTargets=if($weaselPlatform -eq 'x64'){'WeaselTSF;WeaselServer;WeaselDeployer'}else{'WeaselTSF;WeaselSetup'}
    & "$weaselVs\MSBuild\Current\Bin\MSBuild.exe" weasel.sln "/t:$weaselTargets" /p:Configuration=Release "/p:Platform=$weaselPlatform" /p:WindowsTargetPlatformVersion=10.0.26100.0 /m:8 /v:minimal /nologo *> "build-logs/weasel-$weaselPlatform.log"
    if($LASTEXITCODE -ne 0){Get-Content "build-logs/weasel-$weaselPlatform.log" -Tail 45;throw "Weasel $weaselPlatform build failed"}
    Write-Output "Built Weasel $weaselPlatform"
}
} finally { Pop-Location }
