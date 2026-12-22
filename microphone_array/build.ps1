param([string]$Ndk="$env:USERPROFILE\AppData\Local\Android\Sdk\ndk\23.1.7779620")
$ErrorActionPreference='Stop'
$clang=Join-Path $Ndk 'toolchains/llvm/prebuilt/windows-x86_64/bin/armv7a-linux-androideabi30-clang.cmd'
$out=Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Force $out | Out-Null
& $clang -O2 -Wall -Werror -fPIC -shared "$PSScriptRoot/adapter.c" -ldl -llog '-Wl,-soname,libRK_MicAarray_Api.so' -o "$out/libwallpanel_sm41_aec.so"
if($LASTEXITCODE){throw 'Adapter build failed'}
& $clang -O2 -Wall -Werror -fPIC -shared -DSM41_CHECK_PATHS "$PSScriptRoot/adapter.c" -ldl -llog '-Wl,-soname,libRK_MicAarray_Api.so' -o "$out/check-adapter.so"
if($LASTEXITCODE){throw 'Check adapter build failed'}
& $clang -O2 -Wall -Werror -fPIE -pie -DSM41_CHECK_PATHS "$PSScriptRoot/check.c" -ldl -o "$out/check"
if($LASTEXITCODE){throw 'Check harness build failed'}
@('libwallpanel_sm41_aec.so','check-adapter.so','check') | ForEach-Object {
    (Get-FileHash -LiteralPath (Join-Path $out $_) -Algorithm SHA256).Hash.ToLowerInvariant()+'  '+$_
} | Set-Content -LiteralPath (Join-Path $out 'SHA256SUMS') -Encoding ascii
Get-FileHash "$out/libwallpanel_sm41_aec.so" | Select-Object Hash
