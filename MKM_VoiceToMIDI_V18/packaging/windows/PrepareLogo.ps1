param(
    [string]$LogoPath = (Join-Path $PSScriptRoot "..\..\logo.jpg"),
    [string]$OutputPath = (Join-Path $PSScriptRoot "..\..\logo.ico")
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$source = [System.Drawing.Image]::FromFile((Resolve-Path $LogoPath))
try {
    $size = 256
    $bitmap = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.Clear([System.Drawing.Color]::Transparent)
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $scale = [Math]::Min($size / $source.Width, $size / $source.Height)
            $width = [int]($source.Width * $scale)
            $height = [int]($source.Height * $scale)
            $x = [int](($size - $width) / 2)
            $y = [int](($size - $height) / 2)
            $graphics.DrawImage($source, $x, $y, $width, $height)
        } finally { $graphics.Dispose() }
        $icon = [System.Drawing.Icon]::FromHandle($bitmap.GetHicon())
        try {
            $stream = [System.IO.File]::Create($OutputPath)
            try { $icon.Save($stream) } finally { $stream.Dispose() }
        } finally { $icon.Dispose() }
    } finally { $bitmap.Dispose() }
} finally { $source.Dispose() }
Write-Host "Created MKM application icon: $OutputPath"
