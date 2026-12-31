# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
#
# Windows PowerShell: collects the sound state of a Q10 booted with devices/q10/boot/usb.json over
# its USB serial port (a root shell) into a text file.  It only reads on the phone.
#
#   powershell -ExecutionPolicy Bypass -File q10-com-log.ps1 [-Port COM6] [-Out file.txt]
param([string]$Port = '', [string]$Out = "$env:USERPROFILE\q10-audio.txt")

if (-not $Port) {
    $dev = Get-PnpDevice -PresentOnly | Where-Object {
        $_.InstanceId -match 'VID_0525&PID_A4A7' -and $_.FriendlyName -match '\((COM\d+)\)' } | Select-Object -First 1
    if (-not $dev) { Write-Host 'Khong thay cong COM cua Q10. Kiem tra cap USB va Device Manager.'; exit 1 }
    $Port = [regex]::Match($dev.FriendlyName, 'COM\d+').Value
}
$commands = @(
    'id; uptime',
    'cat /proc/cmdline',
    'cat /proc/asound/cards /proc/asound/pcm',
    'cat /proc/asound/card*/pcm*p/sub0/status',
    'for f in /sys/kernel/q20_audio/*; do echo "== $f"; cat $f; done',
    'getprop | grep -i -e audio -e svc',
    'ls -l /dev/snd /vendor/lib/hw/audio*',
    'tinymix 2>/dev/null | grep -i -e slim -e rx -e lineout -e spk -e amp',
    'dmesg | grep -i -e audio -e slim -e tabla -e wcd -e q6 -e snd -e asoc -e adsp',
    'logcat -d -b all | grep -i -e audio_hw -e audioflinger -e audio_route -e msm8960 -e mixer | tail -200')
$sp = New-Object System.IO.Ports.SerialPort $Port, 115200, 'None', 8, 'One'
$sp.DtrEnable = $true
$sp.RtsEnable = $true
$sp.ReadTimeout = 500
$sp.WriteTimeout = 5000
$text = New-Object System.Text.StringBuilder
try {
    $sp.Open()
    $sp.Write("`n")
    Start-Sleep -Milliseconds 500
    $n = 0
    foreach ($c in $commands) {
        $n++
        Write-Host "[$n/$($commands.Count)] $c"
        # the quotes keep the echo of the command itself from looking like the end mark
        $sp.Write("$c; echo Q10'_END_'$n`n")
        $part = ''
        $limit = (Get-Date).AddSeconds(30)
        while ((Get-Date) -lt $limit -and -not $part.Contains("Q10_END_$n")) {
            Start-Sleep -Milliseconds 100
            $part += $sp.ReadExisting()
        }
        if (-not $part.Contains("Q10_END_$n")) { $part += "`n(het 30 giay, chua xong)`n" }
        [void]$text.AppendLine($part)
    }
} catch {
    Write-Host "Loi cong ${Port}: $($_.Exception.Message)"
} finally {
    if ($sp.IsOpen) { $sp.Close() }
}
if ($text.Length -eq 0) { exit 1 }
[System.IO.File]::WriteAllText($Out, $text.ToString())
Write-Host "Da ghi $Out ($($text.Length) ky tu)"
