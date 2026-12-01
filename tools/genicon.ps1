# Generates assets/icon.ico (multi-size, PNG-compressed) and assets/icon.png
# Design: blue rounded square, white magnifier with "CN" inside the lens.
Add-Type -AssemblyName System.Drawing
$root = Split-Path $PSScriptRoot -Parent
$out  = Join-Path $root 'assets'
New-Item -ItemType Directory -Force $out | Out-Null

function New-IconBitmap([int]$size) {
    $bmp = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.TextRenderingHint = 'AntiAliasGridFit'
    $g.Clear([System.Drawing.Color]::Transparent)
    $k = $size / 256.0

    # rounded square background with gradient
    $r = 56 * $k
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = 2 * $r
    $path.AddArc(0, 0, $d, $d, 180, 90)
    $path.AddArc($size - $d - 1, 0, $d, $d, 270, 90)
    $path.AddArc($size - $d - 1, $size - $d - 1, $d, $d, 0, 90)
    $path.AddArc(0, $size - $d - 1, $d, $d, 90, 90)
    $path.CloseFigure()
    $rect = New-Object System.Drawing.RectangleF 0, 0, $size, $size
    $grad = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect,
        ([System.Drawing.Color]::FromArgb(255, 94, 160, 255)),
        ([System.Drawing.Color]::FromArgb(255, 44, 62, 224)), 55
    $g.FillPath($grad, $path)

    # magnifier: ring + handle
    $white = [System.Drawing.Color]::White
    $ringW = [Math]::Max(2, 20 * $k)
    $pen = New-Object System.Drawing.Pen $white, $ringW
    $cx = 112 * $k; $cy = 108 * $k; $rad = 66 * $k
    $g.DrawEllipse($pen, $cx - $rad, $cy - $rad, 2 * $rad, 2 * $rad)
    $hp = New-Object System.Drawing.Pen $white, ([Math]::Max(3, 30 * $k))
    $hp.StartCap = 'Round'; $hp.EndCap = 'Round'
    $a = 45 * [Math]::PI / 180
    $x1 = $cx + ($rad + $ringW / 2 + 2 * $k) * [Math]::Cos($a); $y1 = $cy + ($rad + $ringW / 2 + 2 * $k) * [Math]::Sin($a)
    $g.DrawLine($hp, $x1, $y1, 214 * $k, 210 * $k)

    # "CN" text inside the lens
    $fs = [Math]::Max(6, 62 * $k)
    $font = New-Object System.Drawing.Font 'Segoe UI', $fs, ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
    $sf = New-Object System.Drawing.StringFormat
    $sf.Alignment = 'Center'; $sf.LineAlignment = 'Center'
    $tb = New-Object System.Drawing.SolidBrush $white
    $trect = New-Object System.Drawing.RectangleF ($cx - $rad), ($cy - $rad + 2 * $k), (2 * $rad), (2 * $rad)
    $g.DrawString('CN', $font, $tb, $trect, $sf)
    $g.Dispose()
    return $bmp
}

$sizes = 16, 24, 32, 48, 64, 128, 256
$pngs = @()
foreach ($s in $sizes) {
    $bmp = New-IconBitmap $s
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $pngs += , $ms.ToArray()
    if ($s -eq 256) { $bmp.Save((Join-Path $out 'icon.png'), [System.Drawing.Imaging.ImageFormat]::Png) }
    $bmp.Dispose()
}

$ico = New-Object System.IO.MemoryStream
$w = New-Object System.IO.BinaryWriter $ico
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $b = if ($s -ge 256) { 0 } else { $s }
    $w.Write([byte]$b); $w.Write([byte]$b); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([uint16]1); $w.Write([uint16]32)
    $w.Write([uint32]$pngs[$i].Length); $w.Write([uint32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $w.Write($p) }
$w.Flush()
[IO.File]::WriteAllBytes((Join-Path $out 'icon.ico'), $ico.ToArray())
"wrote icon.ico ($($ico.Length) bytes) and icon.png"
