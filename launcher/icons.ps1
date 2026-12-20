# Рисует значок ярлыка: родной значок Discord (app.ico из папки установки) + украшение выбранного стиля.
# Запуск (делает launcher/icons.js):  powershell -File icons.ps1 -Id pumpkin -Base <app.ico> -Out <файл.ico>
# Рисование через GDI+ (System.Drawing), ничего не скачивается. Результат: многоразмерный .ico (PNG внутри).
param([string]$Id, [string]$Base, [string]$Out)
Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = 'Stop'

function C($hex, $a = 255) { $c = [System.Drawing.ColorTranslator]::FromHtml($hex); [System.Drawing.Color]::FromArgb($a, $c.R, $c.G, $c.B) }
function Br($hex, $a = 255) { New-Object System.Drawing.SolidBrush (C $hex $a) }
function Pn($hex, $w, $a = 255) { $p = New-Object System.Drawing.Pen (C $hex $a), $w; $p.LineJoin = 'Round'; $p.StartCap = 'Round'; $p.EndCap = 'Round'; $p }
function P($x, $y) { New-Object System.Drawing.PointF ([single]$x), ([single]$y) }

# ---- холст и родной значок ----
$bmp = New-Object System.Drawing.Bitmap 256, 256, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = 'AntiAlias'; $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'
try { $baseBmp = (New-Object System.Drawing.Icon $Base, 256, 256).ToBitmap() }
catch { $baseBmp = [System.Drawing.Icon]::ExtractAssociatedIcon($Base).ToBitmap() }
$g.DrawImage($baseBmp, 0, 0, 256, 256)

# ---- украшения ----
function Pumpkin($cx, $cy, $r) {
  $g.FillRectangle((Br '#3f7d20'), ($cx - $r * 0.08), ($cy - $r * 1.12), ($r * 0.2), ($r * 0.4))
  foreach ($d in @(-0.55, 0.55, 0)) {
    $w = if ($d -eq 0) { $r * 1.1 } else { $r * 0.95 }
    $g.FillEllipse((Br '#ff8a00'), ($cx + $d * $r - $w / 2), ($cy - $r * 0.85), $w, ($r * 1.7))
    $g.DrawEllipse((Pn '#8a3b00' 3), ($cx + $d * $r - $w / 2), ($cy - $r * 0.85), $w, ($r * 1.7))
  }
  $dark = Br '#2b0d00'
  foreach ($s in @(-1, 1)) {
    $g.FillPolygon($dark, @((P ($cx + $s * $r * 0.18) ($cy - $r * 0.05)), (P ($cx + $s * $r * 0.5) ($cy - $r * 0.05)), (P ($cx + $s * $r * 0.34) ($cy - $r * 0.38))))
  }
  $g.FillPolygon($dark, @((P ($cx - $r * 0.55) ($cy + $r * 0.2)), (P ($cx - $r * 0.3) ($cy + $r * 0.4)), (P ($cx - $r * 0.15) ($cy + $r * 0.25)), (P $cx ($cy + $r * 0.45)), (P ($cx + $r * 0.15) ($cy + $r * 0.25)), (P ($cx + $r * 0.3) ($cy + $r * 0.4)), (P ($cx + $r * 0.55) ($cy + $r * 0.2)), (P ($cx + $r * 0.4) ($cy + $r * 0.6)), (P ($cx - $r * 0.4) ($cy + $r * 0.6))))
}

function Ghost($x, $y, $w, $h) {
  $path = New-Object System.Drawing.Drawing2D.GraphicsPath
  $path.AddArc($x, $y, $w, $w, 180, 180)
  $pts = @()
  $n = 6
  for ($i = 0; $i -le $n; $i++) { $pts += (P ($x + $w - $i * $w / $n) ($y + $h - (($i % 2) * $h * 0.14))) }
  $path.AddLines([System.Drawing.PointF[]]$pts)
  $path.CloseFigure()
  $g.FillPath((Br '#f6f6ff'), $path)
  $g.DrawPath((Pn '#8c93c9' 4), $path)
  $g.FillEllipse((Br '#20203a'), ($x + $w * 0.25), ($y + $w * 0.38), ($w * 0.15), ($w * 0.22))
  $g.FillEllipse((Br '#20203a'), ($x + $w * 0.6), ($y + $w * 0.38), ($w * 0.15), ($w * 0.22))
  $g.FillEllipse((Br '#20203a'), ($x + $w * 0.42), ($y + $w * 0.68), ($w * 0.16), ($w * 0.2))
}

function Bat($cx, $cy, $s) {
  $wing = @(@(0.1, -0.1), @(0.35, -0.5), @(0.55, -0.3), @(0.78, -0.58), @(1.0, -0.2), @(0.88, 0.0), @(0.74, 0.12), @(0.6, 0.0), @(0.45, 0.2), @(0.3, 0.06), @(0.1, 0.18))
  foreach ($m in @(1, -1)) {
    $pts = @(); foreach ($p in $wing) { $pts += (P ($cx + $m * $p[0] * $s) ($cy + $p[1] * $s)) }
    $g.FillPolygon((Br '#1b1124'), [System.Drawing.PointF[]]$pts)
    $g.DrawPolygon((Pn '#8b5cf6' 2 160), [System.Drawing.PointF[]]$pts)
  }
  $g.FillEllipse((Br '#1b1124'), ($cx - $s * 0.14), ($cy - $s * 0.22), ($s * 0.28), ($s * 0.5))
  foreach ($m in @(-1, 1)) {
    $g.FillPolygon((Br '#1b1124'), @((P ($cx + $m * $s * 0.04) ($cy - $s * 0.2)), (P ($cx + $m * $s * 0.14) ($cy - $s * 0.42)), (P ($cx + $m * $s * 0.15) ($cy - $s * 0.16))))
    $g.FillEllipse((Br '#ff3b3b'), ($cx + $m * $s * 0.07 - $s * 0.025), ($cy - $s * 0.08), ($s * 0.05), ($s * 0.05))
  }
}

function WitchHat($cx, $by, $u) {
  $g.FillEllipse((Br '#2a0f48'), ($cx - $u * 1.35), ($by - $u * 0.3), ($u * 2.7), ($u * 0.6))
  $cone = @((P ($cx - $u * 0.85) ($by)), (P ($cx - $u * 0.5) ($by - $u * 0.9)), (P ($cx - $u * 0.1) ($by - $u * 1.6)), (P ($cx + $u * 0.55) ($by - $u * 2.1)), (P ($cx + $u * 0.5) ($by - $u * 1.5)), (P ($cx + $u * 0.55) ($by - $u * 0.9)), (P ($cx + $u * 0.85) ($by)))
  $g.FillPolygon((Br '#5b21b6'), [System.Drawing.PointF[]]$cone)
  $g.DrawPolygon((Pn '#2a0f48' 3), [System.Drawing.PointF[]]$cone)
  $g.FillPolygon((Br '#ff8a00'), @((P ($cx - $u * 0.78) ($by - $u * 0.18)), (P ($cx + $u * 0.78) ($by - $u * 0.18)), (P ($cx + $u * 0.68) ($by - $u * 0.55)), (P ($cx - $u * 0.66) ($by - $u * 0.55))))
  $g.FillRectangle((Br '#ffd43b'), ($cx - $u * 0.14), ($by - $u * 0.5), ($u * 0.28), ($u * 0.28))
}

function Web {
  # паутина обрезается по кругу значка, чтобы не торчать квадратным углом
  $clip = New-Object System.Drawing.Drawing2D.GraphicsPath; $clip.AddEllipse(0, 0, 256, 256); $g.SetClip($clip)
  $white = Pn '#ffffff' 3 210
  $ends = @()
  foreach ($a in @(0, 22.5, 45, 67.5, 90)) {
    $rad = $a * [Math]::PI / 180
    $ends += , @([Math]::Cos($rad), [Math]::Sin($rad))
    $g.DrawLine($white, 0, 0, ([single]([Math]::Cos($rad) * 170)), ([single]([Math]::Sin($rad) * 170)))
  }
  foreach ($r in @(45, 85, 125, 165)) {
    for ($i = 0; $i -lt $ends.Count - 1; $i++) {
      $a = $ends[$i]; $b = $ends[$i + 1]
      $m = P ((($a[0] + $b[0]) / 2) * $r * 0.93) ((($a[1] + $b[1]) / 2) * $r * 0.93)
      $g.DrawCurve($white, [System.Drawing.PointF[]]@((P ($a[0] * $r) ($a[1] * $r)), $m, (P ($b[0] * $r) ($b[1] * $r))))
    }
  }
  $g.DrawLine((Pn '#ffffff' 2 230), 110, 0, 110, 118)
  $leg = Pn '#111111' 3
  foreach ($k in @(-1, 1)) {
    foreach ($o in @(-22, -8, 8, 22)) { $g.DrawLine($leg, 110, 135, (110 + $k * 26), (135 + $o)) }
  }
  $g.FillEllipse((Br '#111111'), 98, 118, 24, 28)
  $g.FillEllipse((Br '#111111'), 101, 108, 18, 16)
  $g.FillEllipse((Br '#ff3b3b'), 105, 112, 4, 4); $g.FillEllipse((Br '#ff3b3b'), 111, 112, 4, 4)
  $g.ResetClip()
}

function Skull($cx, $cy, $s) {
  $o = Pn '#2b2b2b' 3
  $g.FillRectangle((Br '#f2efe6'), ($cx - $s * 0.5), ($cy + $s * 0.45), ($s * 1.0), ($s * 0.7))
  $g.DrawRectangle($o, ($cx - $s * 0.5), ($cy + $s * 0.45), ($s * 1.0), ($s * 0.7))
  $g.FillEllipse((Br '#f2efe6'), ($cx - $s), ($cy - $s), ($s * 2), ($s * 1.75))
  $g.DrawEllipse($o, ($cx - $s), ($cy - $s), ($s * 2), ($s * 1.75))
  foreach ($m in @(-1, 1)) { $g.FillEllipse((Br '#151515'), ($cx + $m * $s * 0.42 - $s * 0.26), ($cy - $s * 0.15), ($s * 0.52), ($s * 0.58)) }
  $g.FillPolygon((Br '#151515'), @((P $cx ($cy + $s * 0.3)), (P ($cx - $s * 0.1) ($cy + $s * 0.55)), (P ($cx + $s * 0.1) ($cy + $s * 0.55))))
  foreach ($i in @(-0.25, 0, 0.25)) { $g.DrawLine($o, ($cx + $i * $s), ($cy + $s * 0.7), ($cx + $i * $s), ($cy + $s * 1.12)) }
}

function Star($cx, $cy, $r, $hex) {
  $pts = @(); for ($i = 0; $i -lt 8; $i++) { $a = $i * [Math]::PI / 4; $rr = if ($i % 2 -eq 0) { $r } else { $r * 0.3 }; $pts += (P ($cx + $rr * [Math]::Sin($a)) ($cy - $rr * [Math]::Cos($a))) }
  $g.FillPolygon((Br $hex), [System.Drawing.PointF[]]$pts)
}

function Moon {
  $g.DrawEllipse((Pn '#7c3aed' 12 150), 6, 6, 244, 244)
  $g.FillEllipse((Br '#ffd95a' 60), 160, 6, 90, 90)
  $g.FillEllipse((Br '#ffd95a' 110), 166, 12, 78, 78)
  $g.FillEllipse((Br '#ffe27a'), 172, 18, 66, 66)
  foreach ($c in @(@(190, 38, 9), @(212, 58, 7), @(194, 62, 5))) { $g.FillEllipse((Br '#f0c24a'), ($c[0] - $c[2]), ($c[1] - $c[2]), (2 * $c[2]), (2 * $c[2])) }
  Star 30 40 12 '#fff3b0'; Star 62 18 7 '#ffffff'; Star 22 90 6 '#ffffff'; Star 232 130 7 '#fff3b0'
}

function Santa {
  $g.TranslateTransform(84, 116); $g.RotateTransform(-22); $g.ScaleTransform(0.85, 0.85)
  $hat = @((P -52 -8), (P -34 -66), (P 6 -104), (P 46 -98), (P 62 -66), (P 52 -8))
  $g.FillPolygon((Br '#d62828'), [System.Drawing.PointF[]]$hat)
  $g.DrawPolygon((Pn '#7a1010' 3), [System.Drawing.PointF[]]$hat)
  $g.FillEllipse((Br '#ffffff'), 44, -112, 36, 36)
  $g.FillEllipse((Br '#ffffff'), -64, -22, 128, 30)
  $g.DrawEllipse((Pn '#c9ced6' 2), -64, -22, 128, 30)
  $g.ResetTransform()
}

function Flower($cx, $cy, $r, $rot) {
  $g.TranslateTransform($cx, $cy); $g.RotateTransform($rot)
  for ($i = 0; $i -lt 5; $i++) {
    $g.FillEllipse((Br '#ffb7d5'), (-$r * 0.34), (-$r * 1.0), ($r * 0.68), ($r * 0.95))
    $g.DrawEllipse((Pn '#e8739f' 2), (-$r * 0.34), (-$r * 1.0), ($r * 0.68), ($r * 0.95))
    $g.RotateTransform(72)
  }
  $g.FillEllipse((Br '#ffd43b'), (-$r * 0.2), (-$r * 0.2), ($r * 0.4), ($r * 0.4))
  $g.ResetTransform()
}

function Sakura {
  Flower 52 52 30 10; Flower 214 66 22 40; Flower 196 204 28 70; Flower 40 210 16 20
  foreach ($p in @(@(120, 20, 30), @(236, 140, 80), @(110, 236, 120), @(20, 130, 150))) {
    $g.TranslateTransform($p[0], $p[1]); $g.RotateTransform($p[2])
    $g.FillEllipse((Br '#ffb7d5' 230), -7, -11, 14, 22)
    $g.ResetTransform()
  }
}

function Neon {
  foreach ($w in @(26, 18, 12, 6)) { $g.DrawEllipse((Pn '#00e08a' $w ([int](40 + (26 - $w) * 4))), 18, 18, 220, 220) }
  $g.DrawEllipse((Pn '#eafff5' 3), 18, 18, 220, 220)
}

switch ($Id) {
  'pumpkin' { Pumpkin 188 190 56 }
  'ghost'   { Ghost 150 128 100 118 }
  'bat'     { Bat 172 62 62; Bat 62 40 40 }
  'witch'   { WitchHat 128 78 50 }
  'web'     { Web }
  'skull'   { Skull 188 184 50 }
  'moon'    { Moon }
  'santa'   { Santa }
  'sakura'  { Sakura }
  'neon'    { Neon }
  default   { }
}
$g.Dispose()

# ---- сборка .ico: PNG разных размеров внутри одного файла ----
$sizes = @(256, 64, 48, 32, 24, 16)
$pngs = @()
foreach ($sz in $sizes) {
  $small = New-Object System.Drawing.Bitmap $sz, $sz, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $gs = [System.Drawing.Graphics]::FromImage($small)
  $gs.InterpolationMode = 'HighQualityBicubic'; $gs.SmoothingMode = 'AntiAlias'; $gs.PixelOffsetMode = 'HighQuality'
  $gs.DrawImage($bmp, 0, 0, $sz, $sz); $gs.Dispose()
  $ms = New-Object System.IO.MemoryStream
  $small.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); $small.Dispose()
  $pngs += , $ms.ToArray()
}
$dir = [System.IO.Path]::GetDirectoryName($Out)
if ($dir) { [void][System.IO.Directory]::CreateDirectory($dir) }
$fs = [System.IO.File]::Create($Out)
$bw = New-Object System.IO.BinaryWriter $fs
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
  $sz = $sizes[$i]; $wb = if ($sz -ge 256) { 0 } else { $sz }
  $bw.Write([byte]$wb); $bw.Write([byte]$wb); $bw.Write([byte]0); $bw.Write([byte]0)
  $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32]$pngs[$i].Length); $bw.Write([uint32]$offset)
  $offset += $pngs[$i].Length
}
foreach ($d in $pngs) { $bw.Write($d) }
$bw.Close(); $fs.Close()
[Console]::Out.WriteLine('ok')
