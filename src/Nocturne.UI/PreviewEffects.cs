using System.Runtime.InteropServices;

namespace Nocturne;

// Same ordering as the native desktop: protected vignette, then whole-desktop
// Gaussian. Never punch sharp icon holes over an already blurred image.
// 像素合成已收敛到共享渲染核心 Nocturne.Core.dll（与后台同一份头文件实现）；
// 本类只剩参数解析与调用，托管像素循环已删除。
internal static class PreviewEffects
{
    [StructLayout(LayoutKind.Sequential)]
    private struct CoreVignetteParams
    {
        public double Opacity, Radius, Feather, Shape, CenterX, CenterY;
        public int Curve, Tint, CustomTint, DarkenIcons;
        public byte CustomR, CustomG, CustomB;
    }

    [DllImport("Nocturne.Core.dll", CallingConvention = CallingConvention.Cdecl, EntryPoint = "core_compose")]
    private static extern int CoreCompose(byte[] source, byte[] icons, int width, int height,
        ref CoreVignetteParams parameters, byte[] destination);

    // 与原生 vignette_curve.h 逐项对应，黄金值由双方测试共同锁定。
    // 仅作为契约基准保留；真实预览像素走 CoreCompose。
    internal static double Factor(VignetteCurve curve, double t) => curve switch
    {
        VignetteCurve.Linear => t,
        VignetteCurve.Cosine => (1 - Math.Cos(Math.PI * t)) / 2,
        VignetteCurve.Gaussian => (1 - Math.Exp(-3 * t * t)) / (1 - Math.Exp(-3)),
        VignetteCurve.Exponential => (Math.Exp(3 * t) - 1) / (Math.Exp(3) - 1),
        _ => t * t * (3 - 2 * t)
    };

    internal static (int, int, int) ParseTint(string? hex, int legacy)
    {
        if (!string.IsNullOrEmpty(hex))
        {
            string text = hex.StartsWith('#') ? hex[1..] : hex;
            if (text.Length == 6 && int.TryParse(text, System.Globalization.NumberStyles.HexNumber,
                    System.Globalization.CultureInfo.InvariantCulture, out int value))
                return ((value >> 16) & 255, (value >> 8) & 255, value & 255);
        }
        return legacy switch { 1 => (14, 22, 40), 2 => (27, 18, 16), _ => (0, 0, 0) };
    }

    internal static byte[] Draw(byte[] source, byte[] icons, int width, int height,
        Settings settings, double sigma, byte[] destination)
    {
        if (width < 1 || height < 1 || source.Length != checked(width * height * 4) ||
            destination.Length != source.Length || icons.Length != width * height)
            throw new ArgumentException("预览尺寸不正确。");
        (int red, int green, int blue) = ParseTint(settings.TintColor, settings.Tint);
        var parameters = new CoreVignetteParams
        {
            Opacity = settings.Opacity, Radius = settings.Radius, Feather = settings.Feather,
            Shape = settings.Shape, CenterX = settings.CenterX, CenterY = settings.CenterY,
            Curve = (int)settings.Curve, Tint = 0, CustomTint = 1,
            DarkenIcons = settings.DarkenIcons ? 1 : 0,
            CustomR = (byte)red, CustomG = (byte)green, CustomB = (byte)blue
        };
        if (CoreCompose(source, icons, width, height, ref parameters, destination) != 0)
            throw new InvalidOperationException("共享渲染核心参数校验失败。");
        return sigma > 0 ? PreviewBlur.Apply(destination, width, height, sigma) : destination;
    }
}
