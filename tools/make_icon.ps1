# Draws app.ico, a spray can, for the game and its launcher
param([string]$Out = (Join-Path $PSScriptRoot '..\src\launcher\app.ico'))
Add-Type -AssemblyName System.Drawing
$pngs = foreach ($n in 256, 64, 48, 32, 16) {
    $b = New-Object Drawing.Bitmap $n, $n; $g = [Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'; $g.ScaleTransform($n / 64, $n / 64)
    function B($h) { New-Object Drawing.SolidBrush ([Drawing.ColorTranslator]::FromHtml($h)) }
    function Round($x, $y, $w, $h, $r) { $p = New-Object Drawing.Drawing2D.GraphicsPath; $d = 2 * $r; $p.AddArc($x, $y, $d, $d, 180, 90); $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90); $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90); $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90); $p.CloseFigure(); $p }
    $g.FillPath((B '#17171A'), (Round 1 1 62 62 13))
    $g.FillPath((B '#F08218'), (Round 25 27 26 31 4)); $g.FillRectangle((B '#FFB35C'), 29, 31, 4, 23)
    $g.FillPath((B '#C9CBD1'), (Round 27 19 22 9 4)); $g.FillPath((B '#EDEEF1'), (Round 33 11 10 9 2.5))
    foreach ($s in @(24, 12, 4), @(16, 8, 5), @(16, 17, 4.5), @(8, 5, 5), @(8, 14, 5), @(8, 23, 4)) { $g.FillEllipse((B '#F08218'), [single]$s[0], [single]$s[1], [single]$s[2], [single]$s[2]) }
    $g.Dispose(); $m = New-Object IO.MemoryStream; $b.Save($m, [Drawing.Imaging.ImageFormat]::Png); $b.Dispose(); , @($n, $m.ToArray())
}
$w = New-Object IO.BinaryWriter ([IO.File]::Create($Out)); $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$pngs.Count); $at = 6 + 16 * $pngs.Count
foreach ($p in $pngs) { $s = [byte]($p[0] % 256); $w.Write($s); $w.Write($s); $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$p[1].Length); $w.Write([uint32]$at); $at += $p[1].Length }
foreach ($p in $pngs) { $w.Write([byte[]]$p[1]) }; $w.Close()
