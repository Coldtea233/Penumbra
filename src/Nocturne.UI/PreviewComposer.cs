using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using System.Runtime.InteropServices.WindowsRuntime;

namespace Nocturne;

// 预览合成器：持有预览位图与色调缓存状态。缓存键（饱和度/含图标/壁纸状态）
// 变化时由 MainWindow 显式失效，缓存复用规则与原实现逐行为一致。
internal sealed class PreviewComposer
{
    private WriteableBitmap? bitmap;
    private byte[]? pixels;
    private byte[]? colorCache;
    private double colorSaturation = -1;
    private bool colorDarkenIcons;

    private readonly Microsoft.UI.Xaml.Controls.Canvas canvas;

    internal PreviewComposer(Microsoft.UI.Xaml.Controls.Canvas canvas) => this.canvas = canvas;

    internal void InvalidateColor()
    {
        colorCache = null;
        colorSaturation = -1;
        colorDarkenIcons = false;
    }

    // 壁纸快照更换后位图尺寸可能变化，全部缓存作废。
    internal void ResetSnapshot()
    {
        bitmap = null;
        pixels = null;
        InvalidateColor();
    }

    // 预览是对壁纸快照的静态重绘：降饱和不依赖 Wallpaper Engine 是否运行。
    internal void Draw(DesktopSnapshot snapshot, Settings settings, double sigma)
    {
        int width = snapshot.Width, height = snapshot.Height;
        if (bitmap is null || pixels is null || pixels.Length != width * height * 4)
        {
            bitmap = new WriteableBitmap(width, height);
            pixels = new byte[width * height * 4];
            canvas.Background = new Microsoft.UI.Xaml.Media.ImageBrush
                { ImageSource = bitmap, Stretch = Stretch.Uniform };
        }
        var destination = pixels;
        byte[] source = snapshot.Pixels;
        if (settings.SaturationEnabled)
        {
            if (colorCache is null || colorSaturation != settings.Saturation || colorDarkenIcons != settings.DarkenIcons)
            {
                colorCache = PreviewColor.Apply(source, snapshot.Icons, settings.Saturation, settings.DarkenIcons);
                colorSaturation = settings.Saturation;
                colorDarkenIcons = settings.DarkenIcons;
            }
            source = colorCache;
        }
        destination = PreviewEffects.Draw(source, snapshot.Icons, width, height, settings, sigma, destination);
        using (var stream = bitmap.PixelBuffer.AsStream())
        {
            stream.Position = 0;
            stream.Write(destination);
        }
        bitmap.Invalidate();
    }
}
