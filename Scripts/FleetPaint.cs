// Original aircraft-space paint, etched detail and PBR source plates for Voyager.
// Run through New-FleetPaint.ps1. No fonts, source images or random global state.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

public static class FleetPaint
{
    const int Size = 1024;
    const float Scale = Size / 2560f;
    static readonly Color Ink = Color.FromArgb(24,41,54), Ice = Color.FromArgb(230,235,227);
    static readonly Color Warning = Color.FromArgb(241,133,43);
    static readonly Color[] Enamel = {
        Color.FromArgb(15,97,108), Color.FromArgb(181,73,27),
        Color.FromArgb(47,75,158), Color.FromArgb(14,60,153)
    };
    static readonly Color[] Accent = {
        Color.FromArgb(60,201,188), Color.FromArgb(239,172,75),
        Color.FromArgb(158,222,238), Color.FromArgb(249,146,42)
    };

    static void Stroke(Graphics g,Color c,float weight, params float[] path)
    {
        PointF[] points = new PointF[path.Length/2];
        for(int i=0;i<points.Length;i++) points[i]=new PointF(path[2*i],path[2*i+1]);
        using(var pen = new Pen(c,weight))
        {
            pen.LineJoin=LineJoin.Round;
            pen.StartCap=pen.EndCap=LineCap.Round;
            g.DrawLines(pen,points);
        }
    }

    static void Sweep(Graphics g,Color c,float w, float x,float y,float ax,float ay,float bx,float by,float ex,float ey)
    {
        using(var p=new Pen(c,w)) g.DrawBezier(p,x,y,ax,ay,bx,by,ex,ey);
    }

    static void Shape(Graphics g,Color c,params float[] p)
    {
        PointF[] v=new PointF[p.Length/2];
        for(int i=0;i<v.Length;i++)v[i]=new PointF(p[i*2],p[i*2+1]);
        using(var brush=new SolidBrush(c)) g.FillPolygon(brush,v);
    }

    static void Arc(Graphics g,Color c,float w,float x,float y,float r,float start=0,float angle=360)
    {
        using(var pen=new Pen(c,w))g.DrawArc(pen,x-r,y-r,r*2,r*2,start,angle);
    }

    // Narrow, cut-corner fleet numerals, readable from above the wing.
    static void Number(Graphics g,Color color,int model,float x,float y,float scale)
    {
        GraphicsState state=g.Save();
        g.TranslateTransform(x,y);g.ScaleTransform(scale,scale);
        Stroke(g,color,7,-35,-18,-29,-24,-12,-24,-6,-18,-6,18,-12,24,-29,24,-35,18,-35,-18);
        if(model==0)
        {
            Stroke(g,color,7,9,-10,24,-24,24,24);
            Stroke(g,color,7,10,24,36,24);
        }
        if(model==1) Stroke(g,color,7,6,-20,10,-24,30,-24,35,-19,35,-7,6,13,6,24,35,24);
        if(model==2)
        {
            Stroke(g,color,7,5,-24,30,-24,35,-19,35,18,30,24,5,24);
            Stroke(g,color,7,15,-1,33,-1);
        }
        if(model==3)
        {
            Stroke(g,color,7,27,24,27,-24,21,-24,4,5,4,8,36,8);
        }
        g.Restore(state);
    }

    // Four different unit devices. Survey compass, orbital sunrise, twin
    // slipstreams, diving falcon. The geometry here is in local centimetres.
    static void Device(Graphics g,int model,Color c,Color accent)
    {
        if(model==0)
        {
            Arc(g,c,9,0,0,53,-70,140);Arc(g,c,9,0,0,53,110,140);
            Shape(g,c,0,-84,29,23,0,9,-29,23);
            Shape(g,accent,0,80,11,24,-11,24);
        }
        if(model==1)
        {
            Arc(g,c,12,0,1,51,-178,176);
            Arc(g,accent,25,0,1,22,-176,172);
            for(int j=0;j<3;j++) Stroke(g,j==0?Ink:c,8,-64+j*14,13+j*14,64-j*14,13+j*14);
        }
        if(model==2)
        {
            Shape(g,c,-63,47,33,-82,11,-24,-13,25);
            Shape(g,c,-26,63,51,-33,33,22);
            Shape(g,accent,-2,76,62,8,45,55);
        }
        if(model==3)
        {
            Shape(g,c,-63,-60,-13,-29,0,-38,13,-29,63,-60,42,-16,12,-3,0,66,-13,-3,-42,-16);
            Shape(g,accent,-60,-7,-23,10,-14,41);
            Shape(g,accent,60,-7,23,10,14,41);
        }
    }

    static void Port(Graphics h,float x,float y,float size)
    {
        Arc(h,Color.White,2.8f,x,y,size);
        Arc(h,Color.Gray,4,x,y,size-6,20,210);
        Stroke(h,Color.White,3,x-size*.38f,y,x+size*.38f,y);
        Stroke(h,Color.White,4,x,y-size,x,y-size-3);
    }

    static void ServiceMark(Graphics g, int x, int y)
    {
        // Lift point, amber warning triangle and an asymmetrical inspection band.
        Stroke(g,Warning,4,x-13,y+9,x,y-13,x+13,y+9,x-13,y+9);
        Stroke(g,Ink,4,x+22,y-9,x+58,y-9);
        Stroke(g,Ink,3,x+22,y-1,x+51,y-1);
        Stroke(g,Ink,3,x+22,y+7,x+42,y+7);
    }

    static void DrawPlate(Graphics p,Graphics h,int model)
    {
        Color hue=Enamel[model], hot=Accent[model];
        bool shipLong=model==1, fighter=model==3;
        float aft=shipLong?2100:1460;
        var seam=Color.FromArgb(177,177,177);
        var hair=Color.FromArgb(114,114,114);
        var state=p.Save();
        p.TranslateTransform(840,fighter?1150:shipLong?1440:1050);
        if(fighter)p.ScaleTransform(.72f,.72f);
        Device(p,model,fighter?Ice:hue,hot);
        p.Restore(state);
        if(!fighter)
        {
            Number(p,Ink,model,840,shipLong?1570:1185,.94f);
            Port(h,840,578,34);
            Arc(p,Warning,6,840,578,19,195,139);
            // Flush service access outline and a central tail raceway.
            Stroke(h,seam,3,729,525,795,487,885,487,951,525);
            Stroke(h,seam,3,734,708,788,752,892,752,946,708);
            if(shipLong)
            {
                Arc(h,seam,4,840,1020,80); Arc(h,hair,6,840,1020,69);
                Arc(p,hue,12,840,1020,67,-125,245);
                Arc(p,hot,12,840,1020,67,133,69);
                for(int i=0;i<6;i++) Stroke(h,seam,4,802,990+i*12,878,990+i*12);
            }
        }
        for(int sign=-1;sign<=1;sign+=2)
        {
            var sp=p.Save();var sh=h.Save();
            p.TranslateTransform(840,0);h.TranslateTransform(840,0);
            p.ScaleTransform(sign,1);h.ScaleTransform(sign,1);
            // Flush nose latch. Keep the centre and the window sill clear.
            Sweep(h,seam,3,13,78,28,163,48,209,68,256);
            Sweep(p,hue,6,20,99,34,158,54,215,67,235);
            if(!fighter)
            {
                Stroke(h,hair,3,123,480,123,627,155,662,155,787);
                ServiceMark(p,37,671);
            }
            else ServiceMark(p,30,231);
            // Roof and wing-root joint lines follow the flight direction.
            if(!fighter)
            {
                Sweep(h,seam,3,47,345,47,516,103,524,103,731);
                Stroke(h,hair,3,103,731,103,aft-129,63,aft-81,63,aft+63);
                Stroke(p,hue,8,78,729,78,aft-182);
                Stroke(p,hot,6,78,aft-159,78,aft-119);
                Shape(p,hue,8,aft-196,22,aft-171,22,aft+28,8,aft+91);
                Port(h,43,aft-65,12);
            }
            else
            {
                Sweep(h,seam,3,94,854,66,1030,78,1222,39,1428);
                Stroke(p,hot,4,52,1249,33,1380);
            }
            float cy=fighter?1245:1426;
            p.TranslateTransform(0,cy);h.TranslateTransform(0,cy);
            // Swept tip flashes are unique to each wing planform.
            if(fighter)
            {
                Shape(p,hue,404,-260,705,-62,721,25,527,-105);
                Shape(p,hot,422,-196,697,-12,692,6);
                Shape(p,Ink,390,113,685,91,684,107,426,139);
                Sweep(h,hair,3,426,-148,497,-95,531,-57,654,-2);
            }
            else if(model==2)
            {
                Shape(p,hue,500,-160,709,-67,744,66,671,10);
                Shape(p,hot,507,-133,696,-15,704,1);
                Stroke(p,Ink,8,530,82,678,64);
            }
            else if(model==1)
            {
                Shape(p,hue,488,-146,711,-62,711,-27,600,-72);
                Shape(p,hot,651,-46,713,-19,713,83,666,95);
                Stroke(p,Ink,7,508,75,690,75);
            }
            else
            {
                Sweep(p,hue,20,508,-143,625,-50,676,-92,686,67);
                Sweep(p,hot,8,508,-115,609,-48,659,-70,666,61);
                Stroke(p,Ink,5,497,79,672,70);
            }
            Stroke(h,seam,3,410,112,612,112,664,98,727,98);
            Stroke(h,hair,3,618,-55,640,-20,640,53);
            Port(h,628,53,10);
            Stroke(h,hair,3,495,50,505,59,600,59,610,49);
            Stroke(p,Ink,4,515,43,582,43);
            Stroke(p,hot,4,592,43,604,43);
            float mark=fighter?516:564;
            if(sign==1)Number(p,Ink,model,mark,0,1.14f);
            else
            {
                p.TranslateTransform(mark,0);p.ScaleTransform(-.72f,.72f);
                Device(p,model,hue,hot);
            }
            p.Restore(sp);h.Restore(sh);
        }
        // Tail, flanks, then the unwrapped nacelle strip.
        // Rear pressure door is its own high-density island. All decoration
        // here is sized in cm relative to the centre of the boarding panel.
        var tailP=p.Save();var tailH=h.Save();
        p.TranslateTransform(345,2250);h.TranslateTransform(345,2250);
        p.ScaleTransform(2.75f,2.75f);h.ScaleTransform(2.75f,2.75f);
        float label=fighter?-22:-62;
        Number(p,Ice,model,0,label,fighter?.93f:1.05f);
        float bar=label+35;
        for(int s=-1;s<=1;s+=2)
        {
            Stroke(p,hot,2.5f,5*s,bar,31*s,bar,42*s,bar-9);
            Stroke(h,Color.White,1.5f,s*42,bar-63,s*56,bar-47,s*56,bar+12,s*36,bar+26);
            if(!fighter)
            {
                Stroke(p,hue,5,s*69,-81,s*69,-24,s*51,-6,s*51,33);
                Stroke(p,hot,3,s*69,-94,s*69,-86);
                Stroke(h,Color.White,2.1f,s*60,41,s*60,11,s*75,-4);
                for(int i=0;i<3;i++)Stroke(p,Ice,3,s*(22+i*10),36,s*(17+i*10),45);
            }
        }
        if(!fighter)
        {
            Arc(h,Color.White,2,0,17,12);
            Arc(p,hot,3,0,17,8,25,250);
            Stroke(p,Ice,3,-4,17,4,17);
        }
        p.Restore(tailP);h.Restore(tailH);
        Stroke(h,seam,3,1962,1194,1962,aft-92,2009,aft-50,2163,aft-50);
        Stroke(p,hue,10,1984,1224,1984,aft-118);
        Stroke(p,hot,5,1998,1242,1998,aft-118);
        Port(h,2058,aft-119,22);
        for(int i=0;i<3;i++)
            Stroke(h,seam,4,2107,260+i*19,2136,290+i*19);
        ServiceMark(p,2345,1276);
        for(int j=0;j<4;j++)
        {
            int col=2345+50*j;
            Stroke(h,hair,3,col,1154,col,1490);
            Stroke(h,seam,4,col,1523,col,1553);
        }
        Stroke(h,seam,3,2311,1242,2529,1242);
        Stroke(h,seam,4,2311,1510,2529,1510);
        Stroke(p,hue,15,2311,1478,2529,1478);
        Stroke(p,hot,5,2311,1495,2529,1495);
    }

static byte[] ReadPixels(Bitmap bitmap)
    {
        var data=bitmap.LockBits(new Rectangle(0,0,Size,Size),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);
        byte[] pixels=new byte[Size*Size*4];
        Marshal.Copy(data.Scan0,pixels,0,pixels.Length);
        bitmap.UnlockBits(data);
        return pixels;
    }

    static byte Byte(double value) { return (byte)Math.Max(0,Math.Min(255,Math.Round(value))); }

    // Tileable value noise. The same preparation pass works on the unmarked
    // grain used by autonomous ships and on all four painted hulls.
    static double Hash(int x,int y,int mask)
    {
        unchecked
        {
            uint z=(uint)((x&mask)*2246822519u+(y&mask)*3266489917u+7321);
            z=(z^(z>>16))*0x7feb352d;z=(z^(z>>15))*0x846ca68b;
            return (z^(z>>16))/4294967296.0-.5;
        }
    }
    static double Noise(int x,int y,int step)
    {
        int m=Size/step-1, a=x/step,b=y/step;
        double u=(x%step)/(double)step,v=(y%step)/(double)step;
        u=u*u*(3-2*u);v=v*v*(3-2*v);
        return (Hash(a,b,m)*(1-u)+Hash(a+1,b,m)*u)*(1-v)
              +(Hash(a,b+1,m)*(1-u)+Hash(a+1,b+1,m)*u)*v;
    }
    static void Tga(string name,int n,byte[] pixels)
    {
        byte[] header=new byte[18];
        header[2]=2;header[12]=(byte)n;header[13]=(byte)(n>>8);
        header[14]=(byte)n;header[15]=(byte)(n>>8);header[16]=24;header[17]=32;
        using(var file=File.Create(name+".tga"))
        {
            file.Write(header,0,18);file.Write(pixels,0,pixels.Length);
        }
    }
    static void Bake(string prefix, int model)
    {
        bool stock=model<0;
        int n=stock?512:Size;
        byte[] paint,stamp;
        using(var paintMap=new Bitmap(Size,Size))
        using(var height=new Bitmap(Size,Size))
        {
            using(var p=Graphics.FromImage(paintMap))
            using(var h=Graphics.FromImage(height))
            {
                p.Clear(Color.Transparent);h.Clear(Color.Black);
                p.SmoothingMode=h.SmoothingMode=SmoothingMode.AntiAlias;
                p.ScaleTransform(Scale,Scale);h.ScaleTransform(Scale,Scale);
                if(!stock)DrawPlate(p,h,model);
            }
            paint=ReadPixels(paintMap);stamp=ReadPixels(height);
        }
        var rgb=new byte[n*n*3];var normal=new byte[n*n*3];var finish=new byte[n*n*3];
        int step=Size/n;
        for(int y=0;y<n;++y)for(int x=0;x<n;++x)
        {
            int i=y*n+x,j=i*4,t=i*3;
            double grain=Hash(x,y,n-1), brush=Noise(x*step,y*step/8,2);
            double uneven=Noise(x*step,y*step,64)+Noise(x*step,y*step,16)*.6;
            double wear=stamp[j]/255.0, print=paint[j+3]/255.0;
            double body=(stock?221:233)+uneven*12+grain*7+brush*4-wear*112;
            double rough=126+uneven*30+grain*19+brush*13+wear*51-print*13;
            for(int k=0;k<3;k++)rgb[t+k]=Byte(body*(1-print)+paint[j+k]*print);
            // B stores recess depth, G is the enamel coverage to override the
            // underlying slot colour. R modulates the slot's nominal roughness.
            finish[t]=stock?Byte(rough):Byte(wear*255);
            finish[t+1]=stock?Byte(rough):Byte(print*255);
            finish[t+2]=Byte(rough);
            int row=y*n;
            double dx=(stamp[4*(row+(x+1)%n)]-stamp[4*(row+(x+n-1)%n)])*.0016+grain*.034+brush*.022;
            double dy=(stamp[4*((y+1)%n*n+x)]-stamp[4*((y+n-1)%n*n+x)])*.0016+grain*.017;
            double inv=127.5/Math.Sqrt(1+dx*dx+dy*dy);
            normal[t]=Byte(127.5+inv);
            normal[t+1]=Byte(127.5+dy*inv);
            normal[t+2]=Byte(127.5+dx*inv);
        }
        Tga(prefix+(stock?"Panels":"Paint"),n,rgb);
        Tga(prefix+(stock?"Normal":"NormalMap"),n,normal);
        Tga(prefix+(stock?"Roughness":"Finish"),n,finish);
    }
    public static void Generate(string directory)
    {
        Directory.CreateDirectory(directory);
        Bake(Path.Combine(directory,"T_Kestrel"),-1);
        string[] names={"Kestrel","Odyssey","Swift","Peregrine"};
        for(int i=0;i<names.Length;i++) Bake(Path.Combine(directory,"T_Fleet"+names[i]),i);
    }
}
