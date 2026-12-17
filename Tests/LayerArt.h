#pragma once
#import <CoreText/CoreText.h>
#include <vector>
// The graphic is painted once into a transparent atlas. The two strips
// have independent poses and are sampled using separate subrectangles.
struct LayerArt {
    static constexpr int width=1024,strip=144,height=strip*2;
    std::vector<uint8_t> pixels;
    explicit LayerArt(bool openVR):pixels(width*height*4){
        auto space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        auto context=CGBitmapContextCreate(pixels.data(),width,height,8,width*4,space,
            kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
        CHECK(context);CGColorSpaceRelease(space);
        auto box=[&](float x,float y,float w,float h,float r,float red,float green,float blue,float opacity){
            auto path=CGPathCreateWithRoundedRect(CGRectMake(x,y,w,h),r,r,nullptr);
            CGContextAddPath(context,path);CGContextSetRGBFillColor(context,red,green,blue,opacity);
            CGContextFillPath(context);CGPathRelease(path);
        };
        auto text=[&](NSString* value,float x,float y,float size){
            auto font=CTFontCreateWithName(CFSTR("Menlo-Bold"),size,nullptr);
            auto ink=CGColorCreateGenericRGB(.93f,.98f,1,1);
            auto message=[[NSAttributedString alloc] initWithString:value attributes:@{
                (__bridge NSString*)kCTFontAttributeName:(__bridge id)font,
                (__bridge NSString*)kCTForegroundColorAttributeName:(__bridge id)ink}];
            auto line=CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)message);
            CGContextSetTextPosition(context,x,y);CTLineDraw(line,context);
            CFRelease(line);CGColorRelease(ink);CFRelease(font);
        };
        for(int i=0;i<2;++i){
            int y=i?0:strip;
            float r=i?1:.18f,g=i?.65f:.94f,b=i?.2f:.81f;
            box(2,y+2,1020,140,38,r,g,b,.85);
            box(5,y+5,1014,134,35,.024,.073,.126,1);
            box(24,y+24,96,96,23,r,g,b,1);
            for(int j=0;j<=i;j++)box(44,y+47+j*27,56,i?19:48,6,.02,.1,.16,1);
            text(i?@"CURVED  /  TRIGGER":openVR?@"OPENVR   /   QUAD":@"OPENXR 1.1  /  QUAD",160,y+53,i?54:51);
            for(int j=0;j<4;++j)box(846+36*j,y+43,18,58,8,r,g,b,j<3?1:.25);
        }
        CGContextRelease(context);
        // Upload straight alpha so the runtime can premultiply after sRGB decoding.
        for(size_t i=0;i<pixels.size();i+=4)if(pixels[i+3])
            for(int c=0;c<3;c++)pixels[i+c]=uint8_t(std::min(255,pixels[i+c]*255/pixels[i+3]));
    }
};
