# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
#
# Windows PowerShell: collects the sound state of a Q10 booted with devices/q10/boot/usb.json over
# its USB serial port (a root shell) into a text file.  It only reads on the phone.  With -Camera it
# powers the camera processor twice for a moment (q20_cam=q10) and reads what it answers, then what the Android side
# has logged about the cameras.  With -Net it looks at why apps have no Internet over Wi-Fi: clock, addresses, routes, DNS,
# a few test connections, once as root and once with the rights of an app.  With -Web it
# opens a few pages in the phone's browser and keeps what Chromium logs and a picture of the screen (q10-web-1.png ...).  -Mtu sends big packets over
# IPv6, then makes them smaller (1400 bytes, until Wi-Fi reconnects or a reboot; -Mtu writes nothing else) and tries again.  With
# -Photo rear or -Photo front it takes one picture and writes it next to the log (q10-rear.png, and
# the bytes as they came in q10-rear.uyvy).  -Dim sends brightness commands to the AMOLED (what BB10 sends when its slider moves; a reboot clears
# them) and says on the PC what the screen should do: watch the phone while it runs.  -Boot shows which kernel and boot
# words are running, the GPU clock, and moves the brightness three times the way Android does (then puts it back).
# -Gpu switches PLL2 on and moves the running GPU from 192 to 266 MHz until the next reboot, only from the exact state the
# kernel leaves (patch 0120), and measures the clock; if the measurement is wrong it goes back.
# -Power measures how long the processors rest, then lets the GPU's clock stop while it has nothing to draw (patch 0123,
# until the next reboot), swipes, switches the screen off and on, and measures again; a GPU error in the log switches it back.
#
#   powershell -ExecutionPolicy Bypass -File q10-com-log.ps1 [-Port COM6] [-Camera | -Net | -Web | -Mtu | -Dim | -Boot | -Gpu | -Power | -Photo rear] [-Out file.txt]
param([string]$Port = '', [string]$Out = '', [switch]$Camera, [switch]$Net, [switch]$Web, [switch]$Mtu, [switch]$Dim, [switch]$Boot, [switch]$Gpu, [switch]$Power, [ValidateSet('', 'rear', 'front')][string]$Photo = '')
if (-not $Out -and $Photo) { $Out = "$env:USERPROFILE\q10-$Photo.txt" }
if (-not $Out) { $Out = "$env:USERPROFILE\" + $(if ($Power) { 'q10-power.txt' } elseif ($Gpu) { 'q10-gpu.txt' } elseif ($Boot) { 'q10-boot.txt' } elseif ($Dim) { 'q10-dim.txt' } elseif ($Mtu) { 'q10-mtu.txt' } elseif ($Web) { 'q10-web.txt' } elseif ($Net) { 'q10-net.txt' } elseif ($Camera) { 'q10-camera.txt' } else { 'q10-audio.txt' }) }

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
    'for i in 1 2 3 4 5; do cat /proc/asound/card0/pcm0p/sub0/status /sys/kernel/q20_audio/amp; sleep 1; done',
    'for i in 2 3; do cmd media_session volume --stream $i --get; done',
    'dumpsys audio | grep -i -A 6 -e STREAM_MUSIC -e STREAM_RING | head -40',
    'dumpsys audio | grep -i -e "ringer mode" -e "player piid" | tail -20',
    'dumpsys media.audio_flinger | head -120',
    'ls -l /dev/snd /vendor/lib/hw/audio*',
    'tinymix 2>/dev/null | grep -i -e slim -e rx -e lineout -e spk -e amp',
    'dmesg | grep -i -e audio -e slim -e tabla -e wcd -e q6 -e snd -e asoc -e adsp',
    'logcat -d -b all | grep -i -e audio_hw -e audioflinger -e audio_route -e msm8960 -e mixer | tail -200')
if ($Camera) {
    $commands = @(
        'uptime; cat /proc/cmdline',
        'cat /proc/q20_cam',
        'echo probe isp > /proc/q20_cam; cat /proc/q20_cam | head -60',
        'sleep 2; echo start isp > /proc/q20_cam; cat /proc/q20_cam | head -70',
        'dmesg | grep -i -e "q20: cam" -e qup_i2c -e i2c-4 | tail -150',
        'ls -lZ /dev/video* /vendor/lib/hw/camera*; getprop init.svc.vendor.camera-provider-2-4',
        'logcat -d -b main,system | grep -i camera | tail -300',
        'logcat -d -b crash | tail -80',
        'dumpsys media.camera | head -60')
}
if ($Net) {
    $app = 'su 10150,10150,3003'
    $commands = @(
        'date; uptime; getprop persist.sys.timezone; getprop ro.build.date',
        'ip addr show wlan0; ip rule; ip route show table all | grep -v local',
        'gw=$(ip route show table all | grep "default via" | head -1 | sed "s/.*via //;s/ .*//"); echo "gw=$gw"; ping -c 3 -W 3 $gw',
        'ping -c 3 -W 3 8.8.8.8; ping -c 2 -W 3 www.google.com',
        'curl -sS -m 12 -o /dev/null -w "http root %{http_code} %{time_total}\n" http://connectivitycheck.gstatic.com/generate_204',
        'curl -sS -m 12 -o /dev/null -w "https root %{http_code} %{time_total}\n" https://www.google.com/',
        "$app curl -sS -m 12 -o /dev/null -w 'http app %{http_code}\n' http://connectivitycheck.gstatic.com/generate_204",
        "$app curl -sS -m 12 -o /dev/null -w 'https app %{http_code}\n' https://www.google.com/",
        'dumpsys connectivity | grep -i -e "NetworkAgentInfo" -e "Active default" -e validat -e dns | cut -c1-600 | head -20',
        'dumpsys dnsresolver 2>/dev/null | head -60',
        'iptables -L -n -v | head -120',
        'cat /proc/sys/kernel/random/entropy_avail; settings get global private_dns_mode; settings get global http_proxy; settings get global airplane_mode_on',
        'cmd package list packages | grep -i -e webview -e jelly -e browser; dumpsys webviewupdate | head -20',
        'logcat -d -b crash | tail -80',
        'logcat -d -b main,system | grep -i -e NetworkMonitor -e netd -e resolv -e chromium -e jelly -e cr_ -e webview | tail -200',
        'dmesg | grep -i -e dhd -e wlan -e avc | tail -80')
}
if ($Web) {
    $commands = @(
        'date; dumpsys window | grep -i -e mCurrentFocus -e mDreamingLockscreen; getprop | grep -i -e heapsize -e low_ram -e webview; cat /proc/meminfo | head -8',
        'curl -4 -sS -m 12 -o /dev/null -w "v4 %{http_code} %{remote_ip}\n" https://www.google.com/; curl -6 -sS -m 12 -o /dev/null -w "v6 %{http_code} %{remote_ip}\n" https://www.google.com/',
        'for v in 4 6; do head -c 20000 /dev/zero | curl -$v -sS -m 12 --data-binary @- -o /dev/null -w "upload v$v %{http_code} %{size_upload}\n" https://www.google.com/; done',
        'input keyevent KEYCODE_WAKEUP; am force-stop org.lineageos.jelly; ls /data/data/org.lineageos.jelly')
    $page = 0
    foreach ($url in 'http://example.com/', 'https://example.com/', 'https://www.google.com/', 'https://vnexpress.net/') {
        $page++
        $commands += "log -t Q10WEB 'page $page'; am start -a android.intent.action.VIEW -d $url -p org.lineageos.jelly; sleep 12"
        $commands += "logcat -d -b main,system,crash | sed -n '/Q10WEB.*page $page/,`$p' | grep -v -i resolv | grep -i -e Q10WEB -e chromium -e cr_ -e jelly -e webview -e DEBUG -e FATAL | cut -c1-400 | tail -60"
        $commands += "screencap -p /data/local/tmp/q10-web.png; echo Q10'_B64_'; base64 /data/local/tmp/q10-web.png; rm /data/local/tmp/q10-web.png"
    }
}
if ($Mtu) {
    $try = 'head -c 20000 /dev/zero | curl -6 -sS -m 15 --data-binary @- -o /dev/null -w "upload v6 %{http_code} %{time_total}\n" https://www.google.com/'
    $count = 'grep -e PktTooBig -e Icmp6InErrors -e InNoRoutes /proc/net/snmp6; ip -6 route show table all | grep -i mtu'
    $commands = @(
        'date; cat /proc/sys/net/ipv6/conf/wlan0/mtu /sys/class/net/wlan0/mtu; cat /proc/sys/net/ipv6/conf/wlan0/accept_ra',
        $count,
        'for n in 1200 1352 1412 1432 1444 1452; do echo "size $((n + 48))"; ping6 -c 2 -W 2 -M do -s $n www.google.com 2>&1 | tail -n +2 | head -4; done',
        $try,
        $count,
        'echo 1400 > /proc/sys/net/ipv6/conf/wlan0/mtu; cat /proc/sys/net/ipv6/conf/wlan0/mtu',
        $try,
        $count)
}
$say = @{}
if ($Dim) {
    $dcs = '/sys/devices/platform/q20-fb/dcs'
    # F8: its 18th byte is how long the pixels are off in a frame, 02 = full light ... B4 = dark; the rest as BB10 sends it
    $duty = "echo 'w f8 36 1b 00 00 00 82 00 1f 74 07 12 4f 3a 00 00 00 20 {0}' > $dcs; sleep 5"
    # FA: the gamma table BB10 had on this phone; its last six bytes are the brightest red, green and blue. F7: use it
    $gamma = "echo 'w fa 01 5a 44 66 b7 a8 a5 a1 be 98 be cc b9 9c ab 8d b8 c3 b1 {0}' > $dcs; echo 'w f7 03 00' > $dcs; sleep 5"
    $commands = @(
        "uptime; ls -l $dcs; input keyevent KEYCODE_WAKEUP; am start -a android.settings.SETTINGS; sleep 3",
        "for w in 'f0 5a 5a' 'f1 5a 5a' 'fc 5a 5a'; do echo `"w `$w`" > $dcs; done; sleep 1",
        ($duty -f '5a'), ($duty -f 'a2'), ($duty -f '02'),
        ($gamma -f '00 30 00 2a 00 36'), ($gamma -f '00 7f 00 75 00 8c'),
        'dmesg | grep -i -e "dcs:" -e "dsi:" -e q20_fb | tail -60')
    $say = @{ 3 = 'A: man hinh phai TOI con mot nua'; 4 = 'B: man hinh phai RAT TOI'; 5 = 'C: man hinh SANG lai'
        6 = 'D: man hinh phai TOI di (cach thu hai)'; 7 = 'E: man hinh SANG lai nhu cu' }
}
if ($Boot) {
    $led = '/sys/class/leds/lcd-backlight/brightness'
    $commands = @(
        'cat /proc/version; uptime',
        'cat /proc/cmdline',
        'head -150 /proc/q20_gpu; cat /sys/class/kgsl/kgsl-3d0/gpuclk /sys/class/kgsl/kgsl-3d0/max_gpuclk',
        'dmesg | grep -e "gpu: rate" -e "gpu: core" -e "gpu: register" -e "q20: bl" -e "unknown.*q20" -e "ignored" | tail -40',
        "ls -lZ /sys/class/leds/ $led; cat $led; settings get system screen_brightness",
        'getprop | grep -i light; ls -l /vendor/lib/hw/lights*; logcat -d | grep -i -e "lights" -e "backlight" | tail -20',
        "input keyevent KEYCODE_WAKEUP; old=`$(cat $led); for b in 20 255 60; do echo `$b > $led; sleep 4; done; echo `$old > $led; echo was `$old",
        'dmesg | grep -e "q20: bl" -e "dsi:" | tail -20')
    $say = @{ 7 = 'Nhin man hinh Q10: RAT TOI 4 giay, SANG NHAT 4 giay, TOI VUA 4 giay' }
}
if ($Gpu) {
    $commands = @(
        'uptime; g() { devmem 0x04000$1 4; }; w() { devmem 0x04000$1 4 $2; }; hz() { echo gfx3d > /proc/q20_clk; grep "^clk gfx3d " /proc/q20_clk; }',
        'pll() { for r in 31c 320 324 328 32c 330 334; do echo "$r $(g $r)"; done; }; pll; echo "NS $(g 08c) CC $(g 080)"; hz',
        'ok=0; [ $(($(g 08c))) = $((0x380010)) ] && [ $(($(g 080))) = $((0x80ff0505)) ] && ok=1; echo state=$ok',
        '[ $ok = 1 ] && { w 31c 2; sleep 0.1; w 31c 6; sleep 0.1; echo "locking $(g 31c) $(g 334)"; w 31c 7; sleep 0.1; pll; }',
        '[ $ok = 1 ] && { w 08c 0x7b4011; w 088 0x1c; w 080 0x80ff05a5; w 08c 0x3b4011; w 080 0x80ff0da5; sleep 0.1; }; echo "NS $(g 08c) CC $(g 080) halt $(g 1c8)"; m=$(hz); echo "$m"',
        'v=$(echo "$m" | sed "s/ *Hz.*//;s/.* //"); [ "$v" -gt 255000000 ] 2>/dev/null && [ "$v" -lt 275000000 ] && echo GPU_266_OK || { [ $ok = 1 ] && w 080 0x80ff05a5; echo GPU_BACK; hz; }',
        'for i in 1 2 3 4 5 6; do input swipe 360 600 360 200 200; input swipe 360 200 360 600 200; done; hz; g 334; dmesg | tail -30')
    $say = @{ 7 = 'Nhin man hinh Q10 xem co vo hinh hay treo khong' }
}
if ($Power) {
    $commands = @(
        'uptime; cat /proc/version; grep -o "q20_idle=[a-z]*\|q20_screenoff=[a-z]*" /proc/cmdline; head -6 /proc/q20_idle',
        'S=/sys/class/power_supply; G=/sys/module/board_q20_gpu/parameters/gate; rest() { sed -n "s/^cpu\([01]\) .*wfi_ms \([0-9]*\) .*/\2/p" /proc/q20_idle; }; gpu() { grep "^gate:" /proc/q20_gpu; }; bat() { echo "usb $(cat $S/usb/online) uA $(cat $S/battery/current_avg) uV $(cat $S/battery/voltage_now) temp $(cat $S/battery/temp)"; grep "^tsens[0-9]" /proc/q20_batt | cut -c1-60; }; m() { set -- $(rest); sleep 15; set -- $1 $2 $(rest); echo "REST $4 cpu0 $((($3 - $1) / 150))% cpu1 $((($4 - $2) / 150))%"; gpu; bat; }; cat $G',
        'input keyevent KEYCODE_WAKEUP; input keyevent KEYCODE_HOME; sleep 3; m',
        'n0=$(dmesg | grep -c -i "kgsl.*\(hang\|fault\|timeout\|fail\)"); echo 1 > $G; cat $G; gpu; for i in 1 2 3 4 5 6; do input swipe 360 600 360 200 200; input swipe 360 200 360 600 200; done; gpu',
        'for i in 1 2 3; do input keyevent KEYCODE_SLEEP; sleep 2; input keyevent KEYCODE_WAKEUP; sleep 1; input swipe 360 600 360 200 200; done; gpu',
        'input keyevent KEYCODE_HOME; sleep 3; m',
        'input keyevent KEYCODE_SLEEP; sleep 3; m; head -12 /proc/q20_screenoff; input keyevent KEYCODE_WAKEUP',
        'n1=$(dmesg | grep -c -i "kgsl.*\(hang\|fault\|timeout\|fail\)"); if [ "$n1" = "$n0" ] && grep -q "^gate: on" /proc/q20_gpu; then echo GPU_GATE_OK; else echo 0 > $G; echo GPU_GATE_BACK $n0 $n1; fi; dmesg | grep -i -e kgsl -e "q20: idle" -e "q20: gpu" | tail -40')
    $say = @{ 4 = 'Nhin man hinh Q10: no tu vuot len xuong, xem co giat hay soc khong'; 5 = 'Man hinh tat roi bat lai 3 lan, xem co vo hinh khong'
        7 = 'Man hinh tat khoang 20 giay roi bat lai' }
}
if ($Photo) {
    $commands = @(
        "echo grab $Photo > /proc/q20_cam; head -60 /proc/q20_cam",
        'dmesg | grep -i -e "q20: cam" -e qup_i2c -e i2c-4 | tail -100',
        'md5sum /proc/q20_cam_frame',
        "echo Q10'_B64_'; base64 /proc/q20_cam_frame")
}
$shot = 0
function Save-Shot($part, $number) {
    $from = $part.LastIndexOf('Q10_B64_')
    $to = $part.LastIndexOf('Q10_END_')
    if ($from -lt 0 -or $to -le $from) { Write-Host 'Khong co anh man hinh.'; return }
    $file = [System.IO.Path]::Combine([System.IO.Path]::GetDirectoryName([System.IO.Path]::GetFullPath($Out)), "q10-web-$number.png")
    try {
        [System.IO.File]::WriteAllBytes($file, [Convert]::FromBase64String($part.Substring($from + 8, $to - $from - 8)))
        Write-Host "Da ghi $file"
    } catch { Write-Host 'Anh man hinh bi loi tren duong truyen.' }
}
$sp = New-Object System.IO.Ports.SerialPort $Port, 115200, 'None', 8, 'One'
$sp.DtrEnable = $true
$sp.RtsEnable = $true
$sp.ReadTimeout = 500
$sp.ReadBufferSize = 1048576
$sp.WriteTimeout = 5000
$text = New-Object System.Text.StringBuilder
$picture = ''
try {
    $sp.Open()
    $sp.Write("`n")
    Start-Sleep -Milliseconds 500
    $n = 0
    foreach ($c in $commands) {
        $n++
        if ($say[$n]) { Write-Host ">>> $($say[$n])" -ForegroundColor Yellow } else { Write-Host "[$n/$($commands.Count)] $c" }
        # the quotes keep the echo of the command itself from looking like the end mark
        $sp.Write("$c; echo Q10'_END_'$n`n")
        $seconds = $(if ($c -match 'base64') { 180 } else { 30 })
        $got = New-Object System.Text.StringBuilder
        $limit = (Get-Date).AddSeconds($seconds)
        $tail = ''
        while ((Get-Date) -lt $limit -and -not $tail.Contains("Q10_END_$n")) {
            Start-Sleep -Milliseconds 50
            $new = $sp.ReadExisting()
            [void]$got.Append($new)
            $tail += $new
            if ($tail.Length -gt 200) { $tail = $tail.Substring($tail.Length - 200) }
        }
        $part = $got.ToString()
        if (-not $tail.Contains("Q10_END_$n")) { $part += "`n(het $seconds giay, chua xong)`n" }
        if ($c -match 'screencap') { $shot++; Save-Shot $part $shot; [void]$text.AppendLine("(screen picture $shot)") }
        elseif ($c -match 'base64') { $picture = $part } else { [void]$text.AppendLine($part) }
    }
} catch {
    Write-Host "Loi cong ${Port}: $($_.Exception.Message)"
} finally {
    if ($sp.IsOpen) { $sp.Close() }
}
if ($text.Length -eq 0) { exit 1 }
[System.IO.File]::WriteAllText($Out, $text.ToString())
Write-Host "Da ghi $Out ($($text.Length) ky tu)"
if (-not $Photo) { exit 0 }

$from = $picture.LastIndexOf('Q10_B64_')
$to = $picture.LastIndexOf('Q10_END_')
$raw = New-Object byte[] 0
if ($from -ge 0 -and $to -gt $from + 8) {
    try { $raw = [Convert]::FromBase64String($picture.Substring($from + 8, $to - $from - 8)) } catch { Write-Host 'Du lieu anh bi loi tren duong truyen.' }
}
if ($raw.Length -ne 1024 * 768 * 2) {
    Write-Host "Khong co anh ($($raw.Length) byte). Gui file $Out de xem loi."
    exit 1
}
$sum = [BitConverter]::ToString([Security.Cryptography.MD5]::Create().ComputeHash($raw)).Replace('-', '').ToLower()
if (-not $text.ToString().Contains($sum)) { Write-Host 'Canh bao: anh khong khop ma kiem tra, co the bi loi vai diem.' }
$base = [System.IO.Path]::Combine([System.IO.Path]::GetDirectoryName([System.IO.Path]::GetFullPath($Out)), "q10-$Photo")
[System.IO.File]::WriteAllBytes("$base.uyvy", $raw)
# U Y V Y, two pixels in four bytes, to a 24-bit BMP (rows from the bottom up)
Add-Type -TypeDefinition @'
public static class Q10Picture {
    static byte Clip(double v) { return (byte)(v < 0 ? 0 : v > 255 ? 255 : v); }
    static void Put32(byte[] b, int at, int v) { for (int i = 0; i < 4; i++) b[at + i] = (byte)(v >> (8 * i)); }
    public static byte[] Bmp(byte[] s, int w, int h) {
        byte[] o = new byte[54 + w * h * 3];
        o[0] = 66; o[1] = 77;
        Put32(o, 2, o.Length); Put32(o, 10, 54); Put32(o, 14, 40); Put32(o, 18, w); Put32(o, 22, h);
        o[26] = 1; o[28] = 24;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int p = (y * w + (x & ~1)) * 2, q = 54 + ((h - 1 - y) * w + x) * 3;
                double u = s[p] - 128, v = s[p + 2] - 128, l = s[p + 1 + 2 * (x & 1)];
                o[q] = Clip(l + 1.772 * u);
                o[q + 1] = Clip(l - 0.344 * u - 0.714 * v);
                o[q + 2] = Clip(l + 1.402 * v);
            }
        return o;
    }
}
'@
$bmp = [Q10Picture]::Bmp($raw, 1024, 768)
try {
    Add-Type -AssemblyName System.Drawing
    $ms = New-Object System.IO.MemoryStream (, $bmp)
    $img = [System.Drawing.Image]::FromStream($ms)
    $img.Save("$base.png", [System.Drawing.Imaging.ImageFormat]::Png)
    $img.Dispose()
    Write-Host "Da ghi $base.png"
    Invoke-Item "$base.png"
} catch {
    [System.IO.File]::WriteAllBytes("$base.bmp", $bmp)
    Write-Host "Da ghi $base.bmp"
}
