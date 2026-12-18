param([Parameter(Mandatory)][ValidateSet('off','on','status')][string]$Mode)
$ErrorActionPreference='Stop'
$key='HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced'
$name='TaskbarAnimations'
$old=Get-ItemPropertyValue -Path $key -Name $name
if($Mode -ne 'status'){
    $value=[int]($Mode -eq 'on')
    if($old -ne $value){
        Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class TaskbarMotion {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint msg, UIntPtr w, string l, uint flags, uint timeout, out UIntPtr result);
}
'@
        $bar=[TaskbarMotion]::FindWindow('Shell_TrayWnd',$null)
        if(!$bar.ToInt64()){throw 'Taskbar not found'}
        Set-ItemProperty -Path $key -Name $name -Value $value -Type DWord
        $result=[UIntPtr]::Zero
        $sent=[TaskbarMotion]::SendMessageTimeout($bar,0x1A,[UIntPtr]::Zero,'TraySettings',2,1500,[ref]$result)
        if(!$sent.ToInt64()){Write-Warning 'Explorer did not acknowledge the settings notification.'}
    }
}
[pscustomobject]@{Previous=$old;TaskbarAnimations=(Get-ItemPropertyValue -Path $key -Name $name)}
