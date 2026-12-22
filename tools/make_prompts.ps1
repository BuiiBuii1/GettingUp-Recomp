# Draws the button prompt sets in prompts\ (xbox, ps4, ps5): one picture for each of the game's 32x32 button textures,
# named by the texture's key so that the runtime puts it in that texture's place. Run it again after changing a shape.
param([string]$Out = (Join-Path $PSScriptRoot '..\prompts'))
Add-Type -AssemblyName System.Drawing
$Scale = 8  # pixels for one of the game's

# texture, key, the box its picture fills
$Textures = @(
    @('xboxtipbutton-97','33068f1fa0198f38',2,2,23,23),
    @('xboxtipbutton-98','6ac4b98b30318b66',2,2,23,23),
    @('xboxtipbutton-99','dcb77a65aa0e83b9',2,2,23,23),
    @('xboxtipbutton-100','26e878c75f231c39',2,2,23,23),
    @('xboxtipbutton-101','47517b0fc67738d8',0,0,25,22),
    @('xboxtipbutton-102','41b8eff76cc1a2d3',0,0,25,22),
    @('xboxtipbutton-103','660a84d0b0c5a96a',0,1,21,21),
    @('xboxtipbutton-105','5f92c064fe7395a8',0,0,20,21),
    @('xboxtipbutton-107','bda1c356214ce914',1,1,22,21),
    @('xboxtipbutton-109','e358354c2a68ca6e',0,1,20,22),
    @('xboxtipbutton-111','46b346b1fe550595',0,0,21,21),
    @('xboxtipbutton-113','3d742f81ab2c35f2',0,0,21,21),
    @('xboxtipbutton-115','aafcd8a679a116ea',4,4,21,21),
    @('xboxtipbutton-116','cbc488a629604c4f',4,4,21,21),
    @('xboxtipbutton-117','ccb6cc9fce4ef184',0,0,25,22),
    @('xboxtipbutton-119','5af0351a1eb2abc5',0,0,21,21),
    @('xboxtipbutton-121','18acf6401833c816',0,0,25,22),
    @('xboxtipbutton-122','21b0e150c29a9d11',0,0,25,22),
    @('xboxtipbutton-123','4f04b7cc266d8c60',0,0,21,21),
    @('xboxtipbutton-125','2be3fcbcb51c3ada',0,0,25,22),
    @('xboxtipbutton-126','21b0e150c29a9d11',0,0,25,22),
    @('xboxtipbutton-127','4385647cda6e1544',0,0,21,21),
    @('xboxtipbutton-128','486c2508e7f78984',0,0,21,21),
    @('s_c_xbox_abutton01','f6773eac4cd2fc8b',5,5,26,26),
    @('s_c_xbox_bbutton01','454f94b121395659',5,5,26,26),
    @('s_c_xbox_xbutton01','9bb3ff6b3505f20b',5,5,26,26),
    @('s_c_xbox_ybutton01','dba84099c9f14995',5,5,26,26)
)
$Glyph = @{
    'xboxtipbutton-97' = 'south'; 'xboxtipbutton-98' = 'east'; 'xboxtipbutton-99' = 'west'; 'xboxtipbutton-100' = 'north'
    's_c_xbox_abutton01' = 'south'; 's_c_xbox_bbutton01' = 'east'; 's_c_xbox_xbutton01' = 'west'; 's_c_xbox_ybutton01' = 'north'
    'xboxtipbutton-101' = 'lt'; 'xboxtipbutton-117' = 'lt'; 'xboxtipbutton-121' = 'lt'; 'xboxtipbutton-125' = 'lt'
    'xboxtipbutton-102' = 'rt'; 'xboxtipbutton-122' = 'rt'; 'xboxtipbutton-126' = 'rt'
    'xboxtipbutton-111' = 'ls'; 'xboxtipbutton-119' = 'ls'; 'xboxtipbutton-123' = 'ls'; 'xboxtipbutton-127' = 'ls'
    'xboxtipbutton-113' = 'rs'; 'xboxtipbutton-128' = 'rs'
    'xboxtipbutton-115' = 'lb'; 'xboxtipbutton-116' = 'rb'  # white and black
    'xboxtipbutton-103' = 'right'; 'xboxtipbutton-105' = 'down'; 'xboxtipbutton-107' = 'left'; 'xboxtipbutton-109' = 'up'
}
$Labels = @{
    xbox = @{ lt = 'LT'; rt = 'RT'; lb = 'LB'; rb = 'RB'; ls = 'L'; rs = 'R' }
    ps4  = @{ lt = 'L2'; rt = 'R2'; lb = 'L1'; rb = 'R1'; ls = 'L'; rs = 'R' }
    ps5  = @{ lt = 'L2'; rt = 'R2'; lb = 'L1'; rb = 'R1'; ls = 'L'; rs = 'R' }
}
$Colours = @{
    xbox = @{ south = '#7BD34A'; east = '#FF5A4F'; west = '#4FB4FF'; north = '#FFD02E' }
    ps4  = @{ south = '#8FBBF2'; east = '#FF7373'; west = '#F294D8'; north = '#4FE0B0' }
    ps5  = @{ south = '#F4F5F7'; east = '#F4F5F7'; west = '#F4F5F7'; north = '#F4F5F7' }
}
$Letters = @{ south = 'A'; east = 'B'; west = 'X'; north = 'Y' }
function Colour($h) { [Drawing.ColorTranslator]::FromHtml($h) }
function Pen($h, $w) { $p = New-Object Drawing.Pen (Colour $h), ([single]$w); $p.LineJoin = 'Round'; $p.StartCap = 'Round'; $p.EndCap = 'Round'; $p }
function Brush($h) { New-Object Drawing.SolidBrush (Colour $h) }

# text as a shape, centred on what is drawn rather than on the font's line
function Label($g, $text, $cx, $cy, $height, $maxWidth, $colour) {
    $path = New-Object Drawing.Drawing2D.GraphicsPath
    $path.AddString($text, (New-Object Drawing.FontFamily 'Segoe UI'), [int][Drawing.FontStyle]::Bold, 100, (New-Object Drawing.PointF 0, 0), [Drawing.StringFormat]::GenericTypographic)
    $b = $path.GetBounds()
    $k = [Math]::Min($height / $b.Height, $maxWidth / $b.Width)
    $m = New-Object Drawing.Drawing2D.Matrix
    $m.Translate([single]$cx, [single]$cy); $m.Scale([single]$k, [single]$k); $m.Translate([single](-$b.X - $b.Width / 2), [single](-$b.Y - $b.Height / 2))
    $path.Transform($m)
    $g.FillPath((Brush $colour), $path)
}
function RoundBox($x, $y, $w, $h, $top, $bottom) {
    $p = New-Object Drawing.Drawing2D.GraphicsPath
    $t = 2 * $top; $b = 2 * $bottom
    $p.AddArc($x, $y, $t, $t, 180, 90); $p.AddArc($x + $w - $t, $y, $t, $t, 270, 90)
    $p.AddArc($x + $w - $b, $y + $h - $b, $b, $b, 0, 90); $p.AddArc($x, $y + $h - $b, $b, $b, 90, 90)
    $p.CloseFigure(); $p
}
function Disc($g, $cx, $cy, $r, $ring) {
    $g.FillEllipse((Brush '#0A0A0C'), [single]($cx - $r), [single]($cy - $r), [single](2 * $r), [single](2 * $r))
    $i = $r - 1.0
    $g.FillEllipse((Brush '#24262B'), [single]($cx - $i), [single]($cy - $i), [single](2 * $i), [single](2 * $i))
    $g.DrawEllipse((Pen $ring 1.0), [single]($cx - $i), [single]($cy - $i), [single](2 * $i), [single](2 * $i))
}
function Draw($g, $set, $glyph, $x0, $y0, $x1, $y1) {
    $cx = ($x0 + $x1 + 1) / 2; $cy = ($y0 + $y1 + 1) / 2; $r = [Math]::Min($x1 - $x0 + 1, $y1 - $y0 + 1) / 2
    switch -Regex ($glyph) {
        '^(south|east|west|north)$' {
            $c = $Colours[$set][$glyph]
            if ($set -eq 'xbox') { Disc $g $cx $cy $r $c; Label $g $Letters[$glyph] $cx $cy ($r * 1.05) ($r * 1.15) $c; break }
            Disc $g $cx $cy $r '#8B8E96'
            $s = $r * 0.46; $pen = Pen $c ($r * 0.2)
            switch ($glyph) {
                'south' { $g.DrawLine($pen, [single]($cx - $s), [single]($cy - $s), [single]($cx + $s), [single]($cy + $s)); $g.DrawLine($pen, [single]($cx - $s), [single]($cy + $s), [single]($cx + $s), [single]($cy - $s)) }
                'east' { $g.DrawEllipse($pen, [single]($cx - $s * 1.1), [single]($cy - $s * 1.1), [single]($s * 2.2), [single]($s * 2.2)) }
                'west' { $q = $s * 0.95; $g.DrawRectangle($pen, [single]($cx - $q), [single]($cy - $q), [single](2 * $q), [single](2 * $q)) }
                'north' { $t = $s * 1.3; $g.DrawPolygon($pen, [Drawing.PointF[]]@((New-Object Drawing.PointF $cx, ($cy - $t)), (New-Object Drawing.PointF ($cx + $t * 0.92), ($cy + $t * 0.6)), (New-Object Drawing.PointF ($cx - $t * 0.92), ($cy + $t * 0.6)))) }
            }
        }
        '^[lr]t$' {
            $b = RoundBox ($x0 + 1.5) $y0 ($x1 - $x0 - 2) ($y1 - $y0 + 1) 8 3
            $g.FillPath((Brush '#0A0A0C'), $b)
            $b = RoundBox ($x0 + 2.5) ($y0 + 1) ($x1 - $x0 - 4) ($y1 - $y0 - 1) 7 2
            $g.FillPath((Brush '#EDEEF1'), $b)
            Label $g $Labels[$set][$glyph] $cx ($cy + 0.8) 11 15.5 '#17181B'
        }
        '^[lr]b$' {  # small dots in the original: these need the width of a trigger to be read
            $b = RoundBox 1 4 24 17 5 5
            $g.FillPath((Brush '#0A0A0C'), $b)
            $b = RoundBox 2 5 22 15 4 4
            $g.FillPath((Brush '#EDEEF1'), $b)
            Label $g $Labels[$set][$glyph] 13 12.5 9.5 16 '#17181B'
        }
        '^[lr]s$' {
            Disc $g $cx $cy $r '#C9CBD1'
            $i = $r * 0.72
            $g.FillEllipse((Brush '#3A3D45'), [single]($cx - $i), [single]($cy - $i), [single](2 * $i), [single](2 * $i))
            Label $g $Labels[$set][$glyph] $cx $cy ($r * 0.85) ($r * 0.9) '#FFFFFF'
        }
        '^(up|down|left|right)$' {
            $state = $g.Save()
            $g.TranslateTransform([single]$cx, [single]$cy)
            $g.RotateTransform([single]@{ right = 0; down = 90; left = 180; up = 270 }[$glyph])
            foreach ($layer in @('#0A0A0C', 6.2), @('#FFAE2B', 3.4)) {
                $pen = Pen $layer[0] $layer[1]
                $g.DrawLine($pen, [single](-$r + 3.4), 0, [single]($r - 3.4), 0)
                $g.DrawLines($pen, [Drawing.PointF[]]@((New-Object Drawing.PointF ($r - 9), (-$r + 4.4)), (New-Object Drawing.PointF ($r - 3.4), 0), (New-Object Drawing.PointF ($r - 9), ($r - 4.4))))
            }
            $g.Restore($state)
        }
    }
}
foreach ($set in 'xbox', 'ps4', 'ps5') {
    $dir = Join-Path $Out $set
    New-Item -ItemType Directory -Force $dir | Out-Null
    foreach ($t in $Textures) {
        $bmp = New-Object Drawing.Bitmap (32 * $Scale), (32 * $Scale), ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [Drawing.Graphics]::FromImage($bmp)
        $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'
        $g.ScaleTransform($Scale, $Scale)
        Draw $g $set $Glyph[$t[0]] $t[2] $t[3] $t[4] $t[5]
        $g.Dispose()
        $bmp.Save((Join-Path $dir "$($Glyph[$t[0]])_$($t[1])_$($t[0] -replace '_', '-').png"), [Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
    }
}
