# Original artwork in a 256-unit square. Use the same curves for SVG and Windows icons.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$shapes=@(
  '151B38 M 70 8 L 186 8 C 226 8 248 30 248 70 L 248 186 C 248 226 226 248 186 248 L 70 248 C 30 248 8 226 8 186 L 8 70 C 8 30 30 8 70 8 Z'
  '31DAD1 M 49 67 C 42 58 47 48 58 48 L 82 48 C 94 48 100 52 107 61 L 142 106 L 112 143 Z'
  'FFB545 M 207 67 C 214 58 209 48 198 48 L 174 48 C 162 48 156 52 149 61 L 130 85 L 160 123 Z'
  'FF627C M 207 189 C 214 198 209 208 198 208 L 174 208 C 162 208 156 204 149 195 L 114 150 L 144 113 Z'
  '8884FF M 49 189 C 42 198 47 208 58 208 L 82 208 C 94 208 100 204 107 195 L 126 171 L 96 133 Z'
)
$svg='<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">'
$paths=foreach($shape in $shapes){
    $color,$d=$shape.Split(' ',2)
    $svg+='<path fill="#'+$color+'" d="'+$d+'"/>'
    $p=[Drawing.Drawing2D.GraphicsPath]::new()
    $a=$d.Split(' ')
    $x=$y=0
    for($i=0;$i -lt $a.Length;){
        $op=$a[$i++]
        if($op -eq 'Z'){ $p.CloseFigure();break }
        $u=[int]$a[$i++];$v=[int]$a[$i++]
        if($op -eq 'L'){$p.AddLine($x,$y,$u,$v)}
        if($op -eq 'C'){
            $s=[int]$a[$i++];$t=[int]$a[$i++];$r=[int]$a[$i++];$b=[int]$a[$i++]
            $p.AddBezier($x,$y,$u,$v,$s,$t,$r,$b);$u=$r;$v=$b
        }
        $x=$u;$y=$v
    }
    [pscustomobject]@{Path=$p;Brush=[Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml("#$color"))}
}
[IO.File]::WriteAllText("$PSScriptRoot/taskviewx.svg",$svg+'</svg>')
$sizes=16,20,24,32,40,48,64,96,128,256
$writer=[IO.BinaryWriter]::new([IO.File]::Create("$PSScriptRoot/taskviewx.ico"))
try{
    $writer.Write([uint16]0);$writer.Write([uint16]1);$writer.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    $images=foreach($size in $sizes){
        $bitmap=[Drawing.Bitmap]::new($size,$size)
        $g=[Drawing.Graphics]::FromImage($bitmap)
        $g.SmoothingMode='AntiAlias';$g.PixelOffsetMode='Half';$g.ScaleTransform($size/256,$size/256)
        foreach($item in $paths){$g.FillPath($item.Brush,$item.Path)}
        $g.Dispose()
        $stream=[IO.MemoryStream]::new()
        $bitmap.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
        if($size -eq 256){[IO.File]::WriteAllBytes("$PSScriptRoot/taskviewx.png",$stream.ToArray())}
        $bitmap.Dispose()
        $writer.Write([byte]($size%256));$writer.Write([byte]($size%256));$writer.Write([uint16]0)
        $writer.Write([uint16]1);$writer.Write([uint16]32);$writer.Write([int]$stream.Length);$writer.Write([int]$offset)
        $offset+=$stream.Length
        $stream
    }
    foreach($im in $images){$writer.Write($im.ToArray());$im.Dispose()}
}finally{$writer.Dispose();foreach($item in $paths){$item.Brush.Dispose();$item.Path.Dispose()}}
