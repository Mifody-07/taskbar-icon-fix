$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    New-Item obj -ItemType Directory -Force | Out-Null
    $vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Install Visual Studio Build Tools, Desktop development with C++'}
    & cmd.exe /d /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cl /nologo /std:c++20 /utf-8 /EHsc /W4 /O2 /MT /DUNICODE /D_UNICODE /Fo:obj\check-fade.obj tests\check-fade.cpp /link /MANIFEST:EMBED /MANIFESTINPUT:tests\check.manifest /out:obj\check-fade.exe windowsapp.lib ole32.lib user32.lib"
    if($LASTEXITCODE){throw 'Test build failed'}
    .\obj\check-fade.exe
    if($LASTEXITCODE){throw 'XAML tests failed'}
} finally {Pop-Location}
