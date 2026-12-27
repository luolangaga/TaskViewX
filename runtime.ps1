$ErrorActionPreference='Stop'
$runtime=Get-AppxPackage Microsoft.WindowsAppRuntime.1.8 | Where-Object Architecture -eq X64
if(!$runtime){
 Add-AppxPackage -Path "$PSScriptRoot\Microsoft.WindowsAppRuntime.1.8.msix"
}
$ddlm=Get-AppxPackage 'Microsoft.WinAppRuntime.DDLM.8000*' | Where-Object Architecture -eq X64
if(!$ddlm){
 Add-AppxPackage -Path "$PSScriptRoot\Microsoft.WindowsAppRuntime.DDLM.1.8.msix"
}
