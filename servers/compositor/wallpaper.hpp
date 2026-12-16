#pragma once

// Included inside the graphics renderer. Evaluate curves once per column.
// Both the desktop and its thumbnails sample the same normalized artwork.
namespace art {
inline float wave(float turns) {
    float x=turns+16;
    x=2*(x-int(x))-1;
    float y=4*x*(__builtin_fabsf(x)-1);
    return y*(.775f+.225f*__builtin_fabsf(y));
}
inline Color gradient(Color a,Color b,float t) {
    return blend(a,b,clamp(int(255*t),0,255));
}
struct Column {
    float u, ridge[6], light;
    void prepare(float x,int style) {
        u=x;
        if (style==3) {
            // Wind-swept sand, with different slopes on each side of the crest.
            for (int j=0;j<5;j++)
                ridge[j]=.49f+.105f*j+.069f*wave(.82f*x+j*.38f)
                         +.024f*wave(1.6f*x+j*.16f)+.09f*(x-.5f)*(j%2?1:-1);
        } else if (style==4) {
            light=.65f+.24f*wave(3*x)+.08f*wave(14*x)+.04f*wave(64*x);
            ridge[0]=.35f+.094f*wave(1.14f*x)+.037f*wave(2.35f*x);
            for (int j=1;j<=3;j++)
                ridge[j]=.47f+.066f*j-.13f*__builtin_fabsf(x-.58f)
                    +.059f*wave(x*1.8f+j*.38f)+.026f*wave(5*x+j*.23f)
                    +.011f*wave(12*x+j)+.004f*wave(31*x+j*.1f);
        } else if (style==5) {
            for (int j=0;j<6;j++)
                ridge[j]=.15f+.146f*j+.25f*wave(.73f*x+.06f*j)
                    +.069f*wave(1.31f*x+.14f*j)-.15f*(x-.5f);
        }
    }
    Color dunes(float v) const {
        constexpr Color sun[]={0xffcc85,0xffa260,0xff8054,0xd45447,0xa74046};
        constexpr Color shade[]={0xd76a60,0xb43d50,0x802e4d,0x462348,0x201a36};
        for (int i=4;i>=0;--i) if (v>=ridge[i]) {
            float t=v-ridge[i];
            auto c=gradient(sun[i],shade[i],.28f+3.5f*t+.38f*wave(u*.93f+.38f*i));
            return blend(c,0xffdf9d,glow(t,.0017f,128));
        }
        float d=square((u-.63f)*1.6f)+square(v-.33f);
        if (d<.008f) return 0xfff4c6;
        auto sky=gradient(0x512566,0xff9073,v*2.5f);
        return blend(sky,0xffcf80,glow(d,.17f,194));
    }
    Color aurora(float v,unsigned seed) const {
        bool lake=v>.68f;
        float z=lake?1.36f-v+.00012f*int(seed%65)-.004f:v;
        auto c=gradient(0x080f32,0x4765a9,z*1.43f);
        float t=z-ridge[0];
        c=blend(c,0x44ffd2,int(light*glow(t,t<0?.18f:.023f,213)));
        c=blend(c,0xb3ffe1,int(light*glow(t,.007f,97)));
        if (!lake && seed%369==0) c=blend(c,0xffffff,86+(seed>>25));
        float d=square((u-.65f)*1.6f)+square(z-.368f);
        c=d<.0014f?0xfff8d9:blend(c,0xc6fff5,glow(d,.009f,93));
        constexpr Color peaks[]={0x485994,0x243969,0x101f44};
        for (int j=1;j<=3;j++)
            if (z>ridge[j]) c=gradient(peaks[j-1],0x061733,4*(z-ridge[j]));
        if (lake) {
            c=blend(c,0x03102c,84+int(seed%24));
            c=blend(c,0x86ffef,glow(u-.65f,.025f,seed%76));
        }
        return c;
    }
    Color silk(float v) const {
        constexpr Color colors[]={0x7263fc,0xb991ff,0x3c86ff,0x06d1dc,0x98ffdf,0x1085b8};
        for (int i=5;i>=0;--i) if (v>=ridge[i]) {
            float t=v-ridge[i];
            auto c=blend(0x0b143b,colors[i],glow(t,.09f,198));
            c=blend(c,0xe2ffff,glow(t,.002f,154));
            return blend(c,0x071331,glow(u-.1f,.32f,153));
        }
        return gradient(0x100c30,0x483689,u);
    }
    Color sample(int style,float v,unsigned seed) const {
        if (style>=3) {
            auto c=style==3?dunes(v):style==4?aurora(v,seed):silk(v);
            return blend(c,seed&16?0xffffff:0,seed&7);
        }
        float d=v-(.145f+.81f*square(u-1.12f));
        float band=v-(.39f+.85f*square(u-.12f));
        auto c=blend(0x07090f,0x132b4f,glow(u+v-.4f,.39f,134));
        c=blend(c,0x473493,glow(band,.15f,139));
        c=blend(c,0x3c8fee,glow(d,.13f,138));
        if (d<0 && seed%471==0) c=blend(c,0xe6f1ff,36+(seed>>25));
        if (d>=0) {
            c=blend(0x060915,0x1d2055,glow(d,.083f,176));
            c=blend(c,0x482885,glow(band,.18f,105));
        }
        c=blend(c,0x23beff,glow(d,.013f,112));
        c=blend(c,0xa4ecff,glow(d,.0013f,189));
        c=blend(c,0x8f7cff,glow(band,.028f,50));
        return blend(c,0xffffff,seed&3);
    }
};
}
