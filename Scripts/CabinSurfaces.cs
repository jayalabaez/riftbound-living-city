// Original tileable material sources for the Voyager flight deck.
// No system graphics library, image inputs, fonts or mutable random generator.
using System;
using System.IO;

public static class CabinSurfaces
{
    const int Size = 512;
    enum Surface { Ceramic, Graphite, Leather, Metal }

    static byte Quantize(double channel)
    {
        return (byte)Math.Round(Math.Min(1, Math.Max(0, channel)) * 255);
    }

    static double Hash(int x, int y, int seed)
    {
        unchecked
        {
            uint a = (uint)(x * 0xa2c2a1dbu + y * 0x8da6b343u + seed * 0x1b56c4e9u);
            a = (a ^ (a >> 16)) * 0x7feb352d;
            a = (a ^ (a >> 15)) * 0x846ca68b;
            return (a ^ (a >> 16)) / 4294967296.0;
        }
    }

    static double Smooth(double x) { return x * x * (3 - 2 * x); }
    static double Lerp(double a, double b, double t) { return a + (b - a) * t; }
    static double Bell(double d) { return Math.Exp(-d * d); }
    static double Phase(double x) { return x - Math.Floor(x + .5); }

    // Periodic value noise with independent grain directions. Counts are
    // powers of two, including on the long axis of the brushed aluminium.
    static double Noise(double u, double v, int nx, int ny, int seed)
    {
        double x = u * nx, y = v * ny;
        int i = (int)Math.Floor(x), j = (int)Math.Floor(y);
        double sx = Smooth(x - i), sy = Smooth(y - j);
        int a = i & (nx - 1), b = (i + 1) & (nx - 1);
        int c = j & (ny - 1), d = (j + 1) & (ny - 1);
        return Lerp(Lerp(Hash(a, c, seed), Hash(b, c, seed), sx),
                    Lerp(Hash(a, d, seed), Hash(b, d, seed), sx), sy) - .5;
    }

    // Distance between the two nearest skin cells. The dark creases vary
    // in width like the pressed grain on a leather seat bolster.
    static double Grain(double x, double y)
    {
        int ix = (int)Math.Floor(x), iy = (int)Math.Floor(y);
        double first = 9, second = 9;
        for (int j = iy - 1; j <= iy + 1; ++j)
        for (int i = ix - 1; i <= ix + 1; ++i)
        {
            double dx = i + .07 + .86 * Hash(i & 127, j & 63, 2) - x;
            double dy = j + .07 + .86 * Hash(i & 127, j & 63, 3) - y;
            double dist = dx * dx + dy * dy;
            if (dist < first) { second = first; first = dist; }
            else if (dist < second) second = dist;
        }
        return Bell((Math.Sqrt(second) - Math.Sqrt(first)) * 6);
    }

    static void MakeTexel(Surface kind, int x, int y, byte[] surface, double[] heights)
    {
        int idx = y * Size + x;
        double u = (x + .5) / Size, v = (y + .5) / Size;
        double speckle = Hash(x, y, 7) - .5;
        double broad = Noise(u, v, 4, 4, 8) + .5 * Noise(u, v, 8, 8, 5);
        double fleck = Noise(u, v, 64, 64, 6);
        double fine = Noise(u, v, 256, 256, 9);
        double shade, roughness, relief, inlay = 0;
        switch (kind)
        {
            case Surface.Ceramic:
                // Fine orange-peel coating and occasional mineral inclusions.
                double glaze = fine + .28 * fleck;
                double pore = Math.Max(0, glaze + .3 * speckle - .39) * 3;
                shade = .89 + .066 * broad + .068 * fleck + .06 * speckle - .22 * pore;
                roughness = .37 + .087 * broad + .14 * glaze + .11 * pore;
                relief = .054 * glaze + .014 * speckle - .105 * pore;
                break;
            case Surface.Graphite:
                // Soft urethane with staggered, inclined grip lozenges. They
                // read through reflected light rather than contrasting ink.
                double row = v * 32;
                double cx = Phase(u * 32 + .5 * Math.Floor(row));
                double cy = Phase(row - .5);
                double dx = Math.Max(Math.Abs(cx * .88 + cy * .475) - .162, 0);
                double dy = cx * .475 - cy * .88;
                double grip = 1 / (1 + Math.Exp((Math.Sqrt(dx * dx + dy * dy) - .14) * 46));
                double grit = fine + .72 * speckle;
                shade = .80 + .101 * broad + .064 * fleck + .11 * grit + .072 * grip;
                roughness = .658 + .087 * broad + .11 * grit - .103 * grip;
                relief = .179 * grip + .068 * grit + .08 * fleck;
                break;
            case Surface.Leather:
                // Two continuous seams, each with its own raised thread and
                // recessed stitch holes. Units inside this block are texels.
                double grain = Grain(128 * u + 1.33 * Noise(u,v,16,8,5) + .42 * fleck,
                                     64 * v + .76 * Noise(u,v,16,32,2) + .35 * fine);
                double seam = Math.Abs(Phase(u)) * Size - 178 + 1.6 * Noise(.5, v, 4, 8, 4);
                double run = Bell(seam / 3.7);
                double puckering = Bell(seam / 20) * Noise(u, v, 8, 64, 1);
                double along = Phase(64 * v) * 8;
                double across = Math.Abs(seam) - 6.2 + .061 * along;
                double hole = Bell(across / 1.68) * Bell((Math.Abs(along) - 3.35) / 1.48);
                double thread = Bell(across / 1.08) * Bell(Math.Max(0, Math.Abs(along) - 2.18) / 1.02);
                inlay = thread * .94;
                shade = .87 + .11 * broad + .076 * fleck + .091 * fine - .12 * grain
                      - .35 * run + .22 * puckering - .29 * hole;
                roughness = .54 + .105 * grain + .16 * fine + .10 * broad + .12 * hole;
                relief = -.116 * grain + .105 * fine - .63 * run + .26 * puckering
                       + .42 * thread - .27 * hole;
                break;
            default:
                double machine = Noise(u, v, 8, 512, 5) + .6 * Noise(u, v, 32, 256, 6);
                double buff = Noise(u, v, 4, 64, 10) + .21 * broad;
                double scratch = Math.Max(0, Noise(u, v + u, 8, 512, 6) - .30) * 6;
                shade = .84 + .12 * machine + .092 * buff + .055 * speckle - .102 * scratch;
                roughness = .344 + .196 * machine + .116 * buff + .057 * speckle + .194 * scratch;
                relief = .078 * machine + .026 * speckle + .055 * buff - .096 * scratch;
                break;
        }
        // TGA order B,G,R. Keep green for the roughness channel in BC1.
        surface[idx * 3] = Quantize(inlay);
        surface[idx * 3 + 1] = Quantize(roughness);
        surface[idx * 3 + 2] = Quantize(shade);
        heights[idx] = relief;
    }

    static void Save(string filename, byte[] pixels)
    {
        byte[] header = new byte[18];
        header[2] = 2;
        header[13] = header[15] = Size >> 8;
        header[16] = 24;
        header[17] = 32;
        using (var file = File.Create(filename))
        {
            file.Write(header, 0, header.Length);
            file.Write(pixels, 0, pixels.Length);
        }
    }

    static void Bake(string directory, Surface kind)
    {
        var surface = new byte[Size * Size * 3];
        var normal = new byte[surface.Length];
        var heights = new double[Size * Size];
        for (int y = 0; y < Size; ++y)
        for (int x = 0; x < Size; ++x)
            MakeTexel(kind, x, y, surface, heights);

        // Neighbours wrap on both axes, including the outermost texels.
        for (int y = 0; y < Size; ++y)
        for (int x = 0; x < Size; ++x)
        {
            int index = y * Size + x;
            double dx = heights[y * Size + (x + Size - 1) % Size] - heights[y * Size + (x + 1) % Size];
            double dy = heights[((y + Size - 1) % Size) * Size + x] - heights[((y + 1) % Size) * Size + x];
            double inv = .5 / Math.Sqrt(1 + dx * dx + dy * dy);
            normal[index * 3] = Quantize(.5 + inv);
            normal[index * 3 + 1] = Quantize(.5 + dy * inv);
            normal[index * 3 + 2] = Quantize(.5 + dx * inv);
        }
        string path = Path.Combine(directory, "T_Cabin" + kind);
        Save(path + "Surface.tga", surface);
        Save(path + "NormalMap.tga", normal);
    }

    public static void Generate(string directory)
    {
        Directory.CreateDirectory(directory);
        foreach (Surface kind in Enum.GetValues(typeof(Surface))) Bake(directory, kind);
    }
}
