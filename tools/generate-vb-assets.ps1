param([string]$Destination,[string]$PreviewDirectory = '')
Add-Type -AssemblyName System.Drawing
function Save-Tga($Bitmap,[string]$Path) {
 $rect = [Drawing.Rectangle]::new(0,0,$Bitmap.Width,$Bitmap.Height)
 $lock = $Bitmap.LockBits($rect,[Drawing.Imaging.ImageLockMode]::ReadOnly,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
 try {
  $pixels = [byte[]]::new($Bitmap.Width*$Bitmap.Height*4)
  [Runtime.InteropServices.Marshal]::Copy($lock.Scan0,$pixels,0,$pixels.Length)
  $header = [byte[]]::new(18);$header[2]=2;$header[12]=$Bitmap.Width-band255;$header[13]=$Bitmap.Width-shr8;$header[14]=$Bitmap.Height-band255;$header[15]=$Bitmap.Height-shr8;$header[16]=32;$header[17]=40
  $stream=[IO.File]::Create($Path);try {$stream.Write($header,0,18);$stream.Write($pixels,0,$pixels.Length)}finally{$stream.Dispose()}
 } finally {$Bitmap.UnlockBits($lock)}
}
function Canvas([int]$Width,[int]$Height) {
 $b=[Drawing.Bitmap]::new($Width,$Height,[Drawing.Imaging.PixelFormat]::Format32bppArgb);$g=[Drawing.Graphics]::FromImage($b);$g.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::AntiAlias;$g.Clear([Drawing.Color]::Transparent);return @($b,$g)
}
# Draws brand_vb.tga only. pad_vb.tga is a photograph, made by
# tools/make-vb-pad-art.py (source and licence: assets/consoles/vb/NOTICE.txt).
$red=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(255,225,40,46));$dark=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(255,29,30,34))
$canvas=Canvas 80 60;$bitmap=$canvas[0];$graphics=$canvas[1];$pen=[Drawing.Pen]::new($red.Color,5)
$graphics.FillRectangle($dark,7,13,66,35);$graphics.DrawRectangle($pen,8,14,27,33);$graphics.DrawRectangle($pen,45,14,27,33);$graphics.DrawLine($pen,34,30,46,30);$graphics.DrawLine($pen,27,8,53,8)
if ($PreviewDirectory) {$bitmap.Save((Join-Path $PreviewDirectory 'brand-vb-preview.png'),[Drawing.Imaging.ImageFormat]::Png)}
Save-Tga $bitmap (Join-Path $Destination 'brand_vb.tga');$graphics.Dispose();$bitmap.Dispose()
