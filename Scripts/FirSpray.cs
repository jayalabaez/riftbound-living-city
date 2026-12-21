// Offline generation of one feathery conifer branch for crossed foliage cards.
using System;
using System.Drawing;
using System.Drawing.Imaging;

public static class FirSpray
{
    static void Shoot(Graphics g, Random rng, float x, float y, double angle, double length, int depth)
    {
        int steps = depth == 2 ? 20 : depth == 1 ? 14 : 10;
        double step = length / steps, bend = (rng.NextDouble() - .5) * .6;
        int tone = rng.Next(0, 17) - 10;
        using (var p = new Pen(Color.FromArgb(81, 65, 42)))
        {
            for (int i = 1; i <= steps; i++)
            {
                double f = (double)i / steps;
                angle += bend / steps;
                float nx = x + (float)(Math.Sin(angle) * step);
                float ny = y - (float)(Math.Cos(angle) * step);
                p.Width = (float)((depth * 3.3 + 1.7) * (1.12 - f) + 1);
                g.DrawLine(p, x, y, nx, ny);
                x = nx;
                y = ny;
                if (depth > 0)
                {
                    if (depth == 2 && i < 3) continue;
                    int side = i % 2 == 0 ? -1 : 1;
                    double size = (.35 + rng.NextDouble() * .15) * Math.Sqrt(1.1 - f);
                    double a = angle + side * (.79 + rng.NextDouble() * .47 - f * .28);
                    Shoot(g, rng, x, y, a, length * size, depth - 1);
                }
                else
                {
                    for (int j = -1; j <= 1; j++)
                    {
                        double a = angle + j * (.7 + rng.NextDouble() * .55) + rng.NextDouble() * .26;
                        float len = (float)(10 + rng.NextDouble() * 17);
                        int value = (int)(f * 21) + tone + rng.Next(-11, 14);
                        using (var needle = new Pen(Color.FromArgb(56 + value, 84 + value, 43 + value), 2.6f))
                            g.DrawLine(needle, x, y, x + len * (float)Math.Sin(a), y - len * (float)Math.Cos(a));
                    }
                }
            }
        }
    }

    public static void Bake()
    {
        using (var tex = new Bitmap(1024, 1024))
        {
            using (var g = Graphics.FromImage(tex))
            {
                g.Clear(Color.FromArgb(0, 61, 84, 48));
                g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                Shoot(g, new Random(13819), 515, 1011, .04, 873, 2);
            }
            tex.Save("Woodland/T_FirSpray.png", ImageFormat.Png);
        }
    }
}
