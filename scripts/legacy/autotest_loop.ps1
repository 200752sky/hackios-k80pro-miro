$adb='C:\Users\G12233\Desktop\工具\天机解锁\adb.exe'
$fb='C:\Users\G12233\Desktop\工具\天机解锁\fastboot.exe'
$img='G:\ios26\boot26-wdog.img'
$log='G:\ios26\autotest_results.txt'
function W($s){ Add-Content -Path $log -Value ($s); Write-Output $s }
W '=== unattended autotest loop start'
W (Get-Date -Format o)
foreach($m in @(2,1,5,4,3,6)){
  W ("--- mode "+$m+" build start "+(Get-Date -Format HH:mm:ss))
  $null = wsl.exe -e bash /mnt/g/ios26/autotest_build.sh $m 2>&1
  $sha = (wsl.exe -e bash -c "sha256sum /home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho 2>/dev/null") -join ' '
  W ("mode "+$m+" kernel: "+$sha)
  $ok=$false; for($i=0;$i -lt 60;$i++){ $a=(& $adb devices 2>&1 | Select-String '22d') -join ' '; if($a -ne ''){$ok=$true;break}; Start-Sleep -Seconds 1 }
  if(-not $ok){ W ("mode "+$m+" ABORT: no adb device"); break }
  & $adb reboot bootloader 2>&1 | Out-Null
  $fbok=$false; for($i=0;$i -lt 60;$i++){ Start-Sleep -Milliseconds 700; if(((& $fb devices 2>&1)-join ' ') -match 'fastboot'){$fbok=$true;break} }
  if(-not $fbok){ W ("mode "+$m+" ABORT: no fastboot"); break }
  $tboot=Get-Date
  & $fb boot $img 2>&1 | Out-Null
  $ret=-1
  for($i=0;$i -lt 160;$i++){ Start-Sleep -Seconds 1; $a=(& $adb devices 2>&1 | Select-String '22d') -join ' '; if($a -ne ''){ $ret=[math]::Round(((Get-Date)-$tboot).TotalSeconds,1); break } }
  if($ret -lt 0){ W ("mode "+$m+" TIMEOUT_NO_ADB_160s (device may be alive in kernel)"); break }
  W ("mode "+$m+" adb_back_seconds="+$ret)
  Start-Sleep -Seconds 3
  $pl=(& $adb shell su -c 'ls -l /sys/fs/pstore/ 2>/dev/null' 2>&1) -join ' | '
  W ("mode "+$m+" pstore: "+$pl)
  $c=(& $adb shell su -c 'cat /sys/fs/pstore/console-ramoops-0 2>/dev/null | head -c 1500' 2>&1) -join ' '
  W ("mode "+$m+" console: "+$c)
  Start-Sleep -Seconds 5
}
W '=== unattended autotest loop end'
W (Get-Date -Format o)