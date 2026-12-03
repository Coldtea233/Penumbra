namespace Nocturne;

// 预设文件使用 tie:data 文本格式。语法依据 tie 语言规范第 17.1 节：
// 正文是 tie 表字面量，键为带引号字符串，键后是冒号；等号只用于可选表名。
// 这里只读写本程序产生的扁平标量预设，遇到不确定结构一律报错，不静默猜测。
internal static class PresetData
{
    internal const string Header = "type tie<data>";

    internal static string Export(Settings settings, string name)
    {
        string text = Header + "\n[\n";
        text += "    \"kind\": \"penumbra-preset\",\n";
        text += "    \"name\": " + Quote(name) + ",\n";
        text += "    \"opacity\": " + Number(settings.Opacity) + ",\n";
        text += "    \"radius\": " + Number(settings.Radius) + ",\n";
        text += "    \"feather\": " + Number(settings.Feather) + ",\n";
        text += "    \"shape\": " + Number(settings.Shape) + ",\n";
        text += "    \"centerX\": " + Number(settings.CenterX) + ",\n";
        text += "    \"centerY\": " + Number(settings.CenterY) + ",\n";
        text += "    \"tint\": " + (int)settings.Tint + ",\n";
        text += "    \"tintColor\": " + Quote(settings.TintColor ?? string.Empty) + ",\n";
        text += "    \"vignetteCurve\": " + (int)settings.Curve + ",\n";
        text += "    \"primaryOnly\": " + (settings.PrimaryOnly ? "1" : "0") + ",\n";
        text += "    \"darkenIcons\": " + (settings.DarkenIcons ? "1" : "0") + ",\n";
        text += "    \"focusOnly\": " + (settings.FocusOnly ? "1" : "0") + ",\n";
        text += "    \"blurEnabled\": " + (settings.BlurEnabled ? "1" : "0") + ",\n";
        text += "    \"blurRadius\": " + Number(settings.BlurRadius) + ",\n";
        text += "    \"blurRenderRate\": " + (int)settings.BlurRenderRate + ",\n";
        text += "    \"saturationEnabled\": " + (settings.SaturationEnabled ? "1" : "0") + ",\n";
        text += "    \"saturation\": " + Number(settings.Saturation) + ",\n";
        text += "    \"vignetteSpeed\": " + (int)settings.VignetteSpeed + ",\n";
        text += "    \"vignetteFastMs\": " + settings.AnimationDurations.Fast + ",\n";
        text += "    \"vignetteBalancedMs\": " + settings.AnimationDurations.Balanced + ",\n";
        text += "    \"vignetteElegantMs\": " + settings.AnimationDurations.Elegant + ",\n";
        text += "    \"performanceTier\": " + (int)settings.Tier + ",\n";
        text += "    \"ruleMode\": " + (int)settings.RuleMode + ",\n";
        text += "    \"ruleApps\": " + Quote(Settings.NormalizeApps(settings.RuleApps)) + ",\n";
        text += "    \"hotkeyPause\": " + Quote(settings.HotkeyPause) + ",\n";
        return text + "]\n";
    }

    internal static (Settings Settings, string Name) Import(string text)
    {
        var reader = new Reader(text);
        var values = reader.ReadRoot();
        if (!values.TryGetValue("kind", out string? kind) || kind != "penumbra-preset")
            throw new FormatException("不是 Penumbra 预设文件。");
        string name = values.TryGetValue("name", out string? parsedName) ? parsedName : "未命名预设";
        string[] lines = values.Select(pair => pair.Key + "=" + pair.Value).ToArray();
        return (Settings.Parse(lines), name);
    }

    private static string Number(double value) =>
        value.ToString("R", System.Globalization.CultureInfo.InvariantCulture);

    private static string Quote(string value)
    {
        string text = "\"";
        foreach (char c in value)
        {
            switch (c)
            {
                case '"': text += "\\\""; break;
                case '\\': text += "\\\\"; break;
                case '\n': text += "\\n"; break;
                case '\t': text += "\\t"; break;
                case '\r': text += "\\r"; break;
                case '\0': text += "\\0"; break;
                case '\b': text += "\\b"; break;
                case '\f': text += "\\f"; break;
                default:
                    if (c < 0x20) text += "\\u" + ((int)c).ToString("X4");
                    else text += c;
                    break;
            }
        }
        return text + "\"";
    }

    private sealed class Reader
    {
        private readonly string source;
        private int position;
        internal Reader(string text) { source = text; }

        internal Dictionary<string, string> ReadRoot()
        {
            if (source.StartsWith(Header, StringComparison.Ordinal))
            {
                int newline = source.IndexOf('\n');
                position = newline < 0 ? source.Length : newline + 1;
            }
            Skip();
            if (Take() != '[') throw new FormatException("预设必须以表字面量 [ ... ] 开始。");
            var values = new Dictionary<string, string>(StringComparer.Ordinal);
            while (true)
            {
                Skip();
                char c = Peek();
                if (c == ']') { position++; break; }
                if (c == ',') { position++; continue; }
                if (c != '"') throw new FormatException("预设条目必须是带引号的键。");
                string key = ReadString();
                Skip();
                if (Take() != ':') throw new FormatException("键 \"" + key + "\" 后缺少冒号。");
                values[key] = ReadScalar();
                Skip();
                if (Peek() == ',') position++;
            }
            Skip();
            if (position != source.Length) throw new FormatException("预设根值后有额外内容。");
            return values;
        }

        private string ReadScalar()
        {
            Skip();
            if (Peek() == '"') return ReadString();
            int start = position;
            while (position < source.Length)
            {
                char c = source[position];
                if (char.IsWhiteSpace(c) || c == ',' || c == ']' || c == '/') break;
                position++;
            }
            if (start == position) throw new FormatException("缺少值。");
            string token = source[start..position];
            if (token is "true" or "false") return token == "true" ? "1" : "0";
            if (!double.TryParse(token, System.Globalization.NumberStyles.Float,
                    System.Globalization.CultureInfo.InvariantCulture, out double number) || !double.IsFinite(number))
                throw new FormatException("非法数值：" + token);
            return number.ToString("R", System.Globalization.CultureInfo.InvariantCulture);
        }

        private string ReadString()
        {
            position++; // opening quote
            string text = "";
            while (true)
            {
                if (position >= source.Length) throw new FormatException("字符串未闭合。");
                char c = source[position++];
                if (c == '"') return text;
                if (c < 0x20) throw new FormatException("字符串含未转义的控制字符。");
                if (c != '\\') { text += c; continue; }
                if (position >= source.Length) throw new FormatException("转义未闭合。");
                char escape = source[position++];
                text += escape switch
                {
                    '"' => '"', '\\' => '\\', 'n' => '\n', 't' => '\t', 'r' => '\r',
                    '0' => '\0', 'b' => '\b', 'f' => '\f',
                    'u' => ReadUnicode(),
                    _ => throw new FormatException("未知转义：" + escape)
                };
            }
        }

        private char ReadUnicode()
        {
            if (position + 4 > source.Length) throw new FormatException("\\u 转义不完整。");
            string digits = source.Substring(position, 4);
            if (!int.TryParse(digits, System.Globalization.NumberStyles.HexNumber,
                    System.Globalization.CultureInfo.InvariantCulture, out int value))
                throw new FormatException("\\u 转义非法。");
            position += 4;
            return (char)value;
        }

        private char Peek() => position < source.Length ? source[position] : '\0';

        private char Take()
        {
            if (position >= source.Length) throw new FormatException("预设意外结束。");
            return source[position++];
        }

        private void Skip()
        {
            while (position < source.Length)
            {
                char c = source[position];
                if (char.IsWhiteSpace(c)) { position++; continue; }
                if (c == '/' && position + 1 < source.Length && source[position + 1] == '/')
                {
                    while (position < source.Length && source[position] != '\n') position++;
                    continue;
                }
                break;
            }
        }
    }
}
