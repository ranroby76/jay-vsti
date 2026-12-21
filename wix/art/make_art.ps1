# D:\workspace\SONIFY PLUGINS jay\wix\art\make_art.ps1
#
# Draws the Windows installer's two pictures from Jay's and Fanan's logos (assets\jay.png and
# assets\fanan_logo.png), in Jay's colours: its dark panel, the jay's crimson, Fanan's gold, and
# Jay's flipped-colour 3D keyboard.
#   JayDialog.bmp  493 x 312  the welcome and finish pages (WixUIDialogBmp): the left 164 pixels are
#                             the picture, the text sits on the light part to its right.
#   JayBanner.bmp  493 x 58   the strip along the top of the inner pages (WixUIBannerBmp): the page's
#                             title and line of text sit on its light left part.
# Both are 24-bit BMPs at exactly these sizes, as WiX wants them. Run it again after changing a logo:
#     powershell -ExecutionPolicy Bypass -File wix\art\make_art.ps1 [preview folder]

param([string]$PreviewDir = "")

Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = "Stop"

$here   = Split-Path -Parent $MyInvocation.MyCommand.Path
$assets = Join-Path $here "..\..\assets"

$crimson  = [System.Drawing.Color]::FromArgb(255, 200, 16, 46)
$deepRed  = [System.Drawing.Color]::FromArgb(255, 150, 0, 12)
$gold     = [System.Drawing.Color]::FromArgb(255, 222, 172, 30)
$paper    = [System.Drawing.Color]::FromArgb(255, 248, 245, 240)
$panelTop = [System.Drawing.Color]::FromArgb(255, 34, 34, 42)
$panelBot = [System.Drawing.Color]::FromArgb(255, 11, 11, 15)
$water    = [System.Drawing.Color]::FromArgb(255, 234, 226, 214)

$jay   = [System.Drawing.Bitmap]::FromFile((Resolve-Path (Join-Path $assets "jay.png")))
$fanan = [System.Drawing.Bitmap]::FromFile((Resolve-Path (Join-Path $assets "fanan_logo.png")))
# The bird and the word, without the logo's empty margins
$jayCrop = New-Object System.Drawing.Rectangle 70, 262, 1120, 740

function New-Canvas([int]$w, [int]$h)
{
    $bmp = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode     = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.PixelOffsetMode   = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    return @($bmp, $g)
}

function Fill-Vertical($g, [System.Drawing.RectangleF]$r, $top, $bottom)
{
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush $r, $top, $bottom, 90.0
    $g.FillRectangle($br, $r)
    $br.Dispose()
}

function Draw-JayLogo($g, [float]$x, [float]$y, [float]$w)
{
    $h = $w * $jayCrop.Height / $jayCrop.Width
    $g.DrawImage($jay, (New-Object System.Drawing.RectangleF $x, $y, $w, $h), $jayCrop, [System.Drawing.GraphicsUnit]::Pixel)
}

function Draw-FananLogo($g, [float]$x, [float]$y, [float]$w)
{
    $h = $w * $fanan.Height / $fanan.Width
    $g.DrawImage($fanan, (New-Object System.Drawing.RectangleF $x, $y, $w, $h))
}

# A plucked note: a wave that rises fast and dies away; x0..x1 across, around the line y0
function Wave-Points([float]$x0, [float]$x1, [float]$y0, [float]$amp, [float]$cycles, [float]$step)
{
    $pts = New-Object System.Collections.Generic.List[System.Drawing.PointF]
    for ($x = $x0; $x -le $x1; $x += $step)
    {
        $t = ($x - $x0) / ($x1 - $x0)
        $env = [Math]::Min(1.0, $t * 9.0) * [Math]::Exp(-$t * 2.2)
        $y = $y0 - $amp * $env * [Math]::Sin($t * $cycles * 2 * [Math]::PI)
        $pts.Add((New-Object System.Drawing.PointF $x, $y))
    }
    return ,$pts.ToArray()
}

function Draw-Glow($g, $pts, $colour, [float]$width)
{
    foreach ($k in @(@(7, 18), @(4.5, 40), @(2.5, 90)))
    {
        $p = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb($k[1], $colour)), ($width + $k[0])
        $p.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
        $g.DrawCurve($p, $pts, 0.5)
        $p.Dispose()
    }
    $p = New-Object System.Drawing.Pen $colour, $width
    $p.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawCurve($p, $pts, 0.5)
    $p.Dispose()
}

# The sample points along a wave: thin stems from the line to the wave, a dot on each
function Draw-Samples($g, [float]$x0, [float]$x1, [float]$y0, [float]$amp, [float]$cycles, [float]$every, $stemColour, $dotColour, [float]$r)
{
    $stem = New-Object System.Drawing.Pen $stemColour, 1.0
    $dot  = New-Object System.Drawing.SolidBrush $dotColour
    $pts = Wave-Points $x0 $x1 $y0 $amp $cycles $every
    foreach ($p in $pts)
    {
        $g.DrawLine($stem, $p.X, $y0, $p.X, $p.Y)
        $g.FillEllipse($dot, $p.X - $r, $p.Y - $r, 2 * $r, 2 * $r)
    }
    $stem.Dispose(); $dot.Dispose()
}

# Jay's keyboard, its colours flipped: dark naturals, light sharps, with a lip that gives them depth
function Draw-Keyboard($g, [float]$x, [float]$y, [float]$w, [float]$h, [int]$whites, [int]$litKey)
{
    $kw = $w / $whites
    for ($i = 0; $i -lt $whites; $i++)
    {
        $r = New-Object System.Drawing.RectangleF ($x + $i * $kw + 0.5), $y, ($kw - 1.0), $h
        if ($i -eq $litKey) { Fill-Vertical $g $r $crimson $deepRed }
        else { Fill-Vertical $g $r ([System.Drawing.Color]::FromArgb(255, 46, 46, 56)) ([System.Drawing.Color]::FromArgb(255, 16, 16, 20)) }
        $lip = New-Object System.Drawing.RectangleF $r.X, ($y + $h - 4), $r.Width, 4
        $lipBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 64, 64, 76))
        if ($i -eq $litKey) { $lipBrush.Color = [System.Drawing.Color]::FromArgb(255, 235, 70, 80) }
        $g.FillRectangle($lipBrush, $lip); $lipBrush.Dispose()
        $hl = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(110, 255, 255, 255)), 1.0
        $g.DrawLine($hl, $r.X + 1, $y + 1, $r.Right - 1, $y + 1); $hl.Dispose()
    }
    $pattern = @(1, 1, 0, 1, 1, 1, 0)     # a sharp after C, D, F, G and A
    $bw = $kw * 0.6
    $bh = $h * 0.6
    for ($i = 0; $i -lt $whites - 1; $i++)
    {
        if ($pattern[$i % 7] -eq 0) { continue }
        $bx = $x + ($i + 1) * $kw - $bw / 2
        $shadow = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(120, 0, 0, 0))
        $g.FillRectangle($shadow, $bx + 1.5, $y, $bw, $bh + 2); $shadow.Dispose()
        $br = New-Object System.Drawing.RectangleF $bx, $y, $bw, $bh
        Fill-Vertical $g $br ([System.Drawing.Color]::FromArgb(255, 250, 247, 240)) ([System.Drawing.Color]::FromArgb(255, 196, 189, 176))
        $tip = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 160, 152, 140))
        $g.FillRectangle($tip, $bx, $y + $bh - 3, $bw, 3); $tip.Dispose()
    }
    $edge = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(255, 0, 0, 0)), 1.0
    $g.DrawRectangle($edge, $x, $y, $w - 0.5, $h); $edge.Dispose()
}

# ---------------------------------------------------------------- the welcome and finish pages
$c = New-Canvas 493 312; $dlg = $c[0]; $g = $c[1]
$g.Clear($paper)

# The light side: a faint sampled wave below the page's text
$wm = Wave-Points 176 490 262 30 5.5 3
$pen = New-Object System.Drawing.Pen $water, 2.0
$g.DrawCurve($pen, $wm, 0.5); $pen.Dispose()
Draw-Samples $g 176 490 262 30 5.5 12 ([System.Drawing.Color]::FromArgb(255, 238, 231, 220)) $water 2.2

# The panel
Fill-Vertical $g (New-Object System.Drawing.RectangleF 0, 0, 164, 312) $panelTop $panelBot

# The crest: white, its lower edge a swoop like the jay's crest, edged crimson and gold
$crest = New-Object System.Drawing.Drawing2D.GraphicsPath
$crest.AddLine(0, 0, 164, 0)
$crest.AddLine(164, 0, 164, 104)
$crest.AddBezier(164, 104, 118, 106, 62, 112, 0, 146)
$crest.CloseFigure()
$crestBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.RectangleF 0, 0, 164, 146), ([System.Drawing.Color]::White), $paper, 90.0
$g.FillPath($crestBrush, $crest); $crestBrush.Dispose()
$edgePath = New-Object System.Drawing.Drawing2D.GraphicsPath
$edgePath.AddBezier(164, 104, 118, 106, 62, 112, 0, 146)
$p = New-Object System.Drawing.Pen $crimson, 3.5
$g.DrawPath($p, $edgePath); $p.Dispose()
$m = New-Object System.Drawing.Drawing2D.Matrix; $m.Translate(0, 5)
$edgePath.Transform($m)
$p = New-Object System.Drawing.Pen $gold, 1.2
$g.DrawPath($p, $edgePath); $p.Dispose()

Draw-JayLogo $g 10 10 144

# Capture: a crimson note, glowing, with the gold points it is sampled at
Draw-Samples $g 12 152 186 24 3.2 8 ([System.Drawing.Color]::FromArgb(110, 222, 172, 30)) $gold 1.8
$wave = Wave-Points 12 152 186 24 3.2 1.5
Draw-Glow $g $wave $crimson 1.8

Draw-Keyboard $g 6 220 152 38 10 2

Draw-FananLogo $g 27 264 110

# The seam between the panel and the page: crimson into gold
$seam = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.RectangleF 164, 0, 2, 312), $crimson, $gold, 90.0
$g.FillRectangle($seam, 164, 0, 2, 312); $seam.Dispose()

$g.Dispose()

# ---------------------------------------------------------------- the inner pages' banner
$c = New-Canvas 493 58; $ban = $c[0]; $g = $c[1]
$g.Clear($paper)

$wm = Wave-Points 150 312 33 12 4 2
$pen = New-Object System.Drawing.Pen $water, 1.6
$g.DrawCurve($pen, $wm, 0.5); $pen.Dispose()

Draw-JayLogo $g 322 6 72

# The dark slanted end with Fanan's gold
$slant = New-Object System.Drawing.Drawing2D.GraphicsPath
$slant.AddPolygon(@((New-Object System.Drawing.PointF 418, 0), (New-Object System.Drawing.PointF 493, 0),
                    (New-Object System.Drawing.PointF 493, 58), (New-Object System.Drawing.PointF 400, 58)))
$sb = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.RectangleF 400, 0, 93, 58), $panelTop, $panelBot, 90.0
$g.FillPath($sb, $slant); $sb.Dispose()
$p = New-Object System.Drawing.Pen $crimson, 3.0
$g.DrawLine($p, 418, 0, 400, 58); $p.Dispose()
$p = New-Object System.Drawing.Pen $gold, 1.0
$g.DrawLine($p, 423, 0, 405, 58); $p.Dispose()
Draw-FananLogo $g 418 14 72

# A crimson-to-gold rule along the bottom
$rule = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.RectangleF 0, 56, 493, 2), $crimson, $gold, 0.0
$g.FillRectangle($rule, 0, 56, 493, 2); $rule.Dispose()

$g.Dispose()

$dlg.Save((Join-Path $here "JayDialog.bmp"), [System.Drawing.Imaging.ImageFormat]::Bmp)
$ban.Save((Join-Path $here "JayBanner.bmp"), [System.Drawing.Imaging.ImageFormat]::Bmp)
if ($PreviewDir -ne "")
{
    $dlg.Save((Join-Path $PreviewDir "JayDialog.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $ban.Save((Join-Path $PreviewDir "JayBanner.png"), [System.Drawing.Imaging.ImageFormat]::Png)
}
$dlg.Dispose(); $ban.Dispose(); $jay.Dispose(); $fanan.Dispose()
Write-Output "JayDialog.bmp and JayBanner.bmp written to $here"
