// Build-time orthographic rasterizer for the tree OBJ files emitted by
// bootstrap_voyager_nature.py. No editor viewport, lighting rig or render target
// is needed. Bake the original albedo and coverage, leaving sun and tint dynamic.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;

public static class CanopyBake
{
    const int Tile = 256, Pad = 8, AA = 2, Size = Tile * AA;

    struct Vertex
    {
        public double X, Y, Z, U, V;
        public Vertex Project(int view, double width, double height)
        {
            double angle = view * Math.PI / 3;
            double c = Math.Cos(angle), s = Math.Sin(angle);
            double x = view == 3 ? X : X * c + Y * s;
            double y = view == 3 ? .5 - Y / width : 1 - Z / height;
            return new Vertex {
                X = AA * (Pad + (Tile - Pad * 2) * (.5 + x / width)),
                Y = AA * (Pad + (Tile - Pad * 2) * y),
                Z = view == 3 ? Z : X * s - Y * c, U = U, V = V
            };
        }
    }

    static double Number(string s) { return double.Parse(s, CultureInfo.InvariantCulture); }
    static int Index(string s) { return int.Parse(s.Split('/')[0]) - 1; }
    static int Texel(double u, int n) { return Math.Min(n - 1, (int)((u - Math.Floor(u)) * n)); }

    static void Triangle(Vertex a, Vertex b, Vertex c, Bitmap map, Bitmap mask,
                         double[] depth, Color[] pixels)
    {
        double bx = b.X - a.X, by = b.Y - a.Y, cx = c.X - a.X, cy = c.Y - a.Y;
        double area = bx * cy - by * cx;
        if (Math.Abs(area) < 1e-8) return;
        int minX = Math.Max(0, (int)Math.Min(a.X, Math.Min(b.X, c.X)));
        int maxX = Math.Min(Size - 1, (int)Math.Max(a.X, Math.Max(b.X, c.X)));
        int minY = Math.Max(0, (int)Math.Min(a.Y, Math.Min(b.Y, c.Y)));
        int maxY = Math.Min(Size - 1, (int)Math.Max(a.Y, Math.Max(b.Y, c.Y)));
        for (int y = minY; y <= maxY; ++y)
        for (int x = minX; x <= maxX; ++x)
        {
            double dx = x + .5 - a.X, dy = y + .5 - a.Y;
            double j = (dx * cy - dy * cx) / area, k = (dy * bx - dx * by) / area;
            double i = 1 - j - k;
            if (i < 0 || j < 0 || k < 0) continue;
            int p = y * Size + x;
            double z = i * a.Z + j * b.Z + k * c.Z;
            if (z <= depth[p]) continue;
            int u = Texel(i * a.U + j * b.U + k * c.U, map.Width);
            int v = Texel(1 - i * a.V - j * b.V - k * c.V, map.Height);
            if (mask != null && (mask == map ? mask.GetPixel(u, v).A : mask.GetPixel(u, v).R) < 82) continue;
            depth[p] = z;
            pixels[p] = map.GetPixel(u, v);
        }
    }

    static void View(Bitmap atlas, int view, string[] lines, double width, double height,
                     Bitmap bark, Bitmap leaves, Bitmap mask)
    {
        var depth = new double[Size * Size];
        for (int i = 0; i < depth.Length; ++i) depth[i] = double.NegativeInfinity;
        var pixels = new Color[depth.Length];
        var points = new List<Vertex>();
        int uv = 0;
        bool wood = true;
        foreach (string line in lines)
        {
            // The generator writes aligned position/UV/normal indices.
            string[] t = line.Split(' ');
            switch (t[0])
            {
                case "v":
                    points.Add(new Vertex { X = Number(t[1]), Y = Number(t[2]), Z = Number(t[3]) });
                    break;
                case "vt":
                    Vertex pt = points[uv].Project(view, width, height);
                    pt.U = Number(t[1]); pt.V = Number(t[2]);
                    points[uv++] = pt;
                    break;
                case "usemtl": wood = t[1] == "M_NatureBark"; break;
                case "f":
                    Triangle(points[Index(t[1])], points[Index(t[2])], points[Index(t[3])],
                             wood ? bark : leaves, wood ? null : mask, depth, pixels);
                    break;
            }
        }
        for (int y = 0; y < Tile; ++y)
        for (int x = 0; x < Tile; ++x)
        {
            int r = 0, g = 0, b = 0, n = 0;
            for (int j = 0; j < AA; ++j)
            for (int i = 0; i < AA; ++i)
            {
                Color p = pixels[(y * AA + j) * Size + x * AA + i];
                if (p.A == 0) continue;
                r += p.R; g += p.G; b += p.B; ++n;
            }
            Color c = n == 0 ? Color.FromArgb(0, 62, 72, 38)
                             : Color.FromArgb(255 * n / (AA * AA), r / n, g / n, b / n);
            atlas.SetPixel(x + (view % 2) * Tile, y + (view / 2) * Tile, c);
        }
    }

    public static void Render(string species, double width, double height)
    {
        bool broad = species == "Broadleaf" || species == "WoodOak";
        bool fir = species == "WoodFir";
        bool woodland = fir || species == "WoodOak";
        string directory = woodland ? "Woodland/" : "Meshes/";
        var lines = File.ReadAllLines(directory + "SM_" + species + "_LOD2.obj");
        using (var bark = new Bitmap("Textures/pine_bark_diff_2k.jpg"))
        using (var leaves = new Bitmap(fir ? "Woodland/T_FirSpray.png"
                                             : broad ? "Textures/tree_small_02_leaves_diff_2k.jpg"
                                             : "Textures/pine_sapling_small_twig_diff_2k.jpg"))
        using (var mask = broad ? new Bitmap("Textures/tree_small_02_leaves_alpha_2k.png") : null)
        using (var atlas = new Bitmap(Tile * 2, Tile * 2))
        {
            for (int i = 0; i < 4; ++i)
                View(atlas, i, lines, width, height, bark, leaves, fir ? leaves : mask);
            atlas.Save((woodland ? directory : "Textures/") + "T_Canopy" + species + ".png", ImageFormat.Png);
        }
    }
}
