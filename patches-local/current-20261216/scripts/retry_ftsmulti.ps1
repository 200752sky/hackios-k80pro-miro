$ErrorActionPreference='SilentlyContinue'
for($i=1;$i -le 8;$i++){
  $tag="pkm1bt4ai$i"
  Write-Output "ATTEMPT $i $tag $(Get-Date -Format HH:mm:ss)"
  python -u G:\ios26\work\wifi-work\boot_wifi_nopoll.py G:\ios26\work\wifi-work\iter392bx-ftsmulti.bin $tag 3600
  $log="G:\ios26\work\wifi-work\run_$tag\curlog.txt"
  if(Test-Path $log){
    $c=Get-Content $log -Raw -Encoding UTF8
    if($c -match 'bt: connected to com.apple.uart.sk.bluetooth' -or $c -match 'bt: done:'){ Write-Output "BOOTED_OR_DONE $tag $(Get-Date -Format HH:mm:ss)"; break }
    if($c -match 'bt: stop:'){ Write-Output "STALL $tag" } else { Write-Output "NOBT $tag" }
  }
}
Write-Output "LOOP_DONE $(Get-Date -Format HH:mm:ss)"