param([ValidatePattern('^build[\w-]*$')][string]$Output='build')
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    $vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Install Visual Studio Build Tools, Desktop development with C++'}
    New-Item obj,$Output -ItemType Directory -Force | Out-Null
    $envCmd="call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul"
    $cl='cl /nologo /std:c++20 /utf-8 /EHsc /W4 /O2 /MT /DUNICODE /D_UNICODE'
    & cmd.exe /d /c "$envCmd && $cl /LD /Fo:obj\Refresh.obj Refresh.cpp /link /out:$Output\TaskbarIconFix.dll /implib:obj\Refresh.lib windowsapp.lib ole32.lib user32.lib"
    if($LASTEXITCODE){throw 'DLL build failed'}
    & cmd.exe /d /c "$envCmd && $cl /Fo:obj\Host.obj Host.cpp /link /out:$Output\TaskbarIconFix.exe ole32.lib oleaut32.lib user32.lib gdi32.lib"
    if($LASTEXITCODE){throw 'Host build failed'}
    Copy-Item startup.ps1,taskbar-motion.ps1,README.md $Output -Force
} finally { Pop-Location }
