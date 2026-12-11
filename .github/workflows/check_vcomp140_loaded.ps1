# Load <dir>\GMICn.ofx (LoadLibraryW) in this PowerShell process, and check that the vcomp140.dll
# that it loads is <dir>\vcomp140.dll, the bundle's (listed in GMICn.ofx's embedded manifest), not
# System32's copy. One process per GMICn.ofx: pwsh -NoProfile -File check_vcomp140_loaded.ps1 <dir>
param([Parameter(Mandatory = $true)][string]$dir)
$ErrorActionPreference = 'Stop'
$dir = (Resolve-Path $dir).Path
# the plug-in: GMICn.ofx, the only GMIC*.ofx in <dir>
$ofx = @(Get-ChildItem -Path $dir -Filter "GMIC*.ofx")
if ($ofx.Count -ne 1) { throw "$dir must have one GMIC*.ofx" }
$ofx = $ofx[0].FullName
(Get-Item "$dir\vcomp140.dll").VersionInfo | Format-List FileDescription,FileVersion,ProductVersion
Add-Type -Namespace W -Name K -MemberDefinition '[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] public static extern System.IntPtr LoadLibraryW(string f);'
if ([W.K]::LoadLibraryW($ofx) -eq [System.IntPtr]::Zero) { throw "LoadLibrary failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())" }
$vcomp = (Get-Process -Id $PID).Modules | Where-Object ModuleName -ieq 'vcomp140.dll'
Write-Host "$([System.Runtime.InteropServices.RuntimeInformation]::ProcessArchitecture) process, ${ofx}: vcomp140.dll loaded from $($vcomp.FileName)"
if ($vcomp.FileName -ine "$dir\vcomp140.dll") { throw "vcomp140.dll is not the bundle's" }
