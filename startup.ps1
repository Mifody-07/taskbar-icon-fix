param([Parameter(Mandatory)][ValidateSet('enable','disable')] [string]$Action,
      [ValidateSet('watch','guard')] [string]$Mode='watch')
$ErrorActionPreference='Stop'
$link=Join-Path ([Environment]::GetFolderPath('Startup')) 'TaskbarIconFix.lnk'
$shell=New-Object -ComObject WScript.Shell
$shortcut=$shell.CreateShortcut($link)
$exe=Join-Path $PSScriptRoot 'TaskbarIconFix.exe'
if((Test-Path -LiteralPath $link) -and
   ((Split-Path $shortcut.TargetPath -Leaf) -ne 'TaskbarIconFix.exe' -or $shortcut.Arguments -notin '--watch','--guard')){
    throw "Unrecognized shortcut: $link"
}
if($Action -eq 'disable'){
    if(Test-Path -LiteralPath $link){Remove-Item -LiteralPath $link}
    return
}
if(!(Test-Path -LiteralPath $exe) -or !(Test-Path -LiteralPath (Join-Path $PSScriptRoot 'TaskbarIconFix.dll'))){
    throw 'Place startup.ps1 beside TaskbarIconFix.exe and TaskbarIconFix.dll'
}
$shortcut.TargetPath=$exe
$shortcut.WorkingDirectory=$PSScriptRoot
$shortcut.Arguments='--'+$Mode.ToLowerInvariant()
$shortcut.WindowStyle=7
$shortcut.Save()
