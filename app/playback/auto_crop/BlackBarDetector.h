#pragma once
#include <QImage>
#include <QRectF>
#include <cmath>

namespace AutoCrop {
inline const QRectF full{0,0,1,1};
inline bool close(const QRectF &a,const QRectF &b) {
    return std::abs(a.left()-b.left())<.015 && std::abs(a.top()-b.top())<.015 &&
           std::abs(a.right()-b.right())<.015 && std::abs(a.bottom()-b.bottom())<.015;
}
// Empty = insufficient information (fade, blank frame). Full = no safe crop.
inline QRectF detect(const QImage &src,bool force) {
    if(src.isNull()) return {};
    auto g=src.scaled(320,320,Qt::KeepAspectRatio,Qt::FastTransformation)
              .convertToFormat(QImage::Format_Grayscale8);
    const int w=g.width(),h=g.height();
    if(qMin(w,h)<40) return {};
    int bright=0;
    for(int y=0;y<h;y++) {
        auto line=g.constScanLine(y);
        for(int x=0;x<w;x++) bright+=line[x]>44;
    }
    if(bright<w*h/40) return {};
    auto edge=[&](bool rows,bool reverse) {
        const int n=rows?h:w,len=rows?w:h;
        int run=0;
        for(int i=0;i<n/2;i++) {
            int j=reverse?n-1-i:i;
            const auto *p=g.constBits()+(rows?j*g.bytesPerLine():j);
            int stride=rows?1:g.bytesPerLine(), lit=0,sum=0,sq=0;
            for(int k=0;k<len;k++) {
                int v=p[k*stride];
                lit+=v>32;
                v=qMin(v,48);
                sum+=v; sq+=v*v;
            }
            double mean=double(sum)/len;
            bool black=force ? lit<.22*len && mean<22 :
                lit<.025*len && mean<14 && sq/double(len)-mean*mean<90;
            run=black?0:run+1;
            if(run>=3) return i-2;
        }
        return 0;
    };
    auto pair=[&](bool rows,int n) {
        int a=edge(rows,false),b=edge(rows,true);
        if(qMax(a,b)<.035*n || a+b>.86*n) return std::pair{0,0};
        if(!force) {
            // A title or subtitle can interrupt one edge. Keep that whole band.
            if(qMin(a,b)<.025*n) return std::pair{0,0};
            if(std::abs(a-b)>.08*n) a=b=qMin(a,b);
        }
        return std::pair{a,b};
    };
    auto [l,r]=pair(false,w);
    auto [t,b]=pair(true,h);
    return {double(l)/w,double(t)/h,double(w-l-r)/w,double(h-t-b)/h};
}

// A poster may be independent artwork. Never write its bounds to the video.
inline QImage poster(const QImage &image) {
    const auto bounds=detect(image,false);
    if (bounds.isEmpty() || bounds==full) return image;
    const int w=image.width(),h=image.height();
    const auto pixels=QRectF(bounds.x()*w,bounds.y()*h,bounds.width()*w,bounds.height()*h)
                       .toAlignedRect().intersected(image.rect());
    return pixels.isEmpty() ? image : image.copy(pixels);
}
}
