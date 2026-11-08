[CmdletBinding()]
param(
    [ValidateSet('reproduce', 'freeze')][string]$Phase = 'reproduce',
    [string]$OutputRoot = ''
)

# Annotation preparation only. This tool never reads detector or OCR outputs.
$ErrorActionPreference = 'Stop'
$projectRoot = [System.IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$sourceRoot = Join-Path $projectRoot 'build/source-fidelity/fixtures'
$allowedRoot = [System.IO.Path]::GetFullPath((Join-Path $projectRoot 'build/ocr-ink-audit'))
if ($OutputRoot -eq '') { $OutputRoot = $allowedRoot }
$OutputRoot = [System.IO.Path]::GetFullPath($OutputRoot)
if ($OutputRoot -ne $allowedRoot -and -not $OutputRoot.StartsWith($allowedRoot + [System.IO.Path]::DirectorySeparatorChar, [System.StringComparison]::OrdinalIgnoreCase)) { throw 'output_outside_audit_root' }
$rendererSha = 'bcb98a4a5c6e46823e1209f3aac4183958b7d9ba466e968337cfd0e990a44381'
$metadataSha = 'e065c93a6459314309acef56beef5c421c1f680b7b09afa192145fd3cbe86a3f'
function Get-Sha([string]$Path) { return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }
function Write-Json([string]$Path, $Value) {
    [System.IO.File]::WriteAllText($Path, (($Value | ConvertTo-Json -Depth 20) + "`n"), (New-Object System.Text.UTF8Encoding($false)))
}
if ((Get-Sha (Join-Path $sourceRoot 'generate.ps1')) -ne $rendererSha) { throw 'renderer_hash_mismatch' }
if ((Get-Sha (Join-Path $sourceRoot 'rendering-metadata.json')) -ne $metadataSha) { throw 'metadata_hash_mismatch' }
$metadata = Get-Content -LiteralPath (Join-Path $sourceRoot 'rendering-metadata.json') -Raw | ConvertFrom-Json
if ($metadata.Count -ne 12 -or @($metadata | Where-Object { $_.split -notin @('development','prospective') }).Count -ne 0) { throw 'unexpected_fixture_set' }
$manifests = @('development-manifest.json', 'sealed-holdout-manifest.json')
$expected = @{}
foreach ($name in $manifests) {
    $manifest = Get-Content -LiteralPath (Join-Path $sourceRoot $name) -Raw | ConvertFrom-Json
    foreach ($case in $manifest.cases) {
        if ($expected.ContainsKey($case.id)) { throw 'duplicate_fixture' }
        $expected[$case.id] = $case
    }
}
if ($expected.Count -ne 12) { throw 'unexpected_manifest_set' }
if ($Phase -eq 'reproduce') {
    if (Test-Path -LiteralPath $OutputRoot) { throw 'output_already_exists' }
    [System.IO.Directory]::CreateDirectory($OutputRoot) | Out-Null
    $reproductionRoot = Join-Path $OutputRoot 'reproduction'
    [System.IO.Directory]::CreateDirectory($reproductionRoot) | Out-Null
    $copyPath = Join-Path $reproductionRoot 'generate.ps1'
    [System.IO.File]::Copy((Join-Path $sourceRoot 'generate.ps1'), $copyPath, $false)
    # The exact original renderer executes only in this new directory. It has no
    # imports, prediction access, process launches, network or live media input.
    & $copyPath | Out-Null
    $records = @()
    foreach ($row in $metadata) {
        $relative = $row.split + '/' + $row.id + '.bmp'
        $original = Join-Path $sourceRoot $relative
        $recreated = Join-Path $reproductionRoot $relative
        $originalSha = Get-Sha $original
        $recreatedSha = Get-Sha $recreated
        if ($originalSha -ne $expected[$row.id].image_sha256 -or $originalSha -ne $recreatedSha) { throw 'full_bmp_reproduction_mismatch' }
        $refRelative = $row.split + '/' + $row.id + '.ref.txt'
        if ((Get-Sha (Join-Path $sourceRoot $refRelative)) -ne $expected[$row.id].reference_sha256 -or (Get-Sha (Join-Path $reproductionRoot $refRelative)) -ne $expected[$row.id].reference_sha256) { throw 'reference_reproduction_mismatch' }
        $records += [ordered]@{id=$row.id; image_path=$relative; image_sha256=$originalSha; full_bmp_bytes_equal=$true; reference_sha256=$expected[$row.id].reference_sha256}
    }
    Write-Json (Join-Path $OutputRoot 'reproduction.json') ([ordered]@{
        schema_version=1; evidence='exposed_synthetic_renderer_reproduction_only'; renderer_sha256=$rendererSha;
        metadata_sha256=$metadataSha; cases=$records; model_artifacts_accessed=$false;
        note='Full serialized original BMP hashes match. No detector, recognized output, model import or inference access.'
    })
    Write-Output 'reproduced_full_bmp=12/12 references=12/12 model_artifacts_accessed=false'
    exit
}
$contractPath = Join-Path $projectRoot 'docs/text-detector-ink-audit-plan.md'
$reproductionPath = Join-Path $OutputRoot 'reproduction.json'
if (-not (Test-Path -LiteralPath $reproductionPath)) { throw 'reproduction_required' }
$reproduction = Get-Content -LiteralPath $reproductionPath -Raw | ConvertFrom-Json
if ($reproduction.renderer_sha256 -ne $rendererSha -or $reproduction.metadata_sha256 -ne $metadataSha -or $reproduction.cases.Count -ne 12) { throw 'invalid_reproduction' }
foreach ($row in $metadata) {
    $case = $expected[$row.id]
    foreach ($base in @($sourceRoot, (Join-Path $OutputRoot 'reproduction'))) {
        if ((Get-Sha (Join-Path $base $case.image_path)) -ne $case.image_sha256 -or (Get-Sha (Join-Path $base $case.reference_path)) -ne $case.reference_sha256) { throw 'reproduction_changed' }
    }
}
$maskRoot = Join-Path $OutputRoot 'support'
if (Test-Path -LiteralPath $maskRoot) { throw 'support_already_exists' }
# This cohort is declared before rendering and before any model-output access.
$primaryIds = @('dev_outline_one', 'dev_outline_two', 'hold_outline_one')
$cohort = @($metadata | Where-Object { $_.line_count -gt 0 } | ForEach-Object { [ordered]@{id=$_.id; line_count=$_.line_count; primary=($_.id -in $primaryIds)} })
# Ordered dictionaries expose keys through indexing, not adapted properties in
# Measure-Object on every supported PowerShell host.
$cohortLineCount = 0
foreach ($entry in $cohort) { $cohortLineCount += [int]$entry['line_count'] }
if ($cohort.Count -ne 9 -or $cohortLineCount -ne 14) { throw 'unexpected_positive_cohort' }
Write-Json (Join-Path $OutputRoot 'cohort-declaration.json') ([ordered]@{primary_case_ids=$primaryIds; primary_line_count=4; secondary='all_nine_existing_exposed_positive_fixtures'; total_line_count=14; cases=$cohort; predictions_accessed=$false})
[System.IO.Directory]::CreateDirectory($maskRoot) | Out-Null
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class InkSupportBytes {
    public static byte[] Export(Bitmap bitmap) {
        var rect = new Rectangle(0, 0, bitmap.Width, bitmap.Height);
        var data = bitmap.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        try {
            var result = new byte[bitmap.Width * bitmap.Height];
            var row = new byte[bitmap.Width * 4];
            for (int y = 0; y < bitmap.Height; ++y) {
                Marshal.Copy(IntPtr.Add(data.Scan0, y * data.Stride), row, 0, row.Length);
                for (int x = 0; x < bitmap.Width; ++x) {
                    int offset = x * 4;
                    result[y * bitmap.Width + x] = (byte)((row[offset] != 0 || row[offset + 1] != 0 || row[offset + 2] != 0) ? 1 : 0);
                }
            }
            return result;
        } finally { bitmap.UnlockBits(data); }
    }
}
'@ -ReferencedAssemblies System.Drawing
$format = [System.Drawing.StringFormat]::GenericTypographic.Clone()
$format.FormatFlags = $format.FormatFlags -bor [System.Drawing.StringFormatFlags]::NoClip
$fontFiles = @{ 'Arial'='arial.ttf'; 'Segoe UI'='segoeui.ttf'; 'Verdana'='verdana.ttf' }
$fontRecords = @()
foreach ($fontName in @('Arial','Segoe UI','Verdana')) {
    $fontPath = Join-Path ([System.Environment]::GetFolderPath('Fonts')) $fontFiles[$fontName]
    if (-not (Test-Path -LiteralPath $fontPath)) { throw 'font_file_identity_unavailable' }
    $fontRecords += [ordered]@{family=$fontName; regular_file=$fontFiles[$fontName]; file_sha256=(Get-Sha $fontPath); association='Windows standard regular filename; GDI+ resolution checked by Font.Name; no private-font override'}
}
$lines = @()
try {
    foreach ($row in $metadata) {
        if ($row.line_count -eq 0) { continue }
        $case = $expected[$row.id]
        $reference = [System.IO.File]::ReadAllText((Join-Path $sourceRoot $case.reference_path), [System.Text.Encoding]::UTF8)
        $textLines = $reference.Split([char]10)
        if ($textLines.Count -ne $row.line_count -or $reference.Contains("`r")) { throw 'reference_line_layout_mismatch' }
        $font = New-Object System.Drawing.Font($row.font, $row.font_size_pixels, ([System.Drawing.FontStyle]::Regular), ([System.Drawing.GraphicsUnit]::Pixel))
        if ($font.Name -ne $row.font) { throw 'font_substitution' }
        try {
            $maximumWidth = 0.0
            $maximumHeight = 0.0
            for ($lineIndex=0; $lineIndex -lt $textLines.Count; $lineIndex++) {
                $image = New-Object System.Drawing.Bitmap(1920, 1080, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb))
                $graphics = [System.Drawing.Graphics]::FromImage($image)
                try {
                    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::None
                    $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
                    $graphics.Clear([System.Drawing.Color]::Black)
                    $size = $graphics.MeasureString($textLines[$lineIndex], $font, 1100, $format)
                    $maximumWidth = [Math]::Max($maximumWidth, $size.Width)
                    $maximumHeight = [Math]::Max($maximumHeight, $size.Height)
                    $textX = [single](960 - $size.Width/2)
                    $textY = [single](@($row.text_y_pixels)[$lineIndex])
                    if ($row.style -eq 'outline_bright') {
                        for ($strokeY=-2; $strokeY -le 2; $strokeY++) {
                            for ($strokeX=-2; $strokeX -le 2; $strokeX++) {
                                if ($strokeX*$strokeX + $strokeY*$strokeY -le 5) {
                                    $graphics.DrawString($textLines[$lineIndex], $font, [System.Drawing.Brushes]::White, [single]($textX+$strokeX), [single]($textY+$strokeY), $format)
                                }
                            }
                        }
                    }
                    $graphics.DrawString($textLines[$lineIndex], $font, [System.Drawing.Brushes]::White, $textX, $textY, $format)
                    $stem = $row.id + '.line-' + $lineIndex
                    $probePath = Join-Path $maskRoot ($stem + '.bmp')
                    $maskPath = Join-Path $maskRoot ($stem + '.bin')
                    $image.Save($probePath, [System.Drawing.Imaging.ImageFormat]::Bmp)
                    $bytes = [InkSupportBytes]::Export($image)
                    [System.IO.File]::WriteAllBytes($maskPath, $bytes)
                    $lines += [ordered]@{
                        id=$row.id; line_index=$lineIndex; primary=($row.id -in $primaryIds); style=$row.style;
                        source_image_sha256=$case.image_sha256; reference_sha256=$case.reference_sha256;
                        text_origin_float32=@($textX,$textY); measured_size_float32=@($size.Width,$size.Height);
                        font=$font.Name; font_size_pixels=$font.Size; font_style=$font.Style.ToString(); font_unit=$font.Unit.ToString();
                        mask_path=('support/' + $stem + '.bin'); mask_sha256=(Get-Sha $maskPath);
                        probe_path=('support/' + $stem + '.bmp'); probe_sha256=(Get-Sha $probePath);
                        settings=[ordered]@{
                            width=1920; height=1080; dpi=@($image.HorizontalResolution,$image.VerticalResolution);
                            pixel_format=$image.PixelFormat.ToString(); smoothing_mode=$graphics.SmoothingMode.ToString();
                            text_rendering_hint=$graphics.TextRenderingHint.ToString(); compositing_mode=$graphics.CompositingMode.ToString();
                            compositing_quality=$graphics.CompositingQuality.ToString(); pixel_offset_mode=$graphics.PixelOffsetMode.ToString();
                            interpolation_mode=$graphics.InterpolationMode.ToString(); text_contrast=$graphics.TextContrast;
                            transform=@($graphics.Transform.Elements); clip_bounds=@($graphics.ClipBounds.X,$graphics.ClipBounds.Y,$graphics.ClipBounds.Width,$graphics.ClipBounds.Height);
                            page_unit=$graphics.PageUnit.ToString(); page_scale=$graphics.PageScale; string_format_flags=[int]$format.FormatFlags;
                            measure_layout_width=1100; background='opaque_black'; text_brush='opaque_white'; backplate_replayed=$false
                        }
                    }
                } finally { $graphics.Dispose(); $image.Dispose() }
            }
            if ($maximumWidth -ne $row.maximum_measured_line_width -or $maximumHeight -ne $row.maximum_measured_line_height) { throw 'remeasured_extent_mismatch' }
        } finally { $font.Dispose() }
    }
} finally { $format.Dispose() }
$gdiplusPath = Join-Path ([System.Environment]::GetFolderPath('System')) 'gdiplus.dll'
Write-Json (Join-Path $OutputRoot 'support-manifest.json') ([ordered]@{
    schema_version=1; evidence='independent_exposed_synthetic_declared_raster_support'; predictions_accessed=$false;
    renderer_sha256=$rendererSha; metadata_sha256=$metadataSha; reproduction_sha256=(Get-Sha $reproductionPath);
    contract_sha256=(Get-Sha $contractPath); cohort_declaration_sha256=(Get-Sha (Join-Path $OutputRoot 'cohort-declaration.json'));
    source_manifest_sha256=@($manifests | ForEach-Object { [ordered]@{name=$_; sha256=(Get-Sha (Join-Path $sourceRoot $_))} });
    exporter_sha256=(Get-Sha $PSCommandPath); verifier_sha256=(Get-Sha (Join-Path $PSScriptRoot 'ocr_ink_support_audit.py'));
    mask_encoding='one unsigned byte per pixel, values 0 or 1, full-frame row-major, x fastest, top row first';
    support_predicate='probe RGB any channel > 0; ignore alpha; no threshold/filter/morphology';
    width=1920; height=1080; roi=@(384,810,1152,141); coordinate_space='original_full_frame_integer_array_indices';
    primary_line_count=4; secondary_all_positive_line_count=14; font_files=$fontRecords;
    host=[ordered]@{os_version=[System.Environment]::OSVersion.VersionString; runtime=[System.Environment]::Version.ToString(); powershell=$PSVersionTable.PSVersion.ToString(); drawing_assembly=[System.Drawing.Bitmap].Assembly.FullName; gdiplus_sha256=(Get-Sha $gdiplusPath)};
    lines=$lines
})
Write-Output ('support_exported_lines=' + $lines.Count + ' primary_lines=4 predictions_accessed=false; run Python verify-freeze next')
